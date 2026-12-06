"""Scores every model on every benchmark song with fl_bench (the same scoreTab as the
app's benchmark) at two levels and prints a Markdown table; raw numbers go to
_out/results.json.

  basic_pitch  raw  = Basic Pitch decoder output, no clean-up (fl_bench --notes-level raw)
               quant = Basic Pitch notes without the clean-up rules (control for the quant level)
               full = today's whole chain (plain fl_bench)
  xavriley     raw / quant / full  (fl_bench --notes _out/notes/xavriley/<song>.csv --notes-level ...)
               quant = no clean-up rules, but techniques, tempo, quantisation and our fingering
               (what the app would deliver with the model and no Basic Pitch clean-up)
  guitab       raw / full  (string/fret from the model at level raw)
  guitab+viterbi raw: guitab's notes with the positions removed, fingered by our optimiser
  muscriptor_<size>[_gtr] raw / quant / full  (muscriptor/run.py; _gtr = decoding limited to guitars)

Build first (.\\build.cmd), run the models (see README.md), then:
    uv run --no-project python research/model_eval/evaluate.py
"""
import json
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BUILD = ROOT / "build"
NOTES = HERE / "_out" / "notes"
TUNED_ON = {"army_dreamers", "loneliness"}  # songs the clean-up rules were tuned on
# MuScriptor variants (muscriptor/run.py) are picked up from their folders.
MODELS = ("xavriley", "guitab") + tuple(sorted(p.name for p in NOTES.glob("muscriptor*") if p.is_dir()))

F1 = re.compile(r"^notes F1 ([\d.]+) \(P ([\d.]+), R ([\d.]+); (\d+) matched / (\d+) predicted / (\d+) reference")
POS = re.compile(r"^string/fret agreement on matched notes: ([\d.]+)")


def bench(song, *args):
    exe = BUILD / "fl_bench.exe"
    ref = ROOT / "benchmark" / song / "reference.json"
    out = subprocess.run([str(exe), str(ref), *args], cwd=BUILD, capture_output=True, text=True, encoding="utf-8",
                         errors="replace")
    r = {}
    for line in out.stdout.splitlines():
        m = F1.match(line)
        if m and "f1" not in r:
            r.update(f1=float(m[1]), p=float(m[2]), r=float(m[3]), matched=int(m[4]), pred=int(m[5]),
                     ref=int(m[6]))
        m = POS.match(line)
        if m and "pos" not in r:
            r["pos"] = float(m[1])
        m = re.search(r"bar lines (\d+)/(\d+) within", line)
        if m:
            r["bars"] = f"{m[1]}/{m[2]}"
    if "f1" not in r:
        r["error"] = (out.stderr or out.stdout)[-400:]
    return r


def strip_positions(src, dst):
    lines = src.read_text(encoding="utf-8").splitlines()
    dst.write_text("\n".join(",".join(l.split(",")[:4]) for l in lines) + "\n", encoding="utf-8")


def main():
    songs = sorted(p.parent.name for p in (ROOT / "benchmark").glob("*/reference.json"))
    if len(sys.argv) > 1:
        songs = [s for s in songs if s in sys.argv[1:]]
    results = {}
    for song in songs:
        res = results[song] = {}
        res["basic_pitch/raw"] = bench(song, "--notes-level", "raw")
        res["basic_pitch/quant"] = bench(song, "--notes-level", "quant")
        res["basic_pitch/full"] = bench(song)
        for model in MODELS:
            csv = NOTES / model / f"{song}.csv"
            if not csv.exists():
                continue
            for level in ("raw", "quant", "full"):
                res[f"{model}/{level}"] = bench(song, "--notes", str(csv), "--notes-level", level)
        g = NOTES / "guitab" / f"{song}.csv"
        if g.exists():
            nopos = NOTES / "guitab" / f"{song}.nopos.csv"
            strip_positions(g, nopos)
            res["guitab+viterbi/raw"] = bench(song, "--notes", str(nopos), "--notes-level", "raw")
        print(song, {k: v.get("f1") for k, v in res.items()}, flush=True)
    (HERE / "_out" / "results.json").write_text(json.dumps(results, indent=1), encoding="utf-8")

    rows = ["basic_pitch/raw", "basic_pitch/quant", "basic_pitch/full", "xavriley/raw", "xavriley/quant", "xavriley/full", "guitab/raw",
            "guitab/quant", "guitab/full", "guitab+viterbi/raw"]
    rows += [f"{m}/{lvl}" for m in MODELS[2:] for lvl in ("raw", "quant", "full")]
    print("\n| song | model / level | P | R | F1 | string/fret | bar lines |")
    print("|---|---|---|---|---|---|---|")
    for song in songs:
        tag = f"{song} (tuned)" if song in TUNED_ON else song
        for k in rows:
            r = results[song].get(k)
            if not r or "f1" not in r:
                continue
            print(f"| {tag} | {k} | {r['p']:.3f} | {r['r']:.3f} | {r['f1']:.3f} | {r.get('pos', float('nan')):.3f} "
                  f"| {r.get('bars', '')} |")
    # Means over the held-out songs.
    held = [s for s in songs if s not in TUNED_ON]
    print("\nMean over held-out songs (" + ", ".join(held) + "):")
    for k in rows:
        vals = [results[s][k] for s in held if k in results[s] and "f1" in results[s][k]]
        if len(vals) == len(held) and vals:
            f1 = sum(v["f1"] for v in vals) / len(vals)
            pos = sum(v.get("pos", 0) for v in vals) / len(vals)
            print(f"  {k:20s} F1 {f1:.3f}  string/fret {pos:.3f}")


if __name__ == "__main__":
    main()
