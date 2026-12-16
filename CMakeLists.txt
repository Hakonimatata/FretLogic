cmake_minimum_required(VERSION 3.24)

project(FretLogic
    VERSION 1.1.0
    DESCRIPTION "Intelligent guitar transcription and tablature studio"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(FRETLOGIC_BUILD_TESTS "Build unit and integration tests" ON)
option(FRETLOGIC_BUILD_APP "Build the GUI application" ON)

set(FL_TOOLCHAIN_DIR "${CMAKE_SOURCE_DIR}/.toolchain" CACHE PATH "Local toolchain directory")
set(ONNXRUNTIME_ROOT "${FL_TOOLCHAIN_DIR}/onnxruntime" CACHE PATH "ONNX Runtime (include/, lib/)")

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets)
qt_standard_project_setup()

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

# ---------------------------------------------------------------- third party
add_library(fl_thirdparty STATIC
    third_party/miniaudio/miniaudio_impl.c
    third_party/miniz/miniz.c)
target_include_directories(fl_thirdparty SYSTEM PUBLIC
    third_party/miniaudio
    third_party/miniz
    third_party/pocketfft)
target_compile_definitions(fl_thirdparty PUBLIC MA_NO_ENCODING MA_NO_GENERATION MA_NO_ENGINE MA_NO_NODE_GRAPH)
set_target_properties(fl_thirdparty PROPERTIES C_STANDARD 11)
if(NOT MSVC)
    target_compile_options(fl_thirdparty PRIVATE -w)
endif()

add_library(onnxruntime SHARED IMPORTED GLOBAL)
set_target_properties(onnxruntime PROPERTIES
    IMPORTED_LOCATION "${ONNXRUNTIME_ROOT}/lib/onnxruntime.dll"
    IMPORTED_IMPLIB "${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib"
    INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_ROOT}/include")
if(NOT MSVC)
    # MinGW links directly against the DLL (the ORT C API is a plain C ABI).
    set_target_properties(onnxruntime PROPERTIES IMPORTED_IMPLIB "${ONNXRUNTIME_ROOT}/lib/onnxruntime.dll")
endif()

# ---------------------------------------------------------------- engine (no Qt)
add_library(fl_engine STATIC
    src/core/pitch.cpp
    src/core/instrument.cpp
    src/core/timing.cpp
    src/core/ids.cpp
    src/core/project.cpp
    src/core/warp.cpp
    src/dsp/resample.cpp
    src/dsp/peaks.cpp
    src/dsp/onset.cpp
    src/dsp/tempo.cpp
    src/dsp/timestretch.cpp
    src/audio/audio_file.cpp
    src/audio/clip_mix.cpp
    src/analysis/basic_pitch.cpp
    src/analysis/note_cleanup.cpp
    src/analysis/techniques.cpp
    src/analysis/resynth.cpp
    src/analysis/confidence_model.cpp
    src/analysis/dynamics.cpp
    src/analysis/guitar_model.cpp
    src/analysis/live.cpp
    src/analysis/pipeline.cpp
    src/guitar/fretboard.cpp
    src/guitar/fingering.cpp
    src/guitar/playability.cpp
    src/tab/quantize.cpp
    src/tab/meter.cpp
    src/tab/beat_track.cpp
    src/tab/rhythm.cpp
    src/tab/repetition.cpp
    src/tab/repeats.cpp
    src/tab/pattern_fill.cpp
    src/playback/performance.cpp
    src/playback/karplus.cpp
    src/playback/humanize.cpp
    src/playback/envelope_shape.cpp
    src/playback/soundfont.cpp
    src/playback/voices.cpp
    src/playback/sound.cpp
    src/playback/effects.cpp
    src/playback/tab_render.cpp
    src/playback/transport.cpp
    src/playback/metronome.cpp
    src/audio_io/audio_output.cpp
    src/audio_io/audio_input.cpp
    src/app/edit_history.cpp
    src/app/editing.cpp
    src/app/alike.cpp
    src/app/midi_import.cpp
    src/app/clips.cpp
    src/app/warp.cpp
    src/app/flags.cpp)
target_include_directories(fl_engine PUBLIC src)
target_link_libraries(fl_engine PUBLIC fl_thirdparty onnxruntime)

# ---------------------------------------------------------------- persistence + export (Qt Core/Gui, no widgets)
add_library(fl_io STATIC
    src/project/project_file.cpp
    src/project/autosave.cpp
    src/project/sound_presets.cpp
    src/export/tab_layout.cpp
    src/export/pdf_export.cpp
    src/export/midi_export.cpp
    src/export/mp4_writer.cpp
    src/export/video_export.cpp
    src/bench/benchmark.cpp)
target_link_libraries(fl_io PUBLIC fl_engine Qt6::Core Qt6::Gui)
if(WIN32)
    # Video export (export/mp4_writer.cpp): Windows' own H.264/AAC encoders.
    target_link_libraries(fl_io PRIVATE mfplat mfreadwrite mfuuid ole32)
endif()

# ---------------------------------------------------------------- benchmark CLI (development tool, not shipped)
add_executable(fl_bench tools/bench.cpp)
target_link_libraries(fl_bench PRIVATE fl_io)

# ---------------------------------------------------------------- application
if(FRETLOGIC_BUILD_APP)
configure_file(resources/fretlogic.rc.in ${CMAKE_BINARY_DIR}/fretlogic.rc @ONLY)
qt_add_executable(FretLogic WIN32
    src/main.cpp
    src/gui/theme.cpp
    src/gui/theme_dialog.cpp
    src/gui/palette.cpp
    src/gui/icons.cpp
    src/gui/timeline.cpp
    src/gui/waveform_view.cpp
    src/gui/tab_view.cpp
    src/gui/tab_editor.cpp
    src/gui/page_view.cpp
    src/gui/tab_pane.cpp
    src/gui/piano_roll.cpp
    src/gui/panels.cpp
    src/gui/project_bar.cpp
    src/gui/inspector.cpp
    src/gui/layout_panel.cpp
    src/gui/transport_bar.cpp
    src/gui/sound_panel.cpp
    src/gui/sound_overlay.cpp
    src/gui/motion.cpp
    src/gui/knob.cpp
    src/gui/sound_views.cpp
    src/gui/recorder.cpp
    src/gui/transcribing.cpp
    src/gui/midi_import_dialog.cpp
    src/gui/controller.cpp
    src/gui/main_window.cpp
    ${CMAKE_BINARY_DIR}/fretlogic.rc)
target_link_libraries(FretLogic PRIVATE fl_io Qt6::Widgets)
target_compile_definitions(FretLogic PRIVATE FL_VERSION="${PROJECT_VERSION}")
if(WIN32)
    target_link_libraries(FretLogic PRIVATE shell32 ole32 dwmapi)
endif()

# Regenerates resources/fretlogic.ico from the vector logo (run manually: cmake --build build --target icon).
add_executable(fl_make_icon EXCLUDE_FROM_ALL tools/make_icon.cpp src/gui/icons.cpp src/gui/theme.cpp src/gui/palette.cpp src/gui/motion.cpp)
target_include_directories(fl_make_icon PRIVATE src)
target_link_libraries(fl_make_icon PRIVATE Qt6::Widgets)
if(WIN32)
    target_link_libraries(fl_make_icon PRIVATE dwmapi)
endif()
add_custom_target(icon
    COMMAND fl_make_icon "${CMAKE_SOURCE_DIR}/resources/fretlogic.ico" "${CMAKE_SOURCE_DIR}/resources/fretlogic.png"
    DEPENDS fl_make_icon)
# Regenerates the installer artwork in resources/installer/ (cmake --build build --target installer_art).
add_executable(fl_make_installer_art EXCLUDE_FROM_ALL tools/make_installer_art.cpp src/gui/icons.cpp src/gui/theme.cpp src/gui/palette.cpp src/gui/motion.cpp)
target_include_directories(fl_make_installer_art PRIVATE src)
target_link_libraries(fl_make_installer_art PRIVATE Qt6::Widgets)
if(WIN32)
    target_link_libraries(fl_make_installer_art PRIVATE dwmapi)
endif()
add_custom_target(installer_art
    COMMAND fl_make_installer_art "${CMAKE_SOURCE_DIR}/resources/installer"
    DEPENDS fl_make_installer_art)
set_target_properties(FretLogic PROPERTIES OUTPUT_NAME "FretLogic")

# Runtime files next to the executable: ONNX Runtime and the transcription model.
add_custom_command(TARGET FretLogic POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ONNXRUNTIME_ROOT}/lib/onnxruntime.dll" "$<TARGET_FILE_DIR:FretLogic>"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:FretLogic>/models"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/resources/models/basic_pitch.onnx" "$<TARGET_FILE_DIR:FretLogic>/models/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/resources/models/LICENSE-basic-pitch.txt" "$<TARGET_FILE_DIR:FretLogic>/models/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/resources/models/LICENSE-guitar-model.txt" "$<TARGET_FILE_DIR:FretLogic>/models/"
    # Optional (about 99 MB, not in git): tools/fetch_guitar_model.sh creates it.
    COMMAND ${CMAKE_COMMAND} -DSRC="${CMAKE_SOURCE_DIR}/resources/models/guitar_gaps.onnx"
            -DDST="$<TARGET_FILE_DIR:FretLogic>/models" -P "${CMAKE_SOURCE_DIR}/cmake/copy_if_exists.cmake"
    # Optional (32 MB, not in git): tools/fetch_soundfont.sh installs the sampled guitars.
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:FretLogic>/soundfonts"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/resources/soundfonts/LICENSE-GeneralUser-GS.txt" "$<TARGET_FILE_DIR:FretLogic>/soundfonts/"
    COMMAND ${CMAKE_COMMAND} -DSRC="${CMAKE_SOURCE_DIR}/resources/soundfonts/GeneralUser-GS.sf2"
            -DDST="$<TARGET_FILE_DIR:FretLogic>/soundfonts" -P "${CMAKE_SOURCE_DIR}/cmake/copy_if_exists.cmake"
    # Optional (22 MB, not in git, CC BY-NC 4.0): tools/fetch_soundfont_ichiyanagi.sh.
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/resources/soundfonts/LICENSE-Ichiyanagi.txt" "$<TARGET_FILE_DIR:FretLogic>/soundfonts/"
    COMMAND ${CMAKE_COMMAND} -DSRC="${CMAKE_SOURCE_DIR}/resources/soundfonts/Classical-Guitar_Ichiyanagi-v1_03.sf2"
            -DDST="$<TARGET_FILE_DIR:FretLogic>/soundfonts" -P "${CMAKE_SOURCE_DIR}/cmake/copy_if_exists.cmake")

# Make the build folder runnable on its own (double-click / any terminal): copy the Qt DLLs,
# plugins and the MinGW runtime next to the executable.
if(WIN32)
    get_target_property(_qmake Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qtbin "${_qmake}" DIRECTORY)
    find_program(WINDEPLOYQT windeployqt HINTS "${_qtbin}" REQUIRED)
    add_custom_command(TARGET FretLogic POST_BUILD
        COMMAND "${WINDEPLOYQT}" --no-translations --no-system-d3d-compiler --no-opengl-sw --verbose 0
                --skip-plugin-types generic,networkinformation,tls,qmltooling "$<TARGET_FILE:FretLogic>"
        COMMENT "Deploying Qt runtime next to FretLogic.exe")
    if(MINGW)
        get_filename_component(_mingwbin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        foreach(_dll libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
            add_custom_command(TARGET FretLogic POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_mingwbin}/${_dll}" "$<TARGET_FILE_DIR:FretLogic>")
        endforeach()
    endif()
endif()
endif()

# ---------------------------------------------------------------- tests
if(FRETLOGIC_BUILD_TESTS)
    enable_testing()
    add_library(catch2_main STATIC third_party/catch2/catch_amalgamated.cpp)
    target_include_directories(catch2_main SYSTEM PUBLIC third_party/catch2)
    target_compile_definitions(catch2_main PUBLIC CATCH_AMALGAMATED_CUSTOM_MAIN)
    add_executable(fl_tests
        tests/main.cpp
        tests/test_pitch.cpp
        tests/test_instrument.cpp
        tests/test_timing.cpp
        tests/test_dsp.cpp
        tests/test_synth.cpp
        tests/test_transport.cpp
        tests/test_basic_pitch.cpp
        tests/test_tempo.cpp
        tests/test_fingering.cpp
        tests/test_quantize.cpp
        tests/test_editing.cpp
        tests/test_project_file.cpp
        tests/test_export.cpp
        tests/test_pipeline.cpp
        tests/test_round1.cpp
        tests/test_detection.cpp
    tests/test_rubato.cpp
    tests/test_dynamics.cpp
    tests/test_guitar_model.cpp
    tests/test_live.cpp
    tests/test_round4.cpp
    tests/test_round5.cpp
    tests/test_sound.cpp
    tests/test_clips.cpp
    tests/test_round6.cpp
    tests/test_round7.cpp
    tests/test_round8.cpp
    tests/test_round9.cpp
    tests/test_round10.cpp
    tests/test_round11.cpp
    tests/test_round12.cpp
    tests/test_clip_tempo.cpp
    tests/test_midi_import.cpp
    tests/test_round13.cpp
    tests/test_effects.cpp
    tests/test_sf2_modulators.cpp
    tests/test_round18.cpp
    tests/test_round19.cpp
    tests/test_accent.cpp
    tests/test_round20.cpp
    tests/test_compact.cpp
    tests/test_round21.cpp
    src/gui/palette.cpp)
    target_link_libraries(fl_tests PRIVATE fl_io catch2_main)
    target_include_directories(fl_tests PRIVATE tests)
    target_compile_definitions(fl_tests PRIVATE FL_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_custom_command(TARGET fl_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ONNXRUNTIME_ROOT}/lib/onnxruntime.dll" "$<TARGET_FILE_DIR:fl_tests>")
    add_test(NAME fl_tests COMMAND fl_tests)
endif()
