"""Pitch utilities: MIDI note numbers, frequencies and note names.

Pitches are represented as MIDI note numbers (A4 = 69 = 440 Hz by default).
"""

from __future__ import annotations

import math
import re

A4_MIDI = 69
A4_HZ = 440.0

_SHARP_NAMES = ("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")
_NAME_TO_PC = {
    "C": 0, "B#": 0,
    "C#": 1, "DB": 1,
    "D": 2,
    "D#": 3, "EB": 3,
    "E": 4, "FB": 4,
    "F": 5, "E#": 5,
    "F#": 6, "GB": 6,
    "G": 7,
    "G#": 8, "AB": 8,
    "A": 9,
    "A#": 10, "BB": 10,
    "B": 11, "CB": 11,
}  # fmt: skip
_NAME_RE = re.compile(r"^\s*([A-Ga-g])([#b]?)(-?\d+)\s*$")


def midi_to_hz(midi: float, a4_hz: float = A4_HZ) -> float:
    """Convert a (possibly fractional) MIDI pitch to frequency in Hz."""
    return float(a4_hz * 2.0 ** ((midi - A4_MIDI) / 12.0))


def hz_to_midi(hz: float, a4_hz: float = A4_HZ) -> float:
    """Convert a frequency in Hz to a fractional MIDI pitch."""
    if hz <= 0.0:
        raise ValueError(f"Frequency must be positive, got {hz}")
    return A4_MIDI + 12.0 * math.log2(hz / a4_hz)


def note_name(midi: int) -> str:
    """Return the scientific pitch name of a MIDI note, e.g. 64 -> 'E4'."""
    octave = midi // 12 - 1
    return f"{_SHARP_NAMES[midi % 12]}{octave}"


def parse_note_name(name: str) -> int:
    """Parse a scientific pitch name ('E2', 'Bb3', 'F#4') to a MIDI note number."""
    match = _NAME_RE.match(name)
    if match is None:
        raise ValueError(f"Not a valid note name: {name!r}")
    letter, accidental, octave = match.groups()
    pc = _NAME_TO_PC[(letter + accidental).upper()]
    return (int(octave) + 1) * 12 + pc
