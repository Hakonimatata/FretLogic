# FretLogic

**Turn a guitar recording into tab you can actually play, and then make it right.**

FretLogic listens to a guitar recording and writes it out as tablature with rhythm. It runs entirely on your
own PC: no upload, no subscription, no time limit. Everything after the listening is built around one
question: does the tab match what was played?

- **Accurate on real fingerstyle.** The notes are heard by Xavier Riley's open guitar transcription model
  (Queen Mary University of London; see [Credits](#credits)). It hears inner voices and adds fewer ghost
  notes. On recordings that no setting was tuned on, it scores note F1 0.92 against 0.82 for Spotify's
  widely used Basic Pitch model. F1 counts both missed notes and wrong extra notes.
- **Follows the player, not a metronome.** Rubato, ritardandos and fermatas keep the bar lines on the music
  instead of forcing it onto a fixed grid.
- **Fingering you can play.** Strings and frets are chosen for the whole passage, low on the neck first. Hard
  stretches are flagged, and FretLogic suggests the tuning and capo.
- **Built for checking.** Every note shows how sure the analysis is. F3 jumps to the doubtful notes and plays
  the recording and then the tab, so you hear the difference. You can loop, compare A/B and slow down
  without changing pitch.
- **A real editor.** Timeline, printable page and piano roll views. Techniques (hammer-on, pull-off, slide,
  bend, harmonic), keyboard entry and undo. Record yourself and watch the tab appear as you play. Import MIDI
  from anywhere and get it fingered for guitar.
- **Fast and native.** Starts in well under a second and exports vector PDF, MIDI and an MP4 video of the tab playing.

> *Short version:* FretLogic is a Windows app that turns guitar recordings into playable tab. It works
> offline with Xavier Riley's open guitar transcription model, lets the tempo follow rubato and picks
> fingerings you can actually play. Its editor is made for checking every note against the recording.

## About

FretLogic is a Windows desktop studio for guitar transcription. It listens to a
recording of a guitar and turns it into playable tablature with rhythm. You can
then correct the result in a real tab editor, play the tab back with a
string-aware guitar sound next to the original, and export it to PDF, MIDI or a video.

Native C++20 / Qt 6 application. It starts in well under a second and needs no
Python or other runtime.

## What works today (v1.0)

| Area | Status |
|---|---|
| Import | WAV, FLAC and MP3 (decoded in the background). Drag and drop is supported. |
| Waveform and clips | The recording and recorded takes are clips on stacked lanes, like a DAW playlist. Drag a clip by its header to move it (also to another lane), drag its edges to trim. Clips never overlap on a lane: a clip stops flush against the one next to it, and jumps to the other side only once you drag it more than halfway past. While you drag a clip, a thin row with a "+" slides in under the lanes; drag into it and it grows into a new lane for the clip. **S** splits at the playhead, **Del** deletes, **M** mutes; *Cut Audio in Loop Range* leaves silence. Every change can be undone; what is heard, drawn and analysed is the mix of the lanes. Right-click a clip for *Clip Gain*: a slider from −24 to +24 dB, *Normalize* (loudest peak at −1 dB) and *Reset*; the clip header shows the gain. **Warp markers** fix the timing of a take: double-click in a clip's waveform to put a marker on a note, put markers on three notes and drag the middle one, and the audio on one side is squeezed and on the other stretched, in straight lines, with the pitch kept (the speed of each side shows while you drag; snapped to the grid, Alt: free; at most 4× either way). Double-click a marker to remove it, or use the clip's *Warp* menu. The notes transcribed from that lane move with the audio and snap to the grid again; splitting or trimming a warped clip keeps its timing. Min/max pyramid, zoom and scroll, ruler with bars and beats, analysed range, loop range. Left button scrubs (click or drag anywhere, also the playhead); right-drag marks the loop range, which is tinted over the clips, and its edges can be dragged to change it (Alt: no snapping); a right-click opens the menu; Esc removes the loop range. |
| Lanes and analysis per clip | Audio goes straight into the timeline: **Import Audio** (Ctrl+I, also the ⤓ button in the project bar, or a drop) makes the recording of an empty project and a new lane when there is audio already; nothing is replaced and nothing is analysed until you ask. **File › Import Audio as Reference…** adds a lane that is heard but left out when the recording is analysed. **Analyze** follows the selection in the timeline: the loop range in the selected lane, else the selected clip or lane (click a lane's name at the left), else the whole recording; split a clip with ✂ (or S) and analyse just that part. A clip or lane analysis replaces only the notes that lane gave before; its notes take a faint shade of the lane's colour in the tab, the page and the piano roll. Each lane has a green mute switch at its left, as in FL Studio (click it, drag over several, right-click or Ctrl+click to solo the lane), a volume and *Reference only* (right-click its name, or the *Recording lanes* strips in the *Mix* module when there is more than one lane), saved in the project. |
| Transcription | Two note models (*Note model* in the transcription settings: the arrow beside *Analyze* in the project bar). **Basic Pitch** (ONNX, CPU, about 40× real time), then guitar-specific clean-up (re-pluck splitting by harmonic energy, overtone removal tuned for fingerstyle, chord snapping). **Guitar** (the default for new projects when installed; xavriley's guitar model, MIT, about 1.7× real time) is trained on guitar and needs no clean-up: on the benchmark it finds inner voices Basic Pitch misses and makes fewer extra notes (held-out note F1 0.92 against 0.82); it is an optional 99 MB file, see *Running*. Chords & fingerstyle (polyphonic) is the default; single-note mode is optional. Hammer-ons and pull-offs are detected from whether the previous note stops when the new one starts (one string sounds one pitch) and how much energy the new pitch had before its onset; slides also use the model's pitch contour (held-out legato F1 0.34 with Basic Pitch, 0.32 with the guitar model; was 0.24 / 0.17). Hammer-ons and pull-offs without a clear attack, where the model ended the previous note a little early or let it ring on, get a second chance decided by the audio (held-out legato F1 0.38 → 0.44, both models pooled). Every note has a confidence: the probability that the note is right, combined from the note model, Basic Pitch's onset and note activations at the note and whether the bars that repeat its bar have it (held-out ranking of right vs. wrong notes, AUC 0.84 → 0.87 with Basic Pitch, 0.82 → 0.90 with the guitar model). Low-confidence notes can be hidden (and deleted) with a slider. **F3** steps through the doubtful and hard-to-play notes, playing the recording and then the tab around each. How hard each note was played is measured from the audio (its harmonic energy just after the attack) and kept as the note's velocity, which the tab playback uses. Slow rolled chords and a thumb leading the melody are kept together as one chord. Benchmarked against six hand-made reference tabs ([benchmark/](benchmark/README.md)), four of them held out from all tuning: note F1 0.77–0.90 (mean 0.82 on the held-out songs), string/fret 0.95–1.00. |
| Recording | Recording happens in the timeline, with no window of its own. Arm a lane with the ring in its gutter (with nothing armed a take goes on a new lane, or the first lane of an empty project) and press the **record button** in the transport bar (or Ctrl+Shift+N). A count-in (off, 1 or 2 bars) plays from the playhead (or from the start of a marked range), then the song plays along (or not: *Hear the song while recording*) while the take's waveform grows in its lane and Basic Pitch writes the notes you play into the tab, the page and in red outlines, within about half a second. The page grows with the take, so the notes land in their own bars, and the piano roll shows them as red outlines and scrolls to keep them in view. With a range marked, the take starts at the range: with the loop on, the range plays over and over and each pass becomes a clip on its own lane ("Pass 2", "Pass 3", …; the last full pass is heard, the others muted to compare); with the loop off, recording stops at the end of the range. Space, Stop or the record button again keeps the take: it is saved as WAV in `Documents/FretLogic/Recordings` and becomes a clip from where you started, over what the armed lane had there or on the new lane; one Ctrl+Z removes it. Esc throws the take away. The arrow on the record button opens the input settings: device, channel (mix, left or right for an audio interface), **Boost** (0–30 dB, soft-limited) with a level meter, count-in, play along and *Analyze the take when it is done* (only the take's clip): until its notes arrive the live notes stay, faded, and the part being transcribed lights up in the waveform, the timeline and the piano roll with a "Transcribing… N %" pill. The delay between the input and the output devices is measured and compensated. |
| Tempo | Music is often not played on a grid. Beats are taken from the played notes: the tempo may speed up and slow down from beat to beat, and fermatas or breaths are held beats that do not throw the rest off. Time signature, tempo octave and bar 1 come from where the bass falls and where the harmony changes, and bar lines stay on the music after a fermata (a 66 BPM waltz is not written as 132 BPM in 4/4). By default the grid follows the performance (variable tempo); *Timing › Constant tempo* straightens it. ÷2 and ×2, tap tempo, time signature and downbeat (drag flag 1 in the ruler) can be changed. |
| Quantisation | Grids of 1/4, 1/8, 1/16 and 1/32, plus triplets. Measured times are kept separately, so changing the grid re-quantises losslessly. |
| String/fret | Global Viterbi optimisation over hand positions; low positions (counted from the capo) are preferred, so a passage is not played a string thicker and five frets up. **Suggest Tuning & Capo…** in the *Tuning* settings of the project bar (it needs the notes of an analysis) ranks preset tunings × capo 0–7 by how naturally the notes lie (right tuning and capo on all six benchmark songs). Five presets: easiest, minimum movement, beginner, advanced, near position. Locked notes are respected. Ranked alternative positions show their cost. Capo suggestions keep the sounding pitches. |
| Tab editor | Three views with a toolbar (zoom there follows the view: the time axis in Timeline and Piano Roll, the sheet in Page; the note tools appear only when notes are selected, in the place of a short hint, so nothing else in the bar moves): *Timeline* (aligned with the audio), *Page* (scrollable A4 sheets exactly as printed, zoomable) and *Piano Roll* (notes by pitch on the audio's time axis; enter and move notes by pitch with a chosen grid, triplets or no snapping, and the tab finds the easiest fingering for them). Optional white paper; the page lies on a dark desk with a soft shadow, and keeps its place when you switch views. The page view's **Compact** button (the PDF export prints the same) writes passages that are played again once between repeat signs, the longest first, with first and second endings of up to four bars (the playhead goes over them again on each pass); a section that comes back later is printed in full, printed with a small "= bars 9–12" label, or pointed back to with a short "Play bars 9–12" bar (cards with a small sketch each in the *Layout* panel, which stays open while the page changes behind it); a bar that almost repeats another gets a ≈ tag: hover it to see the notes that differ, click it to make the two bars alike. The *Layout* panel also sets the bars per row (flowing, or 2–8 per row) and hide note values (rhythm) to keep just the tab. Symbols for hammer-on/pull-off, slide, bend, natural harmonic and let ring. Rhythm stems, beams, flags and rests. Selection by click, rubber band, Ctrl+drag rectangle (as in FL Studio), Ctrl and Shift. Keyboard entry, move, split, merge, transpose, durations, **Quick legato** (Ctrl+L, as in FL Studio: each selected note lasts until the next one starts), lock, copy, paste and duplicate (Ctrl+D), **Select Alike** (Ctrl+Shift+A: the same notes at the same place in other bars join the selection, so a technique, a typed fret or Ctrl+↑/↓ changes every place at once; *Highlight Alike* outlines them without selecting), context menus, undo and redo. Draggable playhead that snaps to the grid (Alt: free). Note colour shows confidence. |
| Project bar and playback | Two slim rows above the waveform. The **project bar**: the project settings as icon buttons that show their value (song, Tuning · capo, Tempo, Fingering, Confidence; each opens its full settings as a popup under the button), import, split, the Analyze button (it follows what is selected; the arrow beside it opens the transcription settings: chords or single notes, the note model, techniques, tempo and the advanced thresholds), undo, redo, *Export ▾* (PDF, MIDI) and the sound-panel button. The **transport bar**: playback, follow playhead, position, the playback source, metronome and speed. In a narrow window the settings, Analyze and Export show only their icon and the clock time hides. New, Open and Save are in the File menu (Ctrl+N, O, S). Original, Tab, Both, or A/B (alternates each loop pass; the button of the source you hear lights up, so nothing in the bar moves). While audio loads, the play button shows a turning ring and Play starts by itself once the audio is in. The side panel's groups look like small plug-ins, each with its own shade. The *Mix* module has a channel strip per track (recording, tab, metronome): a fader with a live level meter and the level in dB (no mute or solo there: *Original*, *Tab* and *Both* in the transport bar pick what you hear); click a name or press Alt+1/2/3 to hear only that track (again: all), Alt+Shift+1/2/3 mutes, Alt+0 turns everything back on; Space returns the playhead to where playback started (can be turned off). **Flags** mark places to play from, as in a DAW: flag 1 is bar 1, **Alt+T** (or the ruler's menu) sets a numbered flag at the playhead, **Shift+1…9** plays from that flag; drag a flag to move it, right-click it to rename or delete it. They show in the timeline and the piano roll and are saved in the project. Loop range, metronome, and speed from 50 to 125 % (the original is time-stretched without changing pitch). Sampled guitars (steel, 12-string, nylon, clean and jazz electric, from the free GeneralUser GS SoundFont, and the Ichiyanagi classical guitar, a real nylon guitar recorded with one microphone, in a natural and a bright tone) and four built-in Karplus-Strong voices, with string choking; all voices are levelled to the same loudness (within 1 dB). Playback sounds played rather than sequenced: each string is a few cents out of tune, a pluck starts slightly sharp and settles, chords are strummed (down and up), and onsets wander a few milliseconds. The **Guitar sound** module in the side panel shows one real note played by the chosen guitar on a dB scale, with an amplitude envelope over it as in Serum: points for attack, hold, decay, sustain level and release, round handles that bend the attack and decay curves, and a row of A H D S R values to drag (double-click for the default, click the picture to hear the note); knobs for the tone: tone (round … bright), pick (finger … pick), body and ring (how long the string rings), and for the feel: variation (exact … loose: small random changes in timing, level and tone per note), dynamics (even … full, from each note's measured velocity), detune, strum and timing. Presets and the guitar are chosen there too. The **Effects** plug-in sits between the guitar and the reverb: five clean pedals, each with a power switch and its own knobs, chosen with the chips across its top (a lit chip is on): **Vibrato** (rate, depth in cents), **Tremolo** (rate, depth), **Phaser** (rate, depth, resonance), **Chorus** (rate, depth, mix: one swept copy on each side, so the guitar turns stereo and wide) and **Delay** (four kinds: mono, ping-pong between left and right, stereo offset with the right side late by a part of the time, and tape with wobble and soft saturation; a tone knob darkens the repeats; the time free in ms or a note value of the song's tempo: 1/4, 1/8 dotted, 1/8, 1/4 triplet, 1/16; repeats, mix). Presets: Clean, Shimmer chorus, Vintage vibrato, Surf tremolo, Slow phaser, Ambient echoes, Dream. Your own presets: the save button beside the *SOUND* box at the top of the panel saves the whole sound under a name, the one in the Effects header just the effect chain; it is lit while what you hear is not saved, and the bin beside it deletes the selected preset of your own. A sound change is heard within about a tenth of a second (a few seconds from the playhead are rendered first and laid into the playing track, while the rest of the song follows in the background; changing only the effects or the reverb reuses the rendered guitar), also while a knob is being turned. The **Reverb** is a small plug-in below it: power switch, room presets, a display of the reverb's decay (time to fall 60 dB, pre-delay, how fast the highs die, stereo width), and knobs for amount, size, damping, pre-delay and width. Knobs: drag up or right (Shift for fine steps), double-click for the default. WASAPI output with low latency. |
| Projects | `.fretlogic` format: a ZIP containing JSON, versioned, with a migration chain. Audio is an external reference by default (relative path plus SHA-256) or can be embedded. Saving is atomic. Autosave and crash recovery are included, plus a recent-files list. |
| Export | Vector PDF engraved by the same layout code as the page view: A4 pages with title, tuning, capo, tempo, systems, TAB clef, rhythm, technique symbols and page numbers. Whole song or a bar range, flowing or a fixed number of bars per row, with or without note values (rhythm). With *Compact*, passages played again are written once between repeat signs ("3x", first and second endings), and a section that comes back later can be marked "= bars 9–12" or referred to with "Play bars 9–12". Standard MIDI file with one channel per string. **Video** (MP4, H.264 and AAC through Windows' own encoders, 1080p or 720p): the tab scrolls with the playback and lights up the notes that sound, with a title bar (song, tuning, capo, tempo, bar and time) and a progress line; the sound is the recording, the tab or both, for the whole song or the loop range. |
| MIDI import | File › Import MIDI… (Ctrl+Shift+I) or drop a `.mid` on the window. Choose tracks (drums are off by default); replace the tab (optionally with the file's tempo and time signature) or add at the playhead's bar. Pitches outside the guitar move by octaves, chords with more notes than strings keep top, bottom and loudest notes, and the tab fingers the notes. A file from FretLogic's own MIDI export keeps its strings and frets. Opens in the piano roll. |
| Tests | 240 Catch2 test cases (plus a hidden guitar-model benchmark), including live transcription matching the offline analysis, an end-to-end test that renders a guitar phrase, transcribes it and checks pitch, onset, BPM and string/fret, rubato tests (ritardando, fermata, rolled chords), and benchmark tests on six real fingerstyle recordings. A GUI smoke test is also included. |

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
tab is played by the built-in synthesiser. `sh tools/fetch_soundfont_ichiyanagi.sh` adds the
Ichiyanagi classical guitar (22 MB, a real nylon guitar sampled by Kazuma Yamamoto, CC BY-NC 4.0).

## Using it

1. Import a recording with **File › Import Audio** (Ctrl+I) or by dragging a file onto the window
   (it lands in the timeline; more files become new lanes, *Import Audio as Reference* adds one to
   listen along with),
   or play into the timeline: put the playhead where you want to start, arm a lane with the ring at
   its left (or leave it: a new lane), and press the record button in the transport bar
   (Ctrl+Shift+N). After the count-in, play; the notes appear as you go. Space keeps the take,
   Esc throws it away. The arrow next to the record button picks the input and the boost.
   If you know the tuning and capo, set them with the *Tuning* button in the project bar. If not, analyse once,
   press **Suggest Tuning & Capo…** in the same popup, pick a suggestion and analyse again.
2. Choose the *Note model*: *Basic Pitch* is fast; *Guitar* is more accurate on fingerstyle but
   takes about 35 s per minute of audio. Press **Analyze Recording** (Ctrl+R), or select a clip, a lane
   or a loop range in the timeline and press **Analyze** (its label says what it will listen to). Notes appear as tab. The colour of a fret number shows
   the detector's confidence: amber or red means check this note. *Note confidence › Hide below*
   hides doubtful notes; *Delete Hidden Notes* removes them. **F3** (Shift+F3 back) jumps to the
   next doubtful or hard-to-play note and plays the recording, then the tab, around it; Del removes
   it, F3 goes on. Ctrl+F3 compares the selected note the same way.
3. Check the tempo with the *Tempo* button in the project bar. Use ÷2 or ×2 if the detector chose
   double or half time. If bar 1 is wrong, drag flag *1* in the waveform ruler, or use
   **Set Bar 1 at Playhead**. **Tap Tempo**: click it in time with the beat (at least three taps);
   the tempo is set when you stop.
4. Correct notes:
   - Click a note, then type a fret.
   - Ctrl+↑/↓ plays the same pitch on another string.
   - Ctrl+←/→ moves the selected notes one step along the grid (a note off the grid snaps to the next line).
   - Shift+↑/↓ transposes.
   - +/− changes the duration.
   - S splits, J merges, L locks, Del deletes, Esc clears the selection.
   - H hammer-on/pull-off, / slide, B bend, N harmonic, R let ring (or the toolbar).
   - Double-click a string to add a note. It gets the length of the last note you added (or the last length you set), in Timeline and Page.
   - Right-click for alternatives.
5. Listen to the result. Choose *Original*, *Tab*, *Both* or *A/B*. Right-drag in the waveform to
   set a loop (Esc removes it); click or drag with the left button to scrub (the playhead snaps to the grid; hold Alt for none). Slow down to 50–90 % for fast passages.
   Switch the editor to *Page* to see and edit the tab as it will be printed.
   Switch to *Piano Roll* to write notes by pitch: click an empty row to add a note with the last
   length you used (keep the button down and drag to place it; Shift+drag on an empty row starts a short
   note and stretches it to the mouse, as in FL Studio), drag notes to move them, drag an edge to change the length, Alt while
   dragging for no snapping, ↑/↓ a semitone. Ctrl+drag selects the notes in a rectangle (as in FL Studio;
   Ctrl+Shift+drag adds) and Shift+drag copies a note. Shift+drag the edge where two notes meet (one
   ends where the next starts) to move that point: the first gets longer or shorter, the next starts
   there and keeps its end (FL Studio).
   Ctrl+D duplicates the selection right after itself (in every view); the middle mouse button pans.
   Alt+wheel over a note changes its velocity (over a selected note: the whole selection; also in
   the tab views), shown as a bar along each note. Alt+wheel on the keys makes them taller or
   shorter, and F7 (or the expand button) gives the piano roll the waveform's height too; with no
   recording the whole recording row hides, so FretLogic works as a plain tab editor.
   As in FL Studio a right-click (or right-drag) deletes notes, on empty space it clears the
   selection, and Shift+right-click mutes notes
   (grey notes are not played or exported; M mutes in every view), dragging the edge of a selected
   note lengthens the whole selection, and the Vel lane under the roll draws velocities.
   No recording needed: in a new project draw the notes in the piano roll (rows below the tuning
   switch to a tuning that reaches the note), then *Suggest Tuning & Capo…* under the *Tuning* button.
   The fingering is re-optimised after each change; lock a note to keep
   its string and fret. The selected note is on one line under the editor (the *note bar*: pitch,
   string, fret, length, velocity, how sure, how it plays, lock). Its **Positions** button (or A)
   shows the other strings the note can be played on right in the tab, the easiest one named;
   click one to move the note there (Esc or A hides them).
   The sound panel holds the *Mix* (volume of the recording and the tab), the guitar *Sound*,
   the *Effects* and the *Reverb*, so you can change them while listening. Move the mouse
   against the window's right edge and it slides in over the window (nothing behind it moves);
   move out of it and it slides away. F9 or the button at the right end of the project bar
   opens it too (Esc or a click beside it closes it). Space stops and puts the
   playhead back where playback started (the return button in the transport, or Playback ›
   Return to Start on Stop, turns this off).
   Views, themes and panels move with short animations; *View › Animations* turns them off.
   *View › Theme and accent colour…* shows the themes as pictures and the highlight colour as
   swatches; each theme keeps the accent you pick for it. The themes are Studio, Graphite, Midnight,
   Rosewood, Charcoal (the app icon's coral on charcoal, the default), Daylight and Sand.
   A quiet recording: right-click its clip › *Clip Gain* › *Normalize*.
   Edit the audio like clips: drag a clip header to move it (it stops against the next clip),
   drag its edges to trim, S to split at the playhead, Del to delete, M to mute, Ctrl+C / Ctrl+V
   to copy and paste it (at the playhead), Ctrl+D to duplicate it (right-click for more).
6. Save as `.fretlogic`, or export to PDF (Ctrl+P), MIDI or video (*Export ▾ › Export Video…*: an MP4
   with the tab scrolling and lighting up its notes, with the recording, the tab sound or both).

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

## Credits

FretLogic stands on other people's research and open work.

- **Guitar note model** ("Guitar (accurate)", the default): Xavier Riley's guitar transcription model, MIT
  licence. From [hf_midi_transcription](https://github.com/xavriley/hf_midi_transcription), weights at
  [xavriley/midi-transcription-models](https://huggingface.co/xavriley/midi-transcription-models), exported
  unmodified to ONNX.
  - It is trained on the GAPS classical guitar dataset (X. Riley, Z. Guo, D. Edwards, S. Dixon, ISMIR 2024,
    [arXiv:2408.08653](https://arxiv.org/abs/2408.08653)).
  - The method is described in X. Riley, D. Edwards, S. Dixon, "High Resolution Guitar Transcription via Domain
    Adaptation", ICASSP 2024 ([arXiv:2402.15258](https://arxiv.org/abs/2402.15258)).
  - Its architecture and post-processing come from Qiuqiang Kong's piano transcription model: Q. Kong et al.,
    "High-Resolution Piano Transcription With Pedals by Regressing Onset and Offset Times", IEEE/ACM TASLP 2021
    (`piano_transcription_inference`, MIT).
- **Basic Pitch** (the fast note model, used for live recording and as a fallback): Spotify, Apache 2.0.
  R. Bittner, J. J. Bosch, D. Rubinstein, G. Meseguer-Brocal, S. Ewert, "A Lightweight Instrument-Agnostic
  Model for Polyphonic Note Transcription and Multipitch Estimation", ICASSP 2022. FretLogic decodes its
  output with its own C++ implementation of the published post-processing.
- **GeneralUser GS** SoundFont by S. Christian Collins: the sampled guitars in tab playback.
- **Libraries:** Qt (LGPL v3), ONNX Runtime (Microsoft, MIT), miniaudio (David Reid), miniz, pocketfft
  (Max-Planck-Society) and Catch2 for the tests.
- **Evaluation data:** GuitarSet (Q. Xi, R. Bittner, J. Pauwels, X. Ye, J. P. Bello, ISMIR 2018, CC BY 4.0).
  The six benchmark recordings are fingerstyle covers by the YouTube performers linked in
  [benchmark/README.md](benchmark/README.md). They are used only for measuring, and the reference tabs are our
  own.

Licence details for everything that ships with the program are in
[THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).

## Licence

The code is proprietary, © FretLogic, all rights reserved. Third-party components
use permissive licences, except Qt, which is LGPL v3 and linked dynamically. See
[THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
