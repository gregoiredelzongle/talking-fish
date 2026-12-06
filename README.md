# Talking Fish — l'horoscope des Poissons par Billy Bass

Un Big Mouth Billy Bass modifié : on appuie sur son bouton, il annonce avec une voix
de synthèse l'horoscope du jour du signe Poissons, en bougeant la bouche en rythme.

Depuis le 6 décembre 2026, c'est une petite matinale entre deux jingles : Billy salue
Eva, donne la météo du jour et comment s'habiller, une anecdote, l'horoscope des
Poissons et une blague. Le détail est dans [backend/README.md](backend/README.md).

## Comment ça marche

```
[GitHub Actions, 1×/jour]                      [Dans le poisson]
 Open-Meteo → prévisions du jour
 Claude API → texte du programme                Bouton rouge d'origine
 edge-tts + jingles → today.mp3 (mono 24 kHz)         │
 publie today.mp3 + today.json ──HTTPS/WiFi──►  ESP32 ──I2S──► MAX98357A ──► haut-parleur d'origine
 (GitHub Pages)                                   │
                                                  └─ 4 GPIO ─► MX1508 ─► moteur bouche + moteur corps
 Alimentation : carte micro-USB 5 V + condensateur 1000 µF → ESP32, ampli, MX1508
```

- L'ESP32 garde l'audio du jour en cache : l'appui sur le bouton joue tout de suite,
  et rejoue le dernier horoscope connu si le WiFi est coupé.
- La bouche suit le volume de la voix, calculé dans l'ESP32 à partir de l'audio décodé.
- La clé API reste côté GitHub, jamais dans le poisson.

## Matériel

| Pièce | Rôle | Statut |
|---|---|---|
| Big Mouth Billy Bass | moteurs, haut-parleur, bouton, boîtier | en stock |
| Pont en H MX1508 (carte rouge « MOTOR-A / MOTOR-B ») | pilote les 2 moteurs | en stock |
| Carte micro-USB (VCC / D- / D+ / ID / GND) | entrée d'alimentation 5 V | en stock |
| Arduino Mega 2560 | banc de test des moteurs (phase 1) : ses connecteurs évitent toute soudure | en stock |
| ESP32 DevKit (ESP32-WROOM-32, 30 ou 38 broches) | cerveau WiFi | **à acheter** |
| Ampli I2S MAX98357A (mono 3 W) | audio numérique → haut-parleur | **à acheter** |
| Condensateur électrolytique 1000 µF ≥ 10 V | absorbe les appels de courant des moteurs | **à vérifier / acheter** |
| Chargeur USB 5 V ≥ 2 A + câble micro-USB | alimentation | à vérifier |

Non utilisés : Arduino Nano Every (livré sans broches soudées, le sketch de test
fonctionne aussi dessus avec les mêmes numéros de broches), ampli Dollatek (plan B
analogique), kit de potentiomètres, servo Konect, moteur pas-à-pas.

La liste complète à commander, avec les liens, est dans [docs/achats.md](docs/achats.md).

## Câblage

Le pas-à-pas complet, avec les schémas, est dans [docs/guide-montage.md](docs/guide-montage.md).

### Banc de test (phase 1, Arduino Mega)

![Banc de test des moteurs](docs/img/cablage-test.svg)

| Mega | MX1508 | Moteur |
|---|---|---|
| D9 | IN1 | MOTOR-A = corps (tête / queue) |
| D6 | IN2 | MOTOR-A |
| D5 | IN3 | MOTOR-B = bouche |
| D3 | IN4 | MOTOR-B |
| GND | – | masse commune |

Le MX1508 est alimenté (« + » / « – ») par la carte micro-USB branchée sur un chargeur ;
le Mega est alimenté par son propre câble USB relié au PC. **Les masses doivent
être reliées**, mais pas les 5 V.

### Montage final (ESP32 DevKit)

![Câblage final](docs/img/cablage-final.svg)

| ESP32 | Vers |
|---|---|
| GPIO26 / GPIO25 / GPIO22 | MAX98357A BCLK / LRC / DIN |
| GPIO32 / GPIO33 | MX1508 IN1 / IN2 → MOTOR-A = corps |
| GPIO18 / GPIO19 | MX1508 IN3 / IN4 → MOTOR-B = bouche |
| GPIO27 | bouton rouge (autre patte au GND) |
| 5V (VIN) et GND | rail 5 V de la carte micro-USB |

Rail 5 V : micro-USB VCC/GND avec le condensateur 1000 µF en parallèle (patte longue
sur VCC) → ESP32 VIN, MAX98357A Vin, MX1508 « + / – ». Le haut-parleur se branche
uniquement sur les deux bornes du MAX98357A, jamais une borne à la masse.

## Organisation du dépôt

| Dossier | Contenu |
|---|---|
| `docs/` | guide de montage pas à pas, liste d'achats, schémas de câblage |
| `firmware/01_motor_test/` | sketch Arduino (Mega ou Nano Every) pour identifier et régler les moteurs |
| `firmware/billy_horoscope/` | firmware ESP32 final |
| `backend/` | génération quotidienne du texte et de l'audio |
| `.github/workflows/` | automatisation quotidienne et publication |
| `archive/` | texte de chaque horoscope publié |

## Étapes

Chaque étape est détaillée dans le [guide de montage](docs/guide-montage.md).

1. **Dissection et test des moteurs** — étapes 0 à 2 du guide.
2. **Générateur d'horoscope** — voir [backend/README.md](backend/README.md).
3. **Firmware ESP32 sur breadboard** — [firmware/billy_horoscope/billy_horoscope.ino](firmware/billy_horoscope/billy_horoscope.ino) :
   copier `secrets.h.example` en `secrets.h` (WiFi et adresse GitHub Pages), carte « ESP32 Dev Module »,
   bibliothèque ESP8266Audio. Tous les réglages (seuils, PWM, sens des moteurs) sont en tête de fichier.
   Si le programme ne tient pas dans la mémoire, choisir le schéma de partition « No OTA (2MB APP/2MB SPIFFS) ».
4. **Automatisation quotidienne** — GitHub Actions + GitHub Pages.
5. **Intégration dans le poisson** — soudure, colle chaude, fermeture.

## Carnet de dissection (à remplir en phase 1)

Relevé du 5 décembre 2026, à l'ouverture :

- Nombre de moteurs : 2 (quatre fils entrent dans le mécanisme blanc)
- Couleurs des fils — **noir + orange = moteur du corps** (confirmé au banc de test,
  environ 1,5 Ω au multimètre) ; rouge + blanc = moteur de la bouche par élimination.
  Le moteur de la bouche est dans la tête du poisson (condensateur céramique soudé entre
  ses deux bornes, normal). Panne du 5 décembre : un fil coupé sur cette ligne (réparé),
  puis moteur grippé après des années d'arrêt — il ronfle sans tourner tant qu'on ne l'a
  pas lancé une fois à la main. Depuis, il démarre seul dans les deux sens à PWM 225.
- Attention aux doublons : le haut-parleur a lui aussi un fil orange et un fil noir,
  et le bouton deux fils blancs.
- Branchement retenu au banc de test : noir + orange sur MOTOR-A, rouge + blanc sur MOTOR-B.
- Sens « ouvrir la bouche » : IN3 ouvre (peu, à PWM 225), IN4 referme. Correspond au
  firmware avec `MOUTH_REVERSED = false`.
- Corps : IN1 = queue vers l'intérieur, IN2 = queue vers l'extérieur (le battement utile).
  Correspond au firmware avec `BODY_REVERSED = false`.
- **La tête ne sort plus** depuis le remontage : dans le réducteur, le secteur denté de
  gauche tourne librement sur son axe carré (alésage rond, très lâche), alors que celui
  de droite est bloqué sur le sien. Défaut ou conception : non tranché. On continue sans
  la tête, désactivée dans le firmware (`HEAD_KICK_PWM` et `HEAD_HOLD_PWM` à 0).
- Haut-parleur : 8 Ω, 0,5 W. L'ampli peut fournir bien plus : garder `AUDIO_GAIN` bas.
- Piles d'origine : 4 × AA, soit 6 V. Les moteurs tourneront un peu plus doucement en 5 V.
- Bouton : deux fils blancs, simple contact. Aussi présents et inutilisés : un
  interrupteur SENSOR / ON au dos, un capteur de lumière (« CDS » sur la carte d'origine).
- Maquette ESP32 validée le 5 décembre : voix nette à `AUDIO_GAIN = 0.8`, bouche synchronisée,
  queue qui bat aux pauses et trois fois à la fin. Deux pièges rencontrés : un câble USB
  « charge seule » rend l'ESP32 invisible du PC, et il faut tenir le bouton BOOT pendant
  le téléversement. Les fils du haut-parleur, très fins, doivent être repliés en double
  dans le bornier à vis, sinon le son grésille.
- PWM relevés au banc de test (Mega, 5 V) — bouche : s'ouvre franchement à 255, à peine
  à 225 ; le PWM de maintien (`MOUTH_HOLD_PWM`) reste à régler sur l'ESP32, 110 sera
  peut-être trop faible. Queue : bat bien à 225 et à 255.
