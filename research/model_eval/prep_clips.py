"""Writes the analysed audio of every benchmark song (the clip_s excerpt, else the whole
recording) to _out/clips/<song>.wav, 44.1 kHz mono, exactly what fl_bench analyses.

    uv run --no-project --with soundfile --with numpy python research/model_eval/prep_clips.py
"""
import json
from pathlib import Path

import numpy as np
import soundfile as sf

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(__file__).resolve().parent / "_out" / "clips"


def songs():
    """(name, reference dict, media path) for every benchmark folder with a reference.json."""
    for ref in sorted((ROOT / "benchmark").glob("*/reference.json")):
        data = json.loads(ref.read_text(encoding="utf-8"))
        yield ref.parent.name, data, (ref.parent / data["media"]).resolve()


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for name, data, media in songs():
        if not media.exists():
            print(f"{name}: media missing ({media}), run benchmark/fetch_media.sh")
            continue
        x, sr = sf.read(media, dtype="float32", always_2d=True)
        x = x.mean(axis=1)
        a, b = data.get("clip_s", [0.0, 0.0])
        i0 = int(a * sr)
        i1 = int(b * sr) if b > 0 else len(x)
        clip = x[i0:i1]
        sf.write(OUT / f"{name}.wav", clip, sr, subtype="PCM_16")
        print(f"{name}: {len(clip) / sr:.1f} s")


if __name__ == "__main__":
    main()
