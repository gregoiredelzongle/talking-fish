"""Génère le programme du jour de Billy : texte (Claude), voix (edge-tts), jingles.

Le programme enchaîne cinq rubriques entre un jingle d'ouverture et un jingle de fin :
salut, météo, le saviez-vous, horoscope des Poissons, blague.

Sorties, dans backend/out/ (publié tel quel sur GitHub Pages) :
  today.json   {"date": "AAAA-MM-JJ", "text": "...", "sections": {...}, "voice": "...", "audio": "today.mp3"}
  today.mp3    MP3 mono 24 kHz, lu par l'ESP32 (moins de 600 Ko, limite du firmware)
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
import shutil
import subprocess
import sys
import tempfile
from datetime import date, datetime
from pathlib import Path
from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import urlopen
from zoneinfo import ZoneInfo

from jingle import SAMPLE_RATE, write_jingles

BACKEND_DIR = Path(__file__).resolve().parent
ROOT_DIR = BACKEND_DIR.parent
OUT_DIR = BACKEND_DIR / "out"
ARCHIVE_DIR = ROOT_DIR / "archive"
PROMPT_FILE = BACKEND_DIR / "prompt.md"

MODEL = "claude-opus-5-5"
TIMEZONE = ZoneInfo("Europe/Paris")
DEFAULT_VOICE = "fr-FR-RemyMultilingualNeural"  # plus expressive que les voix « Neural » simples
FALLBACK_VOICE = "fr-FR-YvesNeural"  # si la voix choisie n'existe plus chez le fournisseur
DEFAULT_RATE = "+8%"  # débit de la voix, ex. "-10%" pour ralentir

# Voix de personnage, appliquée à la voix seule (pas aux jingles).
# SHIFT décale ensemble la hauteur et le timbre, sans changer le débit : 1.0 = voix
# d'origine, 1.2 = petit personnage aigu, 0.85 = gros personnage grave.
# WOBBLE ajoute un tremblement façon bulles : 0 = aucun, 0.3 = net, 1 = maximum.
DEFAULT_VOICE_SHIFT = 1.22
DEFAULT_VOICE_WOBBLE = 0.0
WOBBLE_HZ = 6.0

# Rubriques, dans l'ordre de passage : clé -> (titre sur la page web, mots min, mots max).
# Les longueurs visées sont dans prompt.md ; ces bornes ne servent qu'à rejeter un raté.
SECTIONS = {
    "salut": ("Bonjour", 5, 35),
    "meteo": ("La météo", 25, 80),
    "savoir": ("Le saviez-vous", 15, 65),
    "horoscope": ("L'horoscope des Poissons", 35, 95),
    "blague": ("La blague du jour", 10, 60),
}
MAX_TOTAL_WORDS = 270

# Combien de programmes passés montrer au modèle pour qu'il ne se répète pas.
HISTORY_DAYS = 10

MIN_VOICE_BYTES = 3_000  # par rubrique : en dessous, la synthèse a échoué
MAX_MP3_BYTES = 600_000  # le firmware refuse au-delà de 600 × 1024 octets
BITRATES_KBPS = (48, 40, 32)  # du meilleur au plus compact, le premier qui tient est gardé
PAUSE_AFTER_JINGLE = 0.25  # secondes de silence ajoutées
PAUSE_BETWEEN_SECTIONS = 0.2  # en plus de la seconde que la voix laisse déjà en fin de phrase

WEATHER_URL = "https://api.open-meteo.com/v1/forecast"
WEATHER_HOURS = {"matin": 8, "après-midi": 14, "soir": 19}
WEATHER_CODES = {  # codes météo de l'OMM renvoyés par Open-Meteo
    0: "ciel dégagé", 1: "peu nuageux", 2: "partiellement nuageux", 3: "couvert",
    45: "brouillard", 48: "brouillard givrant",
    51: "bruine faible", 53: "bruine", 55: "bruine forte",
    56: "bruine verglaçante", 57: "bruine verglaçante forte",
    61: "pluie faible", 63: "pluie", 65: "pluie forte",
    66: "pluie verglaçante", 67: "pluie verglaçante forte",
    71: "neige faible", 73: "neige", 75: "neige forte", 77: "grains de neige",
    80: "averses faibles", 81: "averses", 82: "averses violentes",
    85: "averses de neige", 86: "fortes averses de neige",
    95: "orage", 96: "orage avec grêle", 99: "orage violent avec grêle",
}

JOURS = ["lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi", "dimanche"]
MOIS = [
    "janvier", "février", "mars", "avril", "mai", "juin",
    "juillet", "août", "septembre", "octobre", "novembre", "décembre",
]


def date_in_french(day: date) -> str:
    number = "premier" if day.day == 1 else str(day.day)
    return f"{JOURS[day.weekday()]} {number} {MOIS[day.month - 1]} {day.year}"


def clean_for_speech(text: str) -> str:
    """Retire ce que la synthèse vocale prononcerait mal et met le texte sur une ligne."""
    text = re.sub(r"[*_#`«»\"“”]", "", text)
    return re.sub(r"\s+", " ", text).strip()


def parse_sections(raw: str) -> dict[str, str]:
    """Découpe un texte balisé « [rubrique] texte » en {rubrique: texte}, dans l'ordre."""
    parts = re.split(r"^\s*\[(\w+)\]", raw, flags=re.MULTILINE)
    sections = {key.lower(): clean_for_speech(body) for key, body in zip(parts[1::2], parts[2::2])}
    return {key: body for key, body in sections.items() if body}


def format_sections(sections: dict[str, str]) -> str:
    return "\n\n".join(f"[{key}] {body}" for key, body in sections.items()) + "\n"


def previous_programs(today: date) -> list[str]:
    """Derniers textes archivés (hors aujourd'hui), du plus ancien au plus récent."""
    if not ARCHIVE_DIR.is_dir():
        return []
    files = sorted(p for p in ARCHIVE_DIR.glob("????-??-??.txt") if p.stem < today.isoformat())
    return [p.read_text(encoding="utf-8-sig").strip() for p in files[-HISTORY_DAYS:]]


def fetch_weather(today: date) -> str | None:
    """Prévisions du jour, résumées en français pour le modèle. None si indisponibles.

    Le lieu vient de WEATHER_LATITUDE et WEATHER_LONGITUDE. Il n'est jamais affiché :
    les journaux GitHub Actions d'un dépôt public sont publics.
    """
    latitude = os.environ.get("WEATHER_LATITUDE", "").strip().replace(",", ".")
    longitude = os.environ.get("WEATHER_LONGITUDE", "").strip().replace(",", ".")
    if not latitude or not longitude:
        print("Météo : lieu non configuré (WEATHER_LATITUDE et WEATHER_LONGITUDE), rubrique sautée.")
        return None

    query = urlencode({
        "latitude": latitude,
        "longitude": longitude,
        "timezone": "auto",
        "start_date": today.isoformat(),
        "end_date": today.isoformat(),
        "wind_speed_unit": "kmh",
        "daily": "weather_code,temperature_2m_max,temperature_2m_min,apparent_temperature_max,"
                 "apparent_temperature_min,precipitation_sum,precipitation_probability_max,"
                 "wind_speed_10m_max,wind_gusts_10m_max",
        "hourly": "temperature_2m,weather_code,precipitation_probability",
    })
    try:
        with urlopen(f"{WEATHER_URL}?{query}", timeout=20) as response:
            data = json.load(response)
        daily = {key: values[0] for key, values in data["daily"].items()}
        hourly = data["hourly"]
        lines = [
            f"- ciel dominant : {sky(daily['weather_code'])}",
            f"- températures : de {daily['temperature_2m_min']:.0f} à {daily['temperature_2m_max']:.0f} °C, "
            f"ressenti de {daily['apparent_temperature_min']:.0f} à {daily['apparent_temperature_max']:.0f} °C",
            f"- pluie : probabilité maximale {daily['precipitation_probability_max']:.0f} %, "
            f"cumul prévu {daily['precipitation_sum']:.1f} mm",
            f"- vent : jusqu'à {daily['wind_speed_10m_max']:.0f} km/h, "
            f"rafales jusqu'à {daily['wind_gusts_10m_max']:.0f} km/h",
        ]
        for moment, hour in WEATHER_HOURS.items():
            lines.append(
                f"- {moment} ({hour} h) : {hourly['temperature_2m'][hour]:.0f} °C, "
                f"{sky(hourly['weather_code'][hour])}, "
                f"probabilité de pluie {hourly['precipitation_probability'][hour]:.0f} %"
            )
    except HTTPError as error:
        print(f"Météo indisponible (réponse HTTP {error.code}), rubrique sautée.")
        return None
    except (OSError, ValueError, KeyError, IndexError, TypeError) as error:
        # Pas le détail de l'erreur : il peut contenir l'adresse appelée, donc le lieu.
        print(f"Météo indisponible ({type(error).__name__}), rubrique sautée.")
        return None

    place = os.environ.get("WEATHER_PLACE", "").strip()
    if place:
        lines.insert(0, f"- lieu : {place}")
    return "\n".join(lines)


def sky(code: object) -> str:
    return WEATHER_CODES.get(code, "temps variable")


def check_sections(sections: dict[str, str], expected: list[str]) -> None:
    if list(sections) != expected:
        sys.exit(f"Rubriques inattendues : reçu {list(sections)}, attendu {expected}.")
    for key, body in sections.items():
        _, low, high = SECTIONS[key]
        words = len(body.split())
        if not low <= words <= high:
            sys.exit(f"Rubrique [{key}] de longueur inattendue ({words} mots) :\n{body}")
    total = sum(len(body.split()) for body in sections.values())
    if total > MAX_TOTAL_WORDS:
        sys.exit(f"Programme trop long ({total} mots, maximum {MAX_TOTAL_WORDS}).")


def write_program(today: date, weather: str | None) -> dict[str, str]:
    import anthropic

    expected = [key for key in SECTIONS if key != "meteo" or weather]
    request = (
        f"Nous sommes le {date_in_french(today)}. Écris le programme du jour avec ces "
        f"rubriques, dans cet ordre : {', '.join(f'[{key}]' for key in expected)}."
    )
    if weather:
        request += f"\n\nPrévisions du jour pour la rubrique météo :\n{weather}"
    else:
        request += "\n\nPas de rubrique météo aujourd'hui : les prévisions ne sont pas disponibles."
    history = previous_programs(today)
    if history:
        request += (
            "\n\nVoici les programmes des jours précédents. Ne reprends ni leurs thèmes, ni "
            "leurs formules, ni leur façon de commencer ou de finir, et surtout pas la même "
            "anecdote ni la même blague :\n\n" + "\n\n---\n\n".join(history)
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

    sections = parse_sections("".join(b.text for b in response.content if b.type == "text"))
    check_sections(sections, expected)
    return sections


async def synthesize(text: str, voice: str, rate: str, target: Path) -> None:
    import edge_tts

    problem = "audio vide"
    for candidate in dict.fromkeys((voice, FALLBACK_VOICE)):
        for attempt in range(3):
            try:
                await edge_tts.Communicate(text, candidate, rate=rate).save(str(target))
                if target.stat().st_size >= MIN_VOICE_BYTES:
                    return
            except Exception as error:  # réseau ou service : on réessaie, puis voix de secours
                problem = type(error).__name__
            if attempt < 2:
                await asyncio.sleep(2 * (attempt + 1))
        print(f"Voix {candidate} indisponible ({problem}).")
    sys.exit(f"La synthèse vocale a échoué pour : {text[:60]}...")


def find_ffmpeg() -> str:
    try:
        import imageio_ffmpeg

        return imageio_ffmpeg.get_ffmpeg_exe()
    except ImportError:
        found = shutil.which("ffmpeg")
        if not found:
            sys.exit("ffmpeg introuvable : relance pip install -r backend/requirements.txt")
        return found


def custom_jingle(name: str) -> Path | None:
    """Un fichier backend/jingle-debut.* ou jingle-fin.* remplace le jingle synthétisé."""
    for extension in (".mp3", ".wav"):
        candidate = BACKEND_DIR / f"{name}{extension}"
        if candidate.exists():
            return candidate
    return None


def character_filter(shift: float, wobble: float) -> str:
    """Filtre ffmpeg de la voix de personnage, vide si aucun effet n'est demandé."""
    if not 0.6 <= shift <= 1.6 or not 0 <= wobble <= 1:
        sys.exit("Réglage de voix hors limites : VOICE_SHIFT de 0.6 à 1.6, VOICE_WOBBLE de 0 à 1.")
    steps = []
    if abs(shift - 1.0) > 0.005:
        # Lire plus vite monte la hauteur et le timbre ; atempo rend ensuite le débit d'origine.
        steps += [f"asetrate={SAMPLE_RATE * shift:.0f}", f"aresample={SAMPLE_RATE}", f"atempo={1 / shift:.4f}"]
    if wobble > 0:
        steps.append(f"vibrato=f={WOBBLE_HZ}:d={wobble}")
    return ",".join(steps)


def assemble(parts: list[tuple[Path, float, str]], target: Path, bitrate_kbps: int) -> None:
    """Met bout à bout les fichiers audio en un seul MP3.

    Chaque élément : (fichier, secondes de silence à ajouter après, filtre ffmpeg ou "").
    """
    command = [find_ffmpeg(), "-hide_banner", "-loglevel", "error", "-y"]
    filters = []
    for index, (path, pause, effect) in enumerate(parts):
        command += ["-i", str(path)]
        chain = f"[{index}:a]aresample={SAMPLE_RATE},aformat=sample_fmts=s16:channel_layouts=mono"
        if effect:
            chain += f",{effect}"
        if pause > 0:
            chain += f",apad=pad_dur={pause}"
        filters.append(f"{chain}[a{index}]")
    inputs = "".join(f"[a{index}]" for index in range(len(parts)))
    filters.append(f"{inputs}concat=n={len(parts)}:v=0:a=1[out]")
    command += [
        "-filter_complex", ";".join(filters), "-map", "[out]",
        "-c:a", "libmp3lame", "-b:a", f"{bitrate_kbps}k", "-ar", str(SAMPLE_RATE), "-ac", "1",
        # Ni étiquette ID3 ni en-tête Xing : le décodeur de l'ESP32 n'attend que de l'audio.
        "-write_xing", "0", "-id3v2_version", "0", "-map_metadata", "-1",
        str(target),
    ]
    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode != 0:
        sys.exit(f"ffmpeg a échoué :\n{result.stderr.strip()}")


def build_audio(sections: dict[str, str], voice: str, rate: str, effect: str, target: Path) -> None:
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        jingle_in, jingle_out = write_jingles(work)
        jingle_in = custom_jingle("jingle-debut") or jingle_in
        jingle_out = custom_jingle("jingle-fin") or jingle_out

        parts = [(jingle_in, PAUSE_AFTER_JINGLE, "")]
        for key, body in sections.items():
            voice_file = work / f"{key}.mp3"
            asyncio.run(synthesize(body, voice, rate, voice_file))
            parts.append((voice_file, PAUSE_BETWEEN_SECTIONS, effect))
        parts.append((jingle_out, 0, ""))

        for bitrate in BITRATES_KBPS:
            assemble(parts, target, bitrate)
            size = target.stat().st_size
            if size <= MAX_MP3_BYTES:
                break
        else:
            target.unlink()
            sys.exit(f"Audio trop long pour le poisson ({size // 1024} Ko à {bitrate} kbit/s).")

    seconds = size * 8 / (bitrate * 1000)
    print(f"Audio : {target.relative_to(ROOT_DIR)} ({size // 1024} Ko, {seconds:.0f} s, "
          f"{bitrate} kbit/s, voix {voice})")


def write_outputs(today: date, sections: dict[str, str], voice: str, with_audio: bool) -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    # "date" reste en tête : le firmware lit la première clé "date" qu'il trouve.
    payload = {
        "date": today.isoformat(),
        "text": " ".join(sections.values()),
        "sections": sections,
        "voice": voice,
        "audio": "today.mp3",
    }
    (OUT_DIR / "today.json").write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    player = '<audio controls src="today.mp3"></audio>' if with_audio else ""
    body = "\n".join(
        f"<h2>{html.escape(SECTIONS.get(key, (key.capitalize(),))[0])}</h2>\n<p>{html.escape(text)}</p>"
        for key, text in sections.items()
    )
    (OUT_DIR / "index.html").write_text(
        "<!doctype html>\n"
        '<html lang="fr"><meta charset="utf-8">'
        '<meta name="viewport" content="width=device-width, initial-scale=1">\n'
        "<title>Le programme de Billy</title>\n"
        '<body style="font-family: sans-serif; max-width: 36em; margin: 2em auto; padding: 0 1em">\n'
        f"<h1>Billy, {html.escape(date_in_french(today))}</h1>\n"
        f"{player}\n{body}\n</body></html>\n",
        encoding="utf-8",
    )


def main() -> None:
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")

    try:  # avant les options : leurs valeurs par défaut lisent l'environnement
        from dotenv import load_dotenv

        load_dotenv(ROOT_DIR / ".env")
    except ImportError:
        pass  # en CI la clé vient directement de l'environnement

    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--text", help="texte imposé : n'appelle pas Claude et n'archive rien")
    parser.add_argument("--text-file", type=Path, help="comme --text, lu dans un fichier (balises [rubrique] acceptées)")
    parser.add_argument("--force", action="store_true", help="réécrit le programme même s'il est déjà archivé")
    parser.add_argument("--no-tts", action="store_true", help="ne génère pas l'audio")
    # « or » : une variable d'environnement vide (réglage GitHub absent) vaut la valeur par défaut.
    parser.add_argument("--voice", default=os.environ.get("TTS_VOICE") or DEFAULT_VOICE)
    parser.add_argument("--rate", default=os.environ.get("TTS_RATE") or DEFAULT_RATE)
    parser.add_argument("--shift", type=float, default=float(os.environ.get("VOICE_SHIFT") or DEFAULT_VOICE_SHIFT),
                        help="hauteur et timbre de la voix : 1.0 d'origine, 1.2 aigu, 0.85 grave")
    parser.add_argument("--wobble", type=float, default=float(os.environ.get("VOICE_WOBBLE") or DEFAULT_VOICE_WOBBLE),
                        help="tremblement façon bulles, de 0 (aucun) à 1")
    args = parser.parse_args()
    effect = character_filter(args.shift, args.wobble)

    today = datetime.now(TIMEZONE).date()
    archive_file = ARCHIVE_DIR / f"{today.isoformat()}.txt"
    archived = parse_sections(archive_file.read_text(encoding="utf-8-sig")) if archive_file.exists() else {}

    imposed = args.text_file.read_text(encoding="utf-8-sig") if args.text_file else args.text
    if imposed:
        sections = parse_sections(imposed) or {"texte": clean_for_speech(imposed)}
    elif archived and not args.force:
        # Une archive sans balises (ancien format, horoscope seul) est réécrite.
        sections = archived
        print(f"Texte repris de {archive_file.relative_to(ROOT_DIR)}")
    else:
        sections = write_program(today, fetch_weather(today))
        ARCHIVE_DIR.mkdir(exist_ok=True)
        archive_file.write_text(format_sections(sections), encoding="utf-8")

    total = sum(len(body.split()) for body in sections.values())
    print(f"\n{date_in_french(today)} ({total} mots)\n\n{format_sections(sections)}")

    if not args.no_tts:
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        build_audio(sections, args.voice, args.rate, effect, OUT_DIR / "today.mp3")

    write_outputs(today, sections, args.voice, with_audio=not args.no_tts)
    print(f"Sorties dans {OUT_DIR.relative_to(ROOT_DIR)}")


if __name__ == "__main__":
    main()
