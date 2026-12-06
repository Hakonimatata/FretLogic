"""MuScriptor (Kyutai x Mirelo, https://github.com/muscriptor/muscriptor): code MIT, weights CC BY-NC 4.0.

The weights are gated on Hugging Face: accept the terms on the model pages with your own account,
then `uvx hf auth login` once. The token stays in your Hugging Face cache.

Runs the CLI (`muscriptor transcribe`) on each clip in two variants:
  muscriptor_<size>      every instrument allowed; drum notes dropped
  muscriptor_<size>_gtr  decoding limited to the guitar classes (--instruments)
and writes _out/notes/<variant>/<song>.csv (onset,offset,pitch,velocity) for fl_bench --notes,
the MIDI next to it, and timing.json (seconds per song, CPU).

    cd research/model_eval/muscriptor
    uv run python run.py small            # all clips, both variants
    uv run python run.py medium fireflies # one clip
    FL_EVAL_SET=gs uv run python run.py small   # the GuitarSet subset
"""
import json
import os
import subprocess
import sys
import time
from pathlib import Path

import pretty_midi

HERE = Path(__file__).resolve().parent
GS = os.environ.get("FL_EVAL_SET") == "gs"
CLIPS = HERE.parent / "_out" / ("gs_clips" if GS else "clips")
NOTES = HERE.parent / "_out" / ("gs_notes" if GS else "notes")
EXE = HERE / ".venv" / "Scripts" / "muscriptor.exe"
GUITARS = "acoustic_guitar,clean_electric_guitar,distorted_electric_guitar"
# Without a Hugging Face login the weights load from the local cache (the hub check needs the token).
LOGGED_IN = bool(os.environ.get("HF_TOKEN")) or (Path.home() / ".cache" / "huggingface" / "token").exists()
ENV = os.environ if LOGGED_IN else {**os.environ, "HF_HUB_OFFLINE": "1"}


def run(size, variant, extra, names):
    out = NOTES / variant
    out.mkdir(parents=True, exist_ok=True)
    tfile = out / "timing.json"
    timing = json.loads(tfile.read_text(encoding="utf-8")) if tfile.exists() else {"model": size, "args": extra, "songs": {}}
    for name in names:
        wav = CLIPS / f"{name}.wav"
        mid = out / f"{name}.mid"
        if (out / f"{name}.csv").exists() and "--force" not in sys.argv:
            continue  # done before (--force to redo)
        t = time.perf_counter()
        r = subprocess.run([str(EXE), "transcribe", str(wav), "--model", size, "--device", "cpu", "--output", str(mid),
                            *extra], capture_output=True, text=True, encoding="utf-8", errors="replace", env=ENV)
        secs = time.perf_counter() - t
        if r.returncode != 0:
            print(f"{variant}/{name}: failed\n{r.stderr[-1500:]}", flush=True)
            sys.exit(1)
        pm = pretty_midi.PrettyMIDI(str(mid))
        programs = {}
        notes = []
        for inst in pm.instruments:
            if inst.is_drum:
                continue
            programs[pretty_midi.program_to_instrument_name(inst.program)] = len(inst.notes)
            notes += inst.notes
        notes.sort(key=lambda n: (n.start, n.pitch))
        with open(out / f"{name}.csv", "w", encoding="utf-8") as f:
            f.write("onset,offset,pitch,velocity\n")
            for n in notes:
                f.write(f"{n.start:.4f},{n.end:.4f},{n.pitch},{n.velocity / 127:.3f}\n")
        timing["songs"][name] = {"seconds": secs, "notes": len(notes), "instruments": programs}
        print(f"{variant}/{name}: {len(notes)} notes in {secs:.0f} s {programs}", flush=True)
        tfile.write_text(json.dumps(timing, indent=1), encoding="utf-8")  # after each song


def main():
    size = sys.argv[1] if len(sys.argv) > 1 else "small"
    names = [a for a in sys.argv[2:] if not a.startswith("--")] or [p.stem for p in sorted(CLIPS.glob("*.wav"))]
    run(size, f"muscriptor_{size}", [], names)
    run(size, f"muscriptor_{size}_gtr", ["--instruments", GUITARS], names)


if __name__ == "__main__":
    main()
