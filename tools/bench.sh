#!/bin/sh
# Development helper: build fl_bench and run it on a benchmark song.
#   sh tools/bench.sh [song] [options]     song = folder in benchmark/ (default army_dreamers)
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; TC="$ROOT/.toolchain"; cd "$ROOT"
export PATH="$TC/Qt/Tools/mingw1310_64/bin:$TC/Qt/Tools/CMake_64/bin:$TC/Qt/Tools/Ninja:$TC/Qt/6.10.2/mingw_64/bin:$PATH"
cmake --build build --target fl_bench 2>&1 | grep -E "error|warning: unused" | head -20
SONG=army_dreamers
case "$1" in ""|-*) ;; *) SONG="$1"; shift ;; esac
cd build && ./fl_bench.exe "../benchmark/$SONG/reference.json" "$@"
