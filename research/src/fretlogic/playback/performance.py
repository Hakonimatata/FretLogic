"""Performance events: the well-defined input to the playback engine.

The playback engine never sees the tab editor or the GUI. It receives a list of
:class:`PerformanceNote` objects that say exactly which string and fret is
played, when, for how long and how hard. This keeps string/fret awareness in
the sound engine and lets any synthesis back-end (physical model, samples)
be swapped in behind :class:`GuitarVoice`.
"""

from __future__ import annotations

from collections.abc import Iterable, Sequence
from dataclasses import dataclass, replace
from enum import StrEnum
from typing import Protocol

import numpy as np
import numpy.typing as npt

from fretlogic.domain.instrument import Instrument
from fretlogic.domain.notes import TabNote
from fretlogic.domain.timing import TempoMap

FloatArray = npt.NDArray[np.float32]


class Articulation(StrEnum):
    NORMAL = "normal"
    MUTED = "muted"  # dead note
    PALM_MUTED = "palm_muted"


@dataclass(frozen=True, slots=True)
class PerformanceNote:
    string: int  # 1 = highest string
    fret: int  # capo-relative, as in the tab
    pitch: int  # sounding MIDI pitch (tuning + capo + fret)
    start_s: float
    duration_s: float
    velocity: float = 0.8  # 0..1
    articulation: Articulation = Articulation.NORMAL
    source_id: str | None = None  # TabNote id, for highlighting and cache invalidation


class GuitarVoice(Protocol):
    """A sound engine that renders one note at a time.

    ``render_note`` returns mono audio that starts at the note onset. The
    returned length may exceed the note duration (release tail).
    """

    @property
    def sample_rate(self) -> int: ...

    @property
    def name(self) -> str: ...

    def render_note(self, note: PerformanceNote, string_count: int) -> FloatArray: ...


class TimingMode(StrEnum):
    QUANTIZED = "quantized"  # as written in the tab (grid positions)
    PERFORMED = "performed"  # measured/user-set onsets in seconds


def tab_to_performance(
    notes: Iterable[TabNote],
    instrument: Instrument,
    tempo_map: TempoMap | None,
    mode: TimingMode = TimingMode.QUANTIZED,
) -> list[PerformanceNote]:
    """Convert tab notes into performance events using their string/fret assignment.

    The sounding pitch is recomputed from the instrument (tuning + capo + fret)
    so that what is heard is exactly what the tab says.
    """
    result: list[PerformanceNote] = []
    for note in notes:
        if mode is TimingMode.QUANTIZED and tempo_map is not None:
            start = tempo_map.ticks_to_seconds(note.start_tick)
            end = tempo_map.ticks_to_seconds(note.end_tick)
        else:
            start, end = note.onset_s, note.offset_s
        result.append(
            PerformanceNote(
                string=note.position.string,
                fret=note.position.fret,
                pitch=instrument.pitch_at(note.position),
                start_s=start,
                duration_s=max(end - start, 0.01),
                velocity=note.velocity,
                source_id=note.id,
            )
        )
    result.sort(key=lambda n: (n.start_s, n.string))
    return result


def apply_string_choking(notes: Sequence[PerformanceNote]) -> list[PerformanceNote]:
    """A string can only sound one note: a new note on a string ends the previous one."""
    result = sorted(notes, key=lambda n: n.start_s)
    last_on_string: dict[int, int] = {}
    for i, note in enumerate(result):
        prev_index = last_on_string.get(note.string)
        if prev_index is not None:
            prev = result[prev_index]
            if prev.start_s + prev.duration_s > note.start_s:
                result[prev_index] = replace(
                    prev, duration_s=max(note.start_s - prev.start_s, 0.005)
                )
        last_on_string[note.string] = i
    return result


def render_performance(
    notes: Sequence[PerformanceNote],
    voice: GuitarVoice,
    string_count: int,
    total_duration_s: float | None = None,
) -> FloatArray:
    """Render a list of performance notes to a mono buffer at ``voice.sample_rate``."""
    sr = voice.sample_rate
    notes = apply_string_choking(notes)
    rendered = [(n, voice.render_note(n, string_count)) for n in notes]
    end_s = max((n.start_s + len(a) / sr for n, a in rendered), default=0.0)
    if total_duration_s is not None:
        end_s = max(end_s, total_duration_s)
    out = np.zeros(int(np.ceil(end_s * sr)) + 1, dtype=np.float32)
    for note, audio in rendered:
        start = max(int(round(note.start_s * sr)), 0)
        stop = min(start + len(audio), len(out))
        out[start:stop] += audio[: stop - start]
    return out
