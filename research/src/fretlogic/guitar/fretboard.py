"""Fretboard geometry and candidate generation.

Maps a sounding pitch to every physically valid string/fret combination on a
given instrument (tuning, fret count and capo all taken into account).
"""

from __future__ import annotations

from collections.abc import Iterable, Sequence
from itertools import product

from fretlogic.domain.instrument import FretPosition, Instrument


def candidate_positions(pitch: int, instrument: Instrument) -> list[FretPosition]:
    """All positions that sound ``pitch``, ordered from string 1 (highest) down."""
    result: list[FretPosition] = []
    for string in instrument.strings():
        fret = pitch - instrument.effective_open_pitch(string)
        if 0 <= fret <= instrument.max_relative_fret:
            result.append(FretPosition(string, fret))
    return result


def is_playable_pitch(pitch: int, instrument: Instrument) -> bool:
    return bool(candidate_positions(pitch, instrument))


def chord_candidates(
    pitches: Sequence[int],
    instrument: Instrument,
    max_span: int | None = 4,
) -> list[tuple[FretPosition, ...]]:
    """All assignments of simultaneous pitches to distinct strings.

    The result is aligned with ``pitches``. ``max_span`` limits the distance
    between the lowest and highest *fretted* (non-open) note in frets; pass
    ``None`` to disable the limit. Detailed playability is judged by the
    fingering cost model, this only removes impossible combinations.
    """
    per_pitch = [candidate_positions(p, instrument) for p in pitches]
    if any(not c for c in per_pitch):
        return []
    result: list[tuple[FretPosition, ...]] = []
    for combo in product(*per_pitch):
        strings = [pos.string for pos in combo]
        if len(set(strings)) != len(strings):
            continue
        if max_span is not None and fret_span(combo) > max_span:
            continue
        result.append(combo)
    return result


def fret_span(positions: Iterable[FretPosition]) -> int:
    """Distance in frets between the lowest and highest fretted (non-open) note."""
    fretted = [p.fret for p in positions if p.fret > 0]
    return max(fretted) - min(fretted) if fretted else 0


def fret_distance_mm(fret: int, scale_length_mm: float) -> float:
    """Distance from the nut to a fret, from the equal-temperament fret formula."""
    return float(scale_length_mm * (1.0 - 2.0 ** (-fret / 12.0)))
