"""Plucked-string guitar voice based on extended Karplus-Strong synthesis.

This is the built-in, freely distributable default sound (option A). It is
deliberately simple; a sample-based voice can replace it behind the
:class:`~fretlogic.playback.performance.GuitarVoice` protocol.

Per note:

* excitation: a noise burst, low-passed by velocity, with a pick-position comb;
* string loop: delay line with a two-tap low-pass loss filter and linear
  fractional-delay interpolation, tuned by solving for the exact phase delay
  at the fundamental (accurate pitch);
* two slightly detuned polarisations for natural beating / two-stage decay;
* string-dependent brightness and sustain (wound bass strings are darker and
  ring longer; higher frets decay faster);
* release: when the note ends, the loop gain drops (fretting hand lifts);
* body or pickup/amp colouration per sound profile.

The string loop only references samples at least one period back, so it is
computed one period at a time with vectorised numpy operations.

References: Karplus & Strong (1983); Jaffe & Smith, "Extensions of the
Karplus-Strong plucked-string algorithm", CMJ 7(2), 1983.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np
from scipy import signal

from fretlogic.domain.pitch import midi_to_hz
from fretlogic.playback.performance import Articulation, FloatArray, PerformanceNote


@dataclass(frozen=True, slots=True)
class Resonance:
    freq_hz: float
    q: float
    gain: float


@dataclass(frozen=True, slots=True)
class GuitarProfile:
    """Tunable parameters for one guitar sound."""

    name: str
    t60_low_s: float  # sustain of the lowest open string
    t60_high_s: float  # sustain of the highest open string
    fret_decay_factor: float  # T60 multiplier per 12 frets up the neck
    brightness_low: float  # 0..0.5 loss-filter coefficient (higher = darker)
    brightness_high: float
    pick_position: float  # fraction of string length from the bridge
    release_s: float  # T60 after the note is released
    detune_cents: float  # second polarisation detune
    second_pol_mix: float
    body: tuple[Resonance, ...] = ()
    body_mix: float = 0.0
    output_lowpass_hz: float | None = None
    drive: float = 0.0  # soft saturation amount (electric)
    gain: float = 0.35


ACOUSTIC_STEEL = GuitarProfile(
    name="Acoustic steel",
    t60_low_s=7.0,
    t60_high_s=3.5,
    fret_decay_factor=0.55,
    brightness_low=0.42,
    brightness_high=0.22,
    pick_position=0.13,
    release_s=0.12,
    detune_cents=0.35,
    second_pol_mix=0.3,
    body=(
        Resonance(102.0, 9.0, 1.0),  # air (Helmholtz) mode
        Resonance(205.0, 11.0, 0.8),  # main top-plate mode
        Resonance(395.0, 9.0, 0.35),
        Resonance(2600.0, 1.4, 0.25),  # presence
    ),
    body_mix=0.45,
    output_lowpass_hz=9000.0,
)

NYLON = GuitarProfile(
    name="Classical nylon",
    t60_low_s=5.0,
    t60_high_s=2.4,
    fret_decay_factor=0.6,
    brightness_low=0.46,
    brightness_high=0.34,
    pick_position=0.18,
    release_s=0.14,
    detune_cents=0.25,
    second_pol_mix=0.25,
    body=(
        Resonance(98.0, 8.0, 1.0),
        Resonance(195.0, 10.0, 0.9),
        Resonance(370.0, 8.0, 0.3),
    ),
    body_mix=0.5,
    output_lowpass_hz=6000.0,
)

CLEAN_ELECTRIC = GuitarProfile(
    name="Clean electric",
    t60_low_s=6.0,
    t60_high_s=3.2,
    fret_decay_factor=0.65,
    brightness_low=0.36,
    brightness_high=0.2,
    pick_position=0.11,
    release_s=0.09,
    detune_cents=0.2,
    second_pol_mix=0.2,
    body=(Resonance(2200.0, 1.2, 0.5),),  # pickup resonance
    body_mix=0.35,
    output_lowpass_hz=5000.0,
    drive=0.25,
    gain=0.3,
)

PROFILES: tuple[GuitarProfile, ...] = (ACOUSTIC_STEEL, CLEAN_ELECTRIC, NYLON)


class KarplusStrongGuitar:
    """Default guitar voice. Implements the ``GuitarVoice`` protocol."""

    def __init__(
        self, profile: GuitarProfile = ACOUSTIC_STEEL, sample_rate: int = 44100, seed: int = 7
    ) -> None:
        self._profile = profile
        self._sr = sample_rate
        self._seed = seed
        self._body_sos = _body_filters(profile, sample_rate)
        self._lowpass_sos = (
            signal.butter(2, profile.output_lowpass_hz, fs=sample_rate, output="sos")
            if profile.output_lowpass_hz
            else None
        )
        self._dc_sos = signal.butter(1, 30.0, btype="highpass", fs=sample_rate, output="sos")

    @property
    def sample_rate(self) -> int:
        return self._sr

    @property
    def name(self) -> str:
        return f"{self._profile.name} (built-in)"

    @property
    def profile(self) -> GuitarProfile:
        return self._profile

    def render_note(self, note: PerformanceNote, string_count: int) -> FloatArray:
        p = self._profile
        sr = self._sr
        f0 = midi_to_hz(note.pitch)
        # 0 for the lowest string, 1 for the highest.
        s = 1.0 - (note.string - 1) / max(string_count - 1, 1)
        brightness = p.brightness_low + (p.brightness_high - p.brightness_low) * s
        t60 = p.t60_low_s + (p.t60_high_s - p.t60_low_s) * s
        t60 *= p.fret_decay_factor ** (note.fret / 12.0)
        # Brighter attack for harder picking.
        brightness = min(max(brightness + 0.12 * (0.7 - note.velocity), 0.05), 0.5)
        release = p.release_s
        if note.articulation is Articulation.PALM_MUTED:
            t60, brightness = min(t60, 0.35), 0.5
        elif note.articulation is Articulation.MUTED:
            t60, release, brightness = 0.04, 0.03, 0.5

        held = note.duration_s
        tail = release * 1.2
        n_samples = int((min(held, t60) + tail) * sr) + 1
        rng = np.random.default_rng(self._seed + note.pitch * 31 + note.string)

        period = sr / f0
        excitation = _excitation(period, note.velocity, p.pick_position, rng)
        release_at = int(held * sr)

        main = _string_loop(excitation, period, brightness, t60, release, release_at, n_samples, sr)
        if p.second_pol_mix > 0:
            period2 = period / (2.0 ** (p.detune_cents / 1200.0))
            second = _string_loop(
                excitation, period2, min(brightness + 0.05, 0.5), t60 * 0.6, release,
                release_at, n_samples, sr,
            )  # fmt: skip
            out = (1.0 - p.second_pol_mix) * main + p.second_pol_mix * second
        else:
            out = main

        out = signal.sosfilt(self._dc_sos, out)
        if self._body_sos:
            body = sum(signal.sosfilt(sos, out) for sos in self._body_sos)
            out = (1.0 - p.body_mix) * out + p.body_mix * body
        if self._lowpass_sos is not None:
            out = signal.sosfilt(self._lowpass_sos, out)
        out = out * (p.gain * (0.25 + 0.75 * note.velocity))
        if p.drive > 0:
            k = 1.0 + 6.0 * p.drive
            out = np.tanh(k * out) / k * (1.0 + p.drive)
        # Short fade at the very end to avoid clicks.
        fade = min(len(out), int(0.005 * sr))
        out[-fade:] *= np.linspace(1.0, 0.0, fade)
        return np.asarray(out, dtype=np.float32)


def _excitation(
    period: float, velocity: float, pick_position: float, rng: np.random.Generator
) -> FloatArray:
    n = max(int(round(period)), 2)
    noise = rng.uniform(-1.0, 1.0, n)
    # Velocity-dependent one-pole low-pass: soft picking is darker.
    a = 0.15 + 0.6 * (1.0 - velocity)
    noise = signal.lfilter([1.0 - a], [1.0, -a], noise)
    # Pick-position comb: plucking at fraction beta suppresses harmonics k/beta.
    d = max(int(round(pick_position * n)), 1)
    shaped = noise.copy()
    shaped[d:] -= noise[:-d]
    shaped -= shaped.mean()
    peak = float(np.max(np.abs(shaped))) or 1.0
    return np.asarray(shaped / peak, dtype=np.float32)


def _loop_coefficients(
    period: float, brightness: float, sr: int
) -> tuple[int, float, float, float]:
    """Integer delay N and 3-tap loop filter so the loop's phase delay equals ``period``.

    Loop filter = low-pass ((1-b) + b z^-1) * linear interpolation ((1-f) + f z^-1).
    """
    b = brightness
    w = 2.0 * math.pi / period  # fundamental in radians/sample

    def phase_delay(f: float) -> float:
        c = [(1 - b) * (1 - f), (1 - b) * f + b * (1 - f), b * f]
        re = c[0] + c[1] * math.cos(w) + c[2] * math.cos(2 * w)
        im = -(c[1] * math.sin(w) + c[2] * math.sin(2 * w))
        return -math.atan2(im, re) / w

    # Solve N + phase_delay(f) = period; phase_delay grows monotonically with f.
    n = int(math.floor(period - phase_delay(0.0)))
    lo, hi = 0.0, 1.0
    for _ in range(40):
        mid = 0.5 * (lo + hi)
        if n + phase_delay(mid) < period:
            lo = mid
        else:
            hi = mid
    f = 0.5 * (lo + hi)
    c0, c1, c2 = (1 - b) * (1 - f), (1 - b) * f + b * (1 - f), b * f
    return n, c0, c1, c2


def _loop_gain(period: float, t60: float, c: tuple[float, float, float], sr: int) -> float:
    """Per-period gain giving a -60 dB decay of the fundamental after ``t60`` seconds."""
    w = 2.0 * math.pi / period
    mag = abs(
        c[0]
        + c[1] * complex(math.cos(-w), math.sin(-w))
        + c[2] * complex(math.cos(-2 * w), math.sin(-2 * w))
    )
    per_period = 10.0 ** (-3.0 / (max(t60, 1e-3) * sr / period))
    return float(min(per_period / max(mag, 1e-9), 0.99995))


def _string_loop(
    excitation: FloatArray,
    period: float,
    brightness: float,
    t60: float,
    release_t60: float,
    release_at: int,
    n_samples: int,
    sr: int,
) -> FloatArray:
    n, c0, c1, c2 = _loop_coefficients(period, brightness, sr)
    g_hold = _loop_gain(period, t60, (c0, c1, c2), sr)
    g_release = min(_loop_gain(period, release_t60, (c0, c1, c2), sr), g_hold)
    pad = 2
    y = np.zeros(n_samples + pad, dtype=np.float64)
    k = min(len(excitation), n_samples)
    y[pad : pad + min(k, n)] = excitation[: min(k, n)]
    start = n
    while start < n_samples:
        end = min(start + n, n_samples)
        g = g_hold if start < release_at else g_release
        a, z = start + pad, end + pad
        y[a:z] = g * (
            c0 * y[a - n : z - n] + c1 * y[a - n - 1 : z - n - 1] + c2 * y[a - n - 2 : z - n - 2]
        )
        if start < k:
            m = min(end, k)
            y[a : m + pad] += excitation[start:m]
        start = end
    return y[pad:].astype(np.float32)


def _body_filters(profile: GuitarProfile, sr: int) -> list[np.ndarray]:
    filters = []
    for r in profile.body:
        if r.freq_hz >= sr / 2:
            continue
        bw = r.freq_hz / r.q
        low, high = max(r.freq_hz - bw / 2, 10.0), min(r.freq_hz + bw / 2, sr / 2 - 1)
        sos = signal.butter(1, [low, high], btype="bandpass", fs=sr, output="sos")
        sos[0, :3] *= r.gain * 2.0
        filters.append(sos)
    return filters
