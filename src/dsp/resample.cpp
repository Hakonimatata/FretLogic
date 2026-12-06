#include "dsp/resample.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <stdexcept>
#include <thread>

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

// Output frames [j0, j1) of one channel. Every output sample is computed on its own, so
// ranges can run on different threads with identical results.
void resampleStrided(const float* in, size_t inFrames, size_t inStride, float* out, size_t j0, size_t j1,
                     size_t outStride, const Kernel& k) {
    const int taps = 2 * k.halfWidth;
    const long n = static_cast<long>(inFrames);
    for (size_t j = j0; j < j1; ++j) {
        // Position in input samples = j * M / L (exact rational arithmetic).
        const uint64_t num = static_cast<uint64_t>(j) * static_cast<uint64_t>(k.M);
        const long base = static_cast<long>(num / static_cast<uint64_t>(k.L));
        const int phase = static_cast<int>(num % static_cast<uint64_t>(k.L));
        const float* row = &k.table[static_cast<size_t>(phase) * static_cast<size_t>(taps)];
        double acc = 0.0;
        const long first = base - k.halfWidth + 1;
        if (first >= 0 && first + taps <= n) {  // inside the signal: no bounds checks
            const float* src = in + static_cast<size_t>(first) * inStride;
            for (int t = 0; t < taps; ++t) acc += static_cast<double>(row[t]) * src[static_cast<size_t>(t) * inStride];
        } else {
            for (int t = 0; t < taps; ++t) {
                const long idx = first + t;
                if (idx < 0 || idx >= n) continue;
                acc += static_cast<double>(row[t]) * in[static_cast<size_t>(idx) * inStride];
            }
        }
        out[j * outStride] = static_cast<float>(acc);
    }
}

// Splits the output of every channel over the CPU cores (a long recording converts in a
// fraction of the time; short ones stay on the calling thread).
void resampleParallel(const float* in, size_t inFrames, int channels, float* out, size_t outFrames, const Kernel& k) {
    const size_t ch = static_cast<size_t>(channels);
    const size_t work = outFrames * ch;
    const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    const size_t threads = work < 400000 ? 1 : std::min<size_t>(cores, 16);
    if (threads <= 1) {
        for (size_t c = 0; c < ch; ++c) resampleStrided(in + c, inFrames, ch, out + c, 0, outFrames, ch, k);
        return;
    }
    const size_t chunk = (outFrames + threads - 1) / threads;
    std::vector<std::thread> pool;
    for (size_t t = 0; t < threads; ++t) {
        const size_t j0 = t * chunk, j1 = std::min(outFrames, j0 + chunk);
        if (j0 >= j1) break;
        pool.emplace_back([=, &k] {
            for (size_t c = 0; c < ch; ++c) resampleStrided(in + c, inFrames, ch, out + c, j0, j1, ch, k);
        });
    }
    for (std::thread& th : pool) th.join();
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
    resampleParallel(x.data(), x.size(), 1, y.data(), y.size(), k);
    return y;
}

std::vector<float> resampleInterleaved(const std::vector<float>& x, int channels, int srIn, int srOut) {
    if (channels <= 0) throw std::invalid_argument("Channel count must be positive");
    if (srIn == srOut) return x;
    const Kernel k = makeKernel(srIn, srOut);
    const size_t inFrames = x.size() / static_cast<size_t>(channels);
    const size_t outFrames = outputLength(inFrames, srIn, srOut);
    std::vector<float> y(outFrames * static_cast<size_t>(channels));
    resampleParallel(x.data(), inFrames, channels, y.data(), outFrames, k);
    return y;
}

}  // namespace fl
