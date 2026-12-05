/*
  Billy Horoscope — firmware ESP32 pour Big Mouth Billy Bass
  ===========================================================
  Appui sur le bouton : le poisson lit l'horoscope du jour (signe Poissons)
  en bougeant la bouche en rythme, tête sortie, avec quelques coups de queue
  pendant les silences.

  Fonctionnement
  - Une tâche de fond se connecte au WiFi au démarrage puis toutes les
    SYNC_INTERVAL_MS, lit today.json et, si la date a changé, télécharge
    today.mp3 dans LittleFS (fichier temporaire puis renommage : le cache
    n'est jamais cassé). Le WiFi est coupé entre deux synchronisations.
  - La boucle principale ne fait que : bouton, décodage MP3, machines à états
    des moteurs. Elle ne bloque jamais pendant la lecture (pas de delay).
  - Sans WiFi : le dernier horoscope en cache est rejoué. Sans cache : deux
    battements de bouche.

  Matériel
  - ESP32 DevKit (ESP32-WROOM-32, sans PSRAM)
  - Ampli I2S MAX98357A : BCLK=GPIO26, LRC=GPIO25, DIN=GPIO22
  - Pont en H MX1508 (pas de broche enable, PWM directement sur les entrées) :
      IN1=GPIO32, IN2=GPIO33 -> MOTOR-A = corps (tête / queue)
      IN3=GPIO18, IN4=GPIO19 -> MOTOR-B = bouche (rappel par ressort)
  - Bouton d'origine entre GPIO27 et GND (INPUT_PULLUP)

  Dépendances
  - Core arduino-esp32 3.x (carte "ESP32 Dev Module", FQBN esp32:esp32:esp32)
  - Bibliothèque ESP8266Audio (Earle F. Philhower) >= 2.0
  - secrets.h : copier secrets.h.example en secrets.h et le renseigner

  Compilation
    arduino-cli core install esp32:esp32
    arduino-cli lib install ESP8266Audio
    arduino-cli compile --fqbn esp32:esp32:esp32 firmware/billy_horoscope
  Avec le core 3.3.12 et ESP8266Audio 2.4.3, le binaire occupe 92 % de la
  partition applicative par défaut (1,2 Mo appli / 1,5 Mo LittleFS). S'il
  venait à déborder, compiler avec
    --fqbn esp32:esp32:esp32:PartitionScheme=no_ota   (2 Mo appli / 2 Mo LittleFS)

  Les traces série (115200 bauds) sont volontairement sans accents.
*/

#include <Arduino.h>
#include <WiFi.h>
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include <LittleFS.h>

#include <AudioFileSourceLittleFS.h>
#include <AudioFileSourceID3.h>
#include <AudioGeneratorMP3.h>
#include <AudioOutputI2S.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "secrets.h manquant : copie secrets.h.example en secrets.h et renseigne WIFI_SSID, WIFI_PASSWORD et HOROSCOPE_BASE_URL."
#endif

// ============================================================================
//  RÉGLAGES — tout ce qui se calibre est ici
// ============================================================================

// ---- Broches ---------------------------------------------------------------
const uint8_t PIN_I2S_BCLK  = 26;  // MAX98357A BCLK
const uint8_t PIN_I2S_LRC   = 25;  // MAX98357A LRC (word select)
const uint8_t PIN_I2S_DIN   = 22;  // MAX98357A DIN (sortie de données de l'ESP32)
const uint8_t PIN_BODY_IN1  = 32;  // MX1508 IN1 (corps)
const uint8_t PIN_BODY_IN2  = 33;  // MX1508 IN2 (corps)
const uint8_t PIN_MOUTH_IN3 = 18;  // MX1508 IN3 (bouche)
const uint8_t PIN_MOUTH_IN4 = 19;  // MX1508 IN4 (bouche)
const uint8_t PIN_BUTTON    = 27;  // bouton vers GND, INPUT_PULLUP

// ---- Sens des moteurs ------------------------------------------------------
// Passer à true si le moteur force dans le mauvais sens (au lieu de recâbler).
const bool MOUTH_REVERSED = false;  // sens "avant" = la bouche s'ouvre
const bool BODY_REVERSED  = false;  // sens "avant" = la tête sort ; sens inverse = la queue bat

// ---- PWM moteurs -----------------------------------------------------------
const uint32_t MOTOR_PWM_HZ   = 20000;  // inaudible ; descendre vers 1000 si le couple manque
const uint8_t  MOTOR_PWM_BITS = 8;      // rapports cycliques ci-dessous sur 0..255

// ---- Bouton ----------------------------------------------------------------
const uint32_t BUTTON_DEBOUNCE_MS = 30;
// Après un appui pris en compte, les suivants sont ignorés pendant ce délai :
// un contact qui rebondit (vieux bouton, fil tenu à la main) lançait puis
// arrêtait la lecture dans la foulée.
const uint32_t BUTTON_LOCKOUT_MS  = 500;

// ---- Audio -----------------------------------------------------------------
// Volume logiciel, 0.0 .. 4.0. Le haut-parleur d'origine ne supporte que 0,5 W
// alors que l'ampli peut en fournir plus du triple : partir bas, monter à l'oreille,
// et redescendre dès que le son grésille.
const float AUDIO_GAIN = 0.8f;
// Tampon I2S : AUDIO_DMA_BUFFERS x AUDIO_DMA_FRAMES échantillons, soit environ
// 64 ms à 24 kHz. Le son sort du haut-parleur avec ce retard par rapport au
// moment où le décodeur produit l'échantillon (voir MOUTH_DELAY_MS).
const int AUDIO_DMA_BUFFERS = 6;      // >= 3
const int AUDIO_DMA_FRAMES  = 256;    // échantillons stéréo par tampon

// ---- Synchro de la bouche --------------------------------------------------
const uint32_t PEAK_WINDOW_MS        = 20;    // fenêtre de mesure de l'amplitude crête
const uint16_t MOUTH_OPEN_THRESHOLD  = 6000;  // crête (0..32767, avant volume) qui ouvre la bouche
const uint16_t MOUTH_CLOSE_THRESHOLD = 3500;  // crête sous laquelle la bouche est relâchée (hystérésis)
// Retard appliqué aux mesures avant d'agir sur la bouche : environ le retard du
// tampon I2S moins le temps de réaction mécanique. Augmenter si la bouche est
// en avance sur le son, diminuer (jusqu'à 0) si elle est en retard.
const uint32_t MOUTH_DELAY_MS        = 30;
const int      MOUTH_KICK_PWM        = 255;   // impulsion d'ouverture (plein PWM)
const uint32_t MOUTH_KICK_MS         = 50;    // durée de l'impulsion
const int      MOUTH_HOLD_PWM        = 110;   // maintien ouvert (réduit pour ne pas chauffer en butée)
const uint32_t MOUTH_MIN_OPEN_MS     = 60;    // durée minimale bouche ouverte
const uint32_t MOUTH_MIN_CLOSED_MS   = 40;    // durée minimale bouche relâchée
const bool     LOG_PEAKS             = false; // true : trace chaque crête (traceur série) pour régler les seuils

// ---- Corps : tête ----------------------------------------------------------
// Tête désactivée (les deux PWM à 0) : sur ce poisson, la sortie « tête » du
// réducteur ne transmet plus le mouvement, et le sens "avant" ne fait que plaquer
// la queue vers l'intérieur. Valeurs d'origine si la tête est réparée : 255 et 110.
const int      HEAD_KICK_PWM = 0;    // impulsion pour sortir la tête
const uint32_t HEAD_KICK_MS  = 300;
const int      HEAD_HOLD_PWM = 0;    // maintien de la tête sortie

// ---- Corps : queue pendant les silences ------------------------------------
// Une voix de synthèse marque des pauses courtes (une virgule dure 0,2 à 0,3 s) :
// avec un seuil plus long, la queue ne bat presque jamais.
const uint32_t BODY_SILENCE_MS = 250;  // silence au-delà duquel la queue bat
const uint8_t  TAIL_FLAP_COUNT = 2;    // coups de queue par silence (0 = désactivé)
const uint8_t  TAIL_END_FLAPS  = 3;    // coups de queue quand l'horoscope est terminé (0 = désactivé)
const int      TAIL_PWM        = 255;
const uint32_t TAIL_ON_MS      = 180;  // moteur alimenté
const uint32_t TAIL_OFF_MS     = 180;  // moteur relâché entre deux coups

// ---- Signal "pas d'horoscope en cache" -------------------------------------
const uint8_t  NO_CACHE_BEATS = 2;     // battements de bouche
const uint32_t BEAT_OPEN_MS   = 180;
const uint32_t BEAT_CLOSED_MS = 220;

// ---- Réseau et cache -------------------------------------------------------
const uint32_t SYNC_INTERVAL_MS     = 3UL * 60UL * 60UL * 1000UL;  // entre deux vérifications réussies
const uint32_t SYNC_RETRY_MS        = 10UL * 60UL * 1000UL;        // après un échec
const uint32_t WIFI_JOIN_TIMEOUT_MS = 20000;
const uint16_t NET_HTTP_TIMEOUT_MS  = 15000;
const int      JSON_MAX_BYTES       = 8192;
const int      MP3_MIN_BYTES        = 2000;
const int      MP3_MAX_BYTES        = 600 * 1024;  // ~100 s à 48 kbit/s
const uint32_t SYNC_TASK_STACK      = 12288;       // octets (poignée de main TLS comprise)

const char *const MP3_PATH  = "/today.mp3";
const char *const TMP_PATH  = "/today.tmp";
const char *const DATE_PATH = "/today.date";

// ---- Divers ----------------------------------------------------------------
const uint32_t IDLE_LOOP_DELAY_MS = 5;  // pause de la boucle hors lecture uniquement

// ============================================================================
//  Sortie I2S avec mesure de l'amplitude crête
// ============================================================================

struct PeakWindow {
  uint32_t dueMs;  // instant à partir duquel la mesure doit agir sur la bouche
  uint16_t peak;   // amplitude crête de la fenêtre (0..32767)
};

// Dérive AudioOutputI2S : chaque échantillon accepté par le tampon I2S est
// aussi analysé. Toutes les PEAK_WINDOW_MS, la crête de la fenêtre est mise en
// file avec une échéance (maintenant + MOUTH_DELAY_MS) ; la boucle principale
// dépile les mesures arrivées à échéance. Tout se passe dans la tâche loop().
class MouthSyncOutput : public AudioOutputI2S {
public:
  MouthSyncOutput() : AudioOutputI2S() {
    resetAnalysis();
  }

  virtual bool ConsumeSample(int16_t sample[2]) override {
    // Tampon I2S plein : le décodeur représentera le même échantillon plus
    // tard, il ne faut donc pas le compter deux fois.
    if (!AudioOutputI2S::ConsumeSample(sample)) {
      return false;
    }

    int32_t level = sample[LEFTCHANNEL];
    if (level < 0) {
      level = -level;
    }
    if (channels == 2) {
      int32_t right = sample[RIGHTCHANNEL];
      if (right < 0) {
        right = -right;
      }
      if (right > level) {
        level = right;
      }
    }
    if (level > 32767) {
      level = 32767;
    }
    if (level > _peak) {
      _peak = level;
    }

    uint32_t windowSamples = (uint32_t)hertz * PEAK_WINDOW_MS / 1000UL;
    if (windowSamples == 0) {
      windowSamples = 1;
    }
    if (++_count >= windowSamples) {
      push((uint16_t)_peak);
      _peak = 0;
      _count = 0;
    }
    return true;
  }

  void resetAnalysis() {
    _peak = 0;
    _count = 0;
    _head = 0;
    _tail = 0;
  }

  // Renvoie true et la crête de la plus ancienne mesure arrivée à échéance.
  bool popDue(uint32_t now, uint16_t &peak) {
    if (_tail == _head) {
      return false;
    }
    if ((int32_t)(now - _ring[_tail].dueMs) < 0) {
      return false;
    }
    peak = _ring[_tail].peak;
    _tail = (_tail + 1) % RING_SIZE;
    return true;
  }

private:
  static const uint8_t RING_SIZE = 64;  // 64 x 20 ms : marge large devant MOUTH_DELAY_MS

  void push(uint16_t peak) {
    _ring[_head].dueMs = millis() + MOUTH_DELAY_MS;
    _ring[_head].peak = peak;
    _head = (_head + 1) % RING_SIZE;
    if (_head == _tail) {  // file pleine : la mesure la plus ancienne est perdue
      _tail = (_tail + 1) % RING_SIZE;
    }
  }

  PeakWindow _ring[RING_SIZE];
  uint8_t _head;
  uint8_t _tail;
  int32_t _peak;
  uint32_t _count;
};

// ============================================================================
//  États
// ============================================================================

enum PlayState : uint8_t {
  PLAY_IDLE,      // rien ne joue
  PLAY_RUNNING,   // décodage MP3 en cours
  PLAY_DRAINING   // fichier terminé, on vide le tampon I2S avec du silence
};

enum MouthState : uint8_t {
  MOUTH_RELEASED,  // moteur relâché, le ressort ferme la bouche
  MOUTH_KICK,      // impulsion d'ouverture
  MOUTH_HOLD       // maintien ouvert à PWM réduit
};

enum BodyState : uint8_t {
  BODY_IDLE,       // moteur relâché
  BODY_HEAD_KICK,  // impulsion pour sortir la tête
  BODY_HEAD_HOLD,  // tête maintenue sortie
  BODY_TAIL_ON,    // coup de queue : moteur alimenté en sens inverse
  BODY_TAIL_OFF    // coup de queue : moteur relâché
};

// ---- Audio ----
static MouthSyncOutput *audioOut = nullptr;
static AudioGeneratorMP3 *mp3 = nullptr;
static AudioFileSourceLittleFS *audioFile = nullptr;
static AudioFileSourceID3 *audioId3 = nullptr;

static PlayState playState = PLAY_IDLE;
static uint32_t playStartMs = 0;
static uint32_t drainFramesLeft = 0;
static uint32_t drainDeadlineMs = 0;

// ---- Bouche ----
static MouthState mouthState = MOUTH_RELEASED;
static uint32_t mouthStateMs = 0;   // entrée dans l'état courant
static uint32_t mouthOpenedMs = 0;  // début de l'ouverture en cours
static bool mouthWantOpen = false;  // consigne (analyse audio ou battements)

// ---- Battements de bouche (signal sans cache) ----
static uint8_t beatsLeft = 0;
static bool beatOpen = false;
static uint32_t beatMs = 0;

// ---- Corps ----
static BodyState bodyState = BODY_IDLE;
static uint32_t bodyStateMs = 0;
static uint32_t lastSoundMs = 0;     // dernière fenêtre non silencieuse
static bool silenceHandled = false;  // la queue a déjà battu pour le silence en cours
static uint8_t tailFlapsLeft = 0;

// ---- Bouton ----
static bool buttonRaw = false;
static bool buttonStable = false;
static uint32_t buttonChangeMs = 0;

// ---- Cache et synchronisation ----
static bool fsReady = false;
static char cachedDate[16] = "";
// Partagés entre la tâche de synchronisation et loop() :
static volatile bool isPlaying = false;     // écrit par loop(), lu par la tâche
static volatile bool pendingReady = false;  // TMP_PATH complet, à valider par loop()
static char pendingDate[16] = "";           // écrit par la tâche avant pendingReady = true

// ============================================================================
//  Moteurs (MX1508 : PWM sur une entrée, l'autre à 0 ; les deux à 0 = roue libre)
// ============================================================================

// duty > 0 : sens "avant" ; duty < 0 : sens inverse ; 0 : moteur relâché.
static void motorWrite(uint8_t pinA, uint8_t pinB, bool reversed, int duty) {
  if (reversed) {
    duty = -duty;
  }
  if (duty > 0) {
    ledcWrite(pinB, 0);
    ledcWrite(pinA, (uint32_t)duty);
  } else if (duty < 0) {
    ledcWrite(pinA, 0);
    ledcWrite(pinB, (uint32_t)(-duty));
  } else {
    ledcWrite(pinA, 0);
    ledcWrite(pinB, 0);
  }
}

static void mouthDrive(int duty) {
  motorWrite(PIN_MOUTH_IN3, PIN_MOUTH_IN4, MOUTH_REVERSED, duty);
}

static void bodyDrive(int duty) {
  motorWrite(PIN_BODY_IN1, PIN_BODY_IN2, BODY_REVERSED, duty);
}

static void motorsBegin() {
  const uint8_t pins[] = { PIN_BODY_IN1, PIN_BODY_IN2, PIN_MOUTH_IN3, PIN_MOUTH_IN4 };
  for (uint8_t i = 0; i < sizeof(pins); i++) {
    if (!ledcAttach(pins[i], MOTOR_PWM_HZ, MOTOR_PWM_BITS)) {
      Serial.printf("[moteur] ERREUR : PWM impossible sur GPIO%u\n", pins[i]);
    }
    ledcWrite(pins[i], 0);
  }
}

// ============================================================================
//  Bouche
// ============================================================================

static void mouthRelease(uint32_t now) {
  mouthDrive(0);
  mouthState = MOUTH_RELEASED;
  mouthStateMs = now;
}

static void mouthUpdate(uint32_t now) {
  switch (mouthState) {
    case MOUTH_RELEASED:
      if (mouthWantOpen && (now - mouthStateMs) >= MOUTH_MIN_CLOSED_MS) {
        mouthDrive(MOUTH_KICK_PWM);
        mouthState = MOUTH_KICK;
        mouthStateMs = now;
        mouthOpenedMs = now;
      }
      break;

    case MOUTH_KICK:
      if (!mouthWantOpen && (now - mouthOpenedMs) >= MOUTH_MIN_OPEN_MS) {
        mouthRelease(now);
      } else if ((now - mouthStateMs) >= MOUTH_KICK_MS) {
        mouthDrive(MOUTH_HOLD_PWM);
        mouthState = MOUTH_HOLD;
        mouthStateMs = now;
      }
      break;

    case MOUTH_HOLD:
      if (!mouthWantOpen && (now - mouthOpenedMs) >= MOUTH_MIN_OPEN_MS) {
        mouthRelease(now);
      }
      break;
  }
}

// ---- Battements (hors lecture) : pilotent la consigne de la bouche ----

static void beatsStart(uint8_t count, uint32_t now) {
  if (count == 0) {
    return;
  }
  beatsLeft = count;
  beatOpen = true;
  beatMs = now;
  mouthWantOpen = true;
}

static void beatsCancel() {
  if (beatsLeft > 0) {
    beatsLeft = 0;
    beatOpen = false;
    mouthWantOpen = false;
  }
}

static void beatsUpdate(uint32_t now) {
  if (beatsLeft == 0) {
    return;
  }
  if (beatOpen) {
    if ((now - beatMs) >= BEAT_OPEN_MS) {
      mouthWantOpen = false;
      beatOpen = false;
      beatMs = now;
      beatsLeft--;
    }
  } else if ((now - beatMs) >= BEAT_CLOSED_MS) {
    mouthWantOpen = true;
    beatOpen = true;
    beatMs = now;
  }
}

// ============================================================================
//  Corps (tête et queue)
// ============================================================================

static void bodyEnter(BodyState state, int duty, uint32_t now) {
  bodyDrive(duty);
  bodyState = state;
  bodyStateMs = now;
}

static void bodyHeadOut(uint32_t now) {
  bodyEnter(BODY_HEAD_KICK, HEAD_KICK_PWM, now);
}

static void bodyRelease(uint32_t now) {
  bodyEnter(BODY_IDLE, 0, now);
}

static void bodyUpdate(uint32_t now) {
  const uint32_t elapsed = now - bodyStateMs;
  const bool headEnabled = (HEAD_KICK_PWM > 0) || (HEAD_HOLD_PWM > 0);

  switch (bodyState) {
    case BODY_IDLE:
      break;

    case BODY_HEAD_KICK:
      if (elapsed >= HEAD_KICK_MS) {
        bodyEnter(BODY_HEAD_HOLD, HEAD_HOLD_PWM, now);
      }
      break;

    case BODY_HEAD_HOLD:
      // Silence prolongé pendant la lecture : une série de coups de queue,
      // une seule fois par silence.
      if (playState == PLAY_RUNNING && TAIL_FLAP_COUNT > 0 && !silenceHandled
          && (now - lastSoundMs) >= BODY_SILENCE_MS) {
        silenceHandled = true;
        tailFlapsLeft = TAIL_FLAP_COUNT;
        bodyEnter(BODY_TAIL_ON, -TAIL_PWM, now);
      }
      break;

    // La tête et la queue partagent un moteur : si la tête est active, la voix
    // qui reprend interrompt les coups de queue pour ressortir la tête. Tête
    // désactivée, rien ne presse : la série de coups va jusqu'au bout.
    case BODY_TAIL_ON:
      if (headEnabled && playState == PLAY_RUNNING && !silenceHandled) {
        bodyHeadOut(now);
      } else if (elapsed >= TAIL_ON_MS) {
        if (tailFlapsLeft > 0) {
          tailFlapsLeft--;
        }
        bodyEnter(BODY_TAIL_OFF, 0, now);
      }
      break;

    case BODY_TAIL_OFF:
      if (headEnabled && playState == PLAY_RUNNING && !silenceHandled) {
        bodyHeadOut(now);
      } else if (elapsed >= TAIL_OFF_MS) {
        if (tailFlapsLeft > 0) {
          bodyEnter(BODY_TAIL_ON, -TAIL_PWM, now);
        } else if (playState == PLAY_RUNNING) {
          bodyHeadOut(now);  // fin des coups de queue : la tête ressort
        } else {
          bodyRelease(now);  // salut final terminé : tout se relâche
        }
      }
      break;
  }
}

// ============================================================================
//  Cache LittleFS
// ============================================================================

static bool isValidDate(const String &date) {
  if (date.length() != 10) {
    return false;
  }
  for (uint8_t i = 0; i < 10; i++) {
    const char c = date[i];
    if (i == 4 || i == 7) {
      if (c != '-') {
        return false;
      }
    } else if (c < '0' || c > '9') {
      return false;
    }
  }
  return true;
}

// Date de l'horoscope en cache, ou chaîne vide s'il n'y a pas de cache valide.
static String readCachedDate() {
  if (!fsReady || !LittleFS.exists(MP3_PATH) || !LittleFS.exists(DATE_PATH)) {
    return String();
  }
  File f = LittleFS.open(DATE_PATH, "r");
  if (!f) {
    return String();
  }
  String date = f.readString();
  f.close();
  date.trim();
  return isValidDate(date) ? date : String();
}

// Appelé par loop() hors lecture : remplace le cache par le fichier que la
// tâche de synchronisation vient de télécharger.
static void commitPendingDownload() {
  if (!pendingReady) {
    return;
  }

  bool ok = LittleFS.rename(TMP_PATH, MP3_PATH);  // remplacement atomique
  if (!ok) {
    LittleFS.remove(MP3_PATH);
    ok = LittleFS.rename(TMP_PATH, MP3_PATH);
  }

  if (ok) {
    File f = LittleFS.open(DATE_PATH, "w");
    if (f) {
      f.print(pendingDate);
      f.close();
    }
    strlcpy(cachedDate, pendingDate, sizeof(cachedDate));
    Serial.printf("[cache] nouvel horoscope en cache, date %s\n", cachedDate);
  } else {
    // Cas anormal : sans date mémorisée, la prochaine synchro retéléchargera.
    LittleFS.remove(TMP_PATH);
    LittleFS.remove(DATE_PATH);
    cachedDate[0] = '\0';
    Serial.println("[cache] ERREUR : renommage du fichier telecharge impossible");
  }
  pendingReady = false;
}

// ============================================================================
//  Lecture audio
// ============================================================================

static void mp3StatusCallback(void *cbData, int code, const char *string) {
  (void)cbData;
  Serial.printf("[mp3] statut %d : %s\n", code, string);
}

static void releaseAudioSources() {
  if (audioId3) {
    delete audioId3;
    audioId3 = nullptr;
  }
  if (audioFile) {
    delete audioFile;
    audioFile = nullptr;
  }
}

// Hors lecture, la bibliothèque démonte la sortie I2S et ses trois broches
// flottent : le MAX98357A prend alors les parasites pour une horloge et le
// haut-parleur grésille (encore plus quand on touche les fils). On les tient
// à 0 ; sans horloge, l'ampli se met de lui-même en veille. La lecture suivante
// reconfigure les broches en I2S.
static void i2sPinsQuiet() {
  const uint8_t pins[] = { PIN_I2S_BCLK, PIN_I2S_LRC, PIN_I2S_DIN };
  for (const uint8_t pin : pins) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}

static void startPlayback(uint32_t now) {
  beatsCancel();

  if (!fsReady || !LittleFS.exists(MP3_PATH)) {
    Serial.println("[audio] aucun horoscope en cache");
    beatsStart(NO_CACHE_BEATS, now);
    return;
  }

  audioFile = new AudioFileSourceLittleFS(MP3_PATH);
  audioId3 = new AudioFileSourceID3(audioFile);
  audioOut->resetAnalysis();

  if (!audioFile->isOpen() || !mp3->begin(audioId3, audioOut)) {
    Serial.println("[audio] ERREUR : impossible de demarrer la lecture");
    releaseAudioSources();
    i2sPinsQuiet();
    beatsStart(NO_CACHE_BEATS, now);
    return;
  }

  playState = PLAY_RUNNING;
  isPlaying = true;
  playStartMs = now;
  lastSoundMs = now;
  silenceHandled = false;
  mouthWantOpen = false;
  bodyHeadOut(now);
  Serial.printf("[audio] lecture de l'horoscope du %s (%u octets, memoire libre %u)\n",
                cachedDate[0] ? cachedDate : "?", (unsigned)audioFile->getSize(), (unsigned)ESP.getFreeHeap());
}

// flourish : true quand l'horoscope est allé au bout, pour le salut final de la queue.
static void finishPlayback(const char *reason, uint32_t now, bool flourish) {
  mp3->stop();  // arrête le décodeur, la sortie I2S et ferme le fichier
  i2sPinsQuiet();
  releaseAudioSources();
  audioOut->resetAnalysis();

  playState = PLAY_IDLE;
  isPlaying = false;
  mouthWantOpen = false;  // la bouche se relâche au prochain mouthUpdate()
  if (flourish && TAIL_END_FLAPS > 0) {
    silenceHandled = true;
    tailFlapsLeft = TAIL_END_FLAPS;
    bodyEnter(BODY_TAIL_ON, -TAIL_PWM, now);
  } else {
    bodyRelease(now);
  }
  Serial.printf("[audio] fin de lecture (%s) apres %lu ms\n", reason, (unsigned long)(now - playStartMs));
}

// Une mesure de crête arrivée à échéance : consigne de bouche et suivi des silences.
static void onPeakWindow(uint16_t peak, uint32_t now) {
  if (peak >= MOUTH_OPEN_THRESHOLD) {
    mouthWantOpen = true;
  } else if (peak < MOUTH_CLOSE_THRESHOLD) {
    mouthWantOpen = false;
  }
  if (peak >= MOUTH_CLOSE_THRESHOLD) {
    lastSoundMs = now;
    silenceHandled = false;
  }
  if (LOG_PEAKS) {
    Serial.printf("crete:%u ouverture:%u fermeture:%u\n", peak, MOUTH_OPEN_THRESHOLD, MOUTH_CLOSE_THRESHOLD);
  }
}

static void audioUpdate(uint32_t now) {
  switch (playState) {
    case PLAY_IDLE:
      commitPendingDownload();
      return;

    case PLAY_RUNNING:
      if (!mp3->loop()) {
        if (mp3->isRunning()) {
          // Fin du fichier : il reste le contenu du tampon I2S à jouer.
          playState = PLAY_DRAINING;
          drainFramesLeft = (uint32_t)AUDIO_DMA_BUFFERS * (uint32_t)AUDIO_DMA_FRAMES;
          drainDeadlineMs = now + 1000;
        } else {
          finishPlayback("erreur de decodage", now, false);
          return;
        }
      }
      break;

    case PLAY_DRAINING: {
      // On pousse du silence sans bloquer, autant que le tampon en accepte.
      int16_t silence[2] = { 0, 0 };
      while (drainFramesLeft > 0 && audioOut->ConsumeSample(silence)) {
        drainFramesLeft--;
      }
      if (drainFramesLeft == 0 || (int32_t)(now - drainDeadlineMs) >= 0) {
        finishPlayback("fin du fichier", now, true);
        return;
      }
      break;
    }
  }

  uint16_t peak;
  while (audioOut->popDue(now, peak)) {
    onPeakWindow(peak, now);
  }
}

// ============================================================================
//  Bouton (anti-rebond)
// ============================================================================

// Renvoie true une seule fois par appui (front stable relâché -> appuyé).
static bool buttonPressed(uint32_t now) {
  const bool raw = (digitalRead(PIN_BUTTON) == LOW);
  if (raw != buttonRaw) {
    buttonRaw = raw;
    buttonChangeMs = now;
  }
  if (raw != buttonStable && (now - buttonChangeMs) >= BUTTON_DEBOUNCE_MS) {
    buttonStable = raw;
    return raw;
  }
  return false;
}

// ============================================================================
//  Synchronisation réseau (tâche de fond, ne touche jamais au cache lui-même)
// ============================================================================

static void taskSleep(uint32_t ms) {
  vTaskDelay(ms / portTICK_PERIOD_MS);
}

static String remoteUrl(const char *fileName) {
  String url = HOROSCOPE_BASE_URL;
  while (url.endsWith("/")) {
    url.remove(url.length() - 1);
  }
  url += "/";
  url += fileName;
  return url;
}

static void configureTls(NetworkClientSecure &client) {
#ifdef HOROSCOPE_ROOT_CA
  client.setCACert(HOROSCOPE_ROOT_CA);
#else
  client.setInsecure();  // contenu public : pas de vérification du certificat
#endif
}

static void configureHttp(HTTPClient &http) {
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setConnectTimeout(NET_HTTP_TIMEOUT_MS);
  http.setTimeout(NET_HTTP_TIMEOUT_MS);
}

static void logHttpError(const char *what, int code) {
  if (code < 0) {
    Serial.printf("[sync] ERREUR %s : %s (%d)\n", what, HTTPClient::errorToString(code).c_str(), code);
  } else {
    Serial.printf("[sync] ERREUR %s : HTTP %d\n", what, code);
  }
}

// Après un échec de connexion : dit si le réseau est visible, pour distinguer
// un nom mal écrit, un signal trop faible et un mot de passe refusé.
static void wifiDiagnose() {
  const int status = (int)WiFi.status();
  Serial.printf("[wifi] etat %d (%s)\n", status,
                status == WL_NO_SSID_AVAIL ? "reseau introuvable"
                : status == WL_CONNECT_FAILED ? "connexion refusee"
                : "pas de reponse");
  WiFi.disconnect();
  const int16_t count = WiFi.scanNetworks();
  if (count < 0) {
    Serial.printf("[wifi] balayage impossible (%d)\n", (int)count);
    return;
  }
  bool found = false;
  for (int16_t i = 0; i < count; i++) {
    const String name = WiFi.SSID(i);
    if (name == WIFI_SSID) {
      found = true;
      const wifi_auth_mode_t auth = WiFi.encryptionType(i);
      Serial.printf("[wifi] reseau vu : canal %d, signal %d dBm, %s\n", (int)WiFi.channel(i), (int)WiFi.RSSI(i),
                    auth == WIFI_AUTH_OPEN ? "ouvert"
                    : auth == WIFI_AUTH_WPA3_PSK ? "WPA3 seul (regler la box en WPA2 ou WPA2/WPA3)"
                    : "protege");
      Serial.println("[wifi] le nom est bon : verifier le mot de passe dans secrets.h");
    } else if (name.equalsIgnoreCase(WIFI_SSID)) {
      Serial.printf("[wifi] nom presque identique vu : \"%s\" (majuscules ?)\n", name.c_str());
    }
  }
  if (!found) {
    Serial.printf("[wifi] %d reseaux 2,4 GHz vus, aucun ne s'appelle exactement \"%s\"\n", (int)count, WIFI_SSID);
  }
  WiFi.scanDelete();
}

static bool wifiConnect() {
  Serial.printf("[wifi] connexion a \"%s\"...\n", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if ((millis() - start) >= WIFI_JOIN_TIMEOUT_MS) {
      Serial.println("[wifi] ERREUR : pas de connexion (delai depasse)");
      wifiDiagnose();
      return false;
    }
    taskSleep(250);
  }
  Serial.printf("[wifi] connecte, IP %s, RSSI %d dBm\n", WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
  return true;
}

static void wifiOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

// Valeur d'un champ texte de premier niveau dans un petit JSON (pas d'échappements gérés).
static String extractJsonString(const String &json, const char *key) {
  const String needle = String("\"") + key + "\"";
  const int keyPos = json.indexOf(needle);
  if (keyPos < 0) {
    return String();
  }
  const int colon = json.indexOf(':', keyPos + needle.length());
  if (colon < 0) {
    return String();
  }
  const int open = json.indexOf('"', colon + 1);
  if (open < 0) {
    return String();
  }
  const int close = json.indexOf('"', open + 1);
  if (close < 0) {
    return String();
  }
  return json.substring(open + 1, close);
}

static bool fetchRemoteDate(String &date) {
  NetworkClientSecure client;
  configureTls(client);
  HTTPClient http;
  configureHttp(http);

  if (!http.begin(client, remoteUrl("today.json"))) {
    Serial.println("[sync] ERREUR today.json : URL invalide");
    return false;
  }
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    logHttpError("today.json", code);
    http.end();
    return false;
  }
  if (http.getSize() > JSON_MAX_BYTES) {
    Serial.printf("[sync] ERREUR today.json : trop gros (%d octets)\n", http.getSize());
    http.end();
    return false;
  }
  const String body = http.getString();
  http.end();

  date = extractJsonString(body, "date");
  if (!isValidDate(date)) {
    Serial.printf("[sync] ERREUR today.json : champ \"date\" absent ou invalide (\"%s\")\n", date.c_str());
    return false;
  }
  return true;
}

// Télécharge today.mp3 dans TMP_PATH. Le cache existant n'est pas touché.
static bool downloadMp3() {
  NetworkClientSecure client;
  configureTls(client);
  HTTPClient http;
  configureHttp(http);

  if (!http.begin(client, remoteUrl("today.mp3"))) {
    Serial.println("[sync] ERREUR today.mp3 : URL invalide");
    return false;
  }
  const uint32_t start = millis();
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    logHttpError("today.mp3", code);
    http.end();
    return false;
  }

  const int announced = http.getSize();  // -1 si le serveur n'annonce pas la taille
  const size_t freeBytes = LittleFS.totalBytes() - LittleFS.usedBytes();
  if (announced == 0 || announced > MP3_MAX_BYTES) {
    Serial.printf("[sync] ERREUR today.mp3 : taille refusee (%d octets)\n", announced);
    http.end();
    return false;
  }
  if (announced > 0 && (size_t)announced + 8192 > freeBytes) {
    Serial.printf("[sync] ERREUR today.mp3 : place insuffisante (%d octets a ecrire, %u libres)\n",
                  announced, (unsigned)freeBytes);
    http.end();
    return false;
  }

  LittleFS.remove(TMP_PATH);
  File f = LittleFS.open(TMP_PATH, "w");
  if (!f) {
    Serial.println("[sync] ERREUR : creation du fichier temporaire impossible");
    http.end();
    return false;
  }
  Serial.printf("[sync] telechargement de today.mp3 (%d octets annonces)...\n", announced);
  const int written = http.writeToStream(&f);
  f.close();
  http.end();

  bool ok = true;
  if (written < 0) {
    logHttpError("today.mp3 (transfert)", written);
    ok = false;
  } else if (announced > 0 && written != announced) {
    Serial.printf("[sync] ERREUR today.mp3 : %d octets recus sur %d\n", written, announced);
    ok = false;
  } else if (written < MP3_MIN_BYTES || written > MP3_MAX_BYTES) {
    Serial.printf("[sync] ERREUR today.mp3 : taille anormale (%d octets)\n", written);
    ok = false;
  } else {
    File check = LittleFS.open(TMP_PATH, "r");
    const size_t onDisk = check ? check.size() : 0;
    if (check) {
      check.close();
    }
    if (onDisk != (size_t)written) {
      Serial.printf("[sync] ERREUR today.mp3 : %u octets sur le disque pour %d recus\n", (unsigned)onDisk, written);
      ok = false;
    }
  }

  if (!ok) {
    LittleFS.remove(TMP_PATH);
    return false;
  }
  Serial.printf("[sync] today.mp3 telecharge : %d octets en %lu ms\n", written, (unsigned long)(millis() - start));
  return true;
}

// Une synchronisation complète. Renvoie true si le cache est (ou sera) à jour.
static bool syncOnce() {
  Serial.printf("[sync] verification (memoire libre %u)\n", (unsigned)ESP.getFreeHeap());
  if (!wifiConnect()) {
    wifiOff();
    return false;
  }

  bool ok = false;
  String remoteDate;
  if (fetchRemoteDate(remoteDate)) {
    const String localDate = readCachedDate();
    if (remoteDate == localDate) {
      Serial.printf("[sync] cache a jour (date %s)\n", localDate.c_str());
      ok = true;
    } else {
      Serial.printf("[sync] nouvelle date %s (cache : %s)\n", remoteDate.c_str(),
                    localDate.length() ? localDate.c_str() : "vide");
      if (downloadMp3()) {
        strlcpy(pendingDate, remoteDate.c_str(), sizeof(pendingDate));
        pendingReady = true;  // loop() validera le fichier hors lecture
        ok = true;
      }
    }
  }

  wifiOff();
  return ok;
}

static void syncTask(void *param) {
  (void)param;
  for (;;) {
    // Pas de réseau ni d'écriture flash pendant une lecture, et on attend que
    // loop() ait validé le téléchargement précédent.
    while (isPlaying || pendingReady) {
      taskSleep(500);
    }
    const bool ok = syncOnce();
    Serial.printf("[sync] %s, prochaine tentative dans %lu min (pile libre %u octets)\n",
                  ok ? "termine" : "echec", (unsigned long)((ok ? SYNC_INTERVAL_MS : SYNC_RETRY_MS) / 60000UL),
                  (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    taskSleep(ok ? SYNC_INTERVAL_MS : SYNC_RETRY_MS);
  }
}

// ============================================================================
//  setup / loop
// ============================================================================

void setup() {
  Serial.begin(115200);
  motorsBegin();  // moteurs relâchés avant tout le reste
  pinMode(PIN_BUTTON, INPUT_PULLUP);

  Serial.println();
  Serial.println("=== Billy Horoscope ===");

  fsReady = LittleFS.begin(true);  // formate au premier démarrage
  if (!fsReady) {
    Serial.println("[cache] ERREUR : LittleFS inutilisable, pas de cache ni de telechargement");
  } else {
    LittleFS.remove(TMP_PATH);  // reste d'un téléchargement interrompu
    const String date = readCachedDate();
    strlcpy(cachedDate, date.c_str(), sizeof(cachedDate));
    Serial.printf("[cache] date en cache : %s (LittleFS : %u / %u octets utilises)\n",
                  cachedDate[0] ? cachedDate : "aucune", (unsigned)LittleFS.usedBytes(), (unsigned)LittleFS.totalBytes());
  }

  audioOut = new MouthSyncOutput();
  audioOut->SetPinout(PIN_I2S_BCLK, PIN_I2S_LRC, PIN_I2S_DIN);
  audioOut->SetBuffers(AUDIO_DMA_BUFFERS, AUDIO_DMA_FRAMES * 4);
  audioOut->SetOutputModeMono(true);
  audioOut->SetGain(AUDIO_GAIN);
  i2sPinsQuiet();

  mp3 = new AudioGeneratorMP3();
  mp3->RegisterStatusCB(mp3StatusCallback, nullptr);

  if (fsReady) {
    // Cœur 0 (celui du WiFi) : loop() et l'audio restent seuls sur le cœur 1.
    xTaskCreatePinnedToCore(syncTask, "sync", SYNC_TASK_STACK, nullptr, 1, nullptr, 0);
  }
}

void loop() {
  const uint32_t now = millis();
  static uint32_t lastPressMs = 0;

  if (buttonPressed(now) && (now - lastPressMs) >= BUTTON_LOCKOUT_MS) {
    lastPressMs = now;
    if (playState != PLAY_IDLE) {
      finishPlayback("arret par le bouton", now, false);
    } else {
      startPlayback(now);
    }
  }

  audioUpdate(now);
  beatsUpdate(now);
  mouthUpdate(now);
  bodyUpdate(now);

  // Hors lecture seulement : on laisse respirer le processeur. Pendant la
  // lecture, la boucle tourne sans aucune pause.
  if (playState == PLAY_IDLE) {
    delay(IDLE_LOOP_DELAY_MS);
  }
}
