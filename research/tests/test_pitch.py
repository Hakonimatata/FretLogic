import pytest

from fretlogic.domain.pitch import hz_to_midi, midi_to_hz, note_name, parse_note_name


def test_a4_is_440() -> None:
    assert midi_to_hz(69) == pytest.approx(440.0)
    assert hz_to_midi(440.0) == pytest.approx(69.0)


def test_low_e_frequency() -> None:
    assert midi_to_hz(40) == pytest.approx(82.4069, abs=1e-3)


def test_roundtrip_fractional() -> None:
    for midi in (28.0, 40.5, 64.25, 88.0):
        assert hz_to_midi(midi_to_hz(midi)) == pytest.approx(midi)


@pytest.mark.parametrize(
    ("name", "midi"),
    [("E2", 40), ("A2", 45), ("E4", 64), ("C4", 60), ("Bb3", 58), ("F#4", 66), ("C-1", 0)],
)
def test_parse_note_name(name: str, midi: int) -> None:
    assert parse_note_name(name) == midi


def test_note_name_roundtrip() -> None:
    for midi in range(0, 128):
        assert parse_note_name(note_name(midi)) == midi


def test_invalid_inputs() -> None:
    with pytest.raises(ValueError):
        parse_note_name("H2")
    with pytest.raises(ValueError):
        hz_to_midi(0.0)
