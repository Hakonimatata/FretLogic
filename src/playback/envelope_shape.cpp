#include "playback/envelope_shape.h"

#include <algorithm>
#include <cmath>

#include "playback/sound.h"

namespace fl {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kNeutral = 0.35;   // ToneSettings::attack default: the voice unchanged
constexpr double kSoftRiseS = 0.025;
constexpr double kSoftDb = 7.0;
constexpr double kSoftTauS = 0.05;
constexpr double kPickDb = 6.0;
constexpr double kPickTauS = 0.03;
constexpr double kSustainFromS = 0.08;  // the tilt starts after the attack
constexpr double kMaxBoostDb = 15.0;
}  // namespace

double attackGain(double t, double attack) {
    const double a = std::clamp(attack, 0.0, 1.0);
    if (t < 0) return 0.0;
    if (a < kNeutral) {
        const double soft = (kNeutral - a) / kNeutral;  // 0 ... 1
        double g = 1.0;
        const double rise = kSoftRiseS * soft;
        if (rise > 1e-4 && t < rise) g = 0.5 - 0.5 * std::cos(kPi * t / rise);
        const double floor = std::pow(10.0, -kSoftDb * soft / 20.0);
        return g * (1.0 - (1.0 - floor) * std::exp(-t / kSoftTauS));
    }
    const double hard = (a - kNeutral) / (1.0 - kNeutral);
    return 1.0 + (std::pow(10.0, kPickDb * hard / 20.0) - 1.0) * std::exp(-t / kPickTauS);
}

void applyAttack(std::vector<double>& x, double sampleRate, double attack, size_t onset) {
    if (std::abs(attack - kNeutral) < 1e-4) return;
    const size_t end = std::min(x.size(), onset + static_cast<size_t>(0.4 * sampleRate));
    for (size_t i = onset; i < end; ++i) x[i] *= attackGain(static_cast<double>(i - onset) / sampleRate, attack);
}

double decayRateDbPerS(const std::vector<double>& x, double sampleRate, size_t from, size_t to) {
    to = std::min(to, x.size());
    const size_t win = std::max<size_t>(1, static_cast<size_t>(0.01 * sampleRate));
    if (to <= from || static_cast<double>(to - from) < 0.15 * sampleRate) return 0.0;
    // Least squares line through (time, dB) of the windows that are above the noise floor.
    double st = 0, sd = 0, stt = 0, std_ = 0;
    int n = 0;
    for (size_t a = from; a + win <= to; a += win) {
        double e = 0;
        for (size_t i = a; i < a + win; ++i) e += x[i] * x[i];
        e /= static_cast<double>(win);
        if (e < 1e-10) continue;  // -100 dB: silence (a non-looping sample that ended)
        const double t = static_cast<double>(a) / sampleRate, d = 10.0 * std::log10(e);
        st += t;
        sd += d;
        stt += t * t;
        std_ += t * d;
        ++n;
    }
    if (n < 8) return 0.0;
    const double den = n * stt - st * st;
    if (den <= 0) return 0.0;
    const double slope = (n * std_ - st * sd) / den;  // dB per second
    return std::max(0.0, -slope);
}

void applySustain(std::vector<double>& x, double sampleRate, double sustain, size_t releaseAt) {
    const double s = std::clamp(sustain, 0.3, 2.0);
    if (std::abs(s - 1.0) < 1e-3 || x.empty()) return;
    const size_t from = static_cast<size_t>(0.12 * sampleRate);
    const size_t to = std::min({releaseAt, x.size(), static_cast<size_t>(1.6 * sampleRate)});
    double natural = decayRateDbPerS(x, sampleRate, from, to);
    // A shorter sustain must be heard even on a note that hardly falls (or one too short to
    // measure); a longer one only undoes decay that is really there (never a growing note).
    double extra;  // dB per second added to the decay (negative: slower)
    if (s < 1.0) extra = std::max(natural, 6.0) * (1.0 / s - 1.0);
    else extra = natural * (1.0 / s - 1.0);
    if (std::abs(extra) < 1e-6) return;
    const double t0 = kSustainFromS;
    const double tRelease = static_cast<double>(std::min(releaseAt, x.size())) / sampleRate;
    constexpr size_t kBlock = 32;  // the gain changes slowly: one pow per block
    for (size_t a = static_cast<size_t>(t0 * sampleRate); a < x.size(); a += kBlock) {
        const double t = std::min(static_cast<double>(a) / sampleRate, tRelease);
        const double g = std::pow(10.0, std::clamp(-extra * (t - t0), -90.0, kMaxBoostDb) / 20.0);
        for (size_t i = a; i < std::min(x.size(), a + kBlock); ++i) x[i] *= g;
    }
}

}  // namespace fl

namespace fl {

double envelopeBend(double u, double curve) {
    u = std::clamp(u, 0.0, 1.0);
    const double c = std::clamp(curve, -1.0, 1.0);
    if (std::abs(c) < 1e-6) return u;
    const double k = 1.0 + 5.0 * std::abs(c);  // exponent 1 ... 6
    return c > 0 ? 1.0 - std::pow(1.0 - u, k) : std::pow(u, k);
}

double ampEnvelopeGain(double t, double noteDurS, const ToneSettings& tone) {
    const double a = std::max(0.0, tone.envAttackMs) / 1000.0;
    const double h = std::max(0.0, tone.envHoldMs) / 1000.0;
    const double d = std::max(0.001, tone.envDecayMs / 1000.0);
    const double s = std::clamp(tone.envSustain, 0.0, 1.0);
    t = std::min(std::max(0.0, t), std::max(0.0, noteDurS));  // the level at note off stays
    if (t < a) return envelopeBend(t / a, tone.envAttackCurve);
    if (t < a + h) return 1.0;
    return 1.0 - (1.0 - s) * envelopeBend((t - a - h) / d, tone.envDecayCurve);
}

void applyAmpEnvelope(std::vector<float>& x, double sampleRate, double noteDurS, const ToneSettings& tone) {
    if (!tone.envelopeActive() || x.empty()) return;
    // Exact per sample over the attack (it can be a few ms), then in 1 ms steps.
    const size_t attackEnd = std::min(x.size(), static_cast<size_t>(tone.envAttackMs / 1000.0 * sampleRate) + 1);
    for (size_t i = 0; i < attackEnd; ++i)
        x[i] = static_cast<float>(x[i] * ampEnvelopeGain(static_cast<double>(i) / sampleRate, noteDurS, tone));
    const size_t step = std::max<size_t>(1, static_cast<size_t>(sampleRate / 1000.0));
    double g0 = ampEnvelopeGain(static_cast<double>(attackEnd) / sampleRate, noteDurS, tone);
    for (size_t a = attackEnd; a < x.size(); a += step) {
        const size_t b = std::min(x.size(), a + step);
        const double g1 = ampEnvelopeGain(static_cast<double>(b) / sampleRate, noteDurS, tone);
        for (size_t i = a; i < b; ++i)
            x[i] = static_cast<float>(x[i] * (g0 + (g1 - g0) * static_cast<double>(i - a) / static_cast<double>(b - a)));
        g0 = g1;
    }
}

}  // namespace fl
