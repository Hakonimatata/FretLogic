"""Spike: run Basic Pitch (ONNX) on Windows over the listening-test renders.

Measures speed and note-level precision/recall against the known phrase.
Run after listening_test.py:  uv run python spikes/basic_pitch_spike.py
"""

from __future__ import annotations

import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from listening_test import OUT, phrase

from fretlogic.audio.io import load_audio
from fretlogic.inference.basic_pitch import BasicPitchModel, decode_notes


def score(truth, est, tol=0.05):
    used = set()
    hits = 0
    onset_err = []
    for t in truth:
        best = None
        for j, e in enumerate(est):
            if j in used or e.pitch != t.pitch:
                continue
            d = abs(e.start_s - t.start_s)
            if d <= tol and (best is None or d < best[1]):
                best = (j, d)
        if best:
            used.add(best[0])
            hits += 1
            onset_err.append(best[1])
    p = hits / max(len(est), 1)
    r = hits / max(len(truth), 1)
    return p, r, (sum(onset_err) / len(onset_err) * 1000 if onset_err else float("nan"))


def main() -> None:
    t = time.perf_counter()
    model = BasicPitchModel()
    print(f"model load {1000 * (time.perf_counter() - t):.0f} ms")
    truth = phrase()
    for wav in sorted(OUT.glob("*.wav")):
        buf = load_audio(wav)
        t = time.perf_counter()
        acts = model.activations(buf.mono(), buf.sample_rate)
        t_inf = time.perf_counter() - t
        t = time.perf_counter()
        notes = decode_notes(acts)
        t_dec = time.perf_counter() - t
        p, r, err = score(truth, notes)
        f1 = 2 * p * r / (p + r) if p + r else 0
        print(
            f"{wav.name:38s} dur {buf.duration_s:5.1f}s  infer {t_inf * 1000:5.0f} ms"
            f"  decode {t_dec * 1000:4.0f} ms  notes {len(notes):3d}/{len(truth)}"
            f"  P {p:.2f} R {r:.2f} F1 {f1:.2f}  onset err {err:4.1f} ms"
        )


if __name__ == "__main__":
    main()
