#!/usr/bin/env bash
# Builds a Release and assembles a self-contained Windows distribution:
#   dist/FretLogic/                       the program folder (Qt, MinGW runtime, ONNX Runtime,
#                                         models, sampled guitars, licences)
#   dist/FretLogic-<version>-win64.zip    the same folder zipped (portable, no install)
#   dist/FretLogic-Setup-<version>.exe    one-file installer (Inno Setup; see installer/FretLogic.iss)
# Usage: tools/package.sh   (from the repository root, in Git Bash)
# The installer needs Inno Setup 6.7+: tools/setup_toolchain.sh installs it into .toolchain/.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
source tools/env.sh

BUILD="$ROOT/build-release"
cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DFRETLOGIC_BUILD_TESTS=ON >/dev/null
cmake --build "$BUILD"
echo "== running tests"
(cd "$BUILD" && ./fl_tests.exe --reporter compact)

VERSION="$(grep -m1 -oE 'VERSION [0-9]+\.[0-9]+\.[0-9]+' CMakeLists.txt | cut -d' ' -f2)"
DIST="$ROOT/dist/FretLogic"
rm -rf "$ROOT/dist"
mkdir -p "$DIST"
cp "$BUILD/FretLogic.exe" "$DIST/"
cp "$BUILD/onnxruntime.dll" "$DIST/"
cp -r "$BUILD/models" "$DIST/"
cp -r "$BUILD/soundfonts" "$DIST/"
# The optional big files: warn when they are missing (the app then falls back).
[ -f "$DIST/models/guitar_gaps.onnx" ] ||
    echo "WARNING: no guitar model - run tools/fetch_guitar_model.sh (the package gets Basic Pitch only)"
[ -f "$DIST/soundfonts/GeneralUser-GS.sf2" ] ||
    echo "WARNING: no SoundFont - run tools/fetch_soundfont.sh (the package gets the synth guitar only)"
[ -f "$DIST/soundfonts/Classical-Guitar_Ichiyanagi-v1_03.sf2" ] ||
    echo "WARNING: no Ichiyanagi SoundFont - run tools/fetch_soundfont_ichiyanagi.sh (the package lacks that nylon guitar)"
echo "== windeployqt"
windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw \
    --skip-plugin-types generic,networkinformation,tls,qmltooling "$DIST/FretLogic.exe" >/dev/null
# windeployqt copies the MinGW runtime when it is on PATH; make sure it is there.
for dll in libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll; do
    [ -f "$DIST/$dll" ] || cp "$(dirname "$(command -v g++)")/$dll" "$DIST/"
done
cp README.md THIRD_PARTY_NOTICES.txt "$DIST/"
mkdir -p "$DIST/licenses"
cp resources/licenses/*.txt "$DIST/licenses/"
cp resources/models/LICENSE-basic-pitch.txt "$DIST/licenses/"
cp resources/models/LICENSE-guitar-model.txt "$DIST/licenses/"
cp resources/soundfonts/LICENSE-GeneralUser-GS.txt "$DIST/licenses/"
cp resources/soundfonts/LICENSE-Ichiyanagi.txt "$DIST/licenses/"
cp .toolchain/onnxruntime/LICENSE "$DIST/licenses/LICENSE-onnxruntime.txt"
cp .toolchain/onnxruntime/ThirdPartyNotices.txt "$DIST/licenses/ThirdPartyNotices-onnxruntime.txt"
cp third_party/miniaudio/LICENSE "$DIST/licenses/LICENSE-miniaudio.txt"
cp third_party/miniz/LICENSE "$DIST/licenses/LICENSE-miniz.txt"
cp third_party/pocketfft/LICENSE.md "$DIST/licenses/LICENSE-pocketfft.txt"

ZIP="$ROOT/dist/FretLogic-$VERSION-win64.zip"
(cd "$ROOT/dist" && cmake -E tar cf "$ZIP" --format=zip FretLogic)

# ---- installer
ISCC=""
for c in "$ROOT/.toolchain/InnoSetup/ISCC.exe" "${LOCALAPPDATA:-}/Programs/Inno Setup 6/ISCC.exe" \
         "/c/Program Files (x86)/Inno Setup 6/ISCC.exe" "/c/Program Files/Inno Setup 6/ISCC.exe"; do
    if [ -f "$c" ]; then ISCC="$c"; break; fi
done
[ -n "$ISCC" ] || ISCC="$(command -v iscc 2>/dev/null || true)"
if [ -n "$ISCC" ]; then
    echo "== installer (Inno Setup)"
    # MSYS must not turn ISCC's /D options into paths.
    MSYS2_ARG_CONV_EXCL='*' "$ISCC" /Q "/DAppVersion=$VERSION" "/DSourceDir=$(cygpath -w "$DIST")" \
        "/DOutputDir=$(cygpath -w "$ROOT/dist")" "$(cygpath -w "$ROOT/installer/FretLogic.iss")"
else
    echo "NOTE: Inno Setup not found - no installer built. Run tools/setup_toolchain.sh to install it."
fi
echo "== done"
du -sh "$DIST" "$ROOT"/dist/*.zip "$ROOT"/dist/*.exe 2>/dev/null || true
