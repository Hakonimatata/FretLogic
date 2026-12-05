"""Musical time: time signatures and the tempo map.

The tempo map is a list of measured *quarter-note* beat times in seconds. This
supports variable tempo from the start: a constant tempo is simply evenly
spaced beats. Musical positions are expressed in ticks (``PPQ`` ticks per
quarter note). Measured times (seconds) and musical positions (ticks) are kept
separate throughout the application; this module converts between them.
"""

from __future__ import annotations

import bisect
from dataclasses import dataclass

PPQ = 960  # ticks per quarter note; divisible by 2, 3, 4, 5, 6, 8, 16, 32...


@dataclass(frozen=True, slots=True)
class TimeSignature:
    numerator: int = 4
    denominator: int = 4

    def __post_init__(self) -> None:
        if self.numerator < 1:
            raise ValueError("Time signature numerator must be >= 1")
        if self.denominator not in (1, 2, 4, 8, 16, 32):
            raise ValueError(f"Unsupported time signature denominator {self.denominator}")

    @property
    def ticks_per_bar(self) -> int:
        return self.numerator * PPQ * 4 // self.denominator

    def __str__(self) -> str:
        return f"{self.numerator}/{self.denominator}"


@dataclass(frozen=True, slots=True)
class TempoMap:
    """Quarter-note beat times (seconds), strictly increasing, plus time signature.

    ``beat_times[0]`` is the time of tick 0, i.e. the first downbeat. Before
    the first and after the last beat, the nearest beat interval is
    extrapolated linearly.
    """

    beat_times: tuple[float, ...]
    time_signature: TimeSignature = TimeSignature()

    def __post_init__(self) -> None:
        if len(self.beat_times) < 2:
            raise ValueError("A tempo map needs at least two beats")
        if any(b <= a for a, b in zip(self.beat_times, self.beat_times[1:], strict=False)):
            raise ValueError("Beat times must be strictly increasing")

    @classmethod
    def constant(
        cls,
        bpm: float,
        duration_s: float,
        offset_s: float = 0.0,
        time_signature: TimeSignature | None = None,
    ) -> TempoMap:
        """Evenly spaced quarter-note beats from ``offset_s`` covering ``duration_s``."""
        if bpm <= 0:
            raise ValueError("BPM must be positive")
        period = 60.0 / bpm
        count = max(2, int((duration_s - offset_s) / period) + 2)
        beats = tuple(offset_s + i * period for i in range(count))
        return cls(beats, time_signature or TimeSignature())

    @property
    def is_constant(self) -> bool:
        intervals = [b - a for a, b in zip(self.beat_times, self.beat_times[1:], strict=False)]
        return max(intervals) - min(intervals) < 1e-6

    def bpm_at(self, seconds: float) -> float:
        """Local tempo (quarter notes per minute) at a time."""
        i = self._segment(seconds)
        return 60.0 / (self.beat_times[i + 1] - self.beat_times[i])

    @property
    def average_bpm(self) -> float:
        span = self.beat_times[-1] - self.beat_times[0]
        return 60.0 * (len(self.beat_times) - 1) / span

    def seconds_to_ticks(self, seconds: float) -> float:
        """Fractional tick position of a time. Not rounded: quantization is separate."""
        i = self._segment(seconds)
        t0, t1 = self.beat_times[i], self.beat_times[i + 1]
        return (i + (seconds - t0) / (t1 - t0)) * PPQ

    def ticks_to_seconds(self, ticks: float) -> float:
        beat = ticks / PPQ
        i = min(max(int(beat // 1), 0), len(self.beat_times) - 2)
        t0, t1 = self.beat_times[i], self.beat_times[i + 1]
        return t0 + (beat - i) * (t1 - t0)

    def bar_ticks(self, bar_index: int) -> int:
        """Tick position of the start of a bar (0-based)."""
        return bar_index * self.time_signature.ticks_per_bar

    def _segment(self, seconds: float) -> int:
        """Index i of the beat interval [beat_i, beat_i+1] used for a time."""
        i = bisect.bisect_right(self.beat_times, seconds) - 1
        return min(max(i, 0), len(self.beat_times) - 2)
