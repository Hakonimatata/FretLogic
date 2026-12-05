#include "playback/metronome.h"

#include <cmath>

namespace fl {

std::vector<float> renderMetronome(const TempoMap& tempo, double durationS, int sampleRate) {
    std::vector<float> out(static_cast<size_t>(durationS * sampleRate) + 1, 0.f);
    const Tick beatTicks = tempo.timeSignature().ticksPerBeat();
    const Tick barTicks = tempo.timeSignature().ticksPerBar();
    const double clickS = 0.03;
    for (Tick t = 0;; t += beatTicks) {
        const double s = tempo.ticksToSeconds(static_cast<double>(t));
        if (s > durationS) break;
        const bool down = t % barTicks == 0;
        const double f = down ? 1760.0 : 1320.0;
        const float amp = down ? 0.5f : 0.32f;
        const size_t start = static_cast<size_t>(s * sampleRate);
        const size_t n = static_cast<size_t>(clickS * sampleRate);
        for (size_t i = 0; i < n && start + i < out.size(); ++i) {
            const double tt = static_cast<double>(i) / sampleRate;
            out[start + i] += amp * static_cast<float>(std::sin(2 * 3.14159265358979 * f * tt) * std::exp(-tt / 0.006));
        }
    }
    return out;
}

}  // namespace fl
