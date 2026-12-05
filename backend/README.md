# Générateur d'horoscope

`generate.py` écrit l'horoscope du jour avec Claude, le fait lire par une voix
edge-tts, et dépose le résultat dans `backend/out/` :

| Fichier | Contenu |
|---|---|
| `today.json` | `date` (AAAA-MM-JJ), `text`, `voice`, `audio` |
| `today.mp3` | MP3 mono 24 kHz, celui que télécharge l'ESP32 |
| `index.html` | page pour écouter depuis un navigateur |

Le texte est aussi archivé dans `archive/AAAA-MM-JJ.txt`. Les cinq derniers sont
montrés à Claude pour qu'il ne se répète pas d'un jour à l'autre.

## Installation (une fois)

```powershell
python -m venv .venv
```

```powershell
.\.venv\Scripts\python.exe -m pip install -r backend\requirements.txt
```

Copier `.env.example` en `.env` à la racine et y coller une clé API Anthropic.

## Utilisation

Horoscope du jour complet (appelle Claude une seule fois par jour, puis réutilise l'archive) :

```powershell
.\.venv\Scripts\python.exe backend\generate.py
```

Tester une voix sans clé API ni appel à Claude :

```powershell
.\.venv\Scripts\python.exe backend\generate.py --voice fr-FR-DeniseNeural --text "Chers Poissons, bonjour."
```

Autres options : `--force` (réécrit l'horoscope du jour), `--no-tts` (texte seul),
`--rate -10%` (ralentit la voix). Lister les voix françaises disponibles :

```powershell
.\.venv\Scripts\edge-tts.exe --list-voices | Select-String "fr-"
```

## Régler le ton

Tout le personnage est dans [prompt.md](prompt.md) : modifier ce fichier, puis relancer
avec `--force` pour entendre le résultat.
