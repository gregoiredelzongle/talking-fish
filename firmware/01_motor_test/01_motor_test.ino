/*
 * Banc de test des moteurs du Billy Bass — Arduino Mega 2560 (ou Nano Every) + MX1508
 *
 * But : savoir quel moteur fait quoi, dans quel sens, et avec quel PWM.
 *
 * Câblage (voir docs/guide-montage.md, étape 2) :
 *   D9 -> IN1, D6 -> IN2   (MOTOR-A, supposé : corps = tête / queue)
 *   D5 -> IN3, D3 -> IN4   (MOTOR-B, supposé : bouche)
 *   GND Arduino <-> « – » du MX1508 (masse commune)
 *   MX1508 « + / – » alimenté en 5 V par la carte micro-USB (chargeur), PAS par l'Arduino.
 *
 * Utilisation : moniteur série à 115200 bauds, taper une lettre puis Entrée.
 */

const uint8_t PIN_IN1 = 9;  // MOTOR-A, sens 1
const uint8_t PIN_IN2 = 6;  // MOTOR-A, sens 2
const uint8_t PIN_IN3 = 5;  // MOTOR-B, sens 1
const uint8_t PIN_IN4 = 3;  // MOTOR-B, sens 2

// Sécurité : un moteur en butée chauffe. Toute commande est coupée après ce délai.
const unsigned long MAX_RUN_MS = 1500;

const uint8_t PWM_STEP = 15;
uint8_t pwm = 180;  // 0..255, réglable avec + et -

bool running = false;
unsigned long stopAt = 0;

void stopAll() {
  analogWrite(PIN_IN1, 0);
  analogWrite(PIN_IN2, 0);
  analogWrite(PIN_IN3, 0);
  analogWrite(PIN_IN4, 0);
  running = false;
}

// Alimente une entrée du pont en H (l'autre entrée du même moteur reste à 0).
void drive(uint8_t pin, const __FlashStringHelper *label) {
  stopAll();
  analogWrite(pin, pwm);
  running = true;
  stopAt = millis() + MAX_RUN_MS;
  Serial.print(label);
  Serial.print(F("  (PWM "));
  Serial.print(pwm);
  Serial.println(F(")"));
}

// Fait battre un moteur : utile pour vérifier que la bouche se referme seule (ressort).
void flap(uint8_t pin, uint8_t count, unsigned int onMs, unsigned int offMs) {
  stopAll();
  for (uint8_t i = 0; i < count; i++) {
    analogWrite(pin, pwm);
    delay(onMs);
    analogWrite(pin, 0);
    delay(offMs);
  }
}

void printHelp() {
  Serial.println();
  Serial.println(F("=== Test moteurs Billy Bass ==="));
  Serial.println(F("  1 : IN1 (MOTOR-A sens 1)      2 : IN2 (MOTOR-A sens 2)"));
  Serial.println(F("  3 : IN3 (MOTOR-B sens 1)      4 : IN4 (MOTOR-B sens 2)"));
  Serial.println(F("  a : 5 battements sur IN1      b : 5 battements sur IN2"));
  Serial.println(F("  c : 5 battements sur IN3      d : 5 battements sur IN4"));
  Serial.println(F("  + / - : PWM plus fort / moins fort"));
  Serial.println(F("  x : tout arreter              ? : cette aide"));
  Serial.print(F("Chaque commande se coupe seule apres "));
  Serial.print(MAX_RUN_MS);
  Serial.println(F(" ms. Note ce que fait chaque entree dans le README."));
}

void setup() {
  pinMode(PIN_IN1, OUTPUT);
  pinMode(PIN_IN2, OUTPUT);
  pinMode(PIN_IN3, OUTPUT);
  pinMode(PIN_IN4, OUTPUT);
  stopAll();

  Serial.begin(115200);
  while (!Serial && millis() < 3000) {
  }
  printHelp();
}

void loop() {
  if (running && (long)(millis() - stopAt) >= 0) {
    stopAll();
    Serial.println(F("-> coupe (securite)"));
  }

  if (!Serial.available()) {
    return;
  }

  const char cmd = Serial.read();
  switch (cmd) {
    case '1': drive(PIN_IN1, F("IN1 actif")); break;
    case '2': drive(PIN_IN2, F("IN2 actif")); break;
    case '3': drive(PIN_IN3, F("IN3 actif")); break;
    case '4': drive(PIN_IN4, F("IN4 actif")); break;

    case 'a': Serial.println(F("Battements IN1")); flap(PIN_IN1, 5, 150, 200); break;
    case 'b': Serial.println(F("Battements IN2")); flap(PIN_IN2, 5, 150, 200); break;
    case 'c': Serial.println(F("Battements IN3")); flap(PIN_IN3, 5, 120, 150); break;
    case 'd': Serial.println(F("Battements IN4")); flap(PIN_IN4, 5, 120, 150); break;

    case '+':
      pwm = (pwm > 255 - PWM_STEP) ? 255 : pwm + PWM_STEP;
      Serial.print(F("PWM = "));
      Serial.println(pwm);
      break;
    case '-':
      pwm = (pwm < PWM_STEP) ? 0 : pwm - PWM_STEP;
      Serial.print(F("PWM = "));
      Serial.println(pwm);
      break;

    case 'x':
    case 'X':
      stopAll();
      Serial.println(F("Arret"));
      break;
    case '?':
      printHelp();
      break;

    default:
      break;  // retours chariot, espaces...
  }
}
