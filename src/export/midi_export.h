#pragma once
// Standard MIDI File export (format 1, per the MIDI 1.0 SMF specification).
// Track 0: tempo map and time signature. Track 1: the guitar, one MIDI channel
// per string (channel = string - 1), the common convention that lets guitar
// software recover string assignments.

#include <cstdint>
#include <filesystem>
#include <vector>

#include "core/project.h"

namespace fl {

std::vector<uint8_t> buildMidiFile(const Project& p);
void exportMidi(const Project& p, const std::filesystem::path& file);  // throws std::runtime_error

}  // namespace fl
