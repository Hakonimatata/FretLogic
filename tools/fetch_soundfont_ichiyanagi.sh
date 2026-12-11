#!/bin/sh
# Installs resources/soundfonts/Classical-Guitar_Ichiyanagi-v1_03.sf2 (22 MB, not in git): a
# real classical guitar (Kazuo/Kunihiko Ichiyanagi, 2004) recorded and sampled by Kazuma
# Yamamoto, SoundFont by Ziya Mete Demircan (HEDSound). Licence CC BY-NC 4.0
# (LICENSE-Ichiyanagi.txt): free for non-commercial use, music made with it is free to use.
# Gives the "Classical nylon (Ichiyanagi)" voices in Sound > Instrument. Downloaded from the
# author's link on https://hedsounds.blogspot.com/2020/03/classical-guitar-ichiyanagi-custom.html
# and checked by SHA-256. The next build copies it to build/soundfonts/.
set -e
cd "$(dirname "$0")/.."
DST=resources/soundfonts/Classical-Guitar_Ichiyanagi-v1_03.sf2
SHA=c0ae2e0c4b3efb98b3af49ac553e2ab3bb23258bf4832c3146f94b26cd9236f1
ZIPSHA=69fd8ec1db97131a2cd28343455d2c901aca9083bc8fb7a6611e1ee6cd24ee13
URL="https://drive.google.com/uc?export=download&id=1Wib1vV4PRNOhjXg0KAR7s-OQLsT3SE_0"
if [ -f "$DST" ] && [ "$(sha256sum "$DST" | cut -d' ' -f1)" = "$SHA" ]; then
    echo "Already installed: $DST"
    exit 0
fi
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
curl -fL "$URL" -o "$TMP/ichiyanagi.zip"
if [ "$(sha256sum "$TMP/ichiyanagi.zip" | cut -d' ' -f1)" != "$ZIPSHA" ]; then
    echo "Checksum mismatch: download refused" >&2
    exit 1
fi
unzip -q -o "$TMP/ichiyanagi.zip" Classical-Guitar_Ichiyanagi-v1_03.sf2 -d "$TMP"
if [ "$(sha256sum "$TMP/Classical-Guitar_Ichiyanagi-v1_03.sf2" | cut -d' ' -f1)" != "$SHA" ]; then
    echo "Checksum mismatch in the zip: refused" >&2
    exit 1
fi
mv "$TMP/Classical-Guitar_Ichiyanagi-v1_03.sf2" "$DST"
echo "Installed $DST; rebuild to copy it next to FretLogic.exe"
