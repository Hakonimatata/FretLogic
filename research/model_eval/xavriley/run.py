"""xavriley/midi-transcription-models, guitar model (MIT), via hf_midi_transcription.

Usage from the README (instrument="guitar" -> guitar-gaps.pth, trained on GAPS):
    model = MidiTranscriptionModel(instrument="guitar", device="cpu")
    model.transcribe(wav, mid)
Writes _out/notes/xavriley/<song>.csv (onset,offset,pitch,velocity) for fl_bench --notes,
plus _out/notes/xavriley/timing.json (CPU seconds per song).

    cd research/model_eval/xavriley && HF_HOME=../_weights/hf uv run python run.py [song ...]
"""
import json
import os
import sys
import time
from pathlib import Path

import pretty_midi
import torch

HERE = Path(__file__).resolve().parent
GS = os.environ.get("FL_EVAL_SET") == "gs"  # GuitarSet subset (guitarset.py prep)
CLIPS = HERE.parent / "_out" / ("gs_clips" if GS else "clips")
OUT = HERE.parent / "_out" / ("gs_notes" if GS else "notes") / "xavriley"


def main():
    from hf_midi_transcription import MidiTranscriptionModel

    OUT.mkdir(parents=True, exist_ok=True)
    torch.set_num_threads(max(1, torch.get_num_threads()))
    t0 = time.perf_counter()
    # README's from_pretrained(...) fails with current huggingface_hub (missing 'proxies'/'resume_download'
    # arguments in the package's _from_pretrained); the README's constructor form loads the same checkpoint.
    model = MidiTranscriptionModel(instrument="guitar", device="cpu", batch_size=8)
    load_s = time.perf_counter() - t0
    names = sys.argv[1:] or [p.stem for p in sorted(CLIPS.glob("*.wav"))]
    timing = {"load_s": load_s, "threads": torch.get_num_threads(), "songs": {}}
    for name in names:
        wav = CLIPS / f"{name}.wav"
        mid = OUT / f"{name}.mid"
        t = time.perf_counter()
        model.transcribe(str(wav), str(mid))
        secs = time.perf_counter() - t
        pm = pretty_midi.PrettyMIDI(str(mid))
        notes = sorted((n for inst in pm.instruments for n in inst.notes), key=lambda n: n.start)
        with open(OUT / f"{name}.csv", "w", encoding="utf-8") as f:
            f.write("onset,offset,pitch,velocity\n")
            for n in notes:
                f.write(f"{n.start:.4f},{n.end:.4f},{n.pitch},{n.velocity / 127:.3f}\n")
        dur = pretty_midi.PrettyMIDI(str(mid)).get_end_time()
        timing["songs"][name] = {"seconds": secs, "notes": len(notes)}
        print(f"{name}: {len(notes)} notes, {secs:.1f} s CPU (audio ends {dur:.1f} s)")
    (OUT / "timing.json").write_text(json.dumps(timing, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()
