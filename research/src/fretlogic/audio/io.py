"""Audio file loading, channel handling and resampling."""

from __future__ import annotations

import hashlib
from dataclasses import dataclass
from math import gcd
from pathlib import Path

import numpy as np
import numpy.typing as npt
import soundfile as sf
from scipy import signal

FloatArray = npt.NDArray[np.float32]

SUPPORTED_EXTENSIONS = (".wav", ".flac", ".mp3", ".ogg", ".aif", ".aiff")


class AudioLoadError(Exception):
    """Raised when an audio file cannot be read."""


@dataclass(frozen=True, slots=True)
class AudioBuffer:
    """Decoded audio: ``samples`` has shape (frames, channels), float32 in -1..1."""

    samples: FloatArray
    sample_rate: int

    @property
    def channels(self) -> int:
        return int(self.samples.shape[1])

    @property
    def frames(self) -> int:
        return int(self.samples.shape[0])

    @property
    def duration_s(self) -> float:
        return self.frames / self.sample_rate

    def mono(self) -> FloatArray:
        if self.channels == 1:
            return self.samples[:, 0]
        return self.samples.mean(axis=1, dtype=np.float32)


def load_audio(path: str | Path) -> AudioBuffer:
    """Decode an audio file (WAV, FLAC, MP3, OGG, AIFF) to float32."""
    path = Path(path)
    if not path.exists():
        raise AudioLoadError(f"File not found: {path}")
    try:
        data, sr = sf.read(str(path), dtype="float32", always_2d=True)
    except (sf.LibsndfileError, RuntimeError, TypeError) as exc:
        raise AudioLoadError(f"Could not read {path.name}: {exc}") from exc
    if data.shape[0] == 0:
        raise AudioLoadError(f"{path.name} contains no audio")
    return AudioBuffer(np.ascontiguousarray(data), int(sr))


def resample(x: FloatArray, sr_in: int, sr_out: int) -> FloatArray:
    """Polyphase resampling along axis 0."""
    if sr_in == sr_out:
        return x
    g = gcd(sr_in, sr_out)
    y = signal.resample_poly(x, sr_out // g, sr_in // g, axis=0)
    return np.asarray(y, dtype=np.float32)


def file_sha256(path: str | Path, chunk: int = 1 << 20) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(chunk):
            h.update(block)
    return h.hexdigest()


def peak_envelope(x: FloatArray, bucket: int) -> tuple[FloatArray, FloatArray]:
    """Min/max per bucket of samples, for fast waveform drawing at a given zoom level."""
    n = len(x) // bucket
    if n == 0:
        return np.array([x.min()], np.float32), np.array([x.max()], np.float32)
    trimmed = x[: n * bucket].reshape(n, bucket)
    return trimmed.min(axis=1), trimmed.max(axis=1)
