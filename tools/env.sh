# Source this file to put the local toolchain on PATH:  source tools/env.sh
FL_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
FL_QT="$FL_ROOT/.toolchain/Qt/6.10.2/mingw_64"
export PATH="$FL_ROOT/.toolchain/Qt/Tools/mingw1310_64/bin:$FL_ROOT/.toolchain/Qt/Tools/CMake_64/bin:$FL_ROOT/.toolchain/Qt/Tools/Ninja:$FL_QT/bin:$PATH"
export CMAKE_PREFIX_PATH="$FL_QT"
