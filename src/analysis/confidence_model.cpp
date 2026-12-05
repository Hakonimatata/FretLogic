#include "analysis/confidence_model.h"

#include <algorithm>
#include <cmath>

namespace fl {

void measureModelEvidence(std::vector<DetectedNote>& notes, const Activations& acts) {
    for (DetectedNote& n : notes) {
        const int p = n.pitch - kBasicPitchMidiOffset;
        if (p < 0 || p >= kBasicPitchPitches || acts.frames == 0) continue;
        const int f0 = acts.frameAt(n.onsetS);
        double on = 0.0, frame = 0.0;
        for (int f = std::max(0, f0 - 2); f <= std::min(acts.frames - 1, f0 + 2); ++f)
            on = std::max(on, static_cast<double>(acts.onsetAt(f, p)));
        const int f1 = std::min(acts.frames, acts.frameAt(n.onsetS + 0.1));
        int count = 0;
        for (int f = f0; f < f1; ++f, ++count) frame += acts.noteAt(f, p);
        n.bpOnset = on;
        n.bpFrame = count ? frame / count : 0.0;
    }
}

double combinedConfidence(NoteModel model, double confidence, double bpOnset, double bpFrame, double support) {
    if (bpOnset < 0 || bpFrame < 0) return confidence;  // not measured (old projects, other sources)
    const double s = support < 0 ? 0.5 : support;
    // Weights from tools/bench.cpp --resynth-csv on the tuning songs (logistic regression).
    double z;
    if (model == NoteModel::Guitar)
        z = -4.4664 + 3.1136 * confidence + 2.3349 * bpOnset + 3.8083 * bpFrame + 1.0610 * s;
    else
        z = -6.7113 - 2.3071 * confidence + 8.1664 * bpOnset + 4.3397 * bpFrame + 2.0379 * s;
    return 1.0 / (1.0 + std::exp(-z));
}

}  // namespace fl
