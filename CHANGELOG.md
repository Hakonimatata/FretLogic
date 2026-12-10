# Changelog

All notable changes to FretLogic. Versions follow [semantic versioning](https://semver.org):

- **MAJOR**: big changes, or project files that older versions cannot open.
- **MINOR**: new features (typically one work round from Description.md).
- **PATCH**: bug fixes only.

New entries go under **Unreleased**. `build.cmd release X.Y.Z` turns that heading into the version and date.

## Unreleased

### One row of buttons
- The main toolbar is gone. Its buttons joined the transport bar: the panel buttons at its ends, *Follow Playhead* as a small button after Return to Start, Undo, Redo and one *Export ▾* button (PDF, MIDI). New, Open and Save are in the File menu (Ctrl+N, O, S); Import and Analyze were there twice and are now only in the transport bar, where Analyze follows the selection.
- In a narrow window the transport bar gets compact (Analyze and Export show only their icon, the clock time hides) instead of making the window wider.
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
- A slide (or hammer-on/pull-off) can always be removed: also when the note before it no longer fits or has gone, from the note it starts on, and by clicking the slide line or slur itself (it selects the note; press / or H).
- **Quick legato** (Ctrl+L, as in FL Studio): each selected note lasts until the next note starts (nothing selected: a hint, no change). Also a toolbar button. Loop on/off moved to Ctrl+Shift+L.
- The loop range (right-drag in the timeline) is tinted over the clips, and its edges can be dragged (Alt: no snapping).

### Page view
- A *Layout* menu in the page view's toolbar: *Show What Repeats* tints the first pass with "×N" and later passes with "= bars" (alike) or "≈ bars" (nearly alike); *Write Repeats Once* condenses the page with repeat signs, and the playhead goes over the repeated bars again on each pass.
- Bars per row: flowing as before, or a fixed 2, 3, 4, 5, 6 or 8 per row.
- *Show Note Values* turns rhythm (stems, beams, rests) on or off, leaving only the tab.

### PDF export
- *Write repeated bars once, with repeat signs*: repeated passages print once between repeat signs with "3x", with first and second endings when the last bar differs. Optionally nearly alike bars (1 or 2 notes different) fold too, marked ≈. The dialog shows how many bars will print.
- The PDF dialog also has bars per row and note values on/off. These choices are shared with the page view's *Layout* menu, so the page shows what will print.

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
