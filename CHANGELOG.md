# Changelog

All notable changes to FretLogic. Versions follow [semantic versioning](https://semver.org):

- **MAJOR**: big changes, or project files that older versions cannot open.
- **MINOR**: new features (typically one work round from Description.md).
- **PATCH**: bug fixes only.

New entries go under **Unreleased**. `build.cmd release X.Y.Z` turns that heading into the version and date.

## Unreleased

### Compact page
- One **Compact** button in the page view's toolbar replaces *Show What Repeats*, *Write Repeats Once* and the three tolerance choices. The PDF export prints the same.
- Compact looks for the longest passages first: a 16-bar verse played twice with a new ending is written once, with first and second endings of up to four bars, instead of being chopped into small repeats. A single bar is never folded on its own.
- A section that comes back later (not right away) can be printed in full, printed with a small "= bars 9–12" label, or pointed back to with one short "Play bars 9–12" bar.
- The *Layout* menu is now a panel that stays open while you choose, so the page changes behind it. The three choices for a section that comes back are cards with a small sketch and one line on what each means for reading; bars per row is a row of buttons. The PDF dialog shows the same cards.
- A bar that almost repeats another (one note more or less, or only another technique) gets a ≈ tag. Hover it to see the notes that differ; click it to make the two bars alike (either way round, undoable), so the passage folds.

### Select Alike
- **Edit › Select Alike** (Ctrl+Shift+A, also in the note tools and the right-click menu) adds every bar that has the selected notes at the same place in the bar to the selection. A technique, Ctrl+↑/↓ or a typed fret then changes every place at once (a fret goes to the same note in each place).
- **Edit › Highlight Alike** (off by default) outlines those places while notes are selected, without selecting them.
- A hammer-on, pull-off or slide on a selected run (the 2 and the 3) now goes on the later note only; the first note is no longer tied to the note before the selection.

### Recording in a marked range
- Fixed: with a range marked, recording started from the playhead while the song jumped to the range. A take now starts at the start of the marked range.
- With the loop on, the range plays over and over and you can record pass after pass. Each pass becomes a clip on its own lane ("Pass 2", "Pass 3", …), all from one recording. The last full pass is heard, the others are muted so you can compare them. One undo removes them all.
- With the loop off, recording stops by itself at the end of the range.
- The waveform shows which pass you are on.

### Live notes while recording
- The page view grows as you record, so the notes you play land in their own bars instead of piling up at the end of the page. It goes back to its own length once the take is transcribed.
- The piano roll shows the live notes too, as red outlines on their pitch rows, and scrolls so they stay in view.
- After a take, its live notes stay (faded and dashed) until the transcription replaces them.

### Transcribing indicator
- While notes are transcribed, the part of the timeline being listened to lights up in the waveform, the timeline and the piano roll. A soft light sweeps across it in the waveform, and a small pill with a spinner shows "Transcribing… N %". The page view shows the pill at the top. Nothing moves when *View › Animations* is off.

### Warp markers: fix the timing of a take
- Double-click in a clip's waveform to put a warp marker on a note. Put markers on three notes and drag the middle one: the audio on one side is squeezed and on the other stretched, in straight lines, with the pitch kept. While you drag, the speed of each side is shown (for example 77 % and 143 %).
- Markers snap to the grid (Alt: free), keep a little apart, and stretch at most four times either way. Double-click a marker to remove it; the clip's right-click menu has *Warp › Add / Remove / Clear Warp Markers*.
- The notes transcribed from that lane move with the audio and snap to the grid again, so fixing the timing of a take fixes its tab too. Every change is one undo step, and the markers are saved in the project.
- Splitting, trimming or cutting a warped clip keeps its timing.

### Lanes and clips, FL Studio style
- Each lane has a green mute switch at its left: click it to mute or unmute the lane, or drag over several switches to set them all (one undo step). Right-click (or Ctrl+click) a switch to solo the lane; do it again to hear every lane. *Solo Lane* is in the lane menu too.
- Copy, cut, paste and duplicate audio clips: select a clip and press Ctrl+C, Ctrl+X, Ctrl+V or Ctrl+D (also in the clip's right-click menu). Duplicate puts the copy right after the clip; Paste puts it at the playhead on the selected lane, or after what is already there, so it never covers another clip. *Paste Clip Here* in the right-click menu pastes where you clicked.

### Piano roll and playhead
- Shift+drag the edge where two notes meet (one ends where the next starts) to move that point, as in FL Studio: the first note gets longer or shorter, the next one starts there and keeps its end. Chord notes ending or starting there move together (with a selection of several notes: only those). The cursor shows a split arrow when Shift is held over such an edge; Shift+drag on the middle of a note still copies it.
- The playhead snaps to the grid when you click or drag it in the waveform, the Timeline view and the piano roll's ruler. Hold Alt to place it freely.

### New icons
- Nine toolbar icons drawn from the guitar's own signs: Transcribe a wave landing on tab strings, Tuning a tuning machine, Lanes clips on lanes, Confidence a whole and a dashed ring, Select Alike two bars with the same notes, Warp an elastic between markers, Let ring a note with a ringing tail (no tiny text), Project a guitar headstock and Follow the playhead with its cap.

### New app icon and the Charcoal theme
- A new app icon: a coral F on a round charcoal body, with strings and a fret behind it. The taskbar, the window, *Help › About*, the installer and its wizard pictures use it.
- A new theme, **Charcoal**, in the icon's colours: neutral charcoal greys, warm off-white text and the icon's coral as the accent (*View › Theme and accent colour…*). It is the default for a new install; a theme you picked before is kept.

### Smaller fixes
- Adding a warp marker (or muting, changing a clip's gain, moving a clip) no longer zooms the timeline out to the whole song: the view only fits when new audio is opened or imported.
- The record-arm ring was hidden behind the highlight of the selected lane.
- The waveform panel is tall enough to show up to five lanes, so a new lane (a loop pass) no longer ends up below its edge.
- Fixed: a clip gain above +12 dB came back as +12 dB after saving and opening the project.
- The icon and installer-art generators (`cmake --build build --target icon` / `installer_art`) link again.

## 1.1.0 - 2026-12-12

### Note entry in Timeline and Page
- A new note (double-click, or a fret number typed at the caret) gets the length of the last note you added, or the last length you set with the note values, + − . or the note bar's *Length* box. Before that it is one grid step.
- Ctrl+← / → moves the selected notes one step along the grid, just as Ctrl+↑ / ↓ moves a note to another string. A note off the grid snaps to the next grid line. Alt+← / → does the same; plain ← / → still goes to the previous or next note.

### Faster sound changes
- A change of the sound or an effect is heard within about a tenth of a second (an effect) to a quarter of a second (the guitar's tone) instead of one to two seconds: a few seconds from the playhead are rendered first and laid into the playing track, and the rest of the song follows in the background.
- While a knob is turned you hear it change as you go (about ten updates a second), not only after you let go.
- Changing only the effects or the reverb no longer renders the guitar again, and the phaser, chorus and reverb work on both sides at once, so the whole song is ready sooner too.
- Note edits are heard sooner the same way.

### Page view
- In the dark the page no longer sits in a black frame: it lies on an even dark desk with a soft shadow, so it stands out. White paper has the soft shadow too.
- Fixed: the page no longer scrolls down when you switch to another view and come back.

### Project bar
- The transcription settings (chords or single notes, the note model, techniques, tempo, *Advanced*) moved from their own button to an arrow right beside **Analyze**, where you use them. They open under the Analyze button.

### Theme and accent colour
- Pick the highlight colour (the accent: playhead, selection, main buttons, everything that is switched on) for each theme. Each theme remembers its own; the theme's original is one click away.
- *View › Theme and accent colour…* replaces the Theme menu: every theme is shown as a small picture of the window in its colours, the accents as colour swatches, with real buttons, a check box and a slider as a preview. Every click applies at once and the window stays usable beside it.
- The ten accents come in a bright shade for dark themes and a deeper one for light themes, so they always stand out, and the text on them stays readable. Any other colour can be picked from the wheel.

### Window
- The title bar at the top of the window takes the theme's colours (Windows 11), in dark and light mode.

### Presets
- A real save button (a disk) beside the *SOUND* box and in the Effects header instead of "⋯ to save": it is lit while what you hear is not saved. A bin beside it deletes the selected preset of your own.

### Flags
- **Flags** in the ruler, as in a DAW: flag 1 is bar 1 (drag it to move the downbeat, as the old bar-1 tag did). **Alt+T** (Playback › Add Flag at Playhead, or the ruler's right-click menu) sets a new flag at the playhead, numbered 2, 3, … **Shift+1…9** plays from that flag, from any view (also on keyboards where Shift+digit types a symbol).
- Drag a flag to move it (snapped to the grid, Alt: free), click it to jump there, right-click it to play from it, rename it or delete it. Flags show in the timeline and the piano roll, are saved in the project and can be undone.

### Video export
- **File › Export Video…** (also under *Export ▾*) writes an MP4: the tab scrolls along with the music and lights up the notes as they sound, under a title bar with the song, tuning, capo, tempo, bar and time.
- Choose the sound: the recording, the tab or both (as mixed now), 1080p or 720p, the whole song or the loop range. A progress window can cancel.
- It uses Windows' own H.264 and AAC encoders, so nothing extra is installed (Windows N editions need the Media Feature Pack).

### Sound
- **Envelope as in Serum**: the Guitar sound picture now has an amplitude envelope over the real note: points for attack, hold, decay with the sustain level and release, round handles that bend the attack and decay curves, and a row of A H D S R values you can drag. Double-click a point or value for its default; click the picture to hear the note. With no hold, Ctrl+drag on the attack point pulls the hold out.
- The Attack and Sustain knobs are now called **Pick** and **Ring**, which is what they do; Release moved into the envelope (R).
- **Delay modes**: Mono, Ping-pong (as before), Stereo offset (the right side comes later by a part of the time, the Offset knob) and Tape (wobble and soft saturation). A **Tone** knob darkens the repeats.
- **Your own presets**: the save button beside the *SOUND* box at the top of the panel saves the whole sound (guitar, tone, feel, effects and reverb) under a name; the one in the Effects header saves just the effect chain, which then shows among the built-in effect presets. The bin beside each deletes the selected preset of your own.
- The Mix strips for the recording, the tab and the metronome no longer have mute and solo buttons: *Original*, *Tab* and *Both* in the transport bar already pick what you hear (Alt+1/2/3 still focuses a track). Recording lanes keep their mute.

### Editor
- The expand button (F7) hides the whole recording row when there is no recording, so FretLogic works as a plain tab editor. The row comes back when audio is imported or a lane is armed.
- Piano roll: **Shift+click** on empty space starts a note at its shortest length (one grid step) and drag stretches it, as in FL Studio.
- Piano roll: a thin empty strip under the lowest key shows where the roll ends.
- Piano roll: the rows below the tuning are a flat, quieter shade with one thin line where the tuning ends (and dimmer keys), instead of diagonal hatching.

### Sound panel from the right edge
- The sound panel (Mix, Guitar sound, Effects, Reverb) is no longer a column beside the editor. Move the mouse against the window's right edge and it slides in over everything, while the rest of the window shades a little. Nothing behind it moves. Move the mouse out of the panel and it slides away again.
- A short bar in the middle of the right edge shows where the panel is. The edge reacts across its last few pixels, so it also works when you push the mouse hard against the screen edge in a maximized window. After Esc, it does not pop open again until the mouse has left the edge.
- The panel button (now at the right end of the project bar), View › Sound Panel and **F9** open it too. Opened that way, it stays until the mouse has been in it and left, until you click the shaded window, or until you press Esc.
- The panel is two columns (Mix and Guitar sound, Effects and Reverb), so it fits the window without scrolling. The tone preset sits in the Guitar sound header, *Reset Sound* sits on the FEEL line, and the Mix hint is a tooltip.
- The Tempo button in the project bar has a metronome icon.

### Project bar and one side panel
- The main toolbar is gone. A slim **project bar** sits above the transport: the side-panel button, then the project settings as small icon buttons (song, Transcription, Tuning with capo, Tempo, Fingering, Confidence), then Import, Split and Analyze (it follows the selection), and Undo, Redo and one *Export ▾* button (PDF, MIDI) at the right end. New, Open and Save are in the File menu (Ctrl+N, O, S).
- Each settings button opens its full settings as a small popup under the button. Nothing was removed: the Transcription popup still has its *Advanced* part, Tuning its suggestions. The button shows the current value (for example "Drop D · capo 2") and is lit while its popup is open.
- The left panel's settings moved to the project bar, so the sound controls moved from the right side to the left: there is now **one side panel** (View › Side Panel). Your old right-panel width is used for it.
- The side panel's groups look like plug-ins (screws, a brushed face), each in its own neutral shade so you tell them apart at a glance.
- The selected note moved out of the side panel onto **one line under the editor** (the note bar): pitch, string, fret, length, velocity, confidence, how it plays, lock and the bar position. It has the same height with and without a note, so nothing moves.
- **Positions** (the button in the note bar, or A): the other strings the selected note can be played on appear right in the tab (Timeline and Page), the easiest one named. Hover one for how it plays, click it to move the note there (locked, one Ctrl+Z puts it back). It stays on while you click other notes; Esc or A hides it.
- In a narrow window the bars get compact (the settings, Analyze and Export show only their icon, the clock time hides) instead of making the window wider.
- One zoom: the editor toolbar's zoom and fit work in every view (the time axis in Timeline and Piano Roll, the page in Page), as do Ctrl++, Ctrl+- and Ctrl+0.
- The editor toolbar shows the note tools (techniques, note values, legato, lock, delete) only when notes are selected; otherwise a short hint stands in their place. They are the last items in the bar, so nothing else moves.

### Recording in the timeline
- The Record window is gone: recording happens in the timeline. Arm a lane with the ring in its gutter (or leave it: a new lane), press the record button in the transport bar (Ctrl+Shift+N), and play after the count-in.
- The take's waveform grows in its lane and the notes you play appear in the tab and the page view (red outlines) while you record.
- Space, Stop or the record button keeps the take as a clip from where you started, over what the armed lane had there or on a new lane. One Ctrl+Z removes it. Esc throws it away.
- The arrow on the record button holds the input, channel, boost with a level meter, count-in (off, 1 or 2 bars), play along and *Analyze the take when it is done*.
- Fewer ways in, to keep it simple: the record button in the transport bar and the ring on a lane. The toolbar button, *Record a Layer* and the lane menu's *Arm for Recording* are gone; the record menu says which lane the take goes into. The arrow next to the record button looks tidier.

### Playback
- An imported file plays sooner: resampling is about 4× faster and clip edits no longer resample the audio again. While audio loads, the play button shows a turning ring, and Play starts by itself once the audio is in.
- Fixed: sound could go missing after a new project and an import (a lost track volume or mute, Hear Tab or A/B with no tab yet, an old loop range or speed change from the last project, an output device Windows had stopped).
- A/B mode no longer shows an "Original" text that shifts the bar: the Original or Tab button lights up instead.

### Editing
- Piano roll, as in FL Studio: a click adds a note with the last length you used, and dragging right after the click moves that note instead of stretching it. **Shift+drag** on empty space draws a note and sets its length. A note you move or resize is drawn where it goes while you drag, not as an outline. A right-click on empty space clears the selection.
- A slide (or hammer-on/pull-off) can always be removed: also when the note before it no longer fits or has gone, from the note it starts on, and by clicking the slide line or slur itself (it selects the note; press / or H).
- **Quick legato** (Ctrl+L, as in FL Studio): each selected note lasts until the next note starts (nothing selected: a hint, no change). Also a toolbar button. Loop on/off moved to Ctrl+Shift+L.
- The loop range (right-drag in the timeline) is tinted over the clips, and its edges can be dragged (Alt: no snapping).
- Dragging a clip no longer pops up a whole new lane. A thin row with a "+" slides in under the lanes; drag the clip into it and it grows smoothly into a new lane, then drop.
- Fixed: the piano roll no longer jumps when you add the first note to an empty project.

### Page view
- A *Layout* menu in the page view's toolbar: *Show What Repeats* tints the first pass with "×N" and later passes with "= bars" (alike) or "≈ bars" (nearly alike); *Write Repeats Once* condenses the page with repeat signs, and the playhead goes over the repeated bars again on each pass.
- Bars per row: flowing as before, or a fixed 2, 3, 4, 5, 6 or 8 per row.
- *Show Note Values* turns rhythm (stems, beams, rests) on or off, leaving only the tab.

### PDF export
- *Write repeated bars once, with repeat signs*: repeated passages print once between repeat signs with "3x", with first and second endings when the last bar differs. Optionally nearly alike bars (1 or 2 notes different) fold too, marked ≈. The dialog shows how many bars will print.
- The PDF dialog also has bars per row and note values on/off. These choices are shared with the page view's *Layout* menu, so the page shows what will print.

### Guitar sound and effects
- **Effects**: a new plug-in between the guitar and the reverb with five clean pedals: Vibrato, Tremolo, Phaser, Chorus and Delay. Each has a power switch and its own knobs; the chips across the top show which pedal you are editing and light up when it is on. The chorus and delay make the guitar stereo (wide chorus, echoes alternating left and right).
- The delay can follow the song's tempo: 1/4, 1/8 dotted, 1/8, 1/4 triplet or 1/16, or a free time in ms.
- Effect presets: Clean, Shimmer chorus, Vintage vibrato, Surf tremolo, Slow phaser, Ambient echoes and Dream.
- New guitars: **Classical nylon (Ichiyanagi)**, a real classical guitar recorded with one microphone (natural and bright), installed with `tools/fetch_soundfont_ichiyanagi.sh` (CC BY-NC 4.0), and a **12-string acoustic** from GeneralUser GS. Every guitar plays at the same loudness.
- The sampled steel-string and 12-string guitars no longer sound muffled. Their SoundFont keeps the filter low and opens it with velocity through a filter envelope, which FretLogic did not read; the treble was about 35 dB too low. Now the pluck is bright and the tone mellows as the note rings, as the bank intends, and the 12-string's octave strings can be heard. Both are levelled again.
- The lowest notes of the Ichiyanagi guitar (E2 to G#2) are no longer filtered at 1 kHz. A knock layer's filter was applied to the whole note.

## 1.0.0 - 2026-12-06

### Piano roll and editing (FL Studio workflow)
- Right-click or right-drag deletes notes. Shift+right-click mutes them (grey); **M** mutes in every view.
- Muted notes are left out of playback, PDF and MIDI export.
- Dragging a note edge resizes every selected note by the same amount. A velocity lane sits under the piano roll.
- Empty projects: draw notes without audio, then let *Suggest Tuning & Capo* pick a tuning from 3 notes. Rows reach down to the lowest preset tuning.

### Sound and mix
- Sound and Mix live in the right panel; the Sound dialog is gone.
- Sound controls are knobs. An envelope view draws a real note. New Release control. The reverb is a small plug-in-style module with a decay display.
- Attack and Sustain shape every guitar voice audibly. Sampled notes start at the pluck.
- Mix: channel strips with live meters. **Alt+1/2/3** focuses one track, **Alt+Shift+1/2/3** mutes, **Alt+0** turns all on.

### Timeline, lanes and analysis
- Lanes are channels: volume, mute and *Reference Only* per lane, saved in the project.
- *File › Import Audio as Reference…*: audio you hear but don't analyse.
- Analyse what you select: a clip, a lane, or the loop range in a lane. Only that part's notes are replaced.
- Notes are tinted by the lane they were analysed from.
- Split button (✂) in the transport bar. The Recording card was removed from the left panel; *Store Audio in Project* is in the File menu.
- Clips never overlap on a lane: a dragged clip stops flush against its neighbour (or jumps past it), and trims stop at the neighbour.
- Clip-by-clip analysis keeps one tempo map and one set of bar lines for the whole song. Notes keep the time they were played when the tempo map changes.

### Interface
- Fixed left and right columns that slide in and out with one click. Dialogs have no minimize/maximize.
- Smooth animations (*View › Animations* turns them off). Follow playhead glides with some padding.
- *Return to start* after playback is on by default.
- Theme switching updates every part of the window.
- Faster piano roll and timeline when editing and playing many notes.

### Build
- `build.cmd release X.Y.Z` makes a release; `build.cmd` finds Git Bash itself (a plain `bash` can be WSL).

## 0.3.0 - 2026-12-05

First packaged version: guitar transcription (Basic Pitch and a guitar model), tab editor with Page, Timeline and Piano Roll views, free timing with tempo tracking, techniques, sampled guitar playback, recording onto timeline lanes, MIDI import, PDF and MIDI export, and a Windows installer.
