#include "playback/effects.h"

#include <algorithm>
#include <cmath>
#include <future>

namespace fl {

namespace {

// Runs fn(0) and fn(1), the two sides, at the same time (they share nothing they write).
template <class Fn>
void bothSides(Fn fn) {
    auto right = std::async(std::launch::async, [&] { fn(1); });
    fn(0);
    right.get();
}

constexpr double kTwoPi = 6.283185307179586;

// A sine LFO by rotating a unit vector: one multiply-add per sample instead of std::sin, kept
// on the unit circle every 4096 steps.
struct Lfo {
    double c, s, cw, sw;
    int n = 0;
    Lfo(double w, double phase) : c(std::cos(phase)), s(std::sin(phase)), cw(std::cos(w)), sw(std::sin(w)) {}
    double next() {  // sin, then one step on
        const double out = s;
        const double c2 = c * cw - s * sw;
        s = s * cw + c * sw;
        c = c2;
        if (++n == 4096) {
            n = 0;
            const double r = std::sqrt(c * c + s * s);
            c /= r;
            s /= r;
        }
        return out;
    }
};

// Catmull-Rom read between samples; zero outside the signal.
float readCubic(const float* x, long size, double pos) {
    const long i = static_cast<long>(std::floor(pos));
    const float t = static_cast<float>(pos - static_cast<double>(i));
    float xm1, x0, x1, x2;
    if (i >= 1 && i + 2 < size) {  // the usual case: no bounds to check
        xm1 = x[i - 1];
        x0 = x[i];
        x1 = x[i + 1];
        x2 = x[i + 2];
    } else {
        auto at = [&](long k) { return (k >= 0 && k < size) ? x[k] : 0.f; };
        xm1 = at(i - 1);
        x0 = at(i);
        x1 = at(i + 1);
        x2 = at(i + 2);
    }
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

// Pitch vibrato: the signal is read a little ahead of and behind "now" along a sine, so its
// speed (and pitch) swings by up to +-depth*50 cents.
void vibrato(std::vector<float>& x, double sr, double rate, double depth, double t0) {
    const double f = std::clamp(rate, 0.5, 12.0);
    const double cents = 50.0 * std::clamp(depth, 0.0, 1.0);
    const double amp = (std::pow(2.0, cents / 1200.0) - 1.0) * sr / (kTwoPi * f);  // samples
    if (amp <= 0) return;
    const std::vector<float> in = x;
    Lfo lfo(kTwoPi * f / sr, kTwoPi * f * t0);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = readCubic(in.data(), static_cast<long>(in.size()), static_cast<double>(i) + amp * lfo.next());
}

void tremolo(std::vector<float>& x, double sr, double rate, double depth, double t0) {
    const double d = std::clamp(depth, 0.0, 1.0), f = std::clamp(rate, 0.5, 15.0);
    Lfo lfo(kTwoPi * f / sr, kTwoPi * f * t0);
    for (float& v : x) v = static_cast<float>(v * (1.0 - d * (0.5 + 0.5 * lfo.next())));
}

// Four first-order all-pass stages with feedback; their corner sweeps (exponentially) with
// the LFO, and the half dry, half phased sum makes the moving notches.
void phaser(std::vector<float>& stereo, double sr, double rate, double depth, double feedback, double t0) {
    const size_t frames = stereo.size() / 2;
    const double w = kTwoPi * std::clamp(rate, 0.02, 5.0) / sr;
    const double fMin = 300.0, fMax = std::min(0.45 * sr, fMin * std::pow(2.0, 0.5 + 4.5 * std::clamp(depth, 0.0, 1.0)));
    const double fb = std::clamp(feedback, 0.0, 0.9);
    // Each side in its own buffer: two threads writing every other float would fight over the
    // same cache lines.
    std::vector<float> side[2];
    bothSides([&](int ch) {
        std::vector<float>& x = side[ch];
        x.resize(frames);
        for (size_t i = 0; i < frames; ++i) x[i] = stereo[2 * i + ch];
        double z[4] = {0, 0, 0, 0}, last = 0, a = 0;
        const double phase = ch == 0 ? 0.0 : kTwoPi / 4;  // the sides a quarter cycle apart
        for (size_t i = 0; i < frames; ++i) {
            if (i % 16 == 0) {
                const double lfo = 0.5 + 0.5 * std::sin(w * (static_cast<double>(i) + t0 * sr) + phase);
                const double t = std::tan(3.141592653589793 * fMin * std::pow(fMax / fMin, lfo) / sr);
                a = (t - 1.0) / (t + 1.0);
            }
            const double dry = x[i];
            double v = dry + fb * last;
            for (double& s : z) {
                const double y = a * v + s;
                s = v - a * y;
                v = y;
            }
            last = v;
            x[i] = static_cast<float>(0.5 * (dry + v));
        }
    });
    for (size_t i = 0; i < frames; ++i) {
        stereo[2 * i] = side[0][i];
        stereo[2 * i + 1] = side[1][i];
    }
}

// One delay line per side, 12 ms plus a sweep of up to 7 ms; the sides' LFOs are a quarter
// cycle apart, which is what makes it wide.
std::vector<float> chorus(const std::vector<float>& stereo, double sr, double rate, double depth, double mix, double t0) {
    const size_t frames = stereo.size() / 2;
    const double base = 0.012 * sr, sweep = 0.007 * std::clamp(depth, 0.0, 1.0) * sr;
    const size_t tail = static_cast<size_t>(base + sweep) + 4;
    const double w = kTwoPi * std::clamp(rate, 0.05, 8.0) / sr;
    const float wet = static_cast<float>(0.5 * std::clamp(mix, 0.0, 1.0)), dryG = 1.f - wet;
    std::vector<float> side[2];
    bothSides([&](int ch) {
        std::vector<float> chan(frames);
        std::vector<float>& o = side[ch];
        o.resize(frames + tail);
        for (size_t i = 0; i < frames; ++i) chan[i] = stereo[2 * i + ch];
        Lfo lfo(w, (ch == 0 ? 0.0 : kTwoPi / 4) + w * t0 * sr);
        for (size_t i = 0; i < frames + tail; ++i) {
            const double d = base + sweep * (0.5 + 0.5 * lfo.next());
            const float dry = i < frames ? chan[i] : 0.f;
            o[i] = dryG * dry + wet * readCubic(chan.data(), static_cast<long>(frames), static_cast<double>(i) - d);
        }
    });
    std::vector<float> out(2 * (frames + tail));
    for (size_t i = 0; i < frames + tail; ++i) {
        out[2 * i] = side[0][i];
        out[2 * i + 1] = side[1][i];
    }
    return out;
}

// The echoes. Each side has a delay line written in full (offline), so a line can be read at
// any time behind "now": line[n] = what goes in + feedback x the filtered echo. A gentle
// low-pass in the loop (delayTone) darkens every repeat.
//   Mono: one line, the echo in the middle.
//   Ping-pong: the guitar goes into the left line, each line feeds the other.
//   Stereo offset: a line per side; the right one is `offset` of the time longer (wide).
//   Tape: one line read along a slow wobble (wow) and a fast one (flutter), softly
//     saturated and darker in the loop.
std::vector<float> delay(const std::vector<float>& stereo, double sr, const EffectSettings& e, double timeS, double t0) {
    const size_t frames = stereo.size() / 2;
    const int mode = std::clamp(e.delayMode, 0, 3);
    const double offset = mode == 2 ? std::clamp(e.delayOffset, 0.0, 0.5) : 0.0;
    const size_t T = std::max<size_t>(1, static_cast<size_t>(std::lround(timeS * sr)));
    const size_t TR = std::max<size_t>(1, static_cast<size_t>(std::lround(timeS * (1.0 + offset) * sr)));
    const double fb = std::clamp(e.delayFeedback, 0.0, 0.9);
    const size_t repeats = fb > 0.01 ? static_cast<size_t>(std::ceil(std::log(1e-3) / std::log(fb))) + 1 : 1;
    const size_t tail = std::min(static_cast<size_t>(12.0 * sr), std::max(T, TR) * (repeats + 1));
    const size_t n = frames + tail;
    const float wet = static_cast<float>(std::clamp(e.delayMix, 0.0, 1.0));
    // Loop filter: 4.5 kHz at the default tone (0.6), about 560 Hz ... 18 kHz over the range;
    // the tape is a little darker still.
    double fc = 4500.0 * std::pow(2.0, (std::clamp(e.delayTone, 0.0, 1.0) - 0.6) * 5.0);
    if (mode == 3) fc *= 0.6;
    const double c = 1.0 - std::exp(-kTwoPi * std::min(fc, 0.45 * sr) / sr);
    auto in = [&](size_t i, int ch) { return i < frames ? stereo[2 * i + ch] : 0.f; };
    std::vector<float> lineL(n, 0.f), lineR(n, 0.f), out(2 * n);
    double lpL = 0, lpR = 0;
    if (mode == 3) {
        // Wow (0.5 Hz, +-0.3 %) and flutter (6.5 Hz, +-0.05 %) of the delay time.
        const double wowA = 0.003 * static_cast<double>(T), flutA = 0.0005 * static_cast<double>(T);
        Lfo wow(kTwoPi * 0.5 / sr, kTwoPi * 0.5 * t0), flutter(kTwoPi * 6.5 / sr, 1.0 + kTwoPi * 6.5 * t0);
        for (size_t i = 0; i < n; ++i) {
            const double d = static_cast<double>(T) + wowA * wow.next() + flutA * flutter.next();
            const float echo = i >= T ? readCubic(lineL.data(), static_cast<long>(i), static_cast<double>(i) - d) : 0.f;
            lpL += c * (echo - lpL);
            const float mono = 0.5f * (in(i, 0) + in(i, 1));
            lineL[i] = mono + static_cast<float>(std::tanh(1.2 * fb * lpL) / 1.2);
            out[2 * i] = in(i, 0) + wet * echo;
            out[2 * i + 1] = in(i, 1) + wet * echo;
        }
        return out;
    }
    for (size_t i = 0; i < n; ++i) {
        const float dl = i >= T ? lineL[i - T] : 0.f;
        const float dr = mode == 0 ? dl : (i >= TR ? lineR[i - TR] : 0.f);
        lpL += c * (dl - lpL);
        lpR += c * (dr - lpR);
        const float inL = in(i, 0), inR = in(i, 1);
        switch (mode) {
        case 0:  // mono
            lineL[i] = 0.5f * (inL + inR) + static_cast<float>(fb * lpL);
            break;
        case 1:  // ping-pong
            lineL[i] = 0.5f * (inL + inR) + static_cast<float>(fb * lpR);
            lineR[i] = static_cast<float>(fb * lpL);
            break;
        default:  // stereo offset
            lineL[i] = inL + static_cast<float>(fb * lpL);
            lineR[i] = inR + static_cast<float>(fb * lpR);
            break;
        }
        out[2 * i] = inL + wet * dl;
        out[2 * i + 1] = inR + wet * dr;
    }
    return out;
}

}  // namespace

const std::vector<std::string>& delaySyncNames() {
    static const std::vector<std::string> names = {"Free", "1/4", "1/8 dotted", "1/8", "1/4 triplet", "1/16"};
    return names;
}

const std::vector<std::string>& delayModeNames() {
    static const std::vector<std::string> names = {"Mono", "Ping-pong", "Stereo offset", "Tape"};
    return names;
}

double delayTimeS(const EffectSettings& e, double bpm) {
    static const double beats[] = {0.0, 1.0, 0.75, 0.5, 2.0 / 3.0, 0.25};
    const int sync = std::clamp(e.delaySync, 0, static_cast<int>(std::size(beats)) - 1);
    const double t = sync == 0 ? e.delayMs / 1000.0 : beats[sync] * 60.0 / (bpm > 1.0 ? bpm : 120.0);
    return std::clamp(t, 0.02, 2.0);
}

std::vector<float> applyEffects(const std::vector<float>& mono, int sampleRate, const EffectSettings& e, double bpm,
                                double startS) {
    if (!e.any() || mono.empty()) return monoToStereo(mono);
    const double sr = sampleRate;
    std::vector<float> x = mono;
    if (e.vibrato) vibrato(x, sr, e.vibratoRate, e.vibratoDepth, startS);
    if (e.tremolo) tremolo(x, sr, e.tremoloRate, e.tremoloDepth, startS);
    std::vector<float> st = monoToStereo(x);
    if (e.phaser) phaser(st, sr, e.phaserRate, e.phaserDepth, e.phaserFeedback, startS);
    if (e.chorus) st = chorus(st, sr, e.chorusRate, e.chorusDepth, e.chorusMix, startS);
    if (e.delay) st = delay(st, sr, e, delayTimeS(e, bpm), startS);
    // Drop the silent end of the tails (never shorter than the guitar).
    size_t last = st.size();
    while (last > 2 * mono.size() + 2 && std::abs(st[last - 1]) < 1e-5f && std::abs(st[last - 2]) < 1e-5f) last -= 2;
    st.resize(last);
    return st;
}

std::vector<float> processTabSound(const std::vector<float>& mono, int sampleRate, const SoundSettings& s, double bpm,
                                   double startS) {
    if (!s.effects.any()) return applyReverb(mono, sampleRate, s.reverb);
    return applyReverbStereo(applyEffects(mono, sampleRate, s.effects, bpm, startS), sampleRate, s.reverb);
}

const std::vector<EffectPreset>& effectPresets() {
    static const std::vector<EffectPreset> presets = [] {
        std::vector<EffectPreset> p;
        EffectSettings clean;
        p.push_back({"Clean", clean});
        EffectSettings e = clean;
        e.chorus = true;
        e.chorusRate = 0.8;
        e.chorusDepth = 0.5;
        e.chorusMix = 0.6;
        p.push_back({"Shimmer chorus", e});
        e = clean;
        e.vibrato = true;
        e.vibratoRate = 5.8;
        e.vibratoDepth = 0.3;
        p.push_back({"Vintage vibrato", e});
        e = clean;
        e.tremolo = true;
        e.tremoloRate = 6.5;
        e.tremoloDepth = 0.65;
        e.delay = true;
        e.delaySync = 3;  // 1/8
        e.delayFeedback = 0.2;
        e.delayMix = 0.15;
        p.push_back({"Surf tremolo", e});
        e = clean;
        e.phaser = true;
        e.phaserRate = 0.25;
        e.phaserDepth = 0.7;
        e.phaserFeedback = 0.45;
        p.push_back({"Slow phaser", e});
        e = clean;
        e.chorus = true;
        e.chorusRate = 0.4;
        e.chorusDepth = 0.6;
        e.chorusMix = 0.5;
        e.delay = true;
        e.delaySync = 2;  // 1/8 dotted
        e.delayFeedback = 0.45;
        e.delayMix = 0.3;
        p.push_back({"Ambient echoes", e});
        e = clean;
        e.vibrato = true;
        e.vibratoRate = 4.5;
        e.vibratoDepth = 0.12;
        e.chorus = true;
        e.chorusRate = 0.5;
        e.chorusDepth = 0.5;
        e.chorusMix = 0.5;
        e.delay = true;
        e.delaySync = 1;  // 1/4
        e.delayFeedback = 0.5;
        e.delayMix = 0.3;
        p.push_back({"Dream", e});
        return p;
    }();
    return presets;
}

}  // namespace fl
