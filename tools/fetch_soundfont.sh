#!/bin/sh
# Installs resources/soundfonts/GeneralUser-GS.sf2 (32 MB, not in git): the SoundFont
# behind the sampled guitars (Sound > Instrument "… (sampled)"). GeneralUser GS v2.0.3 by
# S. Christian Collins, free to use, also in software (LICENSE-GeneralUser-GS.txt).
# Downloaded from the author's GitHub repository at a pinned commit and checked by SHA-256.
# The next build copies it to build/soundfonts/.
set -e
cd "$(dirname "$0")/.."
DST=resources/soundfonts/GeneralUser-GS.sf2
SHA=9575028c7a1f589f5770fccc8cff2734566af40cd26ed836944e9a5152688cfe
URL=https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/684543d5e5efaef08d02be50dcda8d552478fa60/GeneralUser-GS.sf2
if [ -f "$DST" ] && [ "$(sha256sum "$DST" | cut -d' ' -f1)" = "$SHA" ]; then
    echo "Already installed: $DST"
    exit 0
fi
SPIKE=research/spikes/_downloads/sf2/GeneralUser-GS.sf2
if [ -f "$SPIKE" ] && [ "$(sha256sum "$SPIKE" | cut -d' ' -f1)" = "$SHA" ]; then
    cp "$SPIKE" "$DST"
else
    curl -fL "$URL" -o "$DST.part"
    if [ "$(sha256sum "$DST.part" | cut -d' ' -f1)" != "$SHA" ]; then
        rm -f "$DST.part"
        echo "Checksum mismatch: download refused" >&2
        exit 1
    fi
    mv "$DST.part" "$DST"
fi
echo "Installed $DST; rebuild to copy it next to FretLogic.exe"
