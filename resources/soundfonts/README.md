# SoundFonts for tab playback

`GeneralUser-GS.sf2` (32 MB, not in git) gives FretLogic its sampled guitars: steel,
nylon, clean and jazz electric, played from the General MIDI guitar presets. Install it
with `tools/fetch_soundfont.sh`, which downloads GeneralUser GS v2.0.3 by S. Christian
Collins from https://github.com/mrbumpy409/GeneralUser-GS at a pinned commit and checks
its SHA-256. The build copies it to `build/soundfonts/`.

Licence: free to use for music creation and in software projects, private or commercial
(`LICENSE-GeneralUser-GS.txt`). Without the file, FretLogic plays the tab with its
built-in Karplus-Strong synthesiser.

`Classical-Guitar_Ichiyanagi-v1_03.sf2` (22 MB, not in git) is a real classical guitar
(Kazuo/Kunihiko Ichiyanagi, 2004) recorded with one condenser microphone and sampled by
Kazuma Yamamoto; SoundFont by Ziya Mete Demircan (HEDSound,
https://hedsounds.blogspot.com/2020/03/classical-guitar-ichiyanagi-custom.html). It gives the
"Classical nylon (Ichiyanagi)" voices: bank 0 (its natural tone) and bank 8 (a brighter edit).
Install it with `tools/fetch_soundfont_ichiyanagi.sh`, which checks the download's SHA-256.

Licence: CC BY-NC 4.0 (`LICENSE-Ichiyanagi.txt`): free to share and adapt for
non-commercial use, with credit; music made with it is free to use.
