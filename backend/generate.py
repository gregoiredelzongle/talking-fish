"""Génère l'horoscope du jour des Poissons : texte (Claude) puis voix (edge-tts).

Sorties, dans backend/out/ (publié tel quel sur GitHub Pages) :
  today.json   {"date": "AAAA-MM-JJ", "text": "...", "voice": "...", "audio": "today.mp3"}
  today.mp3    MP3 mono 24 kHz, lu par l'ESP32
  index.html   petite page pour écouter depuis un navigateur

Le texte du jour est aussi archivé dans archive/AAAA-MM-JJ.txt : relancer le script le
même jour réutilise ce texte au lieu de rappeler l'API (sauf avec --force).
"""

from __future__ import annotations

import argparse
import asyncio
import html
import json
import os
import re
import sys
from datetime import date, datetime
from pathlib import Path
from zoneinfo import ZoneInfo

BACKEND_DIR = Path(__file__).resolve().parent
ROOT_DIR = BACKEND_DIR.parent
OUT_DIR = BACKEND_DIR / "out"
ARCHIVE_DIR = ROOT_DIR / "archive"
PROMPT_FILE = BACKEND_DIR / "prompt.md"

MODEL = "claude-opus-5-5"
TIMEZONE = ZoneInfo("Europe/Paris")
DEFAULT_VOICE = "fr-FR-HenriNeural"
DEFAULT_RATE = "+0%"  # débit de la voix, ex. "-10%" pour ralentir

# Combien d'horoscopes passés montrer au modèle pour qu'il ne se répète pas.
HISTORY_DAYS = 5
MIN_WORDS, MAX_WORDS = 30, 160
MIN_MP3_BYTES = 20_000

JOURS = ["lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi", "dimanche"]
MOIS = [
    "janvier", "février", "mars", "avril", "mai", "juin",
    "juillet", "août", "septembre", "octobre", "novembre", "décembre",
]


def date_in_french(day: date) -> str:
    number = "premier" if day.day == 1 else str(day.day)
    return f"{JOURS[day.weekday()]} {number} {MOIS[day.month - 1]} {day.year}"


def previous_horoscopes(today: date) -> list[str]:
    """Derniers textes archivés (hors aujourd'hui), du plus ancien au plus récent."""
    if not ARCHIVE_DIR.is_dir():
        return []
    files = sorted(p for p in ARCHIVE_DIR.glob("????-??-??.txt") if p.stem < today.isoformat())
    return [p.read_text(encoding="utf-8-sig").strip() for p in files[-HISTORY_DAYS:]]


def clean_for_speech(text: str) -> str:
    """Retire ce que la synthèse vocale prononcerait mal et met le texte sur une ligne."""
    text = re.sub(r"[*_#`«»\"“”]", "", text)
    return re.sub(r"\s+", " ", text).strip()


def write_horoscope(today: date) -> str:
    import anthropic

    request = f"Nous sommes le {date_in_french(today)}. Écris l'horoscope du jour."
    history = previous_horoscopes(today)
    if history:
        request += (
            "\n\nVoici ceux des jours précédents. Ne reprends ni leurs thèmes, ni leurs "
            "formules, ni leur façon de commencer ou de finir :\n\n" + "\n\n".join(history)
        )

    client = anthropic.Anthropic()
    try:
        response = client.beta.messages.create(
            model=MODEL,
            max_tokens=16000,
            # Si le modèle décline la demande, l'API la rejoue sur un modèle de repli.
            betas=["server-side-fallback-2026-07-01"],
            fallbacks="default",
            output_config={"effort": "medium"},
            system=PROMPT_FILE.read_text(encoding="utf-8"),
            messages=[{"role": "user", "content": request}],
        )
    except TypeError as error:
        # Le SDK lève une TypeError quand il ne trouve aucun identifiant.
        if "authentication" not in str(error):
            raise
        sys.exit(
            "Aucune clé API trouvée : copie .env.example en .env et renseigne ANTHROPIC_API_KEY.\n"
            "Pour tester seulement la voix : --text \"...\""
        )
    except anthropic.AuthenticationError:
        sys.exit("Clé API refusée : vérifie ANTHROPIC_API_KEY (fichier .env ou secret GitHub).")
    except anthropic.RateLimitError:
        sys.exit("Limite de débit de l'API atteinte, réessaie dans quelques minutes.")
    except anthropic.APIStatusError as error:
        sys.exit(f"Erreur de l'API Claude ({error.status_code}) : {error.message}")
    except anthropic.APIConnectionError:
        sys.exit("Impossible de joindre l'API Claude : vérifie la connexion.")

    if response.stop_reason != "end_turn":
        sys.exit(f"Réponse incomplète de Claude (stop_reason = {response.stop_reason}).")

    text = clean_for_speech("".join(b.text for b in response.content if b.type == "text"))
    words = len(text.split())
    if not MIN_WORDS <= words <= MAX_WORDS:
        sys.exit(f"Texte de longueur inattendue ({words} mots) :\n{text}")
    return text


async def synthesize(text: str, voice: str, rate: str, target: Path) -> None:
    import edge_tts

    await edge_tts.Communicate(text, voice, rate=rate).save(str(target))


def write_outputs(today: date, text: str, voice: str, with_audio: bool) -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    payload = {"date": today.isoformat(), "text": text, "voice": voice, "audio": "today.mp3"}
    (OUT_DIR / "today.json").write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    player = '<audio controls src="today.mp3"></audio>' if with_audio else ""
    (OUT_DIR / "index.html").write_text(
        "<!doctype html>\n"
        '<html lang="fr"><meta charset="utf-8">'
        '<meta name="viewport" content="width=device-width, initial-scale=1">\n'
        "<title>Horoscope des Poissons</title>\n"
        '<body style="font-family: sans-serif; max-width: 36em; margin: 2em auto; padding: 0 1em">\n'
        f"<h1>Poissons, {html.escape(date_in_french(today))}</h1>\n"
        f"<p>{html.escape(text)}</p>\n{player}\n</body></html>\n",
        encoding="utf-8",
    )


def main() -> None:
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")

    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--text", help="texte imposé : n'appelle pas Claude et n'archive rien")
    parser.add_argument("--force", action="store_true", help="réécrit l'horoscope même s'il est déjà archivé")
    parser.add_argument("--no-tts", action="store_true", help="ne génère pas l'audio")
    parser.add_argument("--voice", default=os.environ.get("TTS_VOICE", DEFAULT_VOICE))
    parser.add_argument("--rate", default=os.environ.get("TTS_RATE", DEFAULT_RATE))
    args = parser.parse_args()

    try:
        from dotenv import load_dotenv

        load_dotenv(ROOT_DIR / ".env")
    except ImportError:
        pass  # en CI la clé vient directement de l'environnement

    today = datetime.now(TIMEZONE).date()
    archive_file = ARCHIVE_DIR / f"{today.isoformat()}.txt"

    if args.text:
        text = clean_for_speech(args.text)
    elif archive_file.exists() and not args.force:
        text = archive_file.read_text(encoding="utf-8-sig").strip()
        print(f"Texte repris de {archive_file.relative_to(ROOT_DIR)}")
    else:
        text = write_horoscope(today)
        ARCHIVE_DIR.mkdir(exist_ok=True)
        archive_file.write_text(text + "\n", encoding="utf-8")

    print(f"\n{date_in_french(today)} ({len(text.split())} mots)\n{text}\n")

    if not args.no_tts:
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        mp3 = OUT_DIR / "today.mp3"
        asyncio.run(synthesize(text, args.voice, args.rate, mp3))
        size = mp3.stat().st_size
        if size < MIN_MP3_BYTES:
            sys.exit(f"Audio anormalement petit ({size} octets) : la synthèse a échoué.")
        print(f"Audio : {mp3.relative_to(ROOT_DIR)} ({size // 1024} Ko, voix {args.voice})")

    write_outputs(today, text, args.voice, with_audio=not args.no_tts)
    print(f"Sorties dans {OUT_DIR.relative_to(ROOT_DIR)}")


if __name__ == "__main__":
    main()
