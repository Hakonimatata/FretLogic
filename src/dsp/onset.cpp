#include "dsp/onset.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

#include "pocketfft_hdronly.h"

namespace fl {

OnsetEnvelope onsetEnvelope(const std::vector<float>& input, int sampleRate) {
    OnsetEnvelope env;
    const double scale = sampleRate / 22050.0;
    size_t nfft = 2048;
    while (static_cast<double>(nfft) < 2048 * scale * 0.75) nfft *= 2;
    while (static_cast<double>(nfft) > 2048 * scale * 1.5 && nfft > 256) nfft /= 2;
    const size_t hop = std::max<size_t>(1, static_cast<size_t>(std::lround(512 * scale)));
    env.frameRate = static_cast<double>(sampleRate) / static_cast<double>(hop);
    // Centred frames: frame f is centred on sample f * hop, so timeOf(f) is the
    // time of the analysed audio (no half-window bias).
    std::vector<float> mono(nfft / 2, 0.f);
    mono.insert(mono.end(), input.begin(), input.end());
    mono.resize(mono.size() + nfft / 2, 0.f);
    if (input.empty()) return env;

    const size_t nFrames = 1 + (mono.size() - nfft) / hop;
    const size_t nBins = nfft / 2 + 1;
    const size_t maxBin = std::min(nBins, static_cast<size_t>(8000.0 / sampleRate * static_cast<double>(nfft)));
    std::vector<float> window(nfft);
    for (size_t i = 0; i < nfft; ++i)
        window[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * static_cast<double>(i) / nfft));

    std::vector<float> frame(nfft);
    std::vector<std::complex<float>> spec(nBins);
    std::vector<float> prev(maxBin, 0.f), cur(maxBin);
    env.values.assign(nFrames, 0.f);
    const pocketfft::shape_t shape{nfft};
    const pocketfft::stride_t sIn{sizeof(float)}, sOut{sizeof(std::complex<float>)};
    for (size_t f = 0; f < nFrames; ++f) {
        for (size_t i = 0; i < nfft; ++i) frame[i] = mono[f * hop + i] * window[i];
        pocketfft::r2c(shape, sIn, sOut, 0, true, frame.data(), spec.data(), 1.0f);
        float flux = 0.f;
        for (size_t b = 1; b < maxBin; ++b) {
            cur[b] = std::log1p(100.f * std::abs(spec[b]));
            if (f > 0) flux += std::max(0.f, cur[b] - prev[b]);
        }
        env.values[f] = flux;
        std::swap(prev, cur);
    }
    // Remove slowly varying level (local mean over ~0.5 s) and normalise.
    const size_t w = std::max<size_t>(1, static_cast<size_t>(env.frameRate * 0.25));
    std::vector<double> csum(nFrames + 1, 0.0);
    for (size_t i = 0; i < nFrames; ++i) csum[i + 1] = csum[i] + env.values[i];
    std::vector<float> out(nFrames);
    for (size_t i = 0; i < nFrames; ++i) {
        const size_t a = i > w ? i - w : 0, b = std::min(nFrames, i + w + 1);
        const double mean = (csum[b] - csum[a]) / static_cast<double>(b - a);
        out[i] = static_cast<float>(std::max(0.0, env.values[i] - mean));
    }
    double sq = 0.0;
    for (float v : out) sq += static_cast<double>(v) * v;
    const double sd = std::sqrt(sq / std::max<size_t>(1, nFrames));
    if (sd > 0)
        for (float& v : out) v = static_cast<float>(v / sd);
    env.values = std::move(out);
    return env;
}

}  // namespace fl
