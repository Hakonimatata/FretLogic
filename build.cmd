@echo off
rem FretLogic build script.
rem   build.cmd           build (Release) and run the tests
rem   build.cmd run       build and start FretLogic
rem   build.cmd package   build, test and create the installer dist\FretLogic-Setup-<version>.exe
rem                       (plus dist\FretLogic-<version>-win64.zip); installs Inno Setup on first use
rem   build.cmd clean     remove build folders
rem The toolchain (Qt, MinGW, CMake, Ninja, ONNX Runtime) is installed in .toolchain\ on first use.
setlocal
cd /d "%~dp0"

set "TC=%~dp0.toolchain"
set "QT=%TC%\Qt\6.10.2\mingw_64"

if /i "%~1"=="clean" (
    if exist build rmdir /s /q build
    if exist build-release rmdir /s /q build-release
    if exist dist rmdir /s /q dist
    echo Cleaned.
    exit /b 0
)

rem --- toolchain (first run only) -------------------------------------------
if not exist "%QT%\bin\Qt6Core.dll" goto setup
if not exist "%TC%\onnxruntime\lib\onnxruntime.dll" goto setup
goto env
:setup
echo == Installing toolchain into .toolchain\ (one time, a few minutes)...
where bash >nul 2>nul || (echo ERROR: Git Bash is required ^(https://git-scm.com^). & exit /b 1)
where uv >nul 2>nul || (echo ERROR: uv is required ^(https://docs.astral.sh/uv/^). & exit /b 1)
bash tools/setup_toolchain.sh || (echo ERROR: toolchain setup failed. & exit /b 1)

:env
set "PATH=%TC%\Qt\Tools\mingw1310_64\bin;%TC%\Qt\Tools\CMake_64\bin;%TC%\Qt\Tools\Ninja;%QT%\bin;%PATH%"
set "CMAKE_PREFIX_PATH=%QT%"

if /i "%~1"=="package" (
    if not exist "%TC%\InnoSetup\ISCC.exe" bash tools/setup_toolchain.sh
    bash tools/package.sh || exit /b 1
    exit /b 0
)

rem --- configure + build ------------------------------------------------------
echo == Configuring
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release >nul || (echo ERROR: CMake configure failed. & exit /b 1)
echo == Building
cmake --build build || (echo ERROR: build failed. & exit /b 1)

if /i "%~1"=="run" (
    start "" "build\FretLogic.exe"
    exit /b 0
)

echo == Testing
pushd build
.\fl_tests.exe --reporter compact
set "RESULT=%ERRORLEVEL%"
popd
if not "%RESULT%"=="0" (echo ERROR: tests failed. & exit /b 1)
echo.
echo Done. Start the program with:  build\FretLogic.exe   (or: build.cmd run)
exit /b 0
