# Guide de montage

Ce guide part du poisson neuf dans sa boîte et va jusqu'au poisson accroché au mur.
Il est découpé en étapes qui se testent une par une : on ne passe à la suivante que
quand la précédente marche. La liste des pièces à commander est dans [achats.md](achats.md).

| Étape | Ce qu'on fait | Matériel nécessaire |
|---|---|---|
| [0](#étape-0--préparer-les-cartes) | Souder les broches sur les petites cartes | fer à souder, barrettes |
| [1](#étape-1--ouvrir-le-poisson) | Ouvrir le poisson, repérer et libérer les fils | tournevis, pince coupante |
| [2](#étape-2--tester-les-moteurs) | Faire bouger les moteurs depuis le PC | Arduino Mega, carte rouge MX1508 |
| [3](#étape-3--mettre-lhoroscope-en-ligne) | Publier l'horoscope du jour sur Internet | PC uniquement |
| [4](#étape-4--la-maquette-sur-breadboard) | Tout faire marcher sur la table | ESP32, ampli, breadboards |
| [5](#étape-5--installer-dans-le-poisson) | Tout rentrer dans le poisson | fer à souder, colle chaude |

Les étapes 0 à 2 se font dès aujourd'hui, sans attendre la commande.

## Avant de commencer

### Cinq règles à ne jamais oublier

1. **On débranche avant de toucher.** Chargeur et câble du PC retirés à chaque fois que tu
   déplaces un fil. La plupart des cartes grillées le sont par un fil qui en frôle un autre.
2. **Toutes les masses ensemble.** Chaque carte a une broche GND (parfois notée « – »).
   Elles doivent toutes être reliées entre elles, sinon rien ne se comprend.
3. **Jamais de 5 V sur une broche « D » de l'ESP32.** Ses broches de signal travaillent
   en 3,3 V. Le 5 V ne va que sur sa broche VIN.
4. **Le condensateur a un sens.** Patte longue sur le +, bande claire marquée « – » sur
   la masse. Monté à l'envers, il chauffe et peut éclater.
5. **Un seul fournisseur de courant pour l'ESP32.** Soit le PC (pendant la mise au point),
   soit le chargeur (dans le poisson), jamais les deux à la fois par VIN. Le détail est
   expliqué à l'étape 4.

### Petit lexique

| Mot | Ce que ça veut dire ici |
|---|---|
| GND, masse, « – » | Le 0 volt, la référence commune à toutes les cartes. Fils noirs. |
| VCC, VIN, Vin, « + », 5 V | L'alimentation positive. Fils rouges. |
| Broche (pin) | Une patte métallique d'une carte, repérée par un nom imprimé à côté. |
| Barrette | Rangée de broches à souder sur une carte pour pouvoir y enficher des câbles. |
| Câble Dupont | Petit fil terminé par un embout enfichable : mâle (une pointe) ou femelle (un trou). |
| Breadboard | Plaque d'essai à trous : on y enfiche cartes et fils sans souder. |
| Pont en H | La carte rouge MX1508 : elle fournit aux moteurs le courant que l'Arduino ou l'ESP32 ne peut pas donner, dans un sens ou dans l'autre. |
| PWM | Façon de doser la puissance d'un moteur, de 0 (arrêt) à 255 (à fond). |
| I2S | Le son sous forme numérique, sur trois fils (BCLK, LRC, DIN). |
| Téléverser | Envoyer un programme du PC vers la carte par le câble USB. |

### Comment marche une breadboard

- Dans la zone centrale, chaque **ligne numérotée** est coupée en deux demi-lignes de
  5 trous (a à e, puis f à j). Les 5 trous d'une demi-ligne sont reliés entre eux.
  Deux fils plantés dans la même demi-ligne sont donc connectés.
- La rainure du milieu sépare les deux moitiés : rien ne passe d'un côté à l'autre.
- Sur les bords, les deux **rails** marqués + (rouge) et – (bleu) sont reliés sur toute
  la longueur. On y distribue le 5 V et la masse. Sur les grandes breadboards, le rail
  est parfois coupé au milieu : vérifie au multimètre en mode continuité (bip).

### Outils

Fer à souder et étain, multimètre, pistolet à colle, petit tournevis cruciforme, pince
coupante, pince à dénuder (ou un cutter), briquet ou décapeur pour la gaine thermo,
du ruban de masquage et un stylo pour étiqueter les fils, une perceuse avec un foret
de 8 à 10 mm pour l'étape 5.

---

## Étape 0 — Préparer les cartes

But : que chaque petite carte ait des broches sur lesquelles enficher des câbles Dupont.
Ainsi presque tout le montage se fait sans soudure et se défait sans dégât.

Rappel pour souder une barrette : plante-la dans la breadboard, broches longues vers le
bas, pose la carte dessus (la breadboard la tient droite), chauffe ensemble la broche
et la pastille pendant deux secondes, apporte l'étain, retire l'étain puis le fer. Une
bonne soudure est un petit cône brillant.

| Carte | Quoi souder | Quand |
|---|---|---|
| Carte rouge MX1508 | Une broche sur chaque pastille : IN1, IN2, IN3, IN4, « + », « – », les deux de MOTOR-A, les deux de MOTOR-B. Coupe la barrette en morceaux de la bonne longueur. Si l'écartement des pastilles ne correspond pas à la barrette, soude à la place un câble Dupont coupé en deux sur chaque pastille. | maintenant |
| Carte micro-USB | La barrette de 5 broches fournie dans son sachet. | maintenant |
| Ampli MAX98357A | La barrette de 7 broches et le petit bornier à vis bleu ou vert fournis. | à réception |
| ESP32 | Rien : elle doit arriver avec ses broches soudées. | — |
| Arduino Mega | Rien : elle a des connecteurs femelles. | — |

Vérification : au multimètre en continuité, aucune broche voisine ne doit biper avec sa
voisine (pas de pont de soudure).

---

## Étape 1 — Ouvrir le poisson

1. Retire les piles s'il y en a.
2. Dévisse le dos. Garde les vis dans un bol.
3. **Photographie l'intérieur** sous plusieurs angles avant de toucher à quoi que ce soit.
4. Repère chaque élément et note-le dans le carnet du [README](../README.md#carnet-de-dissection-à-remplir-en-phase-1) :
   - les **moteurs** : deux en principe. L'un ouvre la bouche. L'autre anime le corps :
     dans un sens il sort la tête, dans l'autre il agite la queue. Note la couleur des
     deux fils de chacun. Certains anciens modèles ont trois moteurs : dans ce cas note
     les trois, on adaptera.
   - le **haut-parleur** : deux fils. Son impédance est écrite au dos (8 Ω le plus souvent).
   - le **bouton rouge** : deux fils.
   - parfois un **capteur de mouvement** (petite fenêtre en façade) : on ne s'en sert pas.
   - le nombre de **piles** prévu.
5. Colle une étiquette en ruban de masquage sur chaque paire de fils : « bouche »,
   « corps », « HP », « bouton ».
6. Coupe les fils **au ras de la carte d'origine**, pour garder toute leur longueur.
   Dévisse la carte et mets-la de côté. Laisse moteurs, haut-parleur et bouton en place.
7. Dénude 5 mm au bout de chaque fil.

### Rendre les fils du poisson enfichables

Pour les **4 fils des moteurs** et les **2 fils du bouton** :

1. Coupe en deux un câble Dupont femelle-femelle : tu obtiens deux bouts de fil terminés
   par un embout femelle.
2. Enfile 2 cm de gaine thermo sur le fil du poisson.
3. Torsade le fil du poisson avec le fil Dupont dénudé, soude la torsade.
4. Glisse la gaine sur la soudure et chauffe-la.

Les 2 fils du haut-parleur restent nus : ils se vissent dans le bornier de l'ampli.

---

## Étape 2 — Tester les moteurs

But : savoir quel moteur fait quoi, dans quel sens, et avec quelle puissance. On utilise
l'Arduino Mega parce que les câbles s'y enfichent directement, sans soudure.

![Banc de test des moteurs](img/cablage-test.svg)

### Câblage

Tout débranché. Plante la carte micro-USB dans la breadboard.

| De | Vers | Câble | Couleur conseillée |
|---|---|---|---|
| Mega **9** | MX1508 **IN1** | mâle-femelle | orange |
| Mega **6** | MX1508 **IN2** | mâle-femelle | jaune |
| Mega **5** | MX1508 **IN3** | mâle-femelle | vert |
| Mega **3** | MX1508 **IN4** | mâle-femelle | bleu |
| Carte micro-USB **VCC** (même demi-ligne de la breadboard) | MX1508 **+** | mâle-femelle | rouge |
| Carte micro-USB **GND** (même demi-ligne) | MX1508 **–** | mâle-femelle | noir |
| Mega **GND** | Carte micro-USB **GND** (même demi-ligne) | mâle-mâle | noir |
| Fils d'un moteur | MX1508 **MOTOR-A** (2 broches) | embouts soudés à l'étape 1 | — |
| Fils de l'autre moteur | MX1508 **MOTOR-B** (2 broches) | embouts soudés à l'étape 1 | — |

Le 5 V du Mega n'est relié à rien : les moteurs sont alimentés par le chargeur, le Mega
par le PC, et seule la masse est commune.

### Vérifications avant de mettre le courant

1. Relis le tableau ligne par ligne, un doigt sur chaque fil.
2. Branche le chargeur sur la carte micro-USB, **moteurs débranchés**. Multimètre sur
   « V continu » : entre « + » et « – » du MX1508 tu dois lire entre 4,8 et 5,3 V, avec le
   + sur la pointe rouge. Si la valeur est négative, VCC et GND sont inversés.
3. Débranche le chargeur, rebranche les moteurs, rebranche le chargeur.

### Téléverser le programme de test

1. Installe l'[IDE Arduino 2](https://www.arduino.cc/en/software).
2. Ouvre `firmware/01_motor_test/01_motor_test.ino`.
3. Relie le Mega au PC. Menu Outils → Carte → Arduino AVR Boards → **Arduino Mega or Mega 2560**,
   puis Outils → Port → celui qui mentionne le Mega.
4. Clique sur la flèche « Téléverser ».
5. Ouvre le moniteur série (loupe en haut à droite) et choisis **115200 baud** en bas à droite.
   Un menu d'aide s'affiche.

### Les essais

Tape un caractère puis Entrée. Chaque commande se coupe seule au bout de 1,5 seconde,
parce qu'un moteur bloqué en bout de course chauffe vite.

| Touche | Effet |
|---|---|
| `1` `2` | alimente MOTOR-A dans un sens, puis dans l'autre |
| `3` `4` | alimente MOTOR-B dans un sens, puis dans l'autre |
| `a` `b` `c` `d` | cinq battements sur IN1, IN2, IN3, IN4 |
| `+` `-` | plus fort / moins fort (PWM de 0 à 255) |
| `x` | arrêt immédiat |

À noter dans le carnet du README :

1. Quelle touche **ouvre la bouche**, et si elle se referme seule quand on coupe (ressort).
2. Quelle touche **sort la tête**, laquelle **agite la queue**.
3. Avec `-`, le PWM le plus bas qui donne encore un mouvement franc.
4. Le PWM le plus bas qui suffit à **garder** la bouche ouverte et la tête sortie.

Si la bouche est sur MOTOR-A au lieu de MOTOR-B, échange simplement les deux paires de
fils sur la carte rouge. Si un sens est inversé, ne touche à rien : ça se corrige par
une ligne dans le programme final.

Rien ne bouge ? Vérifie dans l'ordre : le chargeur est branché, la masse du Mega va bien
à la masse de la carte micro-USB, les embouts des moteurs sont enfoncés à fond, et monte
le PWM avec `+`.

---

## Étape 3 — Mettre l'horoscope en ligne

L'ESP32 télécharge chaque jour deux fichiers, `today.json` et `today.mp3`, sur une page
web publique. Il faut donc que cette page existe avant de tester l'ESP32. Tout se passe
au clavier, sans matériel.

1. **Clé API** : crée une clé sur la console Anthropic et colle-la dans un fichier `.env`
   à la racine du dépôt (modèle : `.env.example`). Teste en local comme indiqué dans
   [backend/README.md](../backend/README.md) : tu dois entendre un vrai horoscope.
2. **Dépôt GitHub** : pousse ce dossier dans un dépôt GitHub **public** nommé `talking-fish`.
3. **Secret** : sur GitHub, Settings → Secrets and variables → Actions → New repository
   secret, nom `ANTHROPIC_API_KEY`, valeur : ta clé.
4. **Pages** : Settings → Pages → Source : **GitHub Actions**.
5. **Premier lancement** : onglet Actions → « Horoscope du jour » → Run workflow.
6. **Vérification** : ouvre `https://TON-PSEUDO.github.io/talking-fish/` dans un navigateur.
   Tu dois voir le texte du jour et pouvoir l'écouter.

Ensuite le workflow tourne seul chaque matin.

---

## Étape 4 — La maquette sur breadboard

But : faire fonctionner tout le poisson à plat sur la table, câbles enfichés, avant de
souder quoi que ce soit de définitif.

![Câblage final](img/cablage-final.svg)

### 4.1 Préparer l'IDE pour l'ESP32

1. Outils → Carte → Gestionnaire de cartes : installe **esp32** (par Espressif Systems).
2. Croquis → Inclure une bibliothèque → Gérer les bibliothèques : installe **ESP8266Audio**.
3. Dans `firmware/billy_horoscope/`, copie `secrets.h.example` en `secrets.h` et remplis-le :
   nom du WiFi (réseau 2,4 GHz obligatoirement), mot de passe, et l'adresse de l'étape 3
   sans barre oblique finale.
4. Ouvre `billy_horoscope.ino`. Outils → Carte → esp32 → **ESP32 Dev Module**.

### 4.2 Premier téléversement, ESP32 toute seule

Rien d'autre que le câble USB n'est branché sur l'ESP32.

1. Relie l'ESP32 au PC, choisis son port dans Outils → Port.
2. Téléverse. Si la console reste sur « Connecting… », maintiens le bouton **BOOT** de la
   carte enfoncé jusqu'à ce que l'envoi démarre.
3. Ouvre le moniteur série à 115200 baud et appuie sur le bouton **EN** (ou RST) de la carte.

Tu dois lire, dans cet ordre : `=== Billy Horoscope ===`, puis `[wifi] connecte`,
`[sync] today.mp3 telecharge`, et enfin `[cache] nouvel horoscope en cache`.
Tant que ces lignes n'apparaissent pas, inutile d'aller plus loin : voir le
[dépannage](#dépannage).

### 4.3 Poser l'alimentation

Débranche tout.

1. Pose l'ESP32 **à cheval sur deux breadboards** collées côte à côte : une rangée de
   broches dans chacune. Sur une seule breadboard, la carte recouvre tous les trous et
   on ne peut plus rien brancher à côté.
2. Plante la carte micro-USB dans une breadboard.
3. Relie sa broche **VCC** au rail **+** et sa broche **GND** au rail **–** (câbles mâle-mâle).
4. Plante le **condensateur 1000 µF** directement dans les rails : patte longue dans le +,
   patte du côté de la bande claire dans le –.
5. Relie une broche **GND** de l'ESP32 au rail **–**.
6. **Ne relie pas VIN pour l'instant** : tant que l'ESP32 est branchée au PC pour la mise
   au point, c'est le PC qui l'alimente. Le chargeur, lui, alimente l'ampli et les moteurs
   par les rails. La masse commune suffit à ce que tout le monde se comprenne.

Vérification : branche le chargeur, mesure 4,8 à 5,3 V entre les rails + et –.

### 4.4 Le son

Débranche tout, puis :

| De | Vers | Couleur conseillée |
|---|---|---|
| ESP32 **D26** | MAX98357A **BCLK** | bleu |
| ESP32 **D25** | MAX98357A **LRC** | vert |
| ESP32 **D22** | MAX98357A **DIN** | violet |
| Rail **+** | MAX98357A **Vin** | rouge |
| Rail **–** | MAX98357A **GND** | noir |
| Fils du haut-parleur | bornier à vis du MAX98357A | sans sens |

Les broches **GAIN** et **SD** de l'ampli restent libres. Selon les cartes, D26 peut être
écrit « G26 », « IO26 » ou « 26 ».

Test : rebranche chargeur et PC. Pour simuler le bouton, plante un fil dans **D27** et
touche brièvement une broche **GND** avec l'autre bout. Billy doit parler. Un second
contact pendant la lecture l'arrête.

### 4.5 Le bouton

Débranche tout. Enfiche les deux embouts du bouton rouge : l'un sur **D27**, l'autre sur
une broche **GND** de l'ESP32 (ou le rail –). Il n'y a pas de sens.

Test : un appui lance la lecture, un autre l'arrête.

### 4.6 Les moteurs

Débranche tout, puis :

| De | Vers | Couleur conseillée |
|---|---|---|
| ESP32 **D32** | MX1508 **IN1** | orange |
| ESP32 **D33** | MX1508 **IN2** | jaune |
| ESP32 **D18** | MX1508 **IN3** | turquoise ou vert |
| ESP32 **D19** | MX1508 **IN4** | rose ou bleu |
| Rail **+** | MX1508 **+** | rouge |
| Rail **–** | MX1508 **–** | noir |
| Moteur du **corps** | MX1508 **MOTOR-A** | — |
| Moteur de la **bouche** | MX1508 **MOTOR-B** | — |

Test : à l'appui, la tête sort, la bouche bat au rythme de la voix, la queue donne
quelques coups pendant les silences, et tout se relâche à la fin.

### 4.7 Les réglages

Tout se règle dans les premières lignes de `billy_horoscope.ino`, puis on téléverse à nouveau.

| Ce que tu observes | Constante à changer |
|---|---|
| La bouche force vers « fermé » au lieu de s'ouvrir | `MOUTH_REVERSED = true` |
| La queue bat au début et la tête sort pendant les silences | `BODY_REVERSED = true` |
| La bouche reste presque toujours ouverte | monter `MOUTH_OPEN_THRESHOLD` et `MOUTH_CLOSE_THRESHOLD` |
| La bouche bouge trop peu | baisser ces deux seuils |
| La bouche est en avance ou en retard sur la voix | monter ou baisser `MOUTH_DELAY_MS` |
| Un moteur chauffe ou grogne en position tenue | baisser `MOUTH_HOLD_PWM` ou `HEAD_HOLD_PWM` (valeurs notées à l'étape 2) |
| La bouche ne s'ouvre pas assez franchement | monter `MOUTH_KICK_MS` |
| Le son est trop fort ou trop faible | `AUDIO_GAIN` (le haut-parleur d'origine ne fait que 0,5 W : monter par petits pas, redescendre si ça grésille) |

Pour choisir les seuils en voyant ce qui se passe : mets `LOG_PEAKS = true`, ouvre
Outils → Traceur série, et regarde la courbe du volume par rapport aux deux lignes de seuil.

Quand la maquette fait tout correctement dix fois de suite, passe à l'étape 5.

---

## Étape 5 — Installer dans le poisson

Dans le poisson il n'y a plus de breadboard : les rails sont remplacés par un petit
faisceau soudé, et les câbles Dupont s'enfichent directement sur les broches des cartes.

### 5.1 Faire de la place

1. Dans le compartiment à piles, arrache les lamelles de contact à la pince et coupe les
   cloisons en plastique : l'ESP32 logera là.
2. Présente les cartes à blanc pour choisir leur place : la carte micro-USB contre un
   bord du boîtier, la carte rouge près des moteurs, l'ampli près du haut-parleur.
   L'extrémité de l'ESP32 qui porte l'antenne (le zigzag doré) doit rester dégagée,
   loin des moteurs.
3. Perce dans le boîtier le passage de la prise micro-USB (foret de 8 à 10 mm, puis
   ajuste au cutter), en face de l'emplacement choisi.

### 5.2 Le faisceau d'alimentation

C'est la seule vraie soudure du projet. Il remplace les rails de la breadboard.

1. Coupe en deux trois câbles Dupont femelle-femelle **rouges** et trois **noirs** :
   garde trois demi-câbles de chaque couleur.
2. Soude le condensateur sur la carte micro-USB : patte longue sur la broche **VCC**,
   patte de la bande claire sur la broche **GND**. Couche-le le long de la carte.
3. Torsade ensemble les trois fils rouges, soude-les sur la patte **+** du condensateur.
   Fais pareil avec les trois noirs sur la patte **–**.
4. Isole chaque soudure à la gaine thermo : aucun métal nu ne doit pouvoir toucher l'autre pôle.
5. Vérification, rien d'autre branché : chargeur sur la carte micro-USB, puis mesure sur
   chaque paire d'embouts rouge/noir. Tu dois lire 4,8 à 5,3 V, positif sur le rouge.

### 5.3 Tout brancher

Chargeur débranché. Enfiche selon le schéma « Câblage final » :

| Embout | Va sur |
|---|---|
| Faisceau rouge n° 1 / noir n° 1 | ESP32 **VIN** / **GND** |
| Faisceau rouge n° 2 / noir n° 2 | MAX98357A **Vin** / **GND** |
| Faisceau rouge n° 3 / noir n° 3 | MX1508 **+** / **–** |
| ESP32 D26, D25, D22 | MAX98357A BCLK, LRC, DIN (câbles femelle-femelle) |
| ESP32 D32, D33, D18, D19 | MX1508 IN1, IN2, IN3, IN4 (câbles femelle-femelle) |
| Bouton rouge | ESP32 **D27** et une autre broche **GND** |
| Moteur du corps / de la bouche | MX1508 MOTOR-A / MOTOR-B |
| Haut-parleur | bornier du MAX98357A |

Cette fois **VIN est relié** : c'est le chargeur qui alimente l'ESP32. À partir de
maintenant, ne branche plus le PC et le chargeur en même temps. Pour reprogrammer :
débranche le chargeur, puis branche le PC.

### 5.4 Essai poisson ouvert

Branche le chargeur, attends une trentaine de secondes (connexion WiFi et
téléchargement), appuie sur le bouton. Tout doit se comporter comme sur la maquette.
Fais dix appuis de suite : si l'ESP32 redémarre quand les moteurs forcent, voir le dépannage.

### 5.5 Fixer et refermer

1. Colle chaque carte à la colle chaude, par les bords, jamais sur les composants ni
   sur l'antenne de l'ESP32.
2. Mets un point de colle sur chaque embout Dupont pour qu'il ne se déboîte pas.
3. Range les fils loin des pièces mobiles : fais bouger tête, queue et bouche à la main
   pour vérifier que rien ne frotte ni ne se coince.
4. Revisse le dos, branche, accroche, appuie.

---

## Dépannage

| Symptôme | Cause probable | Quoi faire |
|---|---|---|
| Le PC ne voit pas la carte | Câble USB de charge seule, ou pilote manquant | Changer de câble ; installer le pilote CH340 |
| Téléversement bloqué sur « Connecting… » | L'ESP32 n'entre pas en mode programmation | Maintenir BOOT enfoncé pendant l'envoi |
| Erreur « Sketch too big » à la compilation | Programme plus gros que la partition par défaut | Outils → Partition Scheme → No OTA (2MB APP/2MB SPIFFS) |
| `[wifi] ERREUR : pas de connexion` | Nom ou mot de passe faux, réseau 5 GHz | Corriger `secrets.h` ; utiliser un réseau 2,4 GHz |
| `[sync] ERREUR today.json : HTTP 404` | Adresse fausse ou page pas encore publiée | Refaire la vérification de l'étape 3 |
| Deux battements de bouche, pas de voix | Aucun horoscope en cache | Regarder les lignes `[wifi]` et `[sync]` du moniteur série |
| Aucun son, mais les traces disent « lecture » | Ampli mal câblé ou en veille | Vérifier BCLK, LRC, DIN et le 5 V sur Vin ; en dernier recours relier SD à Vin |
| Son haché, ou l'ESP32 redémarre quand les moteurs bougent | Alimentation qui s'écroule | Chargeur 2 A ; condensateur présent et dans le bon sens ; masses bien reliées |
| Un moteur ne bouge pas | Embout déboîté ou puissance trop faible | Vérifier les embouts ; monter les PWM |
| Un moteur chauffe | Maintien trop fort en bout de course | Baisser `MOUTH_HOLD_PWM` ou `HEAD_HOLD_PWM` |
| Le son saccade une fois de temps en temps | Appui pendant le téléchargement quotidien | Sans gravité : réessayer quelques secondes plus tard |
| Un condensateur ou une carte chauffe au toucher | Erreur de polarité | **Débrancher tout de suite**, relire le câblage |

## Liste de contrôle finale

- [ ] 5 V mesurés sur chaque sortie du faisceau, dans le bon sens
- [ ] Condensateur : patte longue au +, bande au –
- [ ] Toutes les masses reliées (ESP32, ampli, carte rouge, carte micro-USB)
- [ ] Aucune soudure nue : tout est sous gaine
- [ ] Antenne de l'ESP32 dégagée
- [ ] Rien ne frotte quand la tête, la queue et la bouche bougent
- [ ] Dix appuis de suite sans redémarrage
- [ ] Débranché puis rebranché : il reparle sans intervention
