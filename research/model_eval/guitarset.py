"""GuitarSet subset (CC BY 4.0, Xi et al. 2018): player 05, progression 1 of each genre,
comp and solo = 10 recordings (mono mic). Player 05 is guitab's test player; Basic Pitch
was trained with GuitarSet too, so these numbers favour both models (see the report).

  prep    : writes _out/guitarset/<track>/reference.json (events from the JAMS note_midi
            annotations, onsets within 35 ms = one event, string/fret from the string index)
            and copies the audio to _out/gs_clips/<track>.wav
  score   : mir_eval note F1 (onset +-50 ms, no offset) for every notes CSV found in
            _out/gs_notes/<model>/<track>.csv, plus the recall on "inner voices": reference
            notes that start while a lower note is still sounding.

    uv run --no-project --with mir_eval --with numpy --with scipy python research/model_eval/guitarset.py prep|score
"""
import json
import shutil
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
SUB = HERE / "_data" / "guitarset" / "sub"
REFS = HERE / "_out" / "guitarset"
CLIPS = HERE / "_out" / "gs_clips"
NOTES = HERE / "_out" / "gs_notes"
OPEN = {6: 40, 5: 45, 4: 50, 3: 55, 2: 59, 1: 64}


def jams_notes(path):
    """[(onset, offset, midi, string)] from the six note_midi annotations (data_source 0 = low E)."""
    j = json.loads(path.read_text(encoding="utf-8"))
    out = []
    for ann in j["annotations"]:
        if ann["namespace"] != "note_midi":
            continue
        string = 6 - int(ann["annotation_metadata"]["data_source"])
        for d in ann["data"]:
            out.append((d["time"], d["time"] + d["duration"], float(d["value"]), string))
    return sorted(out)


def prep():
    REFS.mkdir(parents=True, exist_ok=True)
    CLIPS.mkdir(parents=True, exist_ok=True)
    for jp in sorted(SUB.glob("*.jams")):
        track = jp.stem
        wav = SUB / f"{track}_mic.wav"
        shutil.copy(wav, CLIPS / f"{track}.wav")
        notes = jams_notes(jp)
        events, start = [], -1e9
        for on, off, midi, s in notes:
            fret = int(round(midi)) - OPEN[s]
            if fret < 0 or fret > 22:
                continue
            if on - start > 0.035:
                events.append([])
                start = on
            events[-1].append(f"{s}:{fret}")
        # One event per "bar" keeps the reference format simple (no rhythm is scored).
        bars = {str(i + 1): [" ".join(sorted(set(e)))] for i, e in enumerate(events)}
        bpm = int(track.split("-")[1])
        dur = max(n[1] for n in notes)
        ref = {"title": f"GuitarSet {track}", "source": "GuitarSet (CC BY 4.0)",
               "tuning": ["E2", "A2", "D3", "G3", "B3", "E4"], "capo": 0, "time_signature": [4, 4],
               "tempo_bpm": bpm, "media": f"../../gs_clips/{track}.wav", "duration_s": round(dur + 1, 2),
               "bars": bars, "play_order": list(range(1, len(bars) + 1))}
        d = REFS / track
        d.mkdir(exist_ok=True)
        (d / "reference.json").write_text(json.dumps(ref, indent=1), encoding="utf-8")
        print(track, len(notes), "notes", len(events), "events")


def read_csv(path):
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines()[1:]:
        c = line.split(",")
        if len(c) >= 3:
            rows.append((float(c[0]), float(c[1]), int(round(float(c[2])))))
    return rows


def hz(m):
    return 440.0 * 2.0 ** ((np.asarray(m, dtype=float) - 69.0) / 12.0)


def score():
    import mir_eval

    models = sorted(p.name for p in NOTES.iterdir() if p.is_dir())
    tracks = sorted(p.stem for p in SUB.glob("*.jams"))
    table = {m: {"tp": 0, "pred": 0, "ref": 0, "inner_ref": 0, "inner_hit": 0, "f1s": []} for m in models}
    for track in tracks:
        ref = [(on, off, int(round(m))) for on, off, m, _ in jams_notes(SUB / f"{track}.jams")]
        ri = np.array([[a, b] for a, b, _ in ref])
        rp = hz([p for _, _, p in ref])
        # inner voice: starts while a lower note that began earlier is still sounding
        inner = [i for i, (on, off, p) in enumerate(ref)
                 if any(o2 < on - 0.03 and f2 > on + 0.05 and p2 < p for o2, f2, p2 in ref)]
        for m in models:
            f = NOTES / m / f"{track}.csv"
            if not f.exists():
                continue
            est = read_csv(f)
            if not est:
                continue
            ei = np.array([[a, max(b, a + 0.01)] for a, b, _ in est])
            ep = hz([p for _, _, p in est])
            match = mir_eval.transcription.match_notes(ri, rp, ei, ep, onset_tolerance=0.05, offset_ratio=None)
            t = table[m]
            t["tp"] += len(match)
            t["pred"] += len(est)
            t["ref"] += len(ref)
            hit = {i for i, _ in match}
            t["inner_ref"] += len(inner)
            t["inner_hit"] += sum(1 for i in inner if i in hit)
            p, r, f1, _ = mir_eval.transcription.precision_recall_f1_overlap(ri, rp, ei, ep, onset_tolerance=0.05,
                                                                              offset_ratio=None)
            t["f1s"].append(f1)
    print("| model / level | P | R | F1 (pooled) | F1 (mean of tracks) | inner-voice recall |")
    print("|---|---|---|---|---|---|")
    out = {}
    for m, t in table.items():
        if not t["ref"]:
            continue
        p = t["tp"] / max(1, t["pred"])
        r = t["tp"] / t["ref"]
        f1 = 2 * p * r / max(1e-9, p + r)
        ir = t["inner_hit"] / max(1, t["inner_ref"])
        out[m] = {"p": p, "r": r, "f1": f1, "f1_mean": float(np.mean(t["f1s"])), "inner_recall": ir,
                  "inner_ref": t["inner_ref"], "tracks": len(t["f1s"])}
        print(f"| {m} | {p:.3f} | {r:.3f} | {f1:.3f} | {np.mean(t['f1s']):.3f} | {ir:.3f} ({t['inner_hit']}/{t['inner_ref']}) |")
    (HERE / "_out" / "guitarset_results.json").write_text(json.dumps(out, indent=1), encoding="utf-8")


if __name__ == "__main__":
    {"prep": prep, "score": score}[sys.argv[1]]()
