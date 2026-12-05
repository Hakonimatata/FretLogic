"""Note entities.

:class:`DetectedNote` is a raw measurement produced by analysis. It is never
edited; it records what the analysis heard and how sure it was.

:class:`TabNote` is the musical interpretation shown in the tablature: a pitch
played at a specific string/fret, positioned on the musical grid. It keeps both
the measured onset (seconds) and the quantized position (ticks), so the user can
inspect and adjust each independently.
"""

from __future__ import annotations

import uuid
from dataclasses import dataclass
from enum import StrEnum

from fretlogic.domain.instrument import FretPosition


def new_id() -> str:
    return uuid.uuid4().hex[:12]


class NoteSource(StrEnum):
    DETECTED = "detected"  # unchanged result of analysis
    EDITED = "edited"  # detected, then changed by the user
    ADDED = "added"  # created by the user


@dataclass(frozen=True, slots=True)
class DetectedNote:
    """A note as measured from audio."""

    id: str
    onset_s: float
    offset_s: float
    pitch: int  # MIDI
    confidence: float  # 0..1, model/heuristic confidence in pitch and onset
    pitch_hz: float | None = None  # mean measured fundamental, if available
    amplitude: float = 0.0  # peak linear amplitude 0..1

    def __post_init__(self) -> None:
        if self.offset_s <= self.onset_s:
            raise ValueError(f"Note offset {self.offset_s} must follow onset {self.onset_s}")
        if not 0.0 <= self.confidence <= 1.0:
            raise ValueError(f"Confidence {self.confidence} outside 0..1")

    @property
    def duration_s(self) -> float:
        return self.offset_s - self.onset_s


@dataclass(frozen=True, slots=True)
class TabNote:
    """A note in the tablature."""

    id: str
    pitch: int  # sounding MIDI pitch; must agree with position on the instrument
    position: FretPosition
    start_tick: int  # quantized musical position
    duration_ticks: int
    onset_s: float  # measured (or user-set) performance time
    duration_s: float
    velocity: float = 0.8  # 0..1
    source: NoteSource = NoteSource.DETECTED
    detected_id: str | None = None  # link to the DetectedNote it came from
    locked: bool = False  # position fixed by the user; optimizer must keep it

    def __post_init__(self) -> None:
        if self.duration_ticks <= 0:
            raise ValueError("duration_ticks must be positive")
        if self.duration_s <= 0:
            raise ValueError("duration_s must be positive")

    @property
    def end_tick(self) -> int:
        return self.start_tick + self.duration_ticks

    @property
    def offset_s(self) -> float:
        return self.onset_s + self.duration_s
