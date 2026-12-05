import time

import numpy as np
import pytest

from fretlogic.domain.instrument import FretPosition, Instrument
from fretlogic.domain.notes import TabNote
from fretlogic.domain.pitch import hz_to_midi
from fretlogic.domain.timing import PPQ, TempoMap
from fretlogic.playback.karplus import PROFILES, KarplusStrongGuitar
from fretlogic.playback.performance import (
    PerformanceNote,
    TimingMode,
    apply_string_choking,
    render_performance,
    tab_to_performance,
)

SR = 44100


def estimate_f0(x: np.ndarray, sr: int, fmin: float = 60.0, fmax: float = 1500.0) -> float:
    """Autocorrelation pitch estimate with parabolic interpolation (test helper)."""
    x = x - x.mean()
    n = len(x)
    spec = np.fft.rfft(x, 2 * n)
    ac = np.fft.irfft(spec * np.conj(spec))[:n]
    lo, hi = int(sr / fmax), int(sr / fmin)
    lag = lo + int(np.argmax(ac[lo:hi]))
    a, b, c = ac[lag - 1], ac[lag], ac[lag + 1]
    shift = 0.5 * (a - c) / (a - 2 * b + c)
    return sr / (lag + shift)


@pytest.mark.parametrize(
    ("string", "fret"),
    [(6, 0), (6, 5), (5, 3), (4, 7), (3, 2), (2, 1), (1, 0), (1, 12)],
)
def test_rendered_pitch_matches_fretboard_pitch(string: int, fret: int) -> None:
    guitar = Instrument()
    voice = KarplusStrongGuitar(sample_rate=SR)
    pitch = guitar.pitch_at(FretPosition(string, fret))
    audio = voice.render_note(PerformanceNote(string, fret, pitch, 0.0, 1.0, 0.8), 6)
    segment = audio[int(0.15 * SR) : int(0.55 * SR)]
    measured = hz_to_midi(estimate_f0(segment, SR))
    assert measured == pytest.approx(pitch, abs=0.08)  # within 8 cents


def test_all_profiles_render_finite_audio_with_decay() -> None:
    for profile in PROFILES:
        voice = KarplusStrongGuitar(profile, SR)
        audio = voice.render_note(PerformanceNote(5, 0, 45, 0.0, 2.0, 0.8), 6)
        assert np.all(np.isfinite(audio))
        assert 0.01 < np.max(np.abs(audio)) < 1.0
        early = np.sqrt(np.mean(audio[int(0.05 * SR) : int(0.25 * SR)] ** 2))
        late = np.sqrt(np.mean(audio[int(1.6 * SR) : int(1.8 * SR)] ** 2))
        assert late < early  # a plucked string decays


def test_note_is_released_after_its_duration() -> None:
    voice = KarplusStrongGuitar(sample_rate=SR)
    short = voice.render_note(PerformanceNote(3, 2, 57, 0.0, 0.25, 0.8), 6)
    assert len(short) < int(0.6 * SR)
    tail = short[-int(0.03 * SR) :]
    assert np.max(np.abs(tail)) < 0.01 * np.max(np.abs(short))


def test_same_pitch_on_different_strings_sounds_different() -> None:
    voice = KarplusStrongGuitar(sample_rate=SR)
    a = voice.render_note(PerformanceNote(1, 0, 64, 0.0, 1.0, 0.8), 6)
    b = voice.render_note(PerformanceNote(5, 19, 64, 0.0, 1.0, 0.8), 6)
    n = min(len(a), len(b))
    assert not np.allclose(a[:n], b[:n], atol=1e-3)


def test_tab_to_performance_uses_string_fret_and_capo() -> None:
    capo2 = Instrument().with_capo(2)
    tempo = TempoMap.constant(120, 10.0)
    note = TabNote("n1", 61, FretPosition(2, 3), 0, PPQ, onset_s=0.01, duration_s=0.5)
    (perf,) = tab_to_performance([note], capo2, tempo)
    assert perf.pitch == 59 + 2 + 3  # pitch comes from the instrument, not the stored value
    assert (perf.string, perf.fret) == (2, 3)
    assert perf.start_s == pytest.approx(0.0)
    assert perf.duration_s == pytest.approx(0.5)
    (performed,) = tab_to_performance([note], capo2, tempo, TimingMode.PERFORMED)
    assert performed.start_s == pytest.approx(0.01)


def test_new_note_on_same_string_chokes_previous() -> None:
    notes = [
        PerformanceNote(1, 0, 64, 0.0, 2.0),
        PerformanceNote(2, 0, 59, 0.1, 2.0),
        PerformanceNote(1, 3, 67, 0.5, 1.0),
    ]
    choked = apply_string_choking(notes)
    assert choked[0].duration_s == pytest.approx(0.5)
    assert choked[1].duration_s == pytest.approx(2.0)  # other string keeps ringing


def test_render_performance_places_notes_in_time() -> None:
    voice = KarplusStrongGuitar(sample_rate=SR)
    notes = [PerformanceNote(1, 0, 64, 1.0, 0.5)]
    audio = render_performance(notes, voice, 6)
    assert np.max(np.abs(audio[: int(0.99 * SR)])) == 0.0
    onset = int(np.argmax(np.abs(audio) > 0.01))
    assert onset == pytest.approx(SR, abs=int(0.005 * SR))


def test_render_speed_is_practical() -> None:
    voice = KarplusStrongGuitar(sample_rate=SR)
    notes = [
        PerformanceNote(1 + i % 6, i % 12, 40 + 5 * (5 - i % 6) + i % 12, i * 0.25, 0.5)
        for i in range(40)
    ]
    t = time.perf_counter()
    render_performance(notes, voice, 6)
    assert time.perf_counter() - t < 3.0  # 10 s of music, generous bound for slow machines
