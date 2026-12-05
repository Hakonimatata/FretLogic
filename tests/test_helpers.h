#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "core/project.h"

namespace fltest {

inline std::filesystem::path sourceDir() { return std::filesystem::path(FL_SOURCE_DIR); }
inline std::filesystem::path modelPath() { return sourceDir() / "resources" / "models" / "basic_pitch.onnx"; }

inline std::filesystem::path tempDir(const std::string& name) {
    auto d = std::filesystem::temp_directory_path() / ("fretlogic_tests_" + name);
    std::filesystem::remove_all(d);
    std::filesystem::create_directories(d);
    return d;
}

// A tab note at a musical position (constant 120 BPM, 4/4 default tempo map).
inline fl::TabNote tabNote(const fl::Instrument& inst, int string, int fret, fl::Tick start, fl::Tick dur = fl::kPPQ) {
    fl::TabNote n;
    n.id = "n" + std::to_string(start) + "_" + std::to_string(string);
    n.position = {string, fret};
    n.pitch = inst.pitchAt(n.position);
    n.startTick = start;
    n.durationTicks = dur;
    n.onsetS = static_cast<double>(start) / fl::kPPQ * 0.5;
    n.durationS = static_cast<double>(dur) / fl::kPPQ * 0.5;
    return n;
}

}  // namespace fltest
