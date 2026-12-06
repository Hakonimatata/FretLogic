#include "playback/karplus.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <random>

#include "core/pitch.h"
#include "playback/envelope_shape.h"
#include "playback/humanize.h"

namespace fl {

namespace {

constexpr double kPi = 3.14159265358979323846;

// RBJ biquad (transposed direct form II).
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    void process(std::vector<double>& x) const {
        double z1 = 0, z2 = 0;
        for (double& v : x) {
            const double y = b0 * v + z1;
            z1 = b1 * v - a1 * y + z2;
            z2 = b2 * v - a2 * y;
            v = y;
        }
    }
    static Biquad bandpass(double f, double q, double sr) {  // 0 dB peak gain
        const double w = 2 * kPi * f / sr, alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
        return {alpha / a0, 0, -alpha / a0, -2 * std::cos(w) / a0, (1 - alpha) / a0};
    }
    static Biquad lowpass(double f, double sr, double q = 0.7071) {
        const double w = 2 * kPi * f / sr, alpha = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + alpha;
        return {(1 - c) / 2 / a0, (1 - c) / a0, (1 - c) / 2 / a0, -2 * c / a0, (1 - alpha) / a0};
    }
    static Biquad highpass(double f, double sr, double q = 0.7071) {
        const double w = 2 * kPi * f / sr, alpha = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + alpha;
        return {(1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0, -2 * c / a0, (1 - alpha) / a0};
    }
};

struct Loop {
    int n;
    double c0, c1, c2;
};

// Integer delay N and 3-tap loop filter so the loop's phase delay equals `period`.
// Loop filter = low-pass ((1-b) + b z^-1) * linear interpolation ((1-f) + f z^-1).
Loop loopCoefficients(double period, double b) {
    const double w = 2 * kPi / period;
    auto phaseDelay = [&](double f) {
        const double c0 = (1 - b) * (1 - f), c1 = (1 - b) * f + b * (1 - f), c2 = b * f;
        const double re = c0 + c1 * std::cos(w) + c2 * std::cos(2 * w);
        const double im = -(c1 * std::sin(w) + c2 * std::sin(2 * w));
        return -std::atan2(im, re) / w;
    };
    const int n = static_cast<int>(std::floor(period - phaseDelay(0.0)));
    double lo = 0, hi = 1;
    for (int i = 0; i < 40; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (n + phaseDelay(mid) < period) lo = mid;
        else hi = mid;
    }
    const double f = 0.5 * (lo + hi);
    return {n, (1 - b) * (1 - f), (1 - b) * f + b * (1 - f), b * f};
}

// The excitation is normalised to its peak, so the noisier pick/nail excitation carries
// less energy into the string: without this, Attack 1 was 7-10 dB quieter than Attack 0.35
// over the whole note (and Attack 0 about 3 dB louder). Measured level of the held note
// (100-500 ms, five pitches, the four synth guitars averaged) against Attack; the gain
// undoes it so Attack changes the pluck, not the volume.
double attackLevelDb(double attack) {
    static constexpr double a[] = {0.0, 0.1, 0.2, 0.35, 0.5, 0.65, 0.8, 1.0};
    static constexpr double db[] = {2.78, 2.09, 1.33, 0.0, -1.55, -3.39, -5.53, -8.53};
    attack = std::clamp(attack, 0.0, 1.0);
    for (int i = 1; i < 8; ++i)
        if (attack <= a[i]) return db[i - 1] + (db[i] - db[i - 1]) * (attack - a[i - 1]) / (a[i] - a[i - 1]);
    return db[7];
}

// Per-period gain giving -60 dB of the fundamental after t60 seconds.
double loopGain(double period, double t60, const Loop& L, double sr) {
    const double w = 2 * kPi / period;
    const std::complex<double> z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2 * w);
    const double mag = std::abs(L.c0 + L.c1 * z1 + L.c2 * z2);
    const double perPeriod = std::pow(10.0, -3.0 / (std::max(t60, 1e-3) * sr / period));
    return std::min(perPeriod / std::max(mag, 1e-9), 0.99995);
}

// Initial string displacement: a triangle peaked at the pick position (finger: round,
// harmonics fall as 1/k^2) blended with shaped noise (pick/nail: bright).
std::vector<double> excitation(double period, double velocity, double pickPosition, double attack, double tone,
                               std::mt19937& rng) {
    const int n = std::max(2, static_cast<int>(std::lround(period)));
    std::uniform_real_distribution<double> uni(-1.0, 1.0);
    std::vector<double> noise(static_cast<size_t>(n));
    const double a = std::clamp(0.15 + 0.6 * (1.0 - velocity) + 0.25 * (1.0 - attack) - 0.15 * tone, 0.0, 0.95);
    double y = 0;
    for (double& v : noise) {
        y = (1 - a) * uni(rng) + a * y;
        v = y;
    }
    // Pick-position comb: plucking at fraction beta suppresses harmonics k/beta.
    const int d = std::max(1, static_cast<int>(std::lround(pickPosition * n)));
    std::vector<double> shaped = noise;
    for (int i = d; i < n; ++i) shaped[static_cast<size_t>(i)] -= noise[static_cast<size_t>(i - d)];
    std::vector<double> tri(static_cast<size_t>(n));
    const double peakAt = std::clamp(pickPosition, 0.05, 0.5) * n;
    for (int i = 0; i < n; ++i)
        tri[static_cast<size_t>(i)] = i < peakAt ? i / peakAt : (n - i) / std::max(1.0, n - peakAt);
    // Soft fingers round off the corner of the triangle.
    const double soft = std::clamp(0.55 * (1.0 - attack) - 0.2 * tone, 0.0, 0.85);
    for (int pass = 0; pass < 2; ++pass) {
        double z = tri.front();
        for (double& v : tri) v = z = (1 - soft) * v + soft * z;
    }
    auto normalise = [n](std::vector<double>& x) {
        double mean = 0;
        for (double v : x) mean += v;
        mean /= n;
        double peak = 1e-9;
        for (double& v : x) {
            v -= mean;
            peak = std::max(peak, std::abs(v));
        }
        for (double& v : x) v /= peak;
    };
    normalise(shaped);
    normalise(tri);
    const double mixNoise = std::clamp(0.25 + 0.65 * attack, 0.0, 1.0);
    std::vector<double> out(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        out[static_cast<size_t>(i)] = (1 - mixNoise) * tri[static_cast<size_t>(i)] + mixNoise * shaped[static_cast<size_t>(i)];
    normalise(out);
    return out;
}

std::vector<double> stringLoop(const std::vector<double>& exc, double period, double brightness, double t60,
                               double releaseT60, long releaseAt, long nSamples, double sr) {
    const Loop L = loopCoefficients(period, brightness);
    const double gHold = loopGain(period, t60, L, sr);
    const double gRelease = std::min(loopGain(period, releaseT60, L, sr), gHold);
    const long pad = 2, n = L.n;
    std::vector<double> y(static_cast<size_t>(nSamples + pad), 0.0);
    const long k = std::min(static_cast<long>(exc.size()), nSamples);
    for (long i = 0; i < std::min(k, n); ++i) y[static_cast<size_t>(pad + i)] = exc[static_cast<size_t>(i)];
    for (long i = n; i < nSamples; ++i) {
        const double g = i < releaseAt ? gHold : gRelease;
        const size_t a = static_cast<size_t>(i + pad);
        double v = g * (L.c0 * y[a - static_cast<size_t>(n)] + L.c1 * y[a - static_cast<size_t>(n) - 1] +
                        L.c2 * y[a - static_cast<size_t>(n) - 2]);
        if (i < k) v += exc[static_cast<size_t>(i)];
        y[a] = v;
    }
    return std::vector<double>(y.begin() + pad, y.end());
}

}  // namespace

const std::vector<GuitarProfile>& guitarProfiles() {
    static const std::vector<GuitarProfile> profiles = {
        {"Acoustic steel", 7.0, 3.5, 0.55, 0.42, 0.22, 0.13, 0.12, 0.35, 0.3,
         {{102, 9, 1.0}, {205, 11, 0.8}, {395, 9, 0.35}, {560, 7, 0.2}, {820, 6, 0.15}, {1150, 5, 0.12},
          {2600, 1.4, 0.25}},
         0.45, 9000, 0.0, 0.35},
        {"Clean electric", 6.0, 3.2, 0.65, 0.36, 0.20, 0.11, 0.09, 0.2, 0.2, {{2200, 1.2, 0.5}}, 0.35, 5000, 0.25, 0.3},
        {"Classical nylon", 5.0, 2.4, 0.6, 0.46, 0.34, 0.18, 0.14, 0.25, 0.25,
         {{98, 8, 1.0}, {195, 10, 0.9}, {370, 8, 0.3}, {520, 7, 0.18}, {760, 6, 0.12}}, 0.5, 6000, 0.0, 0.35},
        {"Mellow archtop", 4.5, 2.2, 0.6, 0.47, 0.30, 0.20, 0.15, 0.25, 0.25,
         {{110, 6, 0.8}, {240, 8, 0.6}, {480, 6, 0.3}}, 0.4, 3500, 0.05, 0.38},
    };
    return profiles;
}

KarplusStrongGuitar::KarplusStrongGuitar(GuitarProfile profile, int sampleRate, unsigned seed, ToneSettings tone)
    : profile_(std::move(profile)), tone_(tone), sr_(sampleRate), seed_(seed) {}

std::vector<float> KarplusStrongGuitar::renderNote(const PerformanceNote& note, int stringCount) const {
    const GuitarProfile& p = profile_;
    const ToneSettings& ts = tone_;
    const double sr = sr_;
    // Every pluck differs a little (round-robin): seeded by the note itself, so a
    // render is reproducible but repeated notes are not identical. With variation 0
    // the same string and fret always gives the same sound.
    const double var = std::clamp(ts.variation, 0.0, 1.0);
    unsigned noteSeed = seed_ + static_cast<unsigned>(note.pitch * 31 + note.string * 7919);
    if (var > 0.0) noteSeed += static_cast<unsigned>(std::llround(note.startS * 1000.0)) * 2654435761u;
    std::mt19937 rng(noteSeed);
    std::uniform_real_distribution<double> jitter(-1.0, 1.0);
    const double detune = jitter(rng) * 1.5 * var + note.detuneCents;  // cents
    const double f0 = midiToHz(note.pitch) * std::pow(2.0, detune / 1200.0);
    const double vRaw = std::clamp(note.velocity * (1.0 + 0.08 * var * jitter(rng)), 0.02, 1.0);
    // Dynamics: how far velocity spreads loudness and brightness around a middle level.
    const double dyn = std::clamp(ts.dynamics, 0.0, 1.0);
    const double velocity = std::clamp(0.65 + (vRaw - 0.65) * (0.3 + 1.0 * dyn), 0.03, 1.0);
    const double tone = std::clamp(ts.tone, -1.0, 1.0);
    const double attack = std::clamp(ts.attack, 0.0, 1.0);

    const double s = 1.0 - static_cast<double>(note.string - 1) / std::max(stringCount - 1, 1);  // 0 low .. 1 high
    double brightness = p.brightnessLow + (p.brightnessHigh - p.brightnessLow) * s;
    double t60 = (p.t60LowS + (p.t60HighS - p.t60LowS) * s) * std::pow(p.fretDecayFactor, note.fret / 12.0);
    t60 *= std::clamp(ts.sustain, 0.3, 2.0) * (1.0 + 0.1 * var * jitter(rng));
    brightness += 0.12 * (0.7 - velocity) - 0.09 * tone - 0.04 * (attack - 0.35) + 0.02 * var * jitter(rng);
    brightness = std::clamp(brightness, 0.03, 0.5);
    double release = p.releaseS * std::clamp(ts.release, 0.25, 4.0);
    if (note.articulation == Articulation::PalmMuted) {
        t60 = std::min(t60, 0.35);
        brightness = 0.5;
    } else if (note.articulation == Articulation::Muted) {
        t60 = 0.04;
        release = 0.03;
        brightness = 0.5;
    }
    const double tail = release * 1.2;
    const long nSamples = static_cast<long>((std::min(note.durationS, t60) + tail) * sr) + 1;
    const double period = sr / f0;
    const double pick = std::clamp(p.pickPosition + 0.03 * var * jitter(rng), 0.04, 0.45);
    const std::vector<double> exc = excitation(period, velocity, pick, attack, tone, rng);
    const long releaseAt = static_cast<long>(note.durationS * sr);

    std::vector<double> out = stringLoop(exc, period, brightness, t60, release, releaseAt, nSamples, sr);
    if (p.secondPolMix > 0) {
        const double cents = p.detuneCents * (1.0 + 0.4 * var * jitter(rng));
        const double period2 = period / std::pow(2.0, cents / 1200.0);
        const auto second =
            stringLoop(exc, period2, std::min(brightness + 0.05, 0.5), t60 * 0.6, release, releaseAt, nSamples, sr);
        for (size_t i = 0; i < out.size(); ++i) out[i] = (1 - p.secondPolMix) * out[i] + p.secondPolMix * second[i];
    }
    // A plucked string starts a little sharp and settles, then drifts a hair (humanize.h).
    if (note.articulation == Articulation::Normal)
        applyPitchCurve(out, sr, pitchCurveFor(velocity, std::clamp(ts.detune, 0.0, 1.0), noteSeed));
    // Finger or pick transient: a few ms of noise, brighter and louder with a pick.
    if (attack > 0.02 && note.articulation != Articulation::Muted) {
        const size_t len = std::min(out.size(), static_cast<size_t>((0.002 + 0.004 * attack) * sr));
        std::vector<double> click(out.size(), 0.0);
        std::uniform_real_distribution<double> uni(-1.0, 1.0);
        for (size_t i = 0; i < len; ++i) click[i] = uni(rng) * std::exp(-5.0 * static_cast<double>(i) / len);
        Biquad::highpass(900.0 + 2500.0 * attack, sr).process(click);
        const double level = 0.06 * attack * velocity;
        for (size_t i = 0; i < len; ++i) out[i] += level * click[i];
    }
    Biquad::highpass(30.0, sr).process(out);
    if (!p.body.empty()) {
        std::vector<double> body(out.size(), 0.0);
        for (const Resonance& r : p.body) {
            if (r.freqHz >= sr / 2) continue;
            std::vector<double> band = out;
            Biquad::bandpass(r.freqHz * (1.0 + 0.01 * var * jitter(rng)), r.q, sr).process(band);
            for (size_t i = 0; i < out.size(); ++i) body[i] += 2.0 * r.gain * band[i];
        }
        const double mix = std::clamp(p.bodyMix * 2.0 * std::clamp(ts.body, 0.0, 1.0), 0.0, 0.95);
        for (size_t i = 0; i < out.size(); ++i) out[i] = (1 - mix) * out[i] + mix * body[i];
    }
    // Tone: the output low-pass moves with the tone control (round = lower cut-off).
    const double baseLp = p.outputLowpassHz > 0 ? p.outputLowpassHz : 11000.0;
    const double lp = std::min(baseLp * std::pow(2.0, 1.3 * tone), 0.45 * sr);
    if (lp < 0.45 * sr) Biquad::lowpass(lp, sr).process(out);
    if (tone < -0.3) Biquad::lowpass(std::min(lp * 1.4, 0.45 * sr), sr).process(out);  // extra roll-off: round
    // Attack shapes the first 150 ms the same way as on the sampled guitars (envelope_shape.h).
    if (note.articulation != Articulation::Muted) applyAttack(out, sr, attack);
    const double g = p.gain * (0.12 + 0.88 * std::pow(velocity, 1.3)) * (tone < 0 ? 1.0 - 0.15 * tone : 1.0) *
                     std::pow(10.0, -attackLevelDb(attack) / 20.0);
    std::vector<float> result(out.size());
    const double k = 1.0 + 6.0 * p.drive;
    for (size_t i = 0; i < out.size(); ++i) {
        double v = out[i] * g;
        if (p.drive > 0) v = std::tanh(k * v) / k * (1.0 + p.drive);
        result[i] = static_cast<float>(v);
    }
    const size_t fade = std::min(result.size(), static_cast<size_t>(0.005 * sr));
    for (size_t i = 0; i < fade; ++i) result[result.size() - fade + i] *= 1.f - static_cast<float>(i) / fade;
    return result;
}

}  // namespace fl
