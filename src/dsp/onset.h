#pragma once
// Onset strength envelope (log-magnitude spectral flux).

#include <vector>

namespace fl {

struct OnsetEnvelope {
    std::vector<float> values;  // >= 0, normalised to unit standard deviation
    double frameRate = 0.0;     // frames per second
    double timeOf(size_t frame) const { return static_cast<double>(frame) / frameRate; }
};

// mono: audio at sampleRate. Uses a 2048-point STFT with 512-sample hop at 22.05 kHz
// (or the equivalent durations at other rates).
OnsetEnvelope onsetEnvelope(const std::vector<float>& mono, int sampleRate);

}  // namespace fl
