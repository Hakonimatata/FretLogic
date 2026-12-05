import pytest

from fretlogic.domain.instrument import (
    BASS_STANDARD_TUNING,
    DROP_D_TUNING,
    STANDARD_TUNING,
    FretPosition,
    Instrument,
    Tuning,
)
from fretlogic.guitar.fretboard import (
    candidate_positions,
    chord_candidates,
    fret_distance_mm,
    fret_span,
)

GUITAR = Instrument(fret_count=22)


def test_standard_tuning_open_strings() -> None:
    # string 1 = high E4 (64) ... string 6 = low E2 (40)
    assert STANDARD_TUNING.open_pitches == (64, 59, 55, 50, 45, 40)
    assert STANDARD_TUNING.describe() == "E2 A2 D3 G3 B3 E4"


def test_lowest_note_has_one_position() -> None:
    assert candidate_positions(40, GUITAR) == [FretPosition(6, 0)]


def test_below_range_has_no_positions() -> None:
    assert candidate_positions(39, GUITAR) == []


def test_e4_has_five_positions_on_22_frets() -> None:
    positions = candidate_positions(64, GUITAR)
    assert positions == [
        FretPosition(1, 0),
        FretPosition(2, 5),
        FretPosition(3, 9),
        FretPosition(4, 14),
        FretPosition(5, 19),
    ]  # string 6 would need fret 24 > 22


def test_every_candidate_sounds_the_requested_pitch() -> None:
    for pitch in range(GUITAR.lowest_pitch(), GUITAR.highest_pitch() + 1):
        candidates = candidate_positions(pitch, GUITAR)
        assert candidates, pitch
        for pos in candidates:
            assert GUITAR.pitch_at(pos) == pitch


def test_highest_note() -> None:
    assert GUITAR.highest_pitch() == 64 + 22
    assert candidate_positions(86, GUITAR) == [FretPosition(1, 22)]
    assert candidate_positions(87, GUITAR) == []


def test_capo_shifts_open_pitches_and_limits_frets() -> None:
    capo3 = GUITAR.with_capo(3)
    assert capo3.effective_open_pitch(6) == 43  # G2
    assert capo3.max_relative_fret == 19
    # Low E is no longer playable with a capo on fret 3.
    assert candidate_positions(40, capo3) == []
    # G2 is the open low string, written as fret 0 relative to the capo.
    assert candidate_positions(43, capo3) == [FretPosition(6, 0)]
    # Relative fret 5 with capo 3 is physical fret 8.
    assert capo3.absolute_fret(FretPosition(2, 5)) == 8
    assert capo3.pitch_at(FretPosition(2, 5)) == 59 + 3 + 5


def test_capo_never_exceeds_neck() -> None:
    capo5 = GUITAR.with_capo(5)
    for pitch in range(30, 100):
        for pos in candidate_positions(pitch, capo5):
            assert capo5.absolute_fret(pos) <= capo5.fret_count


def test_drop_d() -> None:
    inst = GUITAR.with_tuning(DROP_D_TUNING)
    assert candidate_positions(38, inst) == [FretPosition(6, 0)]
    assert FretPosition(6, 2) in candidate_positions(40, inst)


def test_custom_seven_string_and_bass() -> None:
    seven = Instrument(tuning=Tuning.from_names("7-string", "B1 E2 A2 D3 G3 B3 E4"), fret_count=24)
    assert seven.string_count == 7
    assert candidate_positions(35, seven) == [FretPosition(7, 0)]
    bass = Instrument(name="Bass", tuning=BASS_STANDARD_TUNING, fret_count=20)
    assert bass.string_count == 4
    assert candidate_positions(28, bass) == [FretPosition(4, 0)]


def test_invalid_instrument_configuration() -> None:
    with pytest.raises(ValueError):
        Instrument(capo=22, fret_count=22)
    with pytest.raises(ValueError):
        Tuning("empty", ())
    with pytest.raises(ValueError):
        GUITAR.pitch_at(FretPosition(7, 0))
    with pytest.raises(ValueError):
        GUITAR.pitch_at(FretPosition(1, 23))


def test_open_e_major_chord_is_a_candidate() -> None:
    # E major: E2 B2 E3 G#3 B3 E4
    pitches = [40, 47, 52, 56, 59, 64]
    combos = chord_candidates(pitches, GUITAR)
    open_e = (
        FretPosition(6, 0),
        FretPosition(5, 2),
        FretPosition(4, 2),
        FretPosition(3, 1),
        FretPosition(2, 0),
        FretPosition(1, 0),
    )
    assert open_e in combos
    for combo in combos:
        assert len({p.string for p in combo}) == len(combo)
        assert [GUITAR.pitch_at(p) for p in combo] == pitches


def test_chord_with_unplayable_pitch_has_no_candidates() -> None:
    assert chord_candidates([39, 64], GUITAR) == []


def test_chord_span_filter() -> None:
    combos_wide = chord_candidates([45, 64], GUITAR, max_span=None)
    combos_tight = chord_candidates([45, 64], GUITAR, max_span=2)
    assert len(combos_tight) < len(combos_wide)
    assert all(fret_span(c) <= 2 for c in combos_tight)


def test_more_notes_than_strings_is_impossible() -> None:
    assert chord_candidates([40, 45, 50, 55, 59, 64, 69], GUITAR, max_span=None) == []


def test_fret_distance() -> None:
    assert fret_distance_mm(0, 648.0) == 0.0
    assert fret_distance_mm(12, 648.0) == pytest.approx(324.0)
