#include "dsp/tempo.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace fl {

namespace {

double logGaussianWeight(double bpm, double priorBpm) {
    const double x = std::log2(bpm / priorBpm);
    return std::exp(-0.5 * x * x / (1.0 * 1.0));  // one-octave standard deviation
}

}  // namespace

TempoEstimate estimateTempo(const OnsetEnvelope& env, double minBpm, double maxBpm, double priorBpm) {
    TempoEstimate est;
    const auto& o = env.values;
    const double fps = env.frameRate;
    if (o.size() < 16 || fps <= 0) return est;

    const size_t minLag = static_cast<size_t>(std::floor(fps * 60.0 / maxBpm));
    const size_t maxLag = std::min(o.size() - 1, static_cast<size_t>(std::ceil(fps * 60.0 / minBpm)));
    if (maxLag <= minLag + 2) return est;

    std::vector<double> ac(maxLag + 2, 0.0);
    for (size_t lag = minLag; lag <= maxLag + 1 && lag < o.size(); ++lag) {
        double s = 0.0;
        for (size_t i = lag; i < o.size(); ++i) s += static_cast<double>(o[i]) * o[i - lag];
        ac[lag] = s / static_cast<double>(o.size() - lag);
    }
    size_t best = minLag;
    double bestScore = -1.0, sumScore = 0.0;
    std::vector<double> weighted(maxLag + 2, 0.0);
    for (size_t lag = minLag; lag <= maxLag; ++lag) {
        const double bpm = 60.0 * fps / static_cast<double>(lag);
        weighted[lag] = std::max(0.0, ac[lag]) * logGaussianWeight(bpm, priorBpm);
        sumScore += weighted[lag];
        if (weighted[lag] > bestScore) {
            bestScore = weighted[lag];
            best = lag;
        }
    }
    // Parabolic interpolation around the peak for sub-frame period resolution.
    double lag = static_cast<double>(best);
    if (best > minLag && best < maxLag) {
        const double a = weighted[best - 1], b = weighted[best], c = weighted[best + 1];
        const double den = a - 2 * b + c;
        if (std::abs(den) > 1e-12) lag += std::clamp(0.5 * (a - c) / den, -0.5, 0.5);
    }
    est.bpm = 60.0 * fps / lag;
    const double mean = sumScore / static_cast<double>(maxLag - minLag + 1);
    est.confidence = bestScore > 0 ? std::clamp(1.0 - mean / bestScore, 0.0, 1.0) : 0.0;

    // Dynamic-programming beat tracking.
    const double period = lag;
    constexpr double kTightness = 100.0;
    const size_t n = o.size();
    std::vector<double> score(n), localScore(n);
    std::vector<long> backlink(n, -1);
    // Smooth the envelope with a Gaussian of width period/32 (as in Ellis 2007).
    const double sigma = std::max(1.0, period / 32.0);
    const int half = static_cast<int>(std::ceil(3 * sigma));
    for (size_t i = 0; i < n; ++i) {
        double s = 0.0;
        for (int k = -half; k <= half; ++k) {
            const long j = static_cast<long>(i) + k;
            if (j >= 0 && j < static_cast<long>(n)) s += o[static_cast<size_t>(j)] * std::exp(-0.5 * k * k / (sigma * sigma));
        }
        localScore[i] = s;
    }
    const long pMin = static_cast<long>(std::round(period / 2)), pMax = static_cast<long>(std::round(period * 2));
    for (size_t i = 0; i < n; ++i) {
        double bestPrev = -std::numeric_limits<double>::infinity();
        long arg = -1;
        for (long d = pMin; d <= pMax; ++d) {
            const long j = static_cast<long>(i) - d;
            if (j < 0) break;
            const double pen = std::log(static_cast<double>(d) / period);
            const double cand = score[static_cast<size_t>(j)] - kTightness * pen * pen;
            if (cand > bestPrev) {
                bestPrev = cand;
                arg = j;
            }
        }
        score[i] = localScore[i] + (arg >= 0 ? std::max(0.0, bestPrev) : 0.0);
        backlink[i] = (arg >= 0 && bestPrev > 0) ? arg : -1;
    }
    // Start backtracking from the best-scoring frame in the last period.
    const size_t tailStart = n > static_cast<size_t>(period) ? n - static_cast<size_t>(period) : 0;
    size_t cur = tailStart;
    for (size_t i = tailStart; i < n; ++i)
        if (score[i] > score[cur]) cur = i;
    std::vector<double> beats;
    long c = static_cast<long>(cur);
    while (c >= 0) {
        beats.push_back(env.timeOf(static_cast<size_t>(c)));
        c = backlink[static_cast<size_t>(c)];
    }
    std::reverse(beats.begin(), beats.end());
    est.beatTimes = std::move(beats);
    return est;
}

double tempoFromOnsets(const std::vector<double>& onsetTimes, double minBpm, double maxBpm) {
    if (onsetTimes.size() < 3) return 0.0;
    // Build a pulse train envelope at 100 fps and reuse the autocorrelation estimator.
    OnsetEnvelope env;
    env.frameRate = 100.0;
    const double end = *std::max_element(onsetTimes.begin(), onsetTimes.end()) + 1.0;
    env.values.assign(static_cast<size_t>(end * env.frameRate) + 1, 0.f);
    for (double t : onsetTimes) {
        const long i = std::lround(t * env.frameRate);
        for (int k = -2; k <= 2; ++k) {
            const long j = i + k;
            if (j >= 0 && j < static_cast<long>(env.values.size()))
                env.values[static_cast<size_t>(j)] += static_cast<float>(std::exp(-0.5 * k * k));
        }
    }
    return estimateTempo(env, minBpm, maxBpm).bpm;
}

std::pair<double, double> fitConstantBeats(const std::vector<double>& beats) {
    const size_t n = beats.size();
    if (n < 2) return {0.5, beats.empty() ? 0.0 : beats.front()};
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (size_t i = 0; i < n; ++i) {
        const double x = static_cast<double>(i);
        sx += x;
        sy += beats[i];
        sxx += x * x;
        sxy += x * beats[i];
    }
    const double dn = static_cast<double>(n);
    const double period = (dn * sxy - sx * sy) / (dn * sxx - sx * sx);
    const double offset = (sy - period * sx) / dn;
    return {period, offset};
}

}  // namespace fl
