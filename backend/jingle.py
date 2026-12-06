"""Jingles d'ouverture et de fin du programme, synthétisés par le script.

Aucun fichier audio n'est stocké dans le dépôt : les deux jingles sont recalculés à
chaque génération (quelques notes de marimba et des bulles). Pour les écouter seuls :

    python backend/jingle.py dossier_de_sortie
"""

from __future__ import annotations

import math
import sys
import wave
from array import array
from pathlib import Path

SAMPLE_RATE = 24000  # comme la voix : l'assemblage ne rééchantillonne rien
PEAK = 0.5  # niveau maximal, 1.0 = pleine échelle : en dessous de la voix

NOTES = {"C5": 523.25, "E5": 659.25, "G5": 783.99, "C6": 1046.50, "E6": 1318.51}


def _marimba(buffer: list[float], start: float, note: str, length: float, decay: float) -> None:
    """Note frappée : fondamentale et deux partiels, attaque nette, extinction exponentielle."""
    freq = NOTES[note]
    first = int(start * SAMPLE_RATE)
    for i in range(min(int(length * SAMPLE_RATE), len(buffer) - first)):
        t = i / SAMPLE_RATE
        envelope = min(1.0, t / 0.004) * math.exp(-t / decay)
        tone = (
            math.sin(2 * math.pi * freq * t)
            + 0.15 * math.sin(2 * math.pi * 2 * freq * t)
            + 0.30 * math.sin(2 * math.pi * 4 * freq * t) * math.exp(-t / (decay * 0.3))
        )
        buffer[first + i] += envelope * tone


def _bubble(buffer: list[float], start: float, low: float, high: float, length: float = 0.09) -> None:
    """Bulle : un son pur qui monte très vite du grave vers l'aigu."""
    first = int(start * SAMPLE_RATE)
    for i in range(min(int(length * SAMPLE_RATE), len(buffer) - first)):
        t = i / SAMPLE_RATE
        phase = 2 * math.pi * (low * t + (high - low) * t**3 / (3 * length**2))
        buffer[first + i] += 0.8 * math.sin(math.pi * t / length) * math.sin(phase)


def _finish(buffer: list[float]) -> array:
    """Fondu de sortie, mise au niveau PEAK, conversion en échantillons 16 bits."""
    fade = int(0.05 * SAMPLE_RATE)
    for i in range(fade):
        buffer[-1 - i] *= i / fade
    scale = PEAK * 32767 / max(abs(sample) for sample in buffer)
    return array("h", (int(sample * scale) for sample in buffer))


def intro() -> array:
    """Quatre notes qui montent, deux bulles, un accord qui sonne."""
    buffer = [0.0] * int(2.4 * SAMPLE_RATE)
    for index, note in enumerate(["C5", "E5", "G5", "C6"]):
        _marimba(buffer, index * 0.14, note, 0.5, 0.16)
    _bubble(buffer, 0.62, 500, 1300)
    _bubble(buffer, 0.74, 700, 1700)
    for note in ["G5", "C6", "E6"]:
        _marimba(buffer, 0.90, note, 1.5, 0.55)
    return _finish(buffer)


def outro() -> array:
    """Les notes redescendent, un accord final, trois bulles qui s'éloignent."""
    buffer = [0.0] * int(2.8 * SAMPLE_RATE)
    for index, note in enumerate(["C6", "G5", "E5", "G5"]):
        _marimba(buffer, index * 0.14, note, 0.5, 0.16)
    for note in ["C5", "E5", "G5", "C6"]:
        _marimba(buffer, 0.70, note, 2.1, 0.70)
    for index in range(3):
        _bubble(buffer, 1.55 + index * 0.13, 500 + index * 150, 1300 + index * 300)
    return _finish(buffer)


def write_jingles(directory: Path) -> tuple[Path, Path]:
    """Écrit jingle-debut.wav et jingle-fin.wav dans le dossier, renvoie leurs chemins."""
    paths = []
    for name, samples in (("jingle-debut.wav", intro()), ("jingle-fin.wav", outro())):
        path = directory / name
        with wave.open(str(path), "wb") as wav:
            wav.setnchannels(1)
            wav.setsampwidth(2)
            wav.setframerate(SAMPLE_RATE)
            wav.writeframes(samples.tobytes())
        paths.append(path)
    return paths[0], paths[1]


if __name__ == "__main__":
    target = Path(sys.argv[1]) if len(sys.argv) > 1 else Path.cwd()
    target.mkdir(parents=True, exist_ok=True)
    for written in write_jingles(target):
        print(written)
