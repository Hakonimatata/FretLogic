import numpy as np
import pytest

from fretlogic.domain.instrument import FretPosition, Instrument
from fretlogic.inference.basic_pitch import (
    Activations,
    AnalysisCancelled,
    BasicPitchModel,
    DecodingSettings,
    decode_notes,
)
from fretlogic.playback.karplus import KarplusStrongGuitar
from fretlogic.playback.performance import PerformanceNote, render_performance

FRAME_S = 256 / 22050


def synthetic_activations(n_frames: int, notes: list[tuple[int, int, int]]) -> Activations:
    """Build activations with clean notes: (start_frame, end_frame, midi)."""
    note = np.zeros((n_frames, 88), np.float32)
    onset = np.zeros((n_frames, 88), np.float32)
    for start, end, midi in notes:
        note[start:end, midi - 21] = 0.9
        onset[start, midi - 21] = 0.95
    return Activations(
        note=note,
        onset=onset,
        contour=np.zeros((n_frames, 264), np.float32),
        times_s=np.arange(n_frames) * FRAME_S,
    )


def test_decode_clean_activations() -> None:
    acts = synthetic_activations(400, [(10, 60, 64), (80, 150, 67), (80, 150, 60)])
    events = decode_notes(acts, DecodingSettings(melodia_trick=False))
    got = sorted((round(e.start_s / FRAME_S), e.pitch) for e in events)
    assert got == [(10, 64), (80, 60), (80, 67)]
    first = next(e for e in events if e.pitch == 64)
    assert first.end_s == pytest.approx(60 * FRAME_S, abs=2 * FRAME_S)


def test_decode_drops_too_short_notes() -> None:
    acts = synthetic_activations(200, [(10, 14, 64)])
    assert decode_notes(acts, DecodingSettings(melodia_trick=False)) == []


def test_decode_respects_pitch_limits() -> None:
    acts = synthetic_activations(300, [(10, 80, 30), (10, 80, 64)])
    events = decode_notes(acts, DecodingSettings(min_pitch=40, melodia_trick=False))
    assert [e.pitch for e in events] == [64]


@pytest.fixture(scope="module")
def model() -> BasicPitchModel:
    return BasicPitchModel()


def test_model_transcribes_a_simple_melody(model: BasicPitchModel) -> None:
    guitar = Instrument()
    positions = [(3, 0), (3, 2), (2, 0), (2, 1), (2, 3), (1, 0)]  # G A B C D E
    notes = [
        PerformanceNote(s, f, guitar.pitch_at(FretPosition(s, f)), 0.5 + i * 0.5, 0.45)
        for i, (s, f) in enumerate(positions)
    ]
    sr = 44100
    audio = render_performance(notes, KarplusStrongGuitar(sample_rate=sr), 6, 4.0)
    acts = model.activations(audio, sr)
    assert acts.times_s[0] == pytest.approx(0.0, abs=0.02)
    assert acts.times_s[-1] == pytest.approx(len(audio) / sr, abs=0.05)
    events = decode_notes(acts)
    for truth in notes:
        matches = [
            e for e in events if e.pitch == truth.pitch and abs(e.start_s - truth.start_s) < 0.05
        ]
        assert matches, f"missed {truth.pitch} at {truth.start_s}"


def test_model_reports_progress_and_can_cancel(model: BasicPitchModel) -> None:
    audio = np.zeros(22050 * 20, np.float32)
    seen: list[float] = []
    model.activations(audio, 22050, progress=seen.append)
    assert seen and seen[-1] == pytest.approx(1.0)
    with pytest.raises(AnalysisCancelled):
        model.activations(audio, 22050, cancelled=lambda: True)
