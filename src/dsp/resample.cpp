#include "dsp/resample.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <stdexcept>

namespace fl {

namespace {

constexpr double kPi = 3.14159265358979323846;

double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    const double q = x * x / 4.0;
    for (int k = 1; k < 50; ++k) {
        term *= q / (k * k);
        sum += term;
        if (term < 1e-12 * sum) break;
    }
    return sum;
}

struct Kernel {
    int L = 1, M = 1, halfWidth = 0;
    std::vector<float> table;  // [phase][2*halfWidth] taps
};

Kernel makeKernel(int srIn, int srOut) {
    const int g = std::gcd(srIn, srOut);
    Kernel k;
    k.L = srOut / g;
    k.M = srIn / g;
    const double scale = std::min(1.0, static_cast<double>(k.L) / k.M);  // cutoff scale
    const double cutoff = 0.95 * scale;
    constexpr double kZeroCrossings = 16.0;
    k.halfWidth = static_cast<int>(std::ceil(kZeroCrossings / scale));
    const double beta = 8.6;
    const double i0beta = besselI0(beta);
    const int taps = 2 * k.halfWidth;
    k.table.resize(static_cast<size_t>(k.L) * static_cast<size_t>(taps));
    for (int phase = 0; phase < k.L; ++phase) {
        const double frac = static_cast<double>(phase) / k.L;  // output position fraction
        double norm = 0.0;
        float* row = &k.table[static_cast<size_t>(phase) * static_cast<size_t>(taps)];
        for (int t = 0; t < taps; ++t) {
            // input sample index offset relative to floor(position)
            const double d = (t - k.halfWidth + 1) - frac;
            const double xw = d / k.halfWidth;
            double w = 0.0;
            if (std::abs(xw) <= 1.0) w = besselI0(beta * std::sqrt(1.0 - xw * xw)) / i0beta;
            const double arg = kPi * cutoff * d;
            const double sinc = std::abs(arg) < 1e-12 ? 1.0 : std::sin(arg) / arg;
            const double v = cutoff * sinc * w;
            row[t] = static_cast<float>(v);
            norm += v;
        }
        if (norm != 0.0)
            for (int t = 0; t < taps; ++t) row[t] = static_cast<float>(row[t] / norm);
    }
    return k;
}

void resampleStrided(const float* in, size_t inFrames, size_t inStride, float* out, size_t outFrames,
                     size_t outStride, const Kernel& k) {
    const int taps = 2 * k.halfWidth;
    for (size_t j = 0; j < outFrames; ++j) {
        // Position in input samples = j * M / L (exact rational arithmetic).
        const uint64_t num = static_cast<uint64_t>(j) * static_cast<uint64_t>(k.M);
        const long base = static_cast<long>(num / static_cast<uint64_t>(k.L));
        const int phase = static_cast<int>(num % static_cast<uint64_t>(k.L));
        const float* row = &k.table[static_cast<size_t>(phase) * static_cast<size_t>(taps)];
        double acc = 0.0;
        const long first = base - k.halfWidth + 1;
        for (int t = 0; t < taps; ++t) {
            const long idx = first + t;
            if (idx < 0 || idx >= static_cast<long>(inFrames)) continue;
            acc += static_cast<double>(row[t]) * in[static_cast<size_t>(idx) * inStride];
        }
        out[j * outStride] = static_cast<float>(acc);
    }
}

size_t outputLength(size_t n, int srIn, int srOut) {
    return static_cast<size_t>(std::llround(static_cast<double>(n) * srOut / srIn));
}

}  // namespace

std::vector<float> resampleMono(const std::vector<float>& x, int srIn, int srOut) {
    if (srIn <= 0 || srOut <= 0) throw std::invalid_argument("Sample rates must be positive");
    if (srIn == srOut) return x;
    const Kernel k = makeKernel(srIn, srOut);
    std::vector<float> y(outputLength(x.size(), srIn, srOut));
    resampleStrided(x.data(), x.size(), 1, y.data(), y.size(), 1, k);
    return y;
}

std::vector<float> resampleInterleaved(const std::vector<float>& x, int channels, int srIn, int srOut) {
    if (channels <= 0) throw std::invalid_argument("Channel count must be positive");
    if (srIn == srOut) return x;
    const Kernel k = makeKernel(srIn, srOut);
    const size_t inFrames = x.size() / static_cast<size_t>(channels);
    const size_t outFrames = outputLength(inFrames, srIn, srOut);
    std::vector<float> y(outFrames * static_cast<size_t>(channels));
    for (int c = 0; c < channels; ++c)
        resampleStrided(x.data() + c, inFrames, static_cast<size_t>(channels), y.data() + c, outFrames,
                        static_cast<size_t>(channels), k);
    return y;
}

}  // namespace fl
