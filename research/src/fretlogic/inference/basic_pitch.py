"""Polyphonic note transcription with Spotify's Basic Pitch model (ONNX).

The model file and the note-decoding algorithm come from Basic Pitch
(https://github.com/spotify/basic-pitch), Copyright 2022 Spotify AB, licensed
under the Apache License 2.0 (see resources/models/basic_pitch/LICENSE). The
decoding in :func:`decode_notes` is adapted from
``basic_pitch.note_creation.output_to_notes_polyphonic``. Changes: no
TensorFlow/librosa dependency, exact frame timing computed from the window
positions instead of an empirical offset, cancellation and progress support.
"""

from __future__ import annotations

from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import numpy.typing as npt
from scipy import signal

from fretlogic.audio.io import FloatArray, resample
from fretlogic.inference.models import ModelMissingError, model_path

MODEL_SAMPLE_RATE = 22050
FFT_HOP = 256
WINDOW_SAMPLES = MODEL_SAMPLE_RATE * 2 - FFT_HOP  # 43844
FRAMES_PER_WINDOW = 172
OVERLAP_FRAMES = 30
OVERLAP_SAMPLES = OVERLAP_FRAMES * FFT_HOP
HOP_SAMPLES = WINDOW_SAMPLES - OVERLAP_SAMPLES
MIDI_OFFSET = 21  # model bin 0 = A0
N_PITCHES = 88
BATCH_WINDOWS = 8

ProgressCallback = Callable[[float], None]
CancelCheck = Callable[[], bool]


class AnalysisCancelled(Exception):
    pass


@dataclass(frozen=True, slots=True)
class Activations:
    """Frame-level model output. Rows are frames, columns are MIDI 21..108."""

    note: FloatArray  # (frames, 88) note presence probability
    onset: FloatArray  # (frames, 88) onset probability
    contour: FloatArray  # (frames, 264) pitch salience, 3 bins per semitone
    times_s: npt.NDArray[np.float64]  # (frames,) centre time of each frame


@dataclass(frozen=True, slots=True)
class RawNoteEvent:
    start_s: float
    end_s: float
    pitch: int
    amplitude: float  # mean note activation 0..1
    onset_strength: float  # peak onset activation 0..1 (0 for melodia-recovered notes)


@dataclass(frozen=True, slots=True)
class DecodingSettings:
    onset_threshold: float = 0.5
    frame_threshold: float = 0.3
    min_note_ms: float = 127.7
    min_pitch: int | None = None
    max_pitch: int | None = None
    infer_onsets: bool = True
    melodia_trick: bool = True
    energy_tolerance: int = 11


class BasicPitchModel:
    def __init__(self, path: Path | None = None) -> None:
        import onnxruntime as ort

        path = path or model_path("basic_pitch/nmp.onnx")
        if not path.exists():
            raise ModelMissingError(f"Basic Pitch model not found at {path}")
        options = ort.SessionOptions()
        options.log_severity_level = 3
        self._session = ort.InferenceSession(
            str(path), sess_options=options, providers=["CPUExecutionProvider"]
        )
        self._input = self._session.get_inputs()[0].name
        # Output names as exported by the Basic Pitch project.
        self._outputs = {
            "note": "StatefulPartitionedCall:1",
            "onset": "StatefulPartitionedCall:2",
            "contour": "StatefulPartitionedCall:0",
        }

    def activations(
        self,
        audio: FloatArray,
        sample_rate: int,
        progress: ProgressCallback | None = None,
        cancelled: CancelCheck | None = None,
    ) -> Activations:
        """Run the model over mono audio of any sample rate."""
        x = resample(np.asarray(audio, np.float32), sample_rate, MODEL_SAMPLE_RATE)
        original_len = len(x)
        x = np.concatenate([np.zeros(OVERLAP_SAMPLES // 2, np.float32), x])
        starts = list(range(0, len(x), HOP_SAMPLES))
        trim = OVERLAP_FRAMES // 2
        notes, onsets, contours, times = [], [], [], []
        names = [self._outputs[k] for k in ("note", "onset", "contour")]
        for b in range(0, len(starts), BATCH_WINDOWS):
            if cancelled is not None and cancelled():
                raise AnalysisCancelled
            batch_starts = starts[b : b + BATCH_WINDOWS]
            batch = np.zeros((len(batch_starts), WINDOW_SAMPLES, 1), np.float32)
            for i, s in enumerate(batch_starts):
                chunk = x[s : s + WINDOW_SAMPLES]
                batch[i, : len(chunk), 0] = chunk
            note, onset, contour = self._session.run(names, {self._input: batch})
            for i, s in enumerate(batch_starts):
                frame_idx = np.arange(trim, FRAMES_PER_WINDOW - trim)
                notes.append(note[i, trim:-trim])
                onsets.append(onset[i, trim:-trim])
                contours.append(contour[i, trim:-trim])
                # Frame j of a window is centred on sample s + j*hop of the padded signal.
                times.append((s + frame_idx * FFT_HOP - OVERLAP_SAMPLES // 2) / MODEL_SAMPLE_RATE)
            if progress is not None:
                progress(min((b + len(batch_starts)) / len(starts), 1.0))
        times_all = np.concatenate(times)
        keep = times_all < original_len / MODEL_SAMPLE_RATE
        return Activations(
            note=np.concatenate(notes)[keep],
            onset=np.concatenate(onsets)[keep],
            contour=np.concatenate(contours)[keep],
            times_s=times_all[keep],
        )


def decode_notes(acts: Activations, settings: DecodingSettings | None = None) -> list[RawNoteEvent]:
    """Turn frame activations into note events (adapted from Basic Pitch)."""
    st = settings or DecodingSettings()
    frames = acts.note.astype(np.float64).copy()
    onsets = acts.onset.astype(np.float64).copy()
    n_frames = frames.shape[0]
    if n_frames < 3:
        return []
    frame_s = (
        float(np.median(np.diff(acts.times_s))) if n_frames > 1 else FFT_HOP / MODEL_SAMPLE_RATE
    )
    min_len = int(round(st.min_note_ms / 1000.0 / frame_s))
    max_idx = N_PITCHES - 1

    if st.min_pitch is not None:
        lo = max(st.min_pitch - MIDI_OFFSET, 0)
        frames[:, :lo] = 0
        onsets[:, :lo] = 0
    if st.max_pitch is not None:
        hi = min(st.max_pitch - MIDI_OFFSET + 1, N_PITCHES)
        frames[:, hi:] = 0
        onsets[:, hi:] = 0
    if st.infer_onsets:
        onsets = _inferred_onsets(onsets, frames)

    peak = np.zeros_like(onsets)
    peaks = signal.argrelmax(onsets, axis=0)
    peak[peaks] = onsets[peaks]
    onset_t, onset_f = np.where(peak >= st.onset_threshold)
    order = np.argsort(-onset_t, kind="stable")  # go backwards in time
    remaining = frames.copy()
    events: list[RawNoteEvent] = []

    for t0, f in zip(onset_t[order], onset_f[order], strict=True):
        if t0 >= n_frames - 1:
            continue
        i, k = t0 + 1, 0
        while i < n_frames - 1 and k < st.energy_tolerance:
            k = k + 1 if remaining[i, f] < st.frame_threshold else 0
            i += 1
        i -= k
        if i - t0 <= min_len:
            continue
        remaining[t0:i, f] = 0
        if f < max_idx:
            remaining[t0:i, f + 1] = 0
        if f > 0:
            remaining[t0:i, f - 1] = 0
        events.append(_event(acts, frames, t0, i, f, float(onsets[t0, f])))

    if st.melodia_trick:
        while np.max(remaining) > st.frame_threshold:
            flat = np.unravel_index(int(np.argmax(remaining)), remaining.shape)
            i_mid, f = int(flat[0]), int(flat[1])
            remaining[i_mid, f] = 0
            i_end = _melodia_sweep(remaining, i_mid, f, +1, st, n_frames, max_idx)
            i_start = _melodia_sweep(remaining, i_mid, f, -1, st, n_frames, max_idx)
            if i_end - i_start <= min_len:
                continue
            events.append(_event(acts, frames, i_start, i_end, f, 0.0))

    events.sort(key=lambda e: (e.start_s, e.pitch))
    return events


def _event(
    acts: Activations, frames: np.ndarray, start: int, end: int, f: int, onset: float
) -> RawNoteEvent:
    end_idx = min(end, len(acts.times_s) - 1)
    return RawNoteEvent(
        start_s=float(acts.times_s[start]),
        end_s=float(acts.times_s[end_idx]),
        pitch=f + MIDI_OFFSET,
        amplitude=float(np.mean(frames[start:end, f])),
        onset_strength=onset,
    )


def _melodia_sweep(
    remaining: np.ndarray,
    i_mid: int,
    f: int,
    direction: int,
    st: DecodingSettings,
    n_frames: int,
    max_idx: int,
) -> int:
    i, k = i_mid + direction, 0
    while (i < n_frames - 1 if direction > 0 else i > 0) and k < st.energy_tolerance:
        k = k + 1 if remaining[i, f] < st.frame_threshold else 0
        remaining[i, f] = 0
        if f < max_idx:
            remaining[i, f + 1] = 0
        if f > 0:
            remaining[i, f - 1] = 0
        i += direction
    return i - 1 - k if direction > 0 else i + 1 + k


def _inferred_onsets(onsets: np.ndarray, frames: np.ndarray, n_diff: int = 2) -> np.ndarray:
    diffs = []
    for n in range(1, n_diff + 1):
        padded = np.concatenate([np.zeros((n, frames.shape[1])), frames])
        diffs.append(padded[n:, :] - padded[:-n, :])
    frame_diff = np.min(diffs, axis=0)
    frame_diff[frame_diff < 0] = 0
    frame_diff[:n_diff, :] = 0
    peak = np.max(frame_diff)
    if peak > 0:
        frame_diff = np.max(onsets) * frame_diff / peak
    return np.asarray(np.maximum(onsets, frame_diff))
