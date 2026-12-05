#pragma once
// Metronome click track rendered from the tempo map (accented downbeats).

#include <vector>

#include "core/timing.h"

namespace fl {

std::vector<float> renderMetronome(const TempoMap& tempo, double durationS, int sampleRate);

}  // namespace fl
