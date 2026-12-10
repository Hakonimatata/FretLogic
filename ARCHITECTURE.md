# FretLogic architecture

## Principles

- **The model is the truth.** Everything the user sees, hears and exports is derived from
  `fl::Project`: the tab editor, rhythm, PDF, MIDI and synthesised playback. The GUI never
  keeps its own copy of the musical state.
- **Measured time and musical time are separate.** Each `TabNote` has a quantised position
  (`startTick`, `durationTicks`, with PPQ = 960) and the measured performance time (`onsetS`,
  `durationS`). Changing the tempo, grid or downbeat re-quantises from the measurements, so
  nothing is lost.
- **User decisions win.** Notes the user has edited or added are kept when a section is
  re-analysed. Locked string and fret choices are constraints for the optimiser.
- **The engine has no GUI dependency.** `fl_engine` uses only the C++ standard library and
  small vendored libraries. It can be tested headless and reused later, for example by a CLI
  or a plugin.

## Layers (CMake targets)

```
fl_thirdparty   miniaudio (decode + WASAPI), miniz (ZIP), pocketfft (FFT)
      │
fl_engine       core · dsp · audio · analysis · guitar · tab · playback · audio_io · app      (no Qt)
      │
fl_io           project (.fretlogic, autosave) · export (PDF, MIDI)                         (QtCore/QtGui)
      │
FretLogic.exe   gui: Controller + widgets                                                    (QtWidgets)
```

### Engine modules (`src/`)

| Module | Contents |
|---|---|
| `core/` | Pitch helpers. `Tuning` and `Instrument`: string 1 is the highest string, frets are capo-relative, and the capo is part of the instrument. `TempoMap` is a list of beat times, so variable tempo is exact. Also `TimeSignature`, the note types and `Project`. `paths.h` handles UTF-8 path conversions for Windows. |
| `dsp/` | Kaiser-windowed polyphase resampler (long signals split over up to 16 threads, identical output), waveform peak pyramid, spectral-flux onset envelope (centred frames), tempo estimation (autocorrelation with a log-Gaussian prior, then a DP beat tracker), and WSOLA time-stretch. |
| `audio/` | Decoding of WAV, FLAC and MP3 from a file or from memory via miniaudio. 16-bit WAV writer. `clip_mix`: the unmuted audio clips summed at one rate (takes resampled), with 4 ms fades at clip edges. |
| `analysis/` | `BasicPitchModel` (ONNX Runtime C++ API, windowed inference with exact per-frame times) and the decoder, a port of Basic Pitch's note creation including inferred onsets and the "melodia" step. `note_cleanup` contains the guitar-specific fixes: merging re-onsets caused by other notes (unless the note's harmonic energy jumps or its model onset is strong, i.e. it was re-plucked, and never into a note that is itself an overtone), dropping weak notes without a model onset (except legato take-overs), splitting long notes at re-plucks, removing overtones at +12/+19/+24/+28/+31 semitones with polyphony-aware ratios, octave ambiguity as an alternative pitch, single-note mode, and confidence. `techniques` finds legato candidates (a single note after a note close in pitch that ends at its onset) and decides hammer-ons and pull-offs with `legatoScore`: a log-odds sum of the energy jump (new pitch after the onset against the old pitch before, Goertzel) and the source decay (the old pitch after against before: one string sounds one pitch, so legato silences it, a pluck on another string leaves it ringing), fitted on the two tuning songs. Slides additionally need Basic Pitch's contour (3 bins per semitone) to pass the frets in between. When no source ends within 50 ms of the onset (the model often ends the source of a pull-off early or lets it ring on), a *loose handover* takes the latest source within 3 semitones ending within ±0.25 s, which then needs legatoScore ≥ 0.8 and never becomes a slide (`TechniqueSettings::looseHandoverS`, `looseScoreMin`). `live` is the live transcriber for recording: Basic Pitch's offline windows run as soon as the take fills them (`BasicPitchModel::appendWindows`, identical activations), the newest window runs provisionally, and only the last few seconds are decoded, cleaned up and fingered again. `dynamics` measures how hard each note was played: the Goertzel energy of its own harmonics just after the onset, in dB relative to the loud notes of the same recording (90th percentile), mapped to `DetectedNote::velocity` and then `TabNote::velocity`. The decoder has an optional second pass for softly plucked notes (clear onset, weak frame activation; off by default, it did not win on the held-out songs). `pipeline` is split into `computeActivations` (model, envelope, 22 kHz audio; run once), `decodeAnalysis` (decode, then `decodeAnalysisFromRaw`: clean-up, techniques, dynamics, tempo), so parameter sweeps do not re-run the model and notes from another model can run through the same chain (`fl_bench --notes`). `guitar_model` is the optional second note model (`AnalysisSettings::noteModel`): xavriley's guitar CRNN (Kong et al.) exported to ONNX with its log-mel front end, run on 16 kHz audio in 10 s segments with 50 % overlap, and a port of its regression post-processing (sub-frame onsets and offsets). With it, `computeActivations` still runs Basic Pitch (its activations are evidence for techniques) and `decodeAnalysis` passes the guitar notes through `decodeAnalysisFromRaw` with `CleanupSettings::passthrough` (single-note mode keeps the rules). `confidence_model` gives every note one calibrated confidence: a logistic regression (fitted on the tuning songs, one per note model) on the model's confidence, Basic Pitch's onset and note activations at the note (`DetectedNote::bpOnset`/`bpFrame`, measured in `decodeAnalysisFromRaw`) and repetition support; `applyAnalysis` applies it after the repetition step, so the confidence colours, the filter and the review (F3) read as the probability that the note is right. `resynth` is analysis by synthesis: every note rendered alone through a guitar voice into a semitone spectrogram patch (with its overtones and decay), the recording explained as a sum of those patches with one gain per note (KL multiplicative updates, NMF with fixed time-varying templates); per note it reports the relative gain, the share of its patch's error it explains and the onset rise the other notes do not predict. It is measured in `fl_bench --resynth-csv` and not used by the app (it did not separate right from wrong notes well enough; see ideas/runde6-resultat.md). |
| `guitar/` | Candidate positions and chord shapes. `optimizeFingering` runs a Viterbi search over states (string/fret assignment × hand position) with configurable weights: hand travel in mm (urgency grows with shorter gaps), position shifts, stretch, fingers, neck height, open-string bonus, string jumps, ringing conflicts and a target position. Locked notes restrict the state space. Also alternative positions with cost deltas, and capo suggestions. `guessInstrument` ranks every preset tuning with the instrument's string count × capo 0–7 by the cost of the best fingering of the sounding pitches plus a small prior for standard tuning. The neck-height cost is counted from the capo. |
| `tab/` | Tempo choice and bar-1 anchoring; `beat_track`: the pulse of a free performance from the detected notes (DP over chains of note events, each step 1–4 beats, the beat length may drift step by step, held steps for fermatas keep the tempo); `meter`: time signature, tempo octave and bar 1 from bass accents, bass-pitch changes and harmonic novelty on that pulse (bar lengths of 2–8 pulses; the bar positions are a DP path that may hold or skip a pulse, so bar lines survive fermatas; flat bar-duration prior 1.7–5 s); quantisation, chord snapping (onsets within 45 ms share a tick, rolled chords with wide intervals up to 65 ms, slow upward rolls and a thumb leading the melody scaled to the piece's typical onset gap), melodic steps faster than the grid kept apart, beat-list subdivision/thinning for ÷2/×2 on variable maps, single-note overlap trimming, de-duplication. `rhythm` builds measures, note values (dotted and triplet), rests that do not cross beats, and beaming per beat. The editor and the PDF share it. `repetition` compares bars as sets of (pitch, 16th position); a new note whose bar has repetitions that lack it gets a lower confidence. `repeats` folds the printed tab: bars are compared by what prints (16th position, string, fret, technique), repeated blocks of up to 8 bars become repeat signs (each `PrintedBar` lists the song bars it plays) with "Nx" (greedy, largest saving first), a block whose last bar differs gets first and second endings, empty bars never fold, and an optional tolerance (1–2 notes) folds nearly alike bars and marks them ≈. `TabLayout` lays out the printed bars (`LayoutOptions::condenseRepeats`). |
| `playback/` | `tabToPerformance` and `humanize` (string detune with fret stretch, the attack pitch glide, strummed chords alternating down and up, timing looseness): string- and fret-aware performance notes; the pitch always comes from the instrument (bends add semitones, natural harmonics sound at the node's pitch, let ring sustains, legato notes are softer). String choking: a new note on a string cuts the previous one. The `GuitarVoice` interface with `SampledGuitar` (a minimal SoundFont 2 reader: presets, zones, loops, tuning, volume envelope, low-pass; plays the GM guitars of GeneralUser GS, `voices.h` lists them before the synth) and `KarplusStrongGuitar`: two polarisations, frequency-dependent loss, pick position, release damping and body resonances. Profiles are steel acoustic, clean electric, nylon and mellow archtop. `ToneSettings` (`sound.h`) shape it: tone (round ... bright), attack (finger flesh ... pick, a blend of a soft triangle and noise plus a transient), body, sustain, per-note variation (every pluck differs a little in pick position, tuning, brightness and level, seeded by the note so a render is reproducible, like round-robin samples) and how much velocity changes loudness and brightness. `applyReverb` is Freeverb (public domain): 8 comb + 4 all-pass filters per channel, stereo spread, pre-delay; the tab track becomes stereo. `Transport` mixes immutable track buffers (original, tab, metronome) with gain, mute, solo, loop and seek, a count-in played before the song (`playWithCountIn`, the position held until the clicks end), free run past the end while recording, plus a one-shot preview buffer (`playPreview`: a note auditioned from the piano roll, heard whether or not playback runs). Metronome. `voices` lists the guitars (sampled first, then the synth) and levels each one to the same loudness: `voiceLoudnessDb` measures a reference phrase (single notes over the neck and strummed chords) with K-weighting and a gated mean, as LUFS does, and every catalogue entry carries the gain that brings it to about −22 dB on that scale. |
| `audio_io/` | `AudioOutput`: a miniaudio device (WASAPI, then DirectSound, then WinMM), float stereo at the device rate with a 10 ms period. The callback only calls `Transport::render`; the transport lock is held for microseconds. Reports the audible position with latency compensation. `AudioInput`: capture from any input device at its native rate, mono (mix, left or right channel for an audio interface), into chunked storage that the GUI and the live transcriber read from other threads; a peak meter. |
| `app/` | `clips`: audio clips on lanes (split, cut a range, trim inside the source, move, mute, gain up to +24 dB, normalize to a −1 dBFS peak; a recorded take as a layer or over a lane: the armed one). A project plays its whole main recording as one implicit clip until the first clip edit. `EditHistory`: undo and redo using full project snapshots, limit 200, with a clean marker. `editing`: every edit operation as a pure function `f(Project&, …)` that throws `EditError` on invalid requests. This is the only place notes are mutated. Also the confidence filter (`isVisible`/`visibleNotes`: what is shown, played and exported), techniques, and tempo mode (`makeTempoConstant`, `followPerformanceTempo`, `scaleTempo`). |
| `bench/` (in `fl_io`) | `loadReference` and `scoreTab`: time-free alignment (Needleman–Wunsch over event pitch sets) of a generated tab with a hand-made reference; note P/R/F1, string/fret agreement, legato P/R. Used by `tools/fl_bench` and the benchmark test. |

### I/O (`fl_io`)

- `project_file`: the `.fretlogic` format. It is a ZIP containing `manifest.json` (format,
  `formatVersion`, app version, timestamps), `project.json` and optionally
  `audio/<name>` (stored without compression). Writing goes through `QSaveFile`, so it is
  atomic and the old file survives a failed save. Reading validates every field, including
  that pitch agrees with string and fret. It also runs the `migrate()` chain and refuses
  newer formats with a clear message. External audio is stored with a path relative to the
  project, the last absolute path and a SHA-256 hash; a changed file is detected on open.
- `autosave`: a per-session snapshot in `%LOCALAPPDATA%/FretLogic/autosave` with a small
  JSON sidecar. At startup, files from other sessions are offered for recovery.
- `tab_layout`: `TabLayout` lays out systems justified to the A4 page width (in mm) and
  paginates, then paints a page with any `QPainter`: TAB clef, time signature, fret numbers
  knocked out of the staff lines, stems, beams, flags, dots, tuplets and rests from
  `tab/rhythm`, and technique symbols (h/p slurs, slides, bend arrows, `<12>`, let ring).
  It also maps notes and musical positions to page coordinates and back (`noteBoxes`,
  `position`, `hit`) for the page view. `LayoutOptions` also sets `barsPerRow` (0 = justified flowing rows, else exactly N bars per row, a short last row scaled by its share), `rhythm` (off: no stems, beams, flags or rests, and rows sit closer) and `markRepeats` (`repeatMarks()`: runs of bars per system that are the first pass of a repeat, "×N", or a later pass of it, "=" or "≈", computed with the same folding as `condenseRepeats`). With condensed repeats, `printedTicks()` maps a song position onto the printed bar it plays (`PrintedBar::plays` lists the song bars each printed bar stands for), so the page playhead goes over a repeated passage again on each pass.
- `pdf_export`: a `QPdfWriter` that paints `TabLayout` pages, so the PDF is identical to the
  page view.
- `midi_export`: an SMF format 1 file. Track 0 holds the tempo map (one tempo event per beat
  interval, so variable tempo survives) and the time signature. Track 1 holds the guitar
  with channel = string − 1.

### GUI (`src/gui`)

`Controller` owns the session: project, history, selection, clipboard, audio buffers,
`Transport` and `AudioOutput`, autosave and recent files. Widgets read
`controller.project()` and change it only through `controller.edit(label, fn)`. That
call snapshots the project for undo, catches `EditError` and shows it in the status bar,
then emits `projectChanged`.

Audio reaches the transport through `scheduleMix`: the clips are mixed once for the waveform (peaks at the source rate) and once for playback from sources already converted to the output rate (`outSources_`, converted once per take and kept), so an edit to the clips remixes without resampling again. While anything audio is busy (`audioLoading()`: load, lane, mix or stretch) the play button shows a loading ring; Play then waits (`playWhenReady_`) and starts when the audio is in. A new project resets the listening state (mutes, solos, source, loop) and drops the busy keys and stretches of the old session; a watchdog restarts the output device if Windows stopped it, and rebuilds the transport on a new device rate.

Background work runs on `Workers` threads; the results are posted back with queued
invocations. Generation counters discard stale results. The background jobs are:

- audio decoding, peaks and resampling to the device rate;
- Basic Pitch analysis, with progress and cancel;
- tab rendering, re-run 140 ms after the last edit;
- time-stretching of the original.

`TimelineModel` is a shared time axis (pixels per second and scroll). The waveform and the
tab editor are both time-proportional, so the tab lines up with the audio. Notes are drawn
at their quantised musical position.

Widgets: `WaveformView` (ruler, waveform, loop dragging, playhead scrubbing, clip menu with Clip Gain), `TabPane`
(editor toolbar plus a stack of `TabView`, the time-proportional editor, and `PageView`, A4
pages through `TabLayout` with the options in `PageLayoutSettings` (QSettings `layout/*`, shared with the PDF dialog and edited from the page toolbar's *Layout* menu); both share one `TabEditor` with caret, selection, keyboard
commands and context menu, and `PianoRollView`, notes as bars on pitch rows over the same time axis: notes entered or moved there go through `addPitchNote`/`movePitchNotes`/`setNoteSpan`, stay unlocked and the fingering optimiser places them),
`ProjectPanel`, `TempoPanel`, `Inspector` and `TransportBar` (a compact bar above the waveform and the window's only button row: `addWindowButtons` puts the panel, follow, undo/redo and Export buttons in it; it turns compact, icons only, when the row does not fit). `TabPane::zoomIn/zoomOut/fit` zoom the shared `TimelineModel` or the page, depending on the view; its note tools are hidden without a selection. All of them live in
dockable panels in `MainWindow`. `SoundDialog` (non-modal, from "Sound…" in the transport
bar) edits the playback sound: guitar profile, tone presets and sliders, and the reverb;
the controller stores it in QSettings and re-renders the tab track 350 ms after the last
change. The theme is a Fusion palette plus one style sheet, and the icons are drawn with
QPainter. An application-wide `WheelGuard` (theme.cpp) stops the mouse wheel from changing
combo boxes, spin boxes and sliders that do not have keyboard focus, so scrolling a panel
never changes a setting by accident. `Recorder` (owned by the controller) records straight into the timeline: the armed lane (or a new one), a count-in from the playhead (`Transport::playWithCountIn`, then free run so a take can pass the song's end), the take's min/max blocks for the growing clip in `WaveformView` and a worker thread running `LiveTranscriber` whose notes `TabView` and `PageView` draw in red outlines. The input and output are two devices: when the song starts moving the recorder notes input samples read against the transport position a few times (plus both devices' latency) and takes the median as the take's start. On stop the take is trimmed there, saved as a WAV in Documents/FretLogic/Recordings and added with `Controller::addRecordedTake` as one undoable edit (`addTakeClip` with `TakeMode::Overwrite` on the lane); with *Analyze afterwards* the clip is analysed once it is mixed in. Its settings (device, channel, boost, count-in, play along) sit in the record button's menu in `TransportBar` and in QSettings.

## Data flow

```
audio file ──decode──▶ AudioData ──mono──▶ WaveformPeaks (display + analysis input)
                              └─resample─▶ TrackBuffer "original" (device rate) ─WSOLA (speed≠1)─┐
analysis: mono ─▶ 22.05 kHz ─▶ Basic Pitch ─▶ activations ─▶ decode ─▶ cleanup ─▶ techniques ─▶ DetectedNote[]
          (Guitar note model: mono ─▶ 16 kHz ─▶ guitar CRNN ─▶ notes ─▶ (no cleanup) ─▶ techniques)
          onset envelope ─▶ tempo ─▶ notes ─▶ pulse (beat_track) ─▶ meter ─▶ TempoMap              │
applyAnalysis: DetectedNote[] + TempoMap ─quantise─▶ TabNote[] ─Viterbi─▶ string/fret              │
Project ─tabToPerformance─▶ PerformanceNote[] ─KS voice─▶ TrackBuffer "tab" ──┐                    │
TempoMap ─▶ metronome TrackBuffer ────────────────────────────────────────────┼─▶ Transport ◀──────┘
                                                                              └─▶ AudioOutput (WASAPI)
Project ─▶ rhythm/measures ─▶ TabView; TabLayout ─▶ PageView, PDF        Project ─▶ JSON/ZIP (.fretlogic), MIDI
```

## Extension points

- **Polyphony and source separation.** `AnalysisMode::Polyphonic` already keeps chords
  and the optimiser handles chord shapes. A separation stage can be inserted in
  `analyzeRecording` before inference; the request already carries the full mono signal
  and a section range.
- **Per-string samples.** `SampledGuitar` (`playback/soundfont.h`) plays General MIDI presets of an SF2 bank, the same
  sample for every string. `renderNote` receives string, fret, pitch, velocity and articulation, so a
  bank with per-string zones (or round-robin layers) can be added without touching the
  engine.
- **Live mode.** `AudioOutput` is one miniaudio device. A capture device plus a streaming
  pitch tracker can feed `DetectedNote`s into the same quantise-and-optimise path.
- **New formats.** Exporters take a `const Project&`. Project format changes bump
  `kProjectFormatVersion` and add a `migrate()` case.
