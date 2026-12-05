# Transcription benchmark

Hand-made reference tabs ("ground truth") used to measure and tune the analysis.
The recordings are copyrighted and are **not** in git; `fetch_media.sh` downloads them.

| Song | Style | Reference |
|---|---|---|
| Army Dreamers (Kate Bush), fingerstyle cover, <https://www.youtube.com/watch?v=PJILKqIUPh4> | Fingerstyle, Drop D, capo 2, 3/4, hammer-ons/pull-offs/slides | [army_dreamers/reference.json](army_dreamers/reference.json) |
| Loneliness (Naruto Shippuden), fingerstyle arrangement, <https://www.youtube.com/watch?v=3QX1X1RdF3U> | Fingerstyle, standard tuning, capo 5, 4/4 played freely (rubato, fermatas), rolled chords, grace notes, slides; written rhythm included | [loneliness/reference.json](loneliness/reference.json) |
| Fireflies (Owl City), fingerstyle, <https://www.youtube.com/watch?v=CDHjy3hCu1E> — excerpt bars 1–22 (0–63.5 s) | Fingerstyle, capo 3, 4/4 at 83, percussive hits, hammer-ons/pull-offs | [fireflies/reference.json](fireflies/reference.json) |
| Sadness and Sorrow (Naruto OST), fingerstyle, <https://www.youtube.com/watch?v=1e6F_Ud_q4E> — excerpt bars 1–18 (0–64.5 s) | Fingerstyle, no capo, 4/4 at 67, strums, rolled chords, 12th-fret harmonics, slides, grace notes | [sadness_and_sorrow/reference.json](sadness_and_sorrow/reference.json) |
| 21 Guns (Green Day), fingerstyle, <https://www.youtube.com/watch?v=s0mHMk0m1Lk> — excerpt bars 1–20 (0–64 s) | Fingerstyle with strums, capo 5, 4/4 at 79, double-stop grace slides, percussive hits | [twenty_one_guns/reference.json](twenty_one_guns/reference.json) |
| The Odyssey – Guitar Suite (EPIC: The Musical), <https://www.youtube.com/watch?v=THM8liAy6kM> — excerpt: pickup + 31 bars (0–72 s) | Classical (nylon), 3/4 at ~80, ties, slurs, grace notes | [the_odyssey/reference.json](the_odyssey/reference.json) |

The last four were added in round 3 as **held-out songs**: no analysis rule has been tuned
on them, so they are the fair measure of a change. Their references cover an excerpt;
`clip_s` in the reference makes `fl_bench` analyse just that part of the recording.
Rhythm is not transcribed for them (the videos of three of them show none).

## Running

```sh
sh benchmark/fetch_media.sh                 # once: benchmark/media/*.wav
sh tools/bench.sh                           # analyse + score Army Dreamers
sh tools/bench.sh loneliness                # analyse + score another song (folder name)
sh tools/bench.sh --stats --out benchmark/out   # + confidence/legato statistics, project and audio
```

`--out` writes `army_dreamers.fretlogic` (open it in FretLogic), `army_dreamers_tab.wav`
(the generated tab played by the guitar synth) and `army_dreamers_compare.wav`
(left channel: original recording, right channel: generated tab) for listening.

Other options: `--sweep` (decoding thresholds), `--cleanup-sweep`, `--legato-sweep`,
`--onset/--frame/--minnote`, `--mono`, `--grid n`, `--noonset-amp a`,
`--min-score f` (exit code 2 below F1 f), `--soft-frame/--soft-onset/--soft-jump`
(experimental second chance for softly plucked notes, off by default).

Other models: `--notes file.csv` scores notes from another transcription model
(`onset,offset,pitch[,velocity[,string,fret]]`, times relative to the analysed excerpt);
`--notes-level raw` scores them as they are (onsets within 35 ms = one event, no clean-up;
without `--notes` it scores Basic Pitch's raw decoder output), `--notes-level full` (the
default) runs them through our clean-up, techniques, tempo, quantisation and fingering.
`--note-model guitar` analyses with the app's *Guitar* note model (needs
`resources/models/guitar_gaps.onnx`, see `tools/fetch_guitar_model.sh`); with
`--notes-level raw` it scores the model's notes before quantisation.
`--export-notes f.csv` writes the final notes, `--dump-clip f.wav` the analysed audio.
The model comparison in `research/model_eval/` uses these
(results: [ideas/takmaling-resultat.md](../ideas/takmaling-resultat.md)).

Error analysis: `--diag` sorts every missed reference note into removed by clean-up
(with the rule that removed it), merged into a ringing note, activated without an
onset, or never activated, and every extra note by its relation to the reference
(`FL_BENCH_VERBOSE=1` lists them). `--features` prints labelled feature tables for
the clean-up rules, `--window t0,t1` shows predicted notes next to the reference
events, and `--dump-timing file` writes beats, notes and reference bar lines as JSON.

Round 4 ([ideas/runde4-resultat.md](../ideas/runde4-resultat.md)):
`--legato-csv f.csv` writes every legato candidate with its cues (attack, energy jump,
source decay, Basic Pitch and guitar-model activations) and the reference label;
`--guess-instrument f.csv` ranks tunings × capo by raw fingering cost and prints where
the reference instrument lands; `--confidence-csv f.csv` writes every note's confidence,
repetition support and whether its pitch and position match the reference;
`--fingering-sweep` re-fingers each song over a grid of fingering weights and prints
string/fret per combination. Tune on army_dreamers and loneliness only.

The unit tests `fl_tests "[benchmark]"` run the same analysis and fail if Army Dreamers
drops below note F1 0.84 / string/fret 0.93 or its meter is not 3/4 at ~66 BPM with bar
1 on the first note, or if Loneliness drops below F1 0.80 / rhythm 0.72 or loses 4/4
with bar 1 on the first chord (skipped without the media).

Tuning: the meter and pulse tracker read `FL_METER_*` / `FL_BT_*` environment variables
for experiments (see `src/tab/meter.cpp`, `src/tab/beat_track.cpp`); `FL_METER_DEBUG=1`
and `FL_BT_DEBUG=1` print their decisions, `FL_BT_OFF=1` uses the audio beat tracker.

## Scoring

The reference lists each bar as events (notes plucked together) without rhythm,
plus the play order with repeats. The generated tab is grouped into events by
start tick and aligned with the reference by dynamic programming, so the score
does not depend on tempo or grid:

- **note precision / recall / F1**: shared pitches of aligned events;
- **string/fret**: matched notes on the same string and fret as the reference;
- **legato precision / recall**: hammer-on, pull-off and slide marks on matched notes;
- **rhythm** (references with `rhythm`): of consecutive aligned events (grace notes
  skipped), the share whose distance in the generated tab equals the written distance
  within a 32nd note, at the best of x0.5 / x1 / x2 (the tempo octave is reported).

## Reference format

```json
"bars": { "1": ["6:0 3:2", "2:3h", "1:0r"] }
```

Each event is `string:fret` pairs (string 1 = highest), with an optional suffix:
`h` hammer-on, `p` pull-off, `s` slide (from the previous note on the string),
`r` tied/let ring (not re-struck, ignored when scoring). `tuning` lists the open
strings low to high, `media` is relative to the JSON file. Optional `"clip_s": [start,
end]`: the reference covers only that part of the recording. Optional `"rhythm": {"1": [1,
1, 2]}` gives every event's written duration in quarter notes (0 for a grace note).

## Results

### Army Dreamers (default settings)

| | Note F1 | Precision | Recall | String/fret | Legato P / R |
|---|---|---|---|---|---|
| Before round 1 | 0.699 | 0.656 | 0.748 | 0.881 | – / 0 |
| Round 1 | 0.812 | 0.814 | 0.810 | 0.957 | 0.73 / 0.57 |
| Round 1, hide below 40 % confidence | 0.844 | 0.897 | 0.797 | | |
| Detection round 2 | 0.868 | 0.895 | 0.842 | 0.962 | 0.75 / 0.64 |
| Free timing (both songs tuned) | 0.863 | 0.898 | 0.830 | 0.964 | 0.75 / 0.64 |

Meter (detection round 2): 3/4 at 66.0 BPM with bar 1 at 0.56 s (reference 3/4 at
66.1 BPM, 0.57 s); 27 of 27 reference bar lines within 80 ms. Before: 4/4 at 132 BPM.

What changed in round 2, found with `--diag` / `--features`:

- a real note that starts while its pitch still sounds as an overtone of a bass note
  (E3 after a ringing E2) is no longer merged into that overtone and removed with it;
- a re-onset of a ringing note is kept as a re-pluck when the model onset is >= 0.8
  (every true re-pluck had >= 0.83 among the strong ones, every spurious one <= 0.78);
- notes without a model onset need activation >= 0.5 unless they take over from a
  neighbouring pitch (legato);
- rolled chords (thumb up to 65 ms before the fingers) share one grid position, while
  melodic steps faster than the grid move half a step instead of merging;
- meter, tempo octave and bar 1 from where the bass falls (`src/tab/meter.h`).

### Loneliness (default settings)

| | Note F1 | Precision | Recall | String/fret | Rhythm | Bar lines (80 ms) |
|---|---|---|---|---|---|---|
| Before (detection round 2) | 0.744 | 0.673 | 0.833 | 0.972 | 0.748 (x0.5) | 1 / 26 |
| Slow rolls, thumb-led chords, split notes | 0.783 | 0.711 | 0.872 | | | |
| + octave overtone ratio 1.0, re-pluck jump 6 | 0.811 | 0.748 | 0.887 | | | |
| + note-driven pulse with held beats, DP bar lines | 0.818 | 0.756 | 0.891 | 0.97 | 0.762 (x0.5) | 22 / 26 |

The piece is written in 4/4 at 55 BPM but played freely: rolled chords in bars 1-4 with
a fermata, then eighth-note patterns that speed up and slow down. The analysis now
follows it (68-117 BPM in the tempo map) with bar 1 on the first chord, but writes it
in eighths at 105 BPM (rhythm matches at x0.5): the half-tempo reading wins only
narrowly on the harmony cue and is not chosen below a 110 BPM pulse. Remaining note
errors are mostly the octave of the ringing bass (D4 over D3, which is also a real note
in the piece) and re-onsets of let-ring notes.
