# SoundFonts for tab playback

`GeneralUser-GS.sf2` (32 MB, not in git) gives FretLogic its sampled guitars: steel,
nylon, clean and jazz electric, played from the General MIDI guitar presets. Install it
with `tools/fetch_soundfont.sh`, which downloads GeneralUser GS v2.0.3 by S. Christian
Collins from https://github.com/mrbumpy409/GeneralUser-GS at a pinned commit and checks
its SHA-256. The build copies it to `build/soundfonts/`.

Licence: free to use for music creation and in software projects, private or commercial
(`LICENSE-GeneralUser-GS.txt`). Without the file, FretLogic plays the tab with its
built-in Karplus-Strong synthesiser.
