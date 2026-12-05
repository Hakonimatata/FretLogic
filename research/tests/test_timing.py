import pytest

from fretlogic.domain.instrument import FretPosition
from fretlogic.domain.notes import DetectedNote, NoteSource, TabNote
from fretlogic.domain.timing import PPQ, TempoMap, TimeSignature


def test_constant_tempo_conversion() -> None:
    tm = TempoMap.constant(bpm=120, duration_s=10.0)
    assert tm.is_constant
    assert tm.average_bpm == pytest.approx(120)
    assert tm.seconds_to_ticks(0.5) == pytest.approx(PPQ)
    assert tm.ticks_to_seconds(4 * PPQ) == pytest.approx(2.0)


def test_offset_and_extrapolation_before_first_beat() -> None:
    tm = TempoMap.constant(bpm=60, duration_s=5.0, offset_s=1.0)
    assert tm.seconds_to_ticks(1.0) == pytest.approx(0.0)
    assert tm.seconds_to_ticks(0.5) == pytest.approx(-PPQ / 2)
    assert tm.ticks_to_seconds(-PPQ / 2) == pytest.approx(0.5)


def test_extrapolation_after_last_beat() -> None:
    tm = TempoMap((0.0, 0.5, 1.0))
    assert tm.seconds_to_ticks(2.0) == pytest.approx(4 * PPQ)
    assert tm.ticks_to_seconds(4 * PPQ) == pytest.approx(2.0)


def test_variable_tempo_roundtrip() -> None:
    beats = (0.0, 0.5, 1.0, 1.6, 2.3, 3.1)
    tm = TempoMap(beats)
    assert not tm.is_constant
    for i, b in enumerate(beats):
        assert tm.seconds_to_ticks(b) == pytest.approx(i * PPQ)
    for seconds in (0.1, 0.77, 1.9, 2.95, 4.0):
        assert tm.ticks_to_seconds(tm.seconds_to_ticks(seconds)) == pytest.approx(seconds)
    assert tm.bpm_at(1.2) == pytest.approx(100.0)


def test_time_signature_bar_lengths() -> None:
    assert TimeSignature(4, 4).ticks_per_bar == 4 * PPQ
    assert TimeSignature(3, 4).ticks_per_bar == 3 * PPQ
    assert TimeSignature(6, 8).ticks_per_bar == 3 * PPQ
    with pytest.raises(ValueError):
        TimeSignature(4, 3)


def test_tempo_map_validation() -> None:
    with pytest.raises(ValueError):
        TempoMap((0.0,))
    with pytest.raises(ValueError):
        TempoMap((0.0, 1.0, 1.0))


def test_note_validation() -> None:
    with pytest.raises(ValueError):
        DetectedNote("a", onset_s=1.0, offset_s=1.0, pitch=60, confidence=0.5)
    with pytest.raises(ValueError):
        DetectedNote("a", onset_s=1.0, offset_s=2.0, pitch=60, confidence=1.5)
    note = TabNote(
        "n", 64, FretPosition(1, 0), start_tick=0, duration_ticks=PPQ, onset_s=0.0, duration_s=0.5
    )
    assert note.end_tick == PPQ
    assert note.source is NoteSource.DETECTED
