#include "playback/sound.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace fl {

const std::vector<ReverbPreset>& reverbPresets() {
    static const std::vector<ReverbPreset> p = {
        {"Off", {0.0, 0.55, 0.5, 12.0, 0.9}},
        {"Small room", {0.14, 0.30, 0.55, 4.0, 0.7}},
        {"Studio", {0.18, 0.55, 0.50, 12.0, 0.9}},
        {"Hall", {0.26, 0.80, 0.40, 25.0, 1.0}},
        {"Church", {0.34, 0.95, 0.30, 40.0, 1.0}},
    };
    return p;
}

const std::vector<TonePreset>& tonePresets() {
    static const std::vector<TonePreset> p = {
        {"Balanced", {}},
        {"Warm fingers", {-0.45, 0.15, 0.65, 0.5, 0.7, 1.0}},
        {"Round and soft", {-0.85, 0.0, 0.75, 0.4, 0.5, 0.9}},
        {"Bright pick", {0.55, 0.85, 0.40, 0.5, 0.8, 1.0}},
        {"Studio clean", {0.15, 0.40, 0.45, 0.25, 0.6, 1.1, 0.2, 0.35, 0.1}},
        {"Expressive", {0.0, 0.35, 0.55, 0.8, 1.0, 1.0, 0.6, 0.7, 0.5}},
    };
    return p;
}

namespace {

// Freeverb building blocks (public domain).
class Comb {
public:
    explicit Comb(int n) : buf_(static_cast<size_t>(std::max(1, n)), 0.f) {}
    float process(float in, float feedback, float damp) {
        const float out = buf_[i_];
        store_ = out * (1.f - damp) + store_ * damp;
        buf_[i_] = in + store_ * feedback;
        if (++i_ >= buf_.size()) i_ = 0;
        return out;
    }

private:
    std::vector<float> buf_;
    size_t i_ = 0;
    float store_ = 0.f;
};

class Allpass {
public:
    explicit Allpass(int n) : buf_(static_cast<size_t>(std::max(1, n)), 0.f) {}
    float process(float in) {
        const float b = buf_[i_];
        buf_[i_] = in + b * 0.5f;
        if (++i_ >= buf_.size()) i_ = 0;
        return b - in;
    }

private:
    std::vector<float> buf_;
    size_t i_ = 0;
};

constexpr std::array<int, 8> kCombTuning = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
constexpr std::array<int, 4> kAllpassTuning = {556, 441, 341, 225};
constexpr int kStereoSpread = 23;
constexpr float kFixedGain = 0.015f;

}  // namespace

std::vector<float> monoToStereo(const std::vector<float>& mono) {
    std::vector<float> out(mono.size() * 2);
    for (size_t i = 0; i < mono.size(); ++i) out[2 * i] = out[2 * i + 1] = mono[i];
    return out;
}

std::vector<float> applyReverb(const std::vector<float>& mono, int sampleRate, const ReverbSettings& r) {
    if (!r.enabled() || mono.empty()) return monoToStereo(mono);
    const double scale = sampleRate / 44100.0;
    std::vector<Comb> combL, combR;
    std::vector<Allpass> apL, apR;
    for (int t : kCombTuning) {
        combL.emplace_back(static_cast<int>(t * scale));
        combR.emplace_back(static_cast<int>((t + kStereoSpread) * scale));
    }
    for (int t : kAllpassTuning) {
        apL.emplace_back(static_cast<int>(t * scale));
        apR.emplace_back(static_cast<int>((t + kStereoSpread) * scale));
    }
    const float size = static_cast<float>(std::clamp(r.size, 0.0, 1.0));
    const float feedback = 0.7f + 0.28f * size;
    const float damp = 0.4f * static_cast<float>(std::clamp(r.damping, 0.0, 1.0));
    const float mix = static_cast<float>(std::clamp(r.mix, 0.0, 1.0));
    const float wet = 3.f * mix;
    const float dry = 1.f - 0.35f * mix;
    const float width = static_cast<float>(std::clamp(r.width, 0.0, 1.0));
    const float wet1 = wet * (width / 2 + 0.5f), wet2 = wet * ((1 - width) / 2);
    const size_t pre = static_cast<size_t>(std::clamp(r.preDelayMs, 0.0, 200.0) * 1e-3 * sampleRate);
    // Tail: until the comb feedback has decayed by about 60 dB.
    const double combS = kCombTuning.back() * scale / sampleRate;
    const double tailS = std::min(8.0, combS * std::log(1e-3) / std::log(static_cast<double>(feedback)) + 0.2);
    const size_t n = mono.size() + pre + static_cast<size_t>(tailS * sampleRate);
    std::vector<float> out(2 * n);
    for (size_t i = 0; i < n; ++i) {
        const float x = i < mono.size() ? mono[i] : 0.f;
        const float xr = (i >= pre && i - pre < mono.size()) ? mono[i - pre] * kFixedGain : 0.f;
        float l = 0.f, rr = 0.f;
        for (size_t k = 0; k < combL.size(); ++k) {
            l += combL[k].process(xr, feedback, damp);
            rr += combR[k].process(xr, feedback, damp);
        }
        for (size_t k = 0; k < apL.size(); ++k) {
            l = apL[k].process(l);
            rr = apR[k].process(rr);
        }
        out[2 * i] = x * dry + l * wet1 + rr * wet2;
        out[2 * i + 1] = x * dry + rr * wet1 + l * wet2;
    }
    // Drop the silent end of the tail.
    size_t last = out.size();
    while (last > 2 * mono.size() + 2 && std::abs(out[last - 1]) < 1e-5f && std::abs(out[last - 2]) < 1e-5f) last -= 2;
    out.resize(last);
    return out;
}


std::vector<float> reverbImpulseResponse(const ReverbSettings& r, int sampleRate) {
    std::vector<float> click(static_cast<size_t>(std::max(1, sampleRate / 100)), 0.f);
    click[0] = 1.f;
    return applyReverb(click, sampleRate, r);
}

double reverbDecayS(const ReverbSettings& r, int sampleRate) {
    if (!r.enabled()) return 0.0;
    const std::vector<float> ir = reverbImpulseResponse(r, sampleRate);
    // Schroeder backward integration of the wet energy (the dry click is left out).
    const size_t frames = ir.size() / 2;
    std::vector<double> edc(frames + 1, 0.0);
    for (size_t i = frames; i-- > 1;) edc[i] = edc[i + 1] + double(ir[2 * i]) * ir[2 * i] + double(ir[2 * i + 1]) * ir[2 * i + 1];
    size_t start = 1;
    while (start < frames && edc[start] >= edc[1] * (1.0 - 1e-9)) ++start;  // pre-delay: nothing yet
    const double e0 = edc[start > 1 ? start - 1 : 1];
    if (e0 <= 0.0) return 0.0;
    long t5 = -1, t35 = -1;
    for (size_t i = start; i < frames; ++i) {
        const double db = 10.0 * std::log10(std::max(edc[i], 1e-30) / e0);
        if (t5 < 0 && db <= -5.0) t5 = static_cast<long>(i);
        if (db <= -35.0) {
            t35 = static_cast<long>(i);
            break;
        }
    }
    if (t5 < 0 || t35 <= t5) return static_cast<double>(frames) / sampleRate;
    return 2.0 * static_cast<double>(t35 - t5) / sampleRate;
}

}  // namespace fl
