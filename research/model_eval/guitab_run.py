"""danmor/guitab (weights CC BY-NC-SA 4.0, code MIT; github.com/DanieleMorotti/guitab).

Same steps as the `guitab` command (guitab/pipeline.py) up to the note list: transcribe_file
with the default checkpoint (E25) and default note extraction, then apply_capo with the
reference's capo. String and fret are the model's own (fingering "model"). Frets are
absolute; the CSV gets them relative to the capo, like our tab. guitab knows standard
tuning only, so for songs in another tuning (army_dreamers: D A D G B E) only the pitch is
written (string/fret -1).
Writes _out/notes/guitab/<song>.csv (onset,offset,pitch,velocity=-1,string,fret) and timing.json.

    research/model_eval/_ext/guitab/.venv/Scripts/python.exe research/model_eval/guitab_run.py [song ...]
"""
import json
import os
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
GS = os.environ.get("FL_EVAL_SET") == "gs"  # GuitarSet subset (guitarset.py prep)
CLIPS = HERE / "_out" / ("gs_clips" if GS else "clips")
OUT = HERE / "_out" / ("gs_notes" if GS else "notes") / "guitab"
REFS = HERE / "_out" / "guitarset" if GS else ROOT / "benchmark"
STANDARD = ["E2", "A2", "D3", "G3", "B3", "E4"]


def main():
    import torch
    from guitab.device import pick_device
    from guitab.inference import apply_capo, transcribe_file
    from guitab.paths import DEFAULT_CHECKPOINT

    OUT.mkdir(parents=True, exist_ok=True)
    device = str(pick_device("cpu"))
    names = sys.argv[1:] or [p.stem for p in sorted(CLIPS.glob("*.wav"))]
    timing = {"checkpoint": Path(str(DEFAULT_CHECKPOINT)).name, "threads": torch.get_num_threads(), "songs": {}}
    for name in names:
        ref = json.loads((REFS / name / "reference.json").read_text(encoding="utf-8"))
        capo = int(ref.get("capo", 0))
        standard = ref["tuning"] == STANDARD
        t = time.perf_counter()
        notes = transcribe_file(str(DEFAULT_CHECKPOINT), CLIPS / f"{name}.wav", device, {})
        notes = apply_capo(notes, capo)
        secs = time.perf_counter() - t
        with open(OUT / f"{name}.csv", "w", encoding="utf-8") as f:
            f.write("onset,offset,pitch,velocity,string,fret\n")
            for n in notes:
                s, fr = (n["string"], n["fret"] - capo) if standard else (-1, -1)
                f.write(f"{n['onset']:.4f},{n['offset']:.4f},{n['pitch']},-1,{s},{fr}\n")
        timing["songs"][name] = {"seconds": secs, "notes": len(notes)}
        print(f"{name}: {len(notes)} notes, {secs:.1f} s CPU")
    (OUT / "timing.json").write_text(json.dumps(timing, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()
