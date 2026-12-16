# Development

## Toolchain

Everything is installed in user space under `.toolchain/`. No administrator rights and
no Visual Studio are needed.

```bash
tools/setup_toolchain.sh   # Qt 6.10.2 (mingw_64: qtbase), MinGW 13.1, CMake, Ninja via aqtinstall; ONNX Runtime 1.32.0 (NuGet)
source tools/env.sh        # PATH + CMAKE_PREFIX_PATH for this shell
sh tools/fetch_guitar_model.sh  # optional: the Guitar note model (99 MB, uv) into resources/models/
sh tools/fetch_soundfont.sh     # optional: the sampled guitars (GeneralUser GS, 32 MB, SHA-256 checked) into resources/soundfonts/
sh tools/fetch_soundfont_ichiyanagi.sh  # optional: the Ichiyanagi nylon guitar (22 MB, CC BY-NC 4.0, SHA-256 checked)
```

Requirements: Git Bash and [uv](https://docs.astral.sh/uv/). `uvx` runs aqtinstall.

Why MinGW and not MSVC: the machine this was set up on has no MSVC Build Tools, and
installing them needs admin rights. The CMake project is compiler-agnostic. To build
with MSVC instead, install Qt `win64_msvc2022_64`, open a *Developer Command Prompt* and
run the same CMake commands. On MSVC, ONNX Runtime links through `onnxruntime.lib`
automatically.

## Build and test

```bash
source tools/env.sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
(cd build && ./fl_tests.exe)                 # all tests
(cd build && ./fl_tests.exe "[pipeline]*")   # filter by name, see --help
build/FretLogic.exe
```

CMake options:

| Option | Default | Meaning |
|---|---|---|
| `FRETLOGIC_BUILD_TESTS` | ON | Build `fl_tests`. |
| `FRETLOGIC_BUILD_APP` | ON | Build the GUI. With OFF, only the engine, I/O and tests are built. |

The post-build steps copy `onnxruntime.dll`, `models/` and `soundfonts/` next to the executables.

## Tests

`tests/` uses Catch2 v3 (amalgamated, vendored). `tests/main.cpp` creates a
`QGuiApplication` for the PDF tests.

| File | Covers |
|---|---|
| `test_pitch`, `test_instrument`, `test_timing` | Pitch maths, note names, tunings, capo, positions, chord shapes, tempo maps (constant, variable, extrapolation), time signatures. |
| `test_dsp` | Resampler (length, level, anti-aliasing), peak pyramid against brute force, onset envelope timing, audio file round trip and errors, WSOLA (pitch kept, length scaled, cancel). |
| `test_synth` | Karplus-Strong tuning within 12 cents on every string and profile, decay and release, tab-to-performance timing, string choking, metronome accents; tone settings (variation 0 is deterministic, tone and dynamics change the sound); reverb (stereo, dry when off, a tail). |
| `test_guitar_model` | Guitar-model post-processing on synthetic rolls (sub-frame onset, offset peak, a re-pluck cutting a ringing note, an onset below threshold); the note model setting round-trips through the project file; new projects default to the Guitar model (Basic Pitch when the file is missing); a missing model is a clear error. `[guitar-model]` (skipped without the model file): plucked notes are found across the 10 s segment joins. |
| `test_live` | Live transcription: the windows computed while recording give the same Basic Pitch activations as the offline analysis (48 kHz input resampled in pieces); a played note shows within half a second; old notes are frozen in a long take. |
| `test_round4` | Legato score (energy jump, source decay, semitones, the decay floor); confidence lowered for notes the repetitions of their bar lack; tuning and capo detection (standard for an open-position piece, a lowered tuning for a low D). |
| `test_dynamics` | Played dynamics: notes rendered loud, medium and soft get velocities in that order with a clear spread, including a soft inner voice under a loud bass. |
| `test_transport` | Mixing, mute and solo, gain, end of track, seek clamping, loop wrap and stop. A recording's count-in (clicks first with the position held, then the song in the same buffer) and free run past the end; removing a track keeps its volume, mute and solo. |
| `test_basic_pitch` | Model load, frame timing, silence, single plucked notes (pitch and onset within 35 ms), cancel, clean-up of re-onsets and overtones. |
| `test_tempo` | Click tracks at 72–140 BPM (tempo and beat phase), eighth-note subdivisions, tempo from onsets, beat fitting and bar-1 anchoring. |
| `test_fingering` | Correct pitches, first-position scale, compact high melody, near-position preset, chord shapes, locked notes, infeasibility, alternatives, capo ranking. |
| `test_quantize` | Grid snapping, quantisation with measured times kept, single-note trimming and de-duplication, re-quantisation, note values, measures, rests and beaming. |
| `test_editing` | Every edit operation, chord string conflicts, capo and tuning changes keeping pitch, tempo and grid changes, paste, undo and redo semantics and limit. |
| `test_project_file` | Lossless JSON round trip; external audio with non-ASCII paths, including moving the project folder; embedded audio; damaged, foreign, incomplete, newer-version and inconsistent files; atomic overwrite; autosave and recovery. |
| `test_export` | MIDI structure (chunks, tracks, PPQ, channels per string); PDF pagination and bar ranges. |
| `test_round1` | Energy continuity (legato vs re-pluck) and contour glides on synthetic signals; techniques (set, toggle, direction, playback of bend/let ring); confidence filter; chord snapping; beat subdivision/thinning; constant vs variable tempo and ÷2/×2; project-file round trip of the new fields; benchmark parsing and scoring; page layout positions/hits/painting. `[benchmark]`: the full analysis on `benchmark/army_dreamers` must reach note F1 ≥ 0.84, string/fret ≥ 0.93 and detect 3/4 at ~66 BPM with bar 1 on the first note (skipped without the media). |
| `test_detection` | Meter (waltz pulse → 3/4 at half tempo, 4/4 with a pickup, no decision without an accent pattern, applied by `applyAnalysis` and kept by "follow the performance"); clean-up rules (strong re-plucks kept, weak onset-less notes dropped but legato take-overs kept, overtones do not swallow re-plucks); rolled chords vs fast runs; fast melodic steps and legato notes kept off their source's grid position. |
| `test_rubato` | Free timing: the note-driven pulse tracker follows a ritardando and holds a fermata without losing the tempo after it; bar lines stay on the bass after an extra (held) pulse; slow rolled chords share one position while a fast p-i-m-a pattern stays in sequence; written rhythm in a reference is loaded and scored. `[benchmark]`: `benchmark/loneliness` must reach note F1 ≥ 0.80, string/fret ≥ 0.93, rhythm ≥ 0.72, 4/4 with bar 1 on the first chord. `[benchmark]` held-out songs: Fireflies, Sadness and Sorrow, 21 Guns and The Odyssey must keep their note F1 and string/fret (skipped without the media). Hidden `[guitar-model][benchmark]` (about 5 minutes, run with `fl_tests "[guitar-model]"`): the guitar model must keep its scores on all six songs. |
| `test_round5` | Chord fallback (an unplayable chord drops its least confident note, which is hidden at a 0.2 filter; playable chords never drop notes); hidden notes do not move visible ones; playability (same string, too many fingers, stretch, fast jump, legato onto another string); the tuning and capo suggestion (capo 3); notes from repeated bars (a note one of four repetitions lacks is suggested only when the audio has it). |
| `test_sound` | The SoundFont reader on a generated one-sample bank (presets, zones, loop, envelope); the sampled guitar plays in tune, loops past the sample end with the zone's decay, releases, and follows detune; a missing preset gives no voice (the app falls back to the synth); GeneralUser GS guitars are in tune (skipped without the file); humanize: strum order and spread, alternating down and up strokes, pinches stay together, fixed string detune with fret stretch; the attack pitch glide settles.; every voice in the catalogue plays the reference phrase within 1 dB of the others (K-weighted loudness). |
| `test_clips` | Audio clips: the implicit whole-recording clip; split, cut a range, trim inside the source, move across lanes, delete (stays deleted), mute and gain; a take as a layer (new lane) or over lane 0 (overwrite), a take on an armed lane (replaces only that lane's range; a new lane at the lane count), and a take that began before 0 s; the mix (layers add, resampled takes, muted clips, cut ranges silent with fades, stereo); takes and clips round-trip through the project file. |
| `test_round6` | Analysis by synthesis: the semitone spectrogram puts a tone in its semitone; on a phrase rendered with the synth, the fit keeps the played notes (relative gain about 1), gives a false note and the octave overtone of a played note nothing, and wants a missing candidate note; combined confidence rises with model evidence and repetition support and leaves unmeasured notes alone; model evidence is read from the activations at the note. |
| `test_round7` | A pull-off with no new attack whose source the note model ended 0.2 s early is found by the loose handover (and not without it); a plucked note while its neighbour rings is not legato; clip gain up to +24 dB and reset; piano-roll editing: a note added by pitch gets a valid, unlocked position (a chord uses three strings, an unplayable pitch is refused), moving by pitch transposes, re-fingers and unlocks (an out-of-range move changes nothing), resizing sets start and length. |
| `test_midi_import` | SMF parsing (format 0/1, PPQ scaling, running status, note-on velocity 0, tempo changes, time signature, track names, programs, drums, truncated files); import: replace with the file's tempo, add at a tick keeping the project tempo, octave folding or leaving out, chord thinning to six strings, merged doubles, and a round trip through FretLogic's MIDI export keeping strings and frets. |
| `test_round8` | Duplicating notes (same pitch keeps string/fret and is sorted; a copy at a new pitch is unlocked and fingered; out of range is refused); the Duplicate offset (whole beats, whole bars for a bar or more, measured from the first note's beat, in 3/4); tap tempo from the median interval (one late tap does not pull it). |
| `test_round9` | The Release control: a short release damps the synth's ring after note-off, a long one lets it ring, the held part is unchanged; the same on the sampled guitars (skipped without the SoundFont); the reverb's decay time grows with room size and is 0 when off; the impulse response starts with the dry click and stays silent until the pre-delay. |
| `test_round10` | Attack: the shape (a soft finger rises over 25 ms and is held back, a pick snaps +6 dB, both settle by 300 ms); on every voice Attack 1 is over 6 dB louder than Attack 0 in the first 30 ms while the held part stays within 2 dB; Sustain x0.5 against x1.6 on the sampled guitars is over 10 dB apart at 1.3-1.55 s with the attack untouched; the sustain tilt halves a measured 12 dB/s decay at x2 and never makes a steady tone grow; sampled notes start within 8 ms of the pluck on every key; `setNoteSpans` resizes 40 notes in one step (fingering valid, a left-edge resize keeps the end, unknown ids and zero lengths refused); the mixer level meter (per track after gain, reset on read, 0 for a track another solo silences). |
| `test_round11` | Lanes as channels: lane settings default, drop trailing defaults and round-trip through the project file with each note's `sourceLane` (old files: no lanes, lane -1); lane volume and mute reach the mix (also for the implicit recording clip); analysis scopes (the mix leaves out reference and muted lanes, a lane or clip is heard alone at full volume, a split clip covers only its part, muted clips never); a lane analysis adds tagged notes, keeps the tempo and the mix notes, replaces its own notes on a second run, and a mix analysis keeps the notes of a reference lane but replaces those of a lane it listened to. |
| `test_round12` | Clips never overlap on a lane: a moved clip stops flush against its neighbour or jumps past it, other lanes do not block, small gaps are skipped, trims stop at the neighbour. |
| `test_round13` | Removing a slide always works (also when the note before it no longer fits or is gone; the key on the note a slide starts from removes it; hidden notes do not block; a mixed selection adds where missing); repeated bars in the printed tab (folding with repeat signs and "3x", first and second endings, only exactly alike bars, never empty bars, a tolerance that marks nearly alike bars, the page layout counts song and printed bars); Quick legato (each note lasts until the next distinct start, the last ones keep theirs, nothing to do is an error); the page layout's bars per row (exactly N per row), rhythm off (rows closer together), the playhead in condensed repeats (a later pass maps onto the printed bar) and the repeat marks (a source "×2" and the repeat of its bars). Hidden `[.repeats]`: how much the reference tabs and an analysed project (`FL_PROBE_PROJECT=file`) fold. |
| `test_effects` | The clean effects: all off is the dry guitar on both sides and the old reverb exactly; the stereo reverb equals the mono one for a mono input; tremolo dips to 1 - depth four times a second at 4 Hz; vibrato swings a 440 Hz tone by the set cents (+-30) around 440 Hz with no change in length; chorus makes the sides differ and keeps the level within 3 dB; delay echoes left at the set time, then right, each quieter, and follows the tempo (1/8 at 120 bpm = 250 ms); phaser changes noise, keeps it within 6 dB and sweeps the sides apart; every preset is finite and audible. The Ichiyanagi voices are in the catalogue when their SoundFont is, and (if installed) play at the common loudness within 1 dB. |
| `test_round18` | Flags (1 is bar 1 and moves with the downbeat, new flags take the lowest free number, a flag at the same time is reused, moving, renaming and removing, every number taken is refused, flags survive save and load); the delay modes (mono echoes on both sides at once, ping-pong left then right, stereo offset puts the right side the offset later, tape stays near the time, gets darker and stays finite) and the Tone knob darkening the repeats; the amplitude envelope (the defaults change nothing, attack, hold, decay and sustain shape the level, a slow attack takes the pluck out of a rendered note); every sound setting round-trips through its key and the parts stay apart; sound and effect-chain presets as JSON (an effect preset leaves the guitar alone); the video renderer (the playhead moves, sounding notes are lit, the lines scroll) and a short MP4 with sound written with Windows' encoders, and a cancel that leaves no file. |
| `test_round19` | A part of the tab rendered alone (the quick render from the playhead) sounds as the same part of the whole song, from the dry guitar or from the notes around it, with no effect and with every effect on (the LFOs keep the song's time; under 2 and 3 % RMS difference), exactly so at the very start, silent past the end; the part is laid into the track with short crossfades and makes it longer when needed. Hidden `[.render-timing]`: where a tab render spends its time on the Army Dreamers project (performance, voice, reverb, every effect, each effect alone, a 6 s window). |
| `test_accent` | The accent colour per theme: every theme offers ten hues with its own accent marked once; the theme's own accent (or none) keeps its hand-tuned shades; every offered accent reaches 3:1 against the editor and the panels and its text 4.5:1 (WCAG; a theme's own text colour is kept); a new accent brings lighter hover, darker pressed, its soft fill, the playing-note wash and, in light themes, the slider handle, and nothing else changes; the contrast ratio itself. |
| `test_round20` | Ctrl+Left/Right in the tab (`stepNotes`): one grid step each way with the seconds following; a note off the grid snaps to the next line in that direction (eighths and triplets); a selection moves from its first note and keeps its distances; nothing moves past the start, and a step onto another note's start on the same string is refused with nothing changed (moving both together, or onto another string, is fine). |
| `test_round21` | A take recorded round a loop: one clip per pass at the loop's start (pass 1 on the target lane, later passes on new lanes named "Pass N", one take), the last full pass heard and the others muted, a short last part dropped, a take stopped in its first pass. Warp markers: added where the audio is (nothing moves), the middle of three dragged (one side squeezed, the other stretched, outside unchanged, the map and its inverse agree), kept between neighbours and within 4× speed, the last one shifting the rest, remove and clear; splitting, trimming and cutting a warped clip keep the map; the notes from the clip's lane follow (onset and ticks) and the others stay; the mix puts a burst at its marker's new time with its pitch kept (1 kHz still); markers round-trip through the project file. Lane switches: muting several lanes in one go (only changes counted), the only lane heard counts as soloed, solo mutes the others and soloing again hears every lane, a muted lane can take the solo, names and volumes survive. Clips: duplicate lands right after the clip (or after what follows it) with the same audio, gain and warp map; paste goes to the first free place from the playhead, lands where asked on an empty lane, and skips a gap that is too small; the implicit clip of an untouched recording can be duplicated. Shift+drag where notes meet: the notes ending and starting at a tick (a one-tick gap is not a meeting point; a selection limits them), the spans when the point moves earlier or later (chord notes too, clamped so every note keeps the shortest length), nothing when it does not move, the ends kept once applied. |
| `test_compact` | Compact repeats and alike notes: a 16-bar passage played twice with a new 2-bar ending folds whole (14 + 2 + 2 printed); the longest passage wins over small repeats inside it; a single bar never folds alone; a section that comes back later is written out, marked (`sameAs`, `sectionMarks`) or referred to (one bar, the playhead goes across it); a nearly alike bar is found (`nearlyAlikeBars`, the page's tag), made alike (`makeBarLike`, a ringing note shortened) and then folds; Select Alike (`findAlike`) finds a pattern only at the same place in the bar, `sameRole` gives the same note in each place, and a slide on the places goes on the 3s only, also when two places follow each other. |
| `test_sf2_modulators` | SoundFont modulators: velocity and key sources, negative and bipolar sources, the concave, convex and switch curves, an amount source, "no controller" doing nothing, a controller at its default; the modulation envelope sweeps the filter from base + amount down to its sustain, and velocity opens it. With GeneralUser GS: the steel zones sit at 495 Hz, yet a pluck has over 15 dB more energy above 3 kHz than with the filter stuck there (E3, E4, B4); the 12-string is about as bright as the nylon guitar; the treble falls as the note rings. With Ichiyanagi: E2 has two layers and the knock's 1 kHz filter no longer darkens the string (within 6 dB of the string alone). |
| `test_pipeline` | End to end. A two-bar phrase repeated twice is rendered with the KS voice at 100 BPM, then transcribed, quantised and fingered. The test requires at least 90 % recall and 85 % precision, onset error under 25 ms, BPM within 3 %, at least 85 % correct rhythm and string/fret, plus section re-analysis. Current result: 24/24, 24/24, 24/24, 99.8 BPM, about 6 ms. |

GUI smoke test (developer options, hidden from `--help`). It imports, analyses, saves,
exports a PDF, plays 1.5 s, takes screenshots of the window (`out.png`, and the Page view on
white paper as `out_page.png`) and quits:

```bash
build/FretLogic.exe --smoke-import some.wav --smoke-analyze \
    --smoke-save out.fretlogic --smoke-pdf out.pdf --smoke-screenshot out.png --smoke-log out.txt
```

`--smoke-layer take.wav` (with `--smoke-import`) also puts the WAV on a new lane from 2 s,
trims it to 6 s and splits the recording at 6 s before the screenshot: a check of the
clip lanes. `--smoke-sound-dialog out.png` opens the sound panel and screenshots the window and the panel (`out_side.png`, the sound modules); with a project argument it opens it and selects a note first. With `--smoke-log log.txt` it first drags knobs and the envelope with mouse events (the decay point down for the sustain level, the attack point right, the decay curve, the A value box and the release point; `out_envelope.png`), double-clicks the envelope back to its defaults, double-clicks a knob back to its default, toggles the reverb power, shows the Chorus pedal and switches it on with real clicks (`out_effects.png`, the Effects module) and loads the Dream preset (your sound settings are restored), and slides the sound panel out and in, logging frames per slide, the longest gap between frames and the set-up time (the picture of the window and of the panel); with `--smoke-theme Daylight` it switches the theme first (`out_fade.png` mid-fade) and puts your saved theme back. `--smoke-view piano --smoke-screenshot out.png project.fretlogic` opens a project in one editor view (`timeline`, `page` or `piano`), screenshots it and quits. With `--smoke-log log.txt` and the piano view it first sends real mouse events: a Ctrl+drag rectangle (screenshot `out_drag.png` mid-drag), a second Ctrl+drag replacing the selection, Ctrl+Shift+drag adding, Ctrl+D and undo, a Shift+drag copy of a note, a drag of flag 1 (bar 1) in the waveform ruler, Alt+wheel velocity, key zoom, expand, a right-click delete, a Shift+right-click mute (`out_muted.png`) and an edge drag that lengthens every selected note; the log lists what happened. `--smoke-view perf --smoke-log log.txt project.fretlogic` selects every note in the piano roll and times a drag of all of them (each mouse move followed by a repaint, as on screen), the release, the same for an edge resize, undo, and a full and a 24 px strip repaint (a playback tick) of each view. `--smoke-view lanes --smoke-layer ref.wav --smoke-screenshot out.png --smoke-log log.txt project.fretlogic` imports `ref.wav` as a reference lane, sets it to -6 dB, analyses 10-20 s of that lane only and screenshots the timeline there; the log lists the lanes, the mix scope, the button label and the notes per lane before and after (the project is not saved). `--smoke-view toolbar --smoke-screenshot out.png --smoke-log log.txt project.fretlogic` checks the button rows: the main toolbar is gone and Export and Undo sit in the project bar, the editor bar shows its hint and no note tools without a selection (`out.png`), Ctrl+L then changes nothing, a real click on a note brings the note tools in without moving the buttons to their left (`out_selected.png`), Quick legato works on Ctrl+A, and in a 1280 px window the project bar fits in its compact form (`out_narrow.png`). `--smoke-view panels --smoke-screenshot out.png --smoke-log log.txt project.fretlogic` rests a simulated mouse on the window's right edge and logs whether the sound panel slid in (frames, longest gap, its size, whether the content fits without a scroll bar, that the editor did not move; `out.png`, the modules alone as `out_modules.png`), that it slides out when the mouse leaves, that opened by the button it stays with the mouse elsewhere (`out_slide.png` mid-slide) and Esc closes it, that a cursor put straight on the window's last pixel column (no enter event) opens it and Esc there does not reopen it at once (`out_edgebar.png`, the resting bar), clicks each settings button in the project bar and logs whether its popup shows and the button lights (`out_tuning.png`, `out_transcription.png` with *Advanced* open, so the popup grows; the transcription settings come from the arrow beside Analyze and must open under the Analyze button), checks that the note bar under the editor keeps its height when a note is clicked (`out_notebar.png`), clicks its Positions button and logs the positions drawn in the timeline (`out_positions.png`, `out_positions_hover.png`), clicks one and checks the note moved there (then undo), counts them in the page view (`out_positions_page.png`) and checks Esc and A, drags a clip along its lane (the thin "+" row appears) and holds it over that row (`out_newlane.png`, the row grows into a lane) before dropping it back (no edit), and last adds two notes to a new empty project in the piano roll and logs the top visible pitch before and after (it must not jump), then draws as in FL Studio: a drag right after the click moves the new note and keeps the last length (`out_drawdrag.png` before the release: the note itself under the mouse), Shift+drag on empty space starts the note at one grid step and stretches it to the mouse, and a right-click on empty space clears the selection without deleting. `--smoke-view round19 --smoke-screenshot out.png --smoke-log log.txt project.fretlogic` times sound changes: an effect and a tone change (when the part from the playhead is heard and when the whole song is ready) and a knob turned for a second (how soon and how often it is heard); then checks that the page view keeps its scroll position when you switch to another view and back (also with a note selected by a real click), screenshots the page on its desk in the dark and on white paper (`out_page.png`, `out_paper.png`) and lists the preset save and delete buttons (`out_presets.png`). Your sound and paper setting are put back. `--smoke-view round20 --smoke-screenshot out.png --smoke-log log.txt` opens a new project and with real mouse and key events: double-clicks a note into the Timeline (one grid step long), + makes it an eighth, a second double-click gets an eighth too, . dots it, a digit at the caret adds a dotted eighth; then a click on the first note and Ctrl+Right (the next grid line), Ctrl+Left twice, Alt+Right and plain Right (still the next note); in the Page view a digit adds a dotted eighth and Ctrl+Right/Left snaps it from off the grid (`out.png` the page, `out_timeline.png`). The project is not saved; RESULT ok or FAILED in the log. `--smoke-view compact --smoke-screenshot out.png --smoke-log log.txt` builds a 36-bar song in a new project (a 16-bar passage twice with a new 2-bar ending, one bar of the second pass with an extra note, bars 1-4 again at the end, a 2-3 hammer-on in three bars) and with real mouse events: clicks the page view's Compact button, hovers the ≈ tag over bar 22 (`out_tag.png`), clicks it and chooses *Make Bar 22 Like Bar 6* (the passage then folds: 36 bars, 22 printed, bars 33-36 marked "= bars 1-4"; `out.png`), opens the *Layout* panel with a real click and clicks its *Point back to it* card (the panel stays open, `out_layout.png`; 19 printed, `out_refer.png`), then *Print it in full* (no label), then clicks the 2 and Shift+clicks the 3, turns on *Highlight Alike* (4 notes outlined), runs *Select Alike* (6 notes), presses / (the three 3s slide, the 2s stay plain) and 4 (every 3 becomes a 4), and undoes it in one step. Your page layout is put back; RESULT ok or FAILED in the log. `--smoke-view round21 --smoke-screenshot out.png --smoke-log log.txt` records from a simulated input in a new project: (1) with no range in the Page view, checks that the page reaches the take and the live notes sit in their own places, not piled up (`out_page.png`), and that the page shrinks back after; (2) with a range at 2-6 s, the loop on and the playhead at 0.5 s, checks the take starts at the range and the playhead runs in it, waits for three passes, checks the live notes are in the range and in view in the piano roll (`out_roll.png`), stops and checks three passes on three lanes with one heard and one undo step, the faded notes, the "Transcribing" band over the heard pass (`out_transcribing.png`) and that the faded notes go when the notes come; (3) with the loop off, checks the take stops by itself at the range's end (2.00-5.00 s); (4) puts three warp markers on that take with real double-clicks, drags the middle one with Alt (`out_warp.png`, the speeds on each side), checks it moved and kept its audio, the undo text, a double-click removing a marker and undo. Your record settings are put back; RESULT ok or FAILED in the log, exit code 1 on failure. `--smoke-view lanemute --smoke-screenshot out.png --smoke-log log.txt` builds three lanes from a simulated take in a new project and with real mouse events: clicks lane 2's green switch (muted, "Mute lane"), clicks it again, drags from lane 1's switch over lanes 2 and 3 (`out_drag.png` mid-drag: nothing changed yet, only shown; on release all three muted, "Mute 3 lanes", one undo), right-clicks lane 3's switch (soloed, `out.png`) and Ctrl+clicks it (every lane heard). A click in the waveform ruler puts the playhead on the project grid, with Alt where the mouse is. Then, zoomed in, a double-click adds a warp marker and the zoom and scroll must stay the same after the re-mix; a click selects lane 2's clip and Edit › Copy, Duplicate (right after it) and Paste (the playhead at 1 s: after the two clips there) are triggered (`out_clips.png`), undone in two steps. RESULT ok or FAILED in the log, exit code 1 on failure. `--smoke-view junction --smoke-screenshot out.png --smoke-log log.txt` adds two notes in a new project's piano roll, one ending on beat 3 and one starting there; with real mouse events Shift over the edge between them shows the split cursor, a Shift+drag to beat 4 moves the meeting point (`out_drag.png` mid-drag: drawn, not yet changed; the first note ends at beat 4, the second starts there and keeps its end, no copy, one undo step, `out.png`), Shift+drag on a note's middle still copies it, and a click in the ruler puts the playhead on the grid (with Alt: where the mouse is). RESULT ok or FAILED in the log, exit code 1 on failure. `--smoke-view theme --smoke-screenshot out.png --smoke-log log.txt [project.fretlogic]` opens *View › Theme and accent colour* from its menu action and clicks with real mouse events: the Graphite picture, the Green swatch (saved for Graphite, in the style sheet, readable text on it; `out.png` the window, `out_dialog.png` the dialog), Daylight (keeps its own accent), Violet there (a deeper shade than on dark themes, the slider handle follows; `out_light.png`), Graphite again (its green remembered), its own Blue swatch (the choice forgotten) and Charcoal (the app icon's coral as its accent, text readable on it; `out_charcoal.png`, `out_charcoal_dialog.png`). Your theme and accents are put back; RESULT ok or FAILED in the log, exit code 1 on failure. `--smoke-view round18 --smoke-screenshot out.png --smoke-log log.txt project.fretlogic` checks round 18: two flags set with Alt+T, flag 2 dragged with the mouse in the ruler, Shift+2 and a Shift+3 that arrives as "#" (another keyboard layout) each playing from their flag (`out_flags.png`, `out_rollflags.png` the flags in the piano roll), the four delay modes and the sound panel's size (`out_delay.png`, `out_panel.png`), a 4 s 720p video with sound to `out.mp4`, undo of the flags, and in a new project with no recording that the expand button hides the whole recording row and brings it back (`out_expanded.png`). `--smoke-view clips --smoke-screenshot out.png --smoke-log log.txt project.fretlogic` cuts the recording into two clips with a 4 s gap and drags with real mouse events: an edge trim into the next clip, then a header move that ends up flush against the clip before it, then a right-drag that marks a loop range and drags of both its edges; the log has each position and its expected value (the project is not saved). `--smoke-view sections --smoke-screenshot out.png --smoke-log log.txt project.fretlogic` cuts the recording at 14.14, 17.44 and 26.77 s, analyses the third clip and then the first (the real analysis), and logs the tempo, meter, bar 1, the longest beat in the recording, the largest distance between a note's grid position and where it was played, and how many grid positions the first clip's notes are on; then it seeks the playhead through 150 sub-pixel steps at 24 px/s and logs whether the Timeline view repainted its old and new column (the project is not saved). `--smoke-record out.png --smoke-log log.txt [project.fretlogic]` records into the timeline from a simulated input (plucked notes in real time): it opens the record menu (`out_menu.png`), arms and disarms lane 1 with real clicks on its gutter ring, arms a new lane (an empty project: the first lane), seeks to 2 s and clicks the record button; after the one-bar count-in and about 4 s it saves `out_live.png` (the growing clip and the live notes), clicks the button again and checks the new clip (lane, start at the playhead, length), then that one undo removes it (your record settings are put back; RESULT ok or FAILED in the log, exit code 1 on failure). `--smoke-icons out.png` draws every toolbar icon at 16, 24 and 48 px and the app icon at 16-128 px to one PNG and quits (a quick look after changing `src/gui/icons.cpp`). `--smoke-layout condense=1,earlier=2,rows=4,rhythm=1` sets the page layout (Compact, a section that comes back later: 0 printed in full, 1 labelled, 2 pointed back to; bars per row with 0 = flowing, note values) for this run, with `--smoke-view page` for a screenshot; your saved layout is put back on exit. `--smoke-midi song.mid --smoke-screenshot out.png [project.fretlogic]` screenshots the import dialog (`out_dialog.png`), imports with its default choices and screenshots the piano roll; `--smoke-log` gets the status message and the tab's notes, tempo and meter.

## Benchmark

```bash
sh benchmark/fetch_media.sh                       # once (uv required)
sh tools/bench.sh                                 # build fl_bench, analyse, score (army_dreamers)
sh tools/bench.sh loneliness                      # another song: a folder in benchmark/
sh tools/bench.sh --stats --out benchmark/out     # statistics, project, tab/compare WAVs
sh tools/bench.sh --sweep                         # decoding thresholds (model runs once)
FL_BENCH_VERBOSE=1 sh tools/bench.sh --diag       # where every missed / extra note comes from
sh tools/bench.sh fireflies --notes notes.csv --notes-level quant   # score another model's notes
sh tools/bench.sh fireflies --note-model guitar                      # the app's Guitar note model
sh tools/bench.sh --legato-csv l.csv           # every legato candidate with its cues + reference label
sh tools/bench.sh --fingering-sweep            # re-finger the notes with a grid of fingering weights
sh tools/bench.sh --guess-instrument g.csv     # rank tunings/capos for the transcribed notes
sh tools/bench.sh --confidence-csv c.csv       # per note: confidence, repetition support, positions
sh tools/bench.sh --fingering-diag --min-confidence 0.4   # hard/impossible spots in the fingered tab
sh tools/bench.sh --fingering-sweep2           # height x climb x open-in-melody x melody-string weights
sh tools/bench.sh --pattern-csv p.csv          # notes from repeated bars: every candidate with its audio cues
sh tools/bench.sh fireflies --pattern-fill     # apply them and score (--pf-rise, --pf-drop, --pf-support, --pf-frame)
sh tools/bench.sh --no-guitar-salience         # guitar model without measured onset strength and amplitude
sh tools/bench.sh --out o --no-samples         # write the tab WAVs with the built-in synth instead of the samples
sh tools/bench.sh --resynth-csv r.csv         # analysis by synthesis: per tab note and candidate, fitted gain, explained share, onset rise, model evidence
sh tools/bench.sh --resynth --rs-remove 0.1,0.05   # apply it: remove tab notes below relative gain,explained (--rs-add, --rs-onset, --rs-frame)
sh tools/bench.sh --tta-csv t.csv              # test-time augmentation: votes of the ±1 semitone and half-frame variants per tab note (--tta prints a summary)
sh tools/bench.sh --stretch 0.75                # time-stretch the recording (WSOLA) before the model, times scaled back (worse: ideas/runde7-resultat.md)
sh tools/bench.sh --legato-miss                 # every reference hammer-on/pull-off the tab misses, and why
sh tools/bench.sh --loose-handover 0 --loose-score 0.8   # the loose handover for legato without an attack (0 = off; default 0.25 s, score 0.8)
sh tools/bench.sh --loose-sweep                 # legato precision/recall over loose-handover window and score
```

See [benchmark/README.md](benchmark/README.md) for the reference format and scoring.

## Packaging

```bash
tools/package.sh
```

The script builds a Release in `build-release/` and runs the tests. It then assembles
`dist/FretLogic/` (the exe, Qt DLLs and plugins through `windeployqt`, the MinGW runtime,
ONNX Runtime, both note models, the GeneralUser GS SoundFont, notices and licence texts) and writes
`dist/FretLogic-<version>-win64.zip`. The folder runs on a clean Windows 10/11 x64
machine without any installs. Qt stays dynamically linked, as the LGPL requires. Run
`tools/fetch_guitar_model.sh`, `tools/fetch_soundfont.sh` and `tools/fetch_soundfont_ichiyanagi.sh`
first; the script warns when a big file is missing.

With Inno Setup 6.7+ installed (`tools/setup_toolchain.sh` puts a per-user copy in
`.toolchain/InnoSetup/`, or `build.cmd package` does it on first use) the script also
compiles `installer/FretLogic.iss` into `dist/FretLogic-Setup-<version>.exe`: one file to share.
It installs per user without admin rights (or for all users, chosen in its first dialog), in a
dark wizard matching the app, in English or Norwegian, with a Start-menu entry, an optional desktop
icon, the `.fretlogic` file type, "Open with" for WAV/FLAC/MP3 and an uninstaller. The wizard
images in `resources/installer/` are drawn from the logo code: regenerate them with
`cmake --build build --target installer_art`.

## Branches and releases

`main` is always releasable; new work happens on a branch (one per round, fix or experiment)
and is merged when it builds and the tests pass. Versions follow semantic versioning
(MAJOR.MINOR.PATCH) and live in one place, `project(... VERSION x.y.z)` in `CMakeLists.txt`:
the app (*Help › About*, project files), the zip and the installer read it from there.

```bat
.\build.cmd release 1.1.0
```

`tools/release.sh` refuses unless you are on a clean `main`, the version is newer than the
current one, its tag is new and `CHANGELOG.md` has entries under `## Unreleased`. It sets the
version, turns `## Unreleased` into `## 1.1.0 - <date>`, runs `tools/package.sh` (build, tests,
zip, installer; on failure both files are restored), commits "Release 1.1.0" and creates the
annotated tag `v1.1.0` with the changelog section. Nothing is pushed; the script prints the
`git push` and `gh release create` commands for publishing the installer as a GitHub Release.

## Icon

The logo is vector code in `src/gui/icons.cpp` (`appIconImage`). To regenerate
`resources/fretlogic.ico` and the PNG after changing it, run
`cmake --build build --target icon`, then `installer_art` for the wizard pictures, and rebuild
FretLogic so the exe picks up the new `.ico` (delete `build/CMakeFiles/FretLogic.dir/fretlogic.rc.obj`
if it does not). `--smoke-icons out.png` shows the logo at 16-128 px.

## Research workspace

`research/` holds the earlier Python implementation, used as a reference and evaluation
bench. It contains the listening-test spike (Karplus-Strong vs. FluidSynth with a GM
SoundFont, written to `research/spikes/out/`) and the Basic Pitch ONNX spike. Nothing in
it is shipped.

`research/model_eval/` measures pretrained guitar models against the app's chain with
`fl_bench --notes` (see its README and [ideas/takmaling-resultat.md](ideas/takmaling-resultat.md)).
Weights, datasets and outputs stay in its gitignored `_weights/`, `_data/`, `_ext/` and `_out/`.

```bash
cd research && uv run pytest
```

## Conventions

- C++20. Names are `snake_case` files, `PascalCase` types and `camelCase` functions. The
  namespace is `fl` and the GUI uses `fl::ui`.
- The engine never includes Qt. Paths in the model are UTF-8 strings; use `core/paths.h`
  to convert between them and `std::filesystem::path`.
- Every change to a `Project` is a function in `app/editing` and is routed through
  `Controller::edit` so that it can be undone.
- Third-party code must be MIT, BSD, Apache, zlib, BSL or public domain. LGPL is allowed
  only when dynamically linked. No GPL, no non-commercial licences.
