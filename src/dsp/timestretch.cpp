#include "dsp/timestretch.h"

#include <algorithm>
#include <cmath>

namespace fl {

std::vector<float> timeStretch(const std::vector<float>& x, int channels, int sampleRate, double speed,
                               const std::atomic<bool>* cancel) {
    if (channels <= 0 || x.empty() || std::abs(speed - 1.0) < 1e-6) return x;
    speed = std::clamp(speed, 0.25, 4.0);
    const size_t C = static_cast<size_t>(channels);
    const long inFrames = static_cast<long>(x.size() / C);
    const long N = std::max(256L, static_cast<long>(0.046 * sampleRate)) & ~1L;  // window
    const long Hs = N / 2;                                                       // synthesis hop
    const double Ha = static_cast<double>(Hs) * speed;                           // analysis hop
    const long tol = static_cast<long>(0.012 * sampleRate);                      // search +-tolerance
    const long outFrames = static_cast<long>(static_cast<double>(inFrames) / speed) + N;

    std::vector<float> win(static_cast<size_t>(N));
    for (long i = 0; i < N; ++i)
        win[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * static_cast<double>(i) / static_cast<double>(N)));
    std::vector<float> mono(static_cast<size_t>(inFrames));
    for (long i = 0; i < inFrames; ++i) {
        float s = 0;
        for (size_t c = 0; c < C; ++c) s += x[static_cast<size_t>(i) * C + c];
        mono[static_cast<size_t>(i)] = s;
    }
    auto at = [&](long i) { return (i >= 0 && i < inFrames) ? mono[static_cast<size_t>(i)] : 0.f; };

    std::vector<float> out(static_cast<size_t>(outFrames) * C, 0.f);
    std::vector<float> norm(static_cast<size_t>(outFrames), 0.f);
    long prevPos = 0;  // input position of the previous chosen segment
    for (long k = 0;; ++k) {
        if ((k & 63) == 0 && cancel && cancel->load()) return {};
        const long outPos = k * Hs;
        const long nominal = static_cast<long>(std::lround(static_cast<double>(k) * Ha));
        if (nominal >= inFrames || outPos + N > outFrames) break;
        long best = nominal;
        if (k > 0) {
            // The natural continuation of the previous segment is at prevPos + Hs; find the
            // candidate around `nominal` that best matches it (decimated correlation).
            const long natural = prevPos + Hs;
            double bestScore = -1e30;
            for (long d = -tol; d <= tol; d += 2) {
                const long cand = nominal + d;
                if (cand < 0 || cand + N > inFrames + N / 2) continue;
                double s = 0;
                for (long i = 0; i < N; i += 4) s += static_cast<double>(at(cand + i)) * at(natural + i);
                if (s > bestScore) {
                    bestScore = s;
                    best = cand;
                }
            }
        }
        prevPos = best;
        for (long i = 0; i < N; ++i) {
            const long src = best + i;
            if (src < 0 || src >= inFrames) continue;
            const float w = win[static_cast<size_t>(i)];
            const size_t o = static_cast<size_t>(outPos + i);
            for (size_t c = 0; c < C; ++c) out[o * C + c] += w * x[static_cast<size_t>(src) * C + c];
            norm[o] += w;
        }
    }
    const long finalFrames = static_cast<long>(static_cast<double>(inFrames) / speed);
    out.resize(static_cast<size_t>(finalFrames) * C);
    for (long i = 0; i < finalFrames; ++i) {
        const float n = norm[static_cast<size_t>(i)];
        if (n > 1e-3f)
            for (size_t c = 0; c < C; ++c) out[static_cast<size_t>(i) * C + c] /= n;
    }
    return out;
}

}  // namespace fl
