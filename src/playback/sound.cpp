#include "playback/sound.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <future>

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
    return applyReverbStereo(monoToStereo(mono), sampleRate, r);
}

std::vector<float> applyReverbStereo(const std::vector<float>& stereo, int sampleRate, const ReverbSettings& r) {
    if (!r.enabled() || stereo.size() < 2) return stereo;
    const size_t frames = stereo.size() / 2;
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
    const size_t n = frames + pre + static_cast<size_t>(tailS * sampleRate);
    // The room hears both sides; (x + x) / 2 == x, so a mono input gives the mono result.
    std::vector<float> room(n, 0.f);
    for (size_t i = pre; i < n && i - pre < frames; ++i)
        room[i] = (stereo[2 * (i - pre)] + stereo[2 * (i - pre) + 1]) / 2.f * kFixedGain;
    // The two sides' rooms are independent: one thread each.
    std::vector<float> wetL(n), wetR(n);
    auto side = [&](std::vector<Comb>& combs, std::vector<Allpass>& aps, std::vector<float>& w) {
        for (size_t i = 0; i < n; ++i) {
            float v = 0.f;
            for (Comb& c : combs) v += c.process(room[i], feedback, damp);
            for (Allpass& a : aps) v = a.process(v);
            w[i] = v;
        }
    };
    auto right = std::async(std::launch::async, [&] { side(combR, apR, wetR); });
    side(combL, apL, wetL);
    right.get();
    std::vector<float> out(2 * n);
    for (size_t i = 0; i < n; ++i) {
        const float xl = i < frames ? stereo[2 * i] : 0.f, xrt = i < frames ? stereo[2 * i + 1] : 0.f;
        const float l = wetL[i], rr = wetR[i];
        out[2 * i] = xl * dry + l * wet1 + rr * wet2;
        out[2 * i + 1] = xrt * dry + rr * wet1 + l * wet2;
    }
    // Drop the silent end of the tail.
    size_t last = out.size();
    while (last > 2 * frames + 2 && std::abs(out[last - 1]) < 1e-5f && std::abs(out[last - 2]) < 1e-5f) last -= 2;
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


#define FL_FIELD(key, part, expr)                                                          \
    SoundField {                                                                           \
        key, part, [](const SoundSettings& s) { return static_cast<double>(s.expr); },     \
            [](SoundSettings& s, double v) { s.expr = static_cast<decltype(s.expr)>(v); } \
    }
#define FL_FLAG(key, part, expr)                                                     \
    SoundField {                                                                     \
        key, part, [](const SoundSettings& s) { return s.expr ? 1.0 : 0.0; },        \
            [](SoundSettings& s, double v) { s.expr = v > 0.5; }                      \
    }
#define FL_INT(key, part, expr)                                                               \
    SoundField {                                                                              \
        key, part, [](const SoundSettings& s) { return static_cast<double>(s.expr); },        \
            [](SoundSettings& s, double v) { s.expr = static_cast<int>(std::lround(v)); }    \
    }

const std::vector<SoundField>& soundFields() {
    static const std::vector<SoundField> fields = {
        FL_FIELD("tone", kSoundTone, tone.tone),
        FL_FIELD("attack", kSoundTone, tone.attack),
        FL_FIELD("body", kSoundTone, tone.body),
        FL_FIELD("variation", kSoundTone, tone.variation),
        FL_FIELD("dynamics", kSoundTone, tone.dynamics),
        FL_FIELD("sustain", kSoundTone, tone.sustain),
        FL_FIELD("detune", kSoundTone, tone.detune),
        FL_FIELD("strum", kSoundTone, tone.strum),
        FL_FIELD("timing", kSoundTone, tone.timing),
        FL_FIELD("release", kSoundTone, tone.release),
        FL_FIELD("env/attackMs", kSoundTone, tone.envAttackMs),
        FL_FIELD("env/holdMs", kSoundTone, tone.envHoldMs),
        FL_FIELD("env/decayMs", kSoundTone, tone.envDecayMs),
        FL_FIELD("env/sustain", kSoundTone, tone.envSustain),
        FL_FIELD("env/attackCurve", kSoundTone, tone.envAttackCurve),
        FL_FIELD("env/decayCurve", kSoundTone, tone.envDecayCurve),
        FL_FIELD("reverbMix", kSoundReverb, reverb.mix),
        FL_FIELD("reverbSize", kSoundReverb, reverb.size),
        FL_FIELD("reverbDamping", kSoundReverb, reverb.damping),
        FL_FIELD("reverbPreDelay", kSoundReverb, reverb.preDelayMs),
        FL_FIELD("reverbWidth", kSoundReverb, reverb.width),
        FL_FLAG("fx/vibrato", kSoundEffects, effects.vibrato),
        FL_FIELD("fx/vibratoRate", kSoundEffects, effects.vibratoRate),
        FL_FIELD("fx/vibratoDepth", kSoundEffects, effects.vibratoDepth),
        FL_FLAG("fx/tremolo", kSoundEffects, effects.tremolo),
        FL_FIELD("fx/tremoloRate", kSoundEffects, effects.tremoloRate),
        FL_FIELD("fx/tremoloDepth", kSoundEffects, effects.tremoloDepth),
        FL_FLAG("fx/phaser", kSoundEffects, effects.phaser),
        FL_FIELD("fx/phaserRate", kSoundEffects, effects.phaserRate),
        FL_FIELD("fx/phaserDepth", kSoundEffects, effects.phaserDepth),
        FL_FIELD("fx/phaserFeedback", kSoundEffects, effects.phaserFeedback),
        FL_FLAG("fx/chorus", kSoundEffects, effects.chorus),
        FL_FIELD("fx/chorusRate", kSoundEffects, effects.chorusRate),
        FL_FIELD("fx/chorusDepth", kSoundEffects, effects.chorusDepth),
        FL_FIELD("fx/chorusMix", kSoundEffects, effects.chorusMix),
        FL_FLAG("fx/delay", kSoundEffects, effects.delay),
        FL_FIELD("fx/delayMs", kSoundEffects, effects.delayMs),
        FL_INT("fx/delaySync", kSoundEffects, effects.delaySync),
        FL_FIELD("fx/delayFeedback", kSoundEffects, effects.delayFeedback),
        FL_FIELD("fx/delayMix", kSoundEffects, effects.delayMix),
        FL_INT("fx/delayMode", kSoundEffects, effects.delayMode),
        FL_FIELD("fx/delayOffset", kSoundEffects, effects.delayOffset),
        FL_FIELD("fx/delayTone", kSoundEffects, effects.delayTone),
    };
    return fields;
}

#undef FL_FIELD
#undef FL_FLAG
#undef FL_INT

std::vector<std::pair<std::string, double>> soundValues(const SoundSettings& s, int parts) {
    std::vector<std::pair<std::string, double>> out;
    for (const SoundField& f : soundFields())
        if (f.part & parts) out.emplace_back(f.key, f.get(s));
    return out;
}

void setSoundValues(SoundSettings& s, const std::vector<std::pair<std::string, double>>& values, int parts) {
    for (const auto& [key, v] : values) {
        if (!std::isfinite(v)) continue;
        for (const SoundField& f : soundFields())
            if ((f.part & parts) && key == f.key) f.set(s, v);
    }
}

}  // namespace fl
