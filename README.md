# FretLogic

FretLogic is a Windows desktop studio for guitar transcription. It listens to a
recording of a guitar and turns it into playable tablature with rhythm. You can
then correct the result in a real tab editor, play the tab back with a
string-aware guitar sound next to the original, and export it to PDF or MIDI.

Native C++20 / Qt 6 application. It starts in well under a second and needs no
Python or other runtime.

## What works today (v0.3)

| Area | Status |
|---|---|
| Import | WAV, FLAC and MP3 (decoded in the background). Drag and drop is supported. |
| Waveform and clips | The recording and recorded takes are clips on stacked lanes, like a DAW playlist. Drag a clip by its header to move it (also to another lane), drag its edges to trim, **S** splits at the playhead, **Del** deletes, **M** mutes; *Cut Audio in Loop Range* leaves silence. Every change can be undone; what is heard, drawn and analysed is the mix of the lanes. Right-click a clip for *Clip Gain*: a slider from −24 to +24 dB, *Normalize* (loudest peak at −1 dB) and *Reset*; the clip header shows the gain. Min/max pyramid, zoom and scroll, ruler with bars and beats, analysed range, loop range. Left button scrubs (click or drag anywhere, also the playhead); right-drag marks the loop range, a right-click opens the menu; Esc removes the loop range. |
| Transcription | Two note models (*Note model* in the Transcription panel). **Basic Pitch** (ONNX, CPU, about 40× real time), then guitar-specific clean-up (re-pluck splitting by harmonic energy, overtone removal tuned for fingerstyle, chord snapping). **Guitar** (the default for new projects when installed; xavriley's guitar model, MIT, about 1.7× real time) is trained on guitar and needs no clean-up: on the benchmark it finds inner voices Basic Pitch misses and makes fewer extra notes (held-out note F1 0.92 against 0.82); it is an optional 99 MB file, see *Running*. Chords & fingerstyle (polyphonic) is the default; single-note mode is optional. Hammer-ons and pull-offs are detected from whether the previous note stops when the new one starts (one string sounds one pitch) and how much energy the new pitch had before its onset; slides also use the model's pitch contour (held-out legato F1 0.34 with Basic Pitch, 0.32 with the guitar model; was 0.24 / 0.17). Hammer-ons and pull-offs without a clear attack, where the model ended the previous note a little early or let it ring on, get a second chance decided by the audio (held-out legato F1 0.38 → 0.44, both models pooled). Every note has a confidence: the probability that the note is right, combined from the note model, Basic Pitch's onset and note activations at the note and whether the bars that repeat its bar have it (held-out ranking of right vs. wrong notes, AUC 0.84 → 0.87 with Basic Pitch, 0.82 → 0.90 with the guitar model). Low-confidence notes can be hidden (and deleted) with a slider. **F3** steps through the doubtful and hard-to-play notes, playing the recording and then the tab around each. How hard each note was played is measured from the audio (its harmonic energy just after the attack) and kept as the note's velocity, which the tab playback uses. Slow rolled chords and a thumb leading the melody are kept together as one chord. Benchmarked against six hand-made reference tabs ([benchmark/](benchmark/README.md)), four of them held out from all tuning: note F1 0.77–0.90 (mean 0.82 on the held-out songs), string/fret 0.95–1.00. |
| Recording | **File › Record…** (Ctrl+Shift+N) records from any input (WASAPI; mix, left or right channel) with a level meter, clip warning and **Boost** (0–30 dB, for a weak laptop microphone; soft-limited above −1 dBFS). While you play, Basic Pitch runs on the incoming audio and a scrolling tab shows the notes of the last 10 seconds within about half a second. **Use Take** saves the take as WAV in `Documents/FretLogic/Recordings` and runs the full analysis with the chosen note model. With audio in the project, the take goes onto the timeline from the playhead while the song plays along: on a new lane (*layer*) or replacing the top lane there (*overwrite*); only its range is re-analysed. The delay between starting the input and hearing the song is compensated. |
| Tempo | Music is often not played on a grid. Beats are taken from the played notes: the tempo may speed up and slow down from beat to beat, and fermatas or breaths are held beats that do not throw the rest off. Time signature, tempo octave and bar 1 come from where the bass falls and where the harmony changes, and bar lines stay on the music after a fermata (a 66 BPM waltz is not written as 132 BPM in 4/4). By default the grid follows the performance (variable tempo); *Timing › Constant tempo* straightens it. ÷2 and ×2, tap tempo, time signature and downbeat (drag the bar-1 tag in the ruler) can be changed. |
| Quantisation | Grids of 1/4, 1/8, 1/16 and 1/32, plus triplets. Measured times are kept separately, so changing the grid re-quantises losslessly. |
| String/fret | Global Viterbi optimisation over hand positions; low positions (counted from the capo) are preferred, so a passage is not played a string thicker and five frets up. **Suggest Tuning & Capo…** in the *Tuning & capo* panel (below *Transcription*; it needs the notes of an analysis) ranks preset tunings × capo 0–7 by how naturally the notes lie (right tuning and capo on all six benchmark songs). Five presets: easiest, minimum movement, beginner, advanced, near position. Locked notes are respected. Ranked alternative positions show their cost. Capo suggestions keep the sounding pitches. |
| Tab editor | Three views with a toolbar: *Timeline* (aligned with the audio), *Page* (scrollable A4 sheets exactly as printed, zoomable) and *Piano Roll* (notes by pitch on the audio's time axis; enter and move notes by pitch with a chosen grid, triplets or no snapping, and the tab finds the easiest fingering for them). Optional white paper. Symbols for hammer-on/pull-off, slide, bend, natural harmonic and let ring. Rhythm stems, beams, flags and rests. Selection by click, rubber band, Ctrl+drag rectangle (as in FL Studio), Ctrl and Shift. Keyboard entry, move, split, merge, transpose, durations, lock, copy, paste and duplicate (Ctrl+D), context menus, undo and redo. Draggable playhead. Note colour shows confidence. |
| Playback | A compact transport bar right above the waveform. Original, Tab, Both, or A/B (alternates each loop pass). Volume, mute and solo per track in the *Mix* menu. Loop range, metronome, and speed from 50 to 125 % (the original is time-stretched without changing pitch). Sampled guitars (steel, nylon, clean and jazz electric, from the free GeneralUser GS SoundFont) and four built-in Karplus-Strong voices, with string choking; all voices are levelled to the same loudness (within 1 dB). Playback sounds played rather than sequenced: each string is a few cents out of tune, a pluck starts slightly sharp and settles, chords are strummed (down and up), and onsets wander a few milliseconds. **Sound…** opens tone settings: preset, tone (round … bright), attack (finger … pick), body, sustain, variation (exact … loose: small random changes in timing, level and tone per note), dynamics (even … full, from each note's measured velocity), detune, strum and timing, and reverb (amount and room size). The guitar is chosen there too. WASAPI output with low latency. |
| Projects | `.fretlogic` format: a ZIP containing JSON, versioned, with a migration chain. Audio is an external reference by default (relative path plus SHA-256) or can be embedded. Saving is atomic. Autosave and crash recovery are included, plus a recent-files list. |
| Export | Vector PDF engraved by the same layout code as the page view: A4 pages with title, tuning, capo, tempo, systems, TAB clef, rhythm, technique symbols and page numbers. Whole song or a bar range. Standard MIDI file with one channel per string. |
| MIDI import | File › Import MIDI… (Ctrl+Shift+I) or drop a `.mid` on the window. Choose tracks (drums are off by default); replace the tab (optionally with the file's tempo and time signature) or add at the playhead's bar. Pitches outside the guitar move by octaves, chords with more notes than strings keep top, bottom and loudest notes, and the tab fingers the notes. A file from FretLogic's own MIDI export keeps its strings and frets. Opens in the piano roll. |
| Tests | 134 Catch2 test cases (plus a hidden guitar-model benchmark), including live transcription matching the offline analysis, an end-to-end test that renders a guitar phrase, transcribes it and checks pitch, onset, BPM and string/fret, rubato tests (ritardando, fermata, rolled chords), and benchmark tests on six real fingerstyle recordings. A GUI smoke test is also included. |

MusicXML and Guitar Pro export and standard notation are on the [roadmap](ROADMAP.md).

## Running

From a packaged build, run `FretLogic-Setup-<version>.exe`. It installs per user without administrator rights, adds a Start-menu entry and the `.fretlogic` file type, and can be removed again in Settings › Apps. Without installing: unzip `FretLogic-<version>-win64.zip` and run `FretLogic.exe`.

From source (see [DEVELOPMENT.md](DEVELOPMENT.md)):

```bash
tools/setup_toolchain.sh          # once: Qt, MinGW, CMake, Ninja, ONNX Runtime into .toolchain/
source tools/env.sh
cmake -S . -B build -G Ninja && cmake --build build
build/FretLogic.exe
```

The guitar note model is optional and not in git (about 99 MB). Create it once with
`sh tools/fetch_guitar_model.sh` (downloads the published weights and exports them to
`resources/models/guitar_gaps.onnx`; needs uv), then build again. Without it the
*Guitar* choice is greyed out.

The sampled guitars are optional too (32 MB, not in git): `sh tools/fetch_soundfont.sh`
installs GeneralUser GS and the next build copies it next to the program. Without it the
tab is played by the built-in synthesiser.

## Using it

1. Import a recording with **File › Import Audio** (Ctrl+I) or by dragging a file onto the window,
   or play into the program with **File › Record…** (Ctrl+Shift+N): pick the input, press
   **Record**, watch the notes appear, then **Use Take**.
   With a recording already loaded, put the playhead where you want to play and record a
   *layer* (a new lane) or *overwrite* a part (the top lane); the song plays along.
   If you know the tuning and capo, set them in the *Tuning & capo* panel. If not, analyse once,
   press **Suggest Tuning & Capo…** there (below *Transcription*), pick a suggestion and analyse again.
2. Choose the *Note model*: *Basic Pitch* is fast; *Guitar* is more accurate on fingerstyle but
   takes about 35 s per minute of audio. Press **Analyze Recording** (Ctrl+R). Notes appear as tab. The colour of a fret number shows
   the detector's confidence: amber or red means check this note. *Note confidence › Hide below*
   hides doubtful notes; *Delete Hidden Notes* removes them. **F3** (Shift+F3 back) jumps to the
   next doubtful or hard-to-play note and plays the recording, then the tab, around it; Del removes
   it, F3 goes on. Ctrl+F3 compares the selected note the same way.
3. Check the tempo in the *Tempo & Fingering* panel. Use ÷2 or ×2 if the detector chose
   double or half time. If bar 1 is wrong, drag the small *1* tag in the waveform ruler, or use
   **Set Bar 1 at Playhead**. **Tap Tempo**: click it in time with the beat (at least three taps);
   the tempo is set when you stop.
4. Correct notes:
   - Click a note, then type a fret.
   - Ctrl+↑/↓ plays the same pitch on another string.
   - Shift+↑/↓ transposes.
   - +/− changes the duration.
   - S splits, J merges, L locks, Del deletes, Esc clears the selection.
   - H hammer-on/pull-off, / slide, B bend, N harmonic, R let ring (or the toolbar).
   - Double-click a string to add a note.
   - Right-click for alternatives.
5. Listen to the result. Choose *Original*, *Tab*, *Both* or *A/B*. Right-drag in the waveform to
   set a loop (Esc removes it); click or drag with the left button to scrub. Slow down to 50–90 % for fast passages.
   Switch the editor to *Page* to see and edit the tab as it will be printed.
   Switch to *Piano Roll* to write notes by pitch: click an empty row to add a note (drag for a
   longer one), drag notes to move them, drag an edge to change the length, Alt while dragging for
   no snapping, ↑/↓ a semitone. Ctrl+drag selects the notes in a rectangle (as in FL Studio;
   Ctrl+Shift+drag adds), Shift+drag copies a note, and new notes get the last length you used.
   Ctrl+D duplicates the selection right after itself (in every view); the middle mouse button pans.
   Alt+wheel over a note changes its velocity (over a selected note: the whole selection; also in
   the tab views), shown as a bar along each note. Alt+wheel on the keys makes them taller or
   shorter, and F7 (or the expand button) gives the piano roll the waveform's height too.
   The fingering is re-optimised after each change; lock a note to keep
   its string and fret.
   *Mix* in the transport bar sets the volume of the recording and the tab; *Sound…* the guitar.
   A quiet recording: right-click its clip › *Clip Gain* › *Normalize*.
   Edit the audio like clips: drag a clip header to move it, drag its edges to trim, S to
   split at the playhead, Del to delete, M to mute (right-click for more).
6. Save as `.fretlogic`, or export to PDF (Ctrl+P) or MIDI.

All shortcuts are listed under **Help › Keyboard Shortcuts**. Combo boxes, spin boxes and
sliders only react to the mouse wheel after you click them, so scrolling the window never
changes a value by accident.

## Repository layout

```
src/        C++ sources (engine has no Qt dependency; see ARCHITECTURE.md)
tests/      Catch2 tests
resources/  model, icon, licence texts
third_party/ vendored single-file libraries (miniaudio, miniz, pocketfft, Catch2)
tools/      toolchain setup, env, packaging, icon generator, fl_bench (benchmark runner)
benchmark/  hand-made reference tabs and scoring (recordings downloaded, not in git)
research/   Python reference implementation and spikes (offline evaluation; not shipped)
```

## Licence

The code is proprietary, © FretLogic, all rights reserved. Third-party components
use permissive licences, except Qt, which is LGPL v3 and linked dynamically. See
[THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
