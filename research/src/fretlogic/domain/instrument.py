"""Fretted instrument model: tuning, fret count and capo.

Conventions (shared by the whole application):

* Strings are numbered as in tablature: string 1 is the highest-pitched
  string, string N the lowest. ``Tuning.open_pitches[0]`` is string 1.
* Fret numbers in a :class:`FretPosition` are *relative to the capo*, exactly
  as they are written in tablature with a "Capo N" marking. Fret 0 means the
  string is played open (or at the capo). The physical fret on the neck is
  ``fret + capo``.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from fretlogic.domain.pitch import note_name, parse_note_name


@dataclass(frozen=True, slots=True)
class Tuning:
    """Open-string pitches as MIDI numbers, ordered from string 1 (highest)."""

    name: str
    open_pitches: tuple[int, ...]

    def __post_init__(self) -> None:
        if not self.open_pitches:
            raise ValueError("A tuning needs at least one string")
        if not all(0 <= p <= 127 for p in self.open_pitches):
            raise ValueError(f"Open pitches out of MIDI range: {self.open_pitches}")

    @property
    def string_count(self) -> int:
        return len(self.open_pitches)

    @classmethod
    def from_names(cls, name: str, low_to_high: str) -> Tuning:
        """Build a tuning from note names written low to high, e.g. 'E2 A2 D3 G3 B3 E4'."""
        pitches = [parse_note_name(n) for n in low_to_high.split()]
        return cls(name=name, open_pitches=tuple(reversed(pitches)))

    def describe(self) -> str:
        """Note names low to high, as guitarists usually write them."""
        return " ".join(note_name(p) for p in reversed(self.open_pitches))


STANDARD_TUNING = Tuning.from_names("Standard", "E2 A2 D3 G3 B3 E4")
DROP_D_TUNING = Tuning.from_names("Drop D", "D2 A2 D3 G3 B3 E4")
DADGAD_TUNING = Tuning.from_names("DADGAD", "D2 A2 D3 G3 A3 D4")
OPEN_G_TUNING = Tuning.from_names("Open G", "D2 G2 D3 G3 B3 D4")
HALF_STEP_DOWN_TUNING = Tuning.from_names("Half step down", "Eb2 Ab2 Db3 Gb3 Bb3 Eb4")
BASS_STANDARD_TUNING = Tuning.from_names("Bass standard", "E1 A1 D2 G2")

PRESET_TUNINGS: tuple[Tuning, ...] = (
    STANDARD_TUNING,
    DROP_D_TUNING,
    HALF_STEP_DOWN_TUNING,
    DADGAD_TUNING,
    OPEN_G_TUNING,
)


@dataclass(frozen=True, slots=True, order=True)
class FretPosition:
    """A place on the fretboard: string number (1 = highest) and capo-relative fret."""

    string: int
    fret: int


@dataclass(frozen=True, slots=True)
class Instrument:
    """A fretted string instrument with a tuning, a fret count and a capo position."""

    name: str = "Guitar"
    tuning: Tuning = field(default=STANDARD_TUNING)
    fret_count: int = 22
    capo: int = 0
    scale_length_mm: float = 648.0  # Fender-style 25.5"; used by the hand model

    def __post_init__(self) -> None:
        if self.fret_count < 1:
            raise ValueError("fret_count must be at least 1")
        if not 0 <= self.capo < self.fret_count:
            raise ValueError(f"Capo {self.capo} outside 0..{self.fret_count - 1}")

    @property
    def string_count(self) -> int:
        return self.tuning.string_count

    @property
    def max_relative_fret(self) -> int:
        """Highest fret number that can be written in tab with the current capo."""
        return self.fret_count - self.capo

    def effective_open_pitch(self, string: int) -> int:
        """Sounding pitch of an open string, including the capo."""
        self._check_string(string)
        return self.tuning.open_pitches[string - 1] + self.capo

    def pitch_at(self, position: FretPosition) -> int:
        """Sounding MIDI pitch of a fretboard position."""
        if not self.is_valid(position):
            raise ValueError(f"Invalid position {position} for {self.describe()}")
        return self.effective_open_pitch(position.string) + position.fret

    def is_valid(self, position: FretPosition) -> bool:
        return (
            1 <= position.string <= self.string_count
            and 0 <= position.fret <= self.max_relative_fret
        )

    def absolute_fret(self, position: FretPosition) -> int:
        """Physical fret on the neck (capo-relative fret + capo)."""
        return position.fret + self.capo

    def lowest_pitch(self) -> int:
        return min(self.effective_open_pitch(s) for s in self.strings())

    def highest_pitch(self) -> int:
        return max(self.effective_open_pitch(s) for s in self.strings()) + self.max_relative_fret

    def strings(self) -> range:
        return range(1, self.string_count + 1)

    def with_capo(self, capo: int) -> Instrument:
        return Instrument(self.name, self.tuning, self.fret_count, capo, self.scale_length_mm)

    def with_tuning(self, tuning: Tuning) -> Instrument:
        return Instrument(self.name, tuning, self.fret_count, self.capo, self.scale_length_mm)

    def describe(self) -> str:
        capo = f", capo {self.capo}" if self.capo else ""
        return f"{self.name} ({self.tuning.name}: {self.tuning.describe()}{capo})"

    def _check_string(self, string: int) -> None:
        if not 1 <= string <= self.string_count:
            raise ValueError(f"String {string} outside 1..{self.string_count}")
