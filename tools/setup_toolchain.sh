#!/usr/bin/env bash
# Installs the FretLogic C++ toolchain into ./.toolchain without admin rights:
# Qt 6 (MinGW build, LGPL), MinGW-w64 GCC, CMake and Ninja (official Qt mirrors),
# plus ONNX Runtime (MIT) prebuilt binaries and Inno Setup (for the installer). Re-running is safe.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TC="$ROOT/.toolchain"
QT_VERSION="${QT_VERSION:-6.10.2}"
ORT_VERSION="${ORT_VERSION:-1.32.0}"
AQT="uvx --python 3.12 --from aqtinstall aqt"
mkdir -p "$TC"

if [ ! -d "$TC/Qt/$QT_VERSION/mingw_64" ]; then
  $AQT install-qt windows desktop "$QT_VERSION" win64_mingw --outputdir "$TC/Qt" --archives qtbase qttools
fi
if [ ! -d "$TC/Qt/Tools/mingw1310_64" ]; then
  $AQT install-tool windows desktop tools_mingw1310 qt.tools.win64_mingw1310 --outputdir "$TC/Qt"
fi
if [ ! -d "$TC/Qt/Tools/CMake_64" ]; then
  $AQT install-tool windows desktop tools_cmake --outputdir "$TC/Qt"
fi
if [ ! -d "$TC/Qt/Tools/Ninja" ]; then
  $AQT install-tool windows desktop tools_ninja --outputdir "$TC/Qt"
fi
if [ ! -d "$TC/onnxruntime" ]; then
  # Official Microsoft NuGet package (MIT): headers + prebuilt win-x64 DLL.
  curl -sL -o "$TC/ort.nupkg"     "https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/$ORT_VERSION/microsoft.ml.onnxruntime.$ORT_VERSION.nupkg"
  mkdir -p "$TC/ort_pkg" "$TC/onnxruntime/include" "$TC/onnxruntime/lib"
  (cd "$TC/ort_pkg" && unzip -q -o ../ort.nupkg)
  cp "$TC"/ort_pkg/build/native/include/*.h "$TC/onnxruntime/include/"
  cp "$TC"/ort_pkg/runtimes/win-x64/native/* "$TC/onnxruntime/lib/"
  cp "$TC/ort_pkg/LICENSE" "$TC/onnxruntime/LICENSE" 2>/dev/null || true
  cp "$TC/ort_pkg/ThirdPartyNotices.txt" "$TC/onnxruntime/" 2>/dev/null || true
  rm -rf "$TC/ort_pkg" "$TC/ort.nupkg"
fi
INNO_VERSION="${INNO_VERSION:-6.7.4}"
INNO_SHA256="a549929319f9120716677c685535ca4671e4b937b5fdc87e2585f32d8eb30e8c"  # innosetup-6.7.4.exe
if [ ! -f "$TC/InnoSetup/ISCC.exe" ]; then
  # Inno Setup (free; signed by its maker, Pyrsys B.V.) builds the one-file installer in
  # tools/package.sh. Installed for the current user only, in portable mode, into .toolchain/.
  INNO_EXE="$TC/innosetup-$INNO_VERSION.exe"
  curl -sL -o "$INNO_EXE" "https://github.com/jrsoftware/issrc/releases/download/is-${INNO_VERSION//./_}/innosetup-$INNO_VERSION.exe"
  if [ "$INNO_VERSION" = "6.7.4" ]; then
    echo "$INNO_SHA256 *$INNO_EXE" | sha256sum -c - >/dev/null || { echo "Inno Setup download: checksum mismatch"; rm -f "$INNO_EXE"; exit 1; }
  fi
  # MSYS must not turn the /OPTIONS into paths.
  MSYS2_ARG_CONV_EXCL='*' "$INNO_EXE" /CURRENTUSER /PORTABLE=1 /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /NOICONS \
      "/DIR=$(cygpath -w "$TC/InnoSetup")"
  rm -f "$INNO_EXE"
fi
echo "Toolchain ready in $TC"
