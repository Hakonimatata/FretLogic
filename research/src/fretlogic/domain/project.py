"""The project aggregate: everything a .fretlogic file contains."""

from __future__ import annotations

from dataclasses import dataclass, field
from datetime import UTC, datetime

from fretlogic.domain.instrument import Instrument
from fretlogic.domain.notes import DetectedNote, TabNote
from fretlogic.domain.timing import TempoMap


def utc_now() -> datetime:
    return datetime.now(UTC)


@dataclass(frozen=True, slots=True)
class AudioReference:
    """The original recording a project is based on.

    ``path`` is stored relative to the project file when possible. When
    ``embedded`` is true, the audio lives inside the project package and
    ``path`` is the name inside the package.
    """

    path: str
    sample_rate: int
    channels: int
    duration_s: float
    embedded: bool = False
    sha256: str | None = None  # detects a replaced or modified external file


@dataclass(slots=True)
class Project:
    title: str = "Untitled"
    instrument: Instrument = field(default_factory=Instrument)
    tempo_map: TempoMap | None = None
    audio: AudioReference | None = None
    detected_notes: list[DetectedNote] = field(default_factory=list)
    tab_notes: list[TabNote] = field(default_factory=list)
    created_at: datetime = field(default_factory=utc_now)
    modified_at: datetime = field(default_factory=utc_now)
