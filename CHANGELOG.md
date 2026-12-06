# Changelog

All notable changes to FretLogic. Versions follow [semantic versioning](https://semver.org):

- **MAJOR**: big changes, or project files that older versions cannot open.
- **MINOR**: new features (typically one work round from Description.md).
- **PATCH**: bug fixes only.

New entries go under **Unreleased**. `build.cmd release X.Y.Z` turns that heading into the version and date.

## Unreleased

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
