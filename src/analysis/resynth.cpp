#include "analysis/resynth.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <future>
#include <thread>

#include "pocketfft_hdronly.h"

namespace fl {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Stft {
    size_t nfft = 4096, hop = 441;
    std::vector<float> window;
    std::vector<int> binOf;  // FFT bin -> semitone bin (-1 = ignored)
    explicit Stft(int sampleRate) {
        const double scale = sampleRate / 22050.0;
        nfft = 1;
        while (static_cast<double>(nfft) < 4096.0 * scale * 0.75) nfft <<= 1;
        hop = static_cast<size_t>(std::lround(0.02 * sampleRate));
        window.resize(nfft);
        for (size_t i = 0; i < nfft; ++i) window[i] = static_cast<float>(0.5 - 0.5 * std::cos(2 * kPi * i / (nfft - 1)));
        binOf.assign(nfft / 2 + 1, -1);
        for (size_t k = 1; k <= nfft / 2; ++k) {
            const double f = static_cast<double>(k) * sampleRate / static_cast<double>(nfft);
            if (f < 60.0) continue;
            const int m = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(f / 440.0))) - SemitoneGram::kLo;
            if (m >= 0 && m < SemitoneGram::kBins) binOf[k] = m;
        }
    }
};

// Semitone magnitudes of `x` for frames [0, frames), frame f starting at sample f * hop + offset
// (offset may be negative: samples before the buffer are zero).
std::vector<float> gram(const Stft& st, const std::vector<float>& x, long offset, int frames) {
    std::vector<float> out(static_cast<size_t>(frames) * SemitoneGram::kBins, 0.f);
    std::vector<float> frame(st.nfft);
    std::vector<std::complex<float>> spec(st.nfft / 2 + 1);
    std::vector<double> power(SemitoneGram::kBins);
    const pocketfft::shape_t shape{st.nfft};
    const pocketfft::stride_t sIn{sizeof(float)}, sOut{sizeof(std::complex<float>)};
    for (int f = 0; f < frames; ++f) {
        const long a = static_cast<long>(f) * static_cast<long>(st.hop) + offset;
        bool any = false;
        for (size_t i = 0; i < st.nfft; ++i) {
            const long k = a + static_cast<long>(i);
            const float v = k >= 0 && k < static_cast<long>(x.size()) ? x[static_cast<size_t>(k)] : 0.f;
            frame[i] = v * st.window[i];
            any = any || v != 0.f;
        }
        if (!any) continue;
        pocketfft::r2c(shape, sIn, sOut, 0, true, frame.data(), spec.data(), 1.0f);
        std::fill(power.begin(), power.end(), 0.0);
        for (size_t k = 1; k < spec.size(); ++k)
            if (st.binOf[k] >= 0) power[static_cast<size_t>(st.binOf[k])] += std::norm(spec[k]);
        for (int b = 0; b < SemitoneGram::kBins; ++b)
            out[static_cast<size_t>(f) * SemitoneGram::kBins + static_cast<size_t>(b)] =
                static_cast<float>(std::sqrt(power[static_cast<size_t>(b)]));
    }
    return out;
}

struct Patch {
    int f0 = 0, frames = 0;  // global frame range
    long s0 = 0;             // onset sample in the recording
    std::vector<float> mag;  // frames x kBins
};

}  // namespace

SemitoneGram semitoneGram(const std::vector<float>& audio, int sampleRate) {
    const Stft st(sampleRate);
    SemitoneGram g;
    g.hopS = static_cast<double>(st.hop) / sampleRate;
    g.frames = static_cast<int>(audio.size() / st.hop) + 1;
    g.mag = gram(st, audio, 0, g.frames);
    return g;
}

std::vector<ResynthFit> fitResynthesis(const std::vector<ResynthNote>& notes, const std::vector<float>& audio,
                                       int sampleRate, double audioStartS, const GuitarVoice& voice,
                                       int stringCount, const ResynthSettings& s) {
    std::vector<ResynthFit> fits(notes.size());
    if (notes.empty() || audio.empty() || voice.sampleRate() != sampleRate) return fits;
    const Stft st(sampleRate);
    const SemitoneGram orig = semitoneGram(audio, sampleRate);
    const int B = SemitoneGram::kBins;

    // One patch per note: the note rendered alone, framed on the recording's grid.
    std::vector<Patch> patches(notes.size());
    const unsigned workers = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
    std::vector<std::future<void>> jobs;
    for (unsigned w = 0; w < workers; ++w)
        jobs.push_back(std::async(std::launch::async, [&, w] {
            for (size_t i = w; i < notes.size(); i += workers) {
                const ResynthNote& n = notes[i];
                PerformanceNote pn;
                pn.pitch = n.pitch;
                pn.string = n.position.string;
                pn.fret = n.position.fret;
                pn.startS = 0.0;
                pn.durationS = std::clamp(n.durationS, 0.05, s.maxNoteS);
                pn.velocity = 0.8;
                std::vector<float> a = voice.renderNote(pn, stringCount);
                a.resize(std::min(a.size(), static_cast<size_t>((s.maxNoteS + 0.3) * sampleRate)));
                const long s0 = std::lround((n.onsetS - audioStartS) * sampleRate);
                // First frame whose window reaches the onset.
                const long first = std::max(0L, (s0 - static_cast<long>(st.nfft)) / static_cast<long>(st.hop) + 1);
                const long last = std::min<long>(orig.frames - 1,
                                                 (s0 + static_cast<long>(a.size())) / static_cast<long>(st.hop));
                Patch& p = patches[i];
                p.s0 = s0;
                if (last < first) continue;
                p.f0 = static_cast<int>(first);
                p.frames = static_cast<int>(last - first + 1);
                p.mag = gram(st, a, first * static_cast<long>(st.hop) - s0, p.frames);
            }
        }));
    for (auto& j : jobs) j.get();

    // Floor for what the notes do not model (noise, room): a low percentile of the recording.
    std::vector<float> sorted(orig.mag);
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<long>(sorted.size() / 5), sorted.end());
    const double floorMag = std::max(1e-6, static_cast<double>(sorted[sorted.size() / 5]));

    std::vector<double> g(notes.size(), 1.0);
    std::vector<double> model(orig.mag.size(), 0.0);
    auto rebuild = [&] {
        std::fill(model.begin(), model.end(), floorMag);
        for (size_t i = 0; i < patches.size(); ++i)
            for (int f = 0; f < patches[i].frames; ++f)
                for (int b = 0; b < B; ++b)
                    model[static_cast<size_t>(patches[i].f0 + f) * B + b] +=
                        g[i] * patches[i].mag[static_cast<size_t>(f) * B + b];
    };
    // Start from one common gain that matches the overall level.
    {
        double o = 0, m = 0;
        for (const Patch& p : patches)
            for (int f = 0; f < p.frames; ++f)
                for (int b = 0; b < B; ++b) {
                    o += orig.at(p.f0 + f, b);
                    m += p.mag[static_cast<size_t>(f) * B + b];
                }
        const double start = m > 0 ? o / m : 1.0;
        std::fill(g.begin(), g.end(), start);
    }
    for (int it = 0; it < s.iterations; ++it) {
        rebuild();
        for (size_t i = 0; i < patches.size(); ++i) {
            const Patch& p = patches[i];
            double num = 0, den = 0;
            for (int f = 0; f < p.frames; ++f)
                for (int b = 0; b < B; ++b) {
                    const double w = p.mag[static_cast<size_t>(f) * B + b];
                    if (w <= 0) continue;
                    const size_t k = static_cast<size_t>(p.f0 + f) * B + b;
                    num += w * orig.mag[k] / model[k];
                    den += w;
                }
            if (den > 0) g[i] *= num / den;
        }
    }
    rebuild();
    // KL divergence of the patch region with and without the note.
    auto kl = [](double o, double v) { return o > 0 ? o * std::log(o / v) - o + v : v; };
    for (size_t i = 0; i < patches.size(); ++i) {
        const Patch& p = patches[i];
        double with = 0, without = 0;
        for (int f = 0; f < p.frames; ++f)
            for (int b = 0; b < B; ++b) {
                const double w = g[i] * p.mag[static_cast<size_t>(f) * B + b];
                if (w <= 0) continue;
                const size_t k = static_cast<size_t>(p.f0 + f) * B + b;
                with += kl(orig.mag[k], model[k]);
                without += kl(orig.mag[k], std::max(floorMag, model[k] - w));
            }
        fits[i].gain = g[i];
        fits[i].explained = without > 0 ? std::clamp((without - with) / without, 0.0, 1.0) : 0.0;
    }
    // Unexplained rise at the onset: frames centred ~60 ms before and ~60 ms after it.
    for (size_t i = 0; i < patches.size(); ++i) {
        const Patch& p = patches[i];
        if (p.frames == 0) continue;
        const long half = static_cast<long>(st.nfft / 2), hop = static_cast<long>(st.hop);
        const long lag = std::lround(0.06 * sampleRate);
        const long fb = (p.s0 - lag - half) / hop, fa = (p.s0 + lag - half) / hop;
        if (fb < 0 || fa >= orig.frames || fa < p.f0 || fa >= p.f0 + p.frames) continue;
        double ro = 0, rm = 0, level = 0;
        for (int b = 0; b < B; ++b) {
            const double w = p.mag[static_cast<size_t>(fa - p.f0) * B + b];
            if (w <= 0) continue;
            const double mine = g[i] * w;
            const double before = fb >= p.f0 ? g[i] * p.mag[static_cast<size_t>(fb - p.f0) * B + b] : 0.0;
            const size_t ka = static_cast<size_t>(fa) * B + b, kb = static_cast<size_t>(fb) * B + b;
            ro += w * std::max(0.0, static_cast<double>(orig.mag[ka]) - orig.mag[kb]);
            rm += w * std::max(0.0, (model[ka] - mine) - (model[kb] - before));
            level += w * orig.mag[ka];
        }
        fits[i].rise = level > 0 ? std::clamp((ro - rm) / level, 0.0, 1.0) : 0.0;
    }
    // Relative gain: against the tab notes nearby (the level of the playing changes).
    for (size_t i = 0; i < notes.size(); ++i) {
        std::vector<double> near;
        for (size_t j = 0; j < notes.size(); ++j)
            if (!notes[j].candidate && j != i && std::abs(notes[j].onsetS - notes[i].onsetS) < 5.0 && g[j] > 0)
                near.push_back(g[j]);
        if (near.empty()) continue;
        std::nth_element(near.begin(), near.begin() + static_cast<long>(near.size() / 2), near.end());
        fits[i].relGain = g[i] / std::max(1e-12, near[near.size() / 2]);
    }
    return fits;
}

}  // namespace fl
