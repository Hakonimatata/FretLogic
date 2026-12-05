#include "analysis/dynamics.h"

#include <algorithm>
#include <cmath>

#include "analysis/techniques.h"

namespace fl {

double noteLevelDb(const std::vector<float>& audio, int sampleRate, const DetectedNote& n, const DynamicsSettings& st) {
    const double t0 = n.onsetS + st.startS;
    const double t1 = t0 + std::min(st.windowS, std::max(0.02, n.durationS()));
    const double e = harmonicEnergy(audio, sampleRate, n.pitch, t0, t1);
    // Per-second energy, so short windows (very short notes) compare fairly.
    return 10.0 * std::log10(e / std::max(1e-3, t1 - t0) + 1e-12);
}

void estimateDynamics(std::vector<DetectedNote>& notes, const std::vector<float>& audio, int sampleRate,
                      const DynamicsSettings& st) {
    if (notes.empty() || audio.empty()) return;
    std::vector<double> level;
    level.reserve(notes.size());
    for (const DetectedNote& n : notes) level.push_back(noteLevelDb(audio, sampleRate, n, st));
    std::vector<double> sorted = level;
    std::sort(sorted.begin(), sorted.end());
    const size_t k = std::min(sorted.size() - 1,
                              static_cast<size_t>(std::lround(st.referencePercentile * (sorted.size() - 1))));
    const double ref = sorted[k];
    for (size_t i = 0; i < notes.size(); ++i) {
        const double v = st.referenceVelocity + 0.75 * (level[i] - ref) / st.rangeDb;
        notes[i].velocity = std::clamp(v, st.minVelocity, 1.0);
    }
}

}  // namespace fl
