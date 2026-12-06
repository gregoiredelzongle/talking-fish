# Générateur du programme du jour

`generate.py` écrit le programme du jour avec Claude, le fait lire par une voix
edge-tts, l'encadre de deux jingles, et dépose le résultat dans `backend/out/` :

| Fichier | Contenu |
|---|---|
| `today.json` | `date` (AAAA-MM-JJ), `text`, `sections`, `voice`, `audio` |
| `today.mp3` | MP3 mono 24 kHz, celui que télécharge l'ESP32 (moins de 600 Ko) |
| `index.html` | page pour écouter depuis un navigateur |

Le programme, dans l'ordre :

1. jingle d'ouverture ;
2. `[salut]` Billy salue Eva ;
3. `[meteo]` le temps de la journée et comment s'habiller ;
4. `[savoir]` une anecdote vraie ;
5. `[horoscope]` l'horoscope des Poissons ;
6. `[blague]` la blague du jour, et au revoir ;
7. jingle de fin.

Le texte est aussi archivé dans `archive/AAAA-MM-JJ.txt`, une rubrique par paragraphe.
Les dix derniers sont montrés à Claude pour qu'il ne se répète pas d'un jour à l'autre.

## Installation (une fois)

```powershell
python -m venv .venv
```

```powershell
.\.venv\Scripts\python.exe -m pip install -r backend\requirements.txt
```

Copier `.env.example` en `.env` à la racine et y coller une clé API Anthropic.

## La météo

Les prévisions viennent d'[Open-Meteo](https://open-meteo.com/), gratuit et sans clé.
Le lieu est donné par deux réglages, en degrés décimaux :

| Réglage | Exemple |
|---|---|
| `WEATHER_LATITUDE` | `48.85` |
| `WEATHER_LONGITUDE` | `2.35` |
| `WEATHER_PLACE` (optionnel) | nom du lieu, si Billy doit le prononcer |

En local ils vont dans `.env`. Sur GitHub, la latitude et la longitude sont deux
**secrets** du dépôt (le dépôt et ses journaux sont publics), et `WEATHER_PLACE` une
variable. Sans lieu, ou si Open-Meteo ne répond pas, la rubrique météo est simplement
sautée : le reste du programme est publié normalement.

## Les jingles

Ils sont synthétisés par [jingle.py](jingle.py) : quelques notes de marimba et des
bulles, aucun fichier audio dans le dépôt. Pour les écouter seuls :

```powershell
.\.venv\Scripts\python.exe backend\jingle.py backend\out
```

Pour utiliser ses propres jingles, déposer `backend/jingle-debut.mp3` et
`backend/jingle-fin.mp3` (ou `.wav`) : ils remplacent les jingles synthétisés.
Quelques secondes chacun, pas plus, et libres de droits : le résultat est publié en ligne.

## La voix

Billy parle avec une voix de dessin animé : une voix edge-tts expressive, un peu
accélérée, dont la hauteur et le timbre sont remontés à l'assemblage. Quatre réglages,
tous facultatifs (variables d'environnement, `.env` en local, variables du dépôt sur
GitHub, ou options de la ligne de commande) :

| Réglage | Option | Défaut | Effet |
|---|---|---|---|
| `TTS_VOICE` | `--voice` | `fr-FR-RemyMultilingualNeural` | la voix de départ |
| `TTS_RATE` | `--rate` | `+8%` | le débit |
| `VOICE_SHIFT` | `--shift` | `1.22` | hauteur et timbre : `1.0` voix d'origine, `1.2` aigu, `0.85` grave |
| `VOICE_WOBBLE` | `--wobble` | `0` | tremblement façon bulles, de `0` à `1` (`0.25` s'entend bien) |

Si la voix choisie disparaît du service, le script se rabat sur `fr-FR-YvesNeural`.

## Utilisation

Programme du jour complet (appelle Claude une seule fois par jour, puis réutilise l'archive) :

```powershell
.\.venv\Scripts\python.exe backend\generate.py
```

Tester une voix sans clé API ni appel à Claude :

```powershell
.\.venv\Scripts\python.exe backend\generate.py --voice fr-FR-DeniseNeural --text "Bonjour Eva."
```

Autres options : `--force` (réécrit le programme du jour), `--no-tts` (texte seul),
`--rate -10%` (ralentit la voix), `--text-file fichier.txt` (texte imposé lu dans un
fichier, avec les mêmes balises `[rubrique]` que l'archive). Lister les voix françaises
disponibles :

```powershell
.\.venv\Scripts\edge-tts.exe --list-voices | Select-String "fr-"
```

## Régler le ton

Tout le personnage et le contenu de chaque rubrique sont dans [prompt.md](prompt.md) :
modifier ce fichier, puis relancer avec `--force` pour entendre le résultat. Le prénom
de la personne à qui Billy s'adresse s'y trouve aussi.

## La limite de durée

Le firmware refuse un fichier de plus de 600 Ko, soit environ 100 secondes à
48 kbit/s. Le script encode à 48, puis 40, puis 32 kbit/s et garde le premier qui
tient ; un programme normal fait 80 à 90 secondes.
