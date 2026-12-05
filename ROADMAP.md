# Roadmap

## Milestone 1 — vertical slice ✅ (v0.2, C++)

Every step of the vertical slice is implemented and tested:

1. Import WAV, FLAC or MP3.
2. Waveform display.
3. Monophonic analysis with Basic Pitch and guitar clean-up.
4. BPM and beat detection.
5. String/fret mapping.
6. Global fingering optimisation.
7. Tab display with rhythm.
8. Manual correction in the editor, with undo.
9. Synchronised playback: original, tab, both, A/B, loop and speed.
10. Save and reopen `.fretlogic`, with autosave and recovery.
11. PDF export, plus MIDI.

The application was ported from the Python prototype to C++/Qt so that startup and
interaction are fast; startup now takes under a second, compared with about 2.5 s of
imports in Python.

## Round 1 — fingerstyle, editor and timing ✅ (v0.3)

- Benchmark with a hand-made reference tab (Army Dreamers, fingerstyle, Drop D, capo 2) and
  `fl_bench`: note F1 0.70 → 0.81, string/fret 0.88 → 0.96, legato detection added.
- Polyphonic ("Chords & fingerstyle") analysis is the default; re-pluck splitting and
  fingerstyle-tuned overtone removal; chord snapping.
- Hammer-on, pull-off and slide detection (STFT attack, harmonic energy continuity, pitch
  contour); bend, natural harmonic and let ring can be added in the editor. Shown in the
  editor and PDF, played by the synth.
- Confidence colours and a "hide below" filter (affects view, playback and export).
- Variable tempo by default, with a constant-tempo option.
- Editor toolbar, Page view (A4, as printed) and Timeline view, optional white paper.
- Capo and neck as drop-downs; draggable playhead; Esc clears selection / loop range.

## Detection round 2 ✅

Error analysis on the benchmark (`fl_bench --diag/--features`) and fixes for the
largest error sources: note F1 0.81 → 0.87 (precision 0.81 → 0.90), string/fret 0.96,
and the meter is now detected — 3/4 at 66 BPM with every bar line in place (was 4/4 at
132 BPM). See [benchmark/README.md](benchmark/README.md).

## Free timing and a second benchmark ✅

A second reference, `benchmark/loneliness` (rubato, rolled chords, fermatas, with the
written rhythm), and timing that follows a free performance:

- beats from the notes with a tempo that may drift step by step, and held beats for
  fermatas (`src/tab/beat_track.h`); before, one global tempo pulled every beat;
- bar lines by dynamic programming that survive a held beat; bass-pitch and harmony
  changes as downbeat cues; bar 1 on the first note after leading silence;
- slow rolled chords (up to ~300 ms, scaled to the piece) and a thumb leading the melody
  are one chord; a second onset 0.2 s into a note is one note; stricter octave overtones;
- the benchmark scores rhythm (note-to-note distances as written).

Loneliness: note F1 0.744 → 0.818, bar lines 1 → 22 of 26, written rhythm 0.73 → 0.76.
Army Dreamers: 0.868 → 0.863, meter unchanged (27/27).

## Round 3 — sound, dynamics, more benchmarks, model evaluation ✅

- **Dynamics.** Each note's velocity is measured from the audio (harmonic energy after the
  attack, relative to the recording's loud notes) and drives the tab playback.
- **Sound.** A *Sound…* dialog: tone, attack, body, sustain, variation, dynamics and a
  Freeverb-style reverb (also a slider in the transport bar).
- **Mouse wheel.** Combo boxes, spin boxes and sliders ignore the wheel unless focused.
- **Four held-out benchmarks** (Fireflies, Sadness and Sorrow, 21 Guns, The Odyssey), never
  used for tuning; `test_rubato` guards their scores.
- **Pretrained guitar models measured** ([ideas/takmaling-resultat.md](ideas/takmaling-resultat.md)):
  xavriley's guitar model reaches note F1 0.915 on the held-out songs against 0.817 for
  today's chain; guitab 0.887.
- **Guitar model as a note model** (after round 3): *Note model › Guitar* in the
  Transcription panel runs the model in C++ (ONNX Runtime, post-processing ported), with
  no Basic Pitch clean-up. Same scores as the Python measurement; held-out mean 0.920.
- A second, softer note pass for weakly plucked notes was tried and left off (no gain on
  the held-out songs).

## Round 4 — legato, string choice, tuning/capo, repetition, recording ✅

Details and all numbers: [ideas/runde4-resultat.md](ideas/runde4-resultat.md).

- **Hammer-on/pull-off.** A learned score from the energy jump and whether the previous
  pitch stops (one string, one pitch). Held-out legato F1 0.24 → 0.34 (Basic Pitch),
  0.17 → 0.32 (guitar model). Adding Basic Pitch activations to the guitar model's
  evidence gave no further gain.
- **String choice.** Height cost 0.08 → 0.6 per fret above the capo: held-out
  string/fret 0.936 → 0.975 (Basic Pitch), 0.925 → 0.978 (guitar model).
- **Detect Tuning & Capo** in the Instrument panel: right on all six songs, both models.
- **Repetition confidence.** Notes missing from the repeats of their bar lose confidence;
  held-out confidence AUC 0.815 → 0.823 (small).
- **Recording with live notes.** *File › Record…*: Basic Pitch on the incoming audio,
  a scrolling live tab, and the take analysed in full afterwards.

## Next: accuracy and everyday use

- **Legato recall on The Odyssey and 21 Guns** (≤ 0.08): their legato notes get no
  candidate because the previous note does not end at the new onset. Slides (18–19 per
  song there) still use the old rule.
- **Repetition: suggest missing notes** that every other repeat of a bar has.
- **Re-analyse after a tuning change** to a lower range (notes below the old lowest string
  are dropped by the decoder).
- **Live: bars and rhythm** while recording, count-in and metronome.

- **More benchmark songs.** Six fingerstyle references now; add strummed, single-note and
  electric ones.
- **Tempo octave of slow pieces.** Loneliness is written at 55 BPM; the analysis writes
  it in eighths at 105 BPM (the bar length cannot tell 4.4 s bars from 2.2 s ones; the
  harmony changes are too weak a cue so far). The ÷2 button fixes it.
- **Free-time notation.** A timing mode with no grid at all (notes spaced by time, no
  stems) for cadenzas and intros.
- **Export round 2** (Description.md): a simpler tab export with a live preview.
- **Inner voices under a bass.** The largest remaining loss (about 34 notes on the
  benchmark): inner-voice notes an octave or a twelfth above a ringing bass that the model
  activates only weakly (strong onset, short frame activation). Needs a better cue than
  the activation ratio, e.g. per-recording calibration of each bass string's overtones.
- **6/8 vs 3/4.** Meter detection finds the bar length and bar 1; it always writes six
  eighths as 3/4.
- **Per-string guitar samples.** The sampled voice (GeneralUser GS) is done and is the
  default. It plays one sample set for all strings. A set recorded per string, with
  round-robin layers, would add the differences in timbre between strings.
  `SampledGuitar` already receives string and fret.
- **Tempo UX.** Edit single beats when the tempo is variable (the model supports it
  already). Tap tempo and dragging the bar-1 tag in the ruler are done (Description.md round 7).
- **Editor.** Vibrato and palm mute; bend amount editing; ties across bar lines. A per-note "measured vs. quantised"
  ghost display.
- **Chords.** Add chord names above
  the tab (key and chord estimation from the activations).
- **Installer.** An Inno Setup or MSIX package with a `.fretlogic` file association and a
  Start menu entry. Code signing.

## Later

- **Live Mode, round 2.** A live fretboard view and a lower-latency tracker for single
  notes (recording with live Basic Pitch tab exists since round 4).
- **Source separation** for full mixes, for example an ONNX Demucs-like guitar stem in
  front of analysis.
- **Exports.** MusicXML (tab plus standard notation) and Guitar Pro (`.gp`, which is
  zipped XML), after checking format licensing.
- **Standard notation** above the tab.
- **Localisation.** The UI strings already go through `tr()`; Norwegian could be the first
  translation.
- **GPU inference** through ONNX Runtime DirectML, for long files.

## Known limitations (v0.3)

- Analysis is tuned for clean, single-guitar recordings. Distortion, mixes and dense
  strumming lower accuracy.
- Meter detection is tuned on one recording; it falls back to the pulse tempo and the
  previous time signature when the bass pattern is unclear.
- Legato detection finds 35–90 % of hammer-ons/pull-offs/slides depending on the song (under
  10 % on two of six); bends, harmonics and
  let ring are not detected, only entered by hand.
- Durations are shown as values on a grid; ties are not modelled yet.
- The tab voice is a physical model (Karplus-Strong). It is realistic for plucked notes
  but not yet for strums or articulations.
