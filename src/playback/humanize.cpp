#include "playback/humanize.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace fl {

namespace {

constexpr double kPi = 3.14159265358979323846;

double cubic(const std::vector<double>& x, double pos) {
    const long i = static_cast<long>(std::floor(pos));
    const double f = pos - static_cast<double>(i);
    auto at = [&](long k) { return k >= 0 && k < static_cast<long>(x.size()) ? x[static_cast<size_t>(k)] : 0.0; };
    const double y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
    // Catmull-Rom.
    return y1 + 0.5 * f * (y2 - y0 + f * (2 * y0 - 5 * y1 + 4 * y2 - y3 + f * (3 * (y1 - y2) + y3 - y0)));
}

}  // namespace

double stringDetuneCents(int string, int fret, double amount, unsigned seed) {
    if (amount <= 0.0) return 0.0;
    std::mt19937 rng(seed * 977u + static_cast<unsigned>(string) * 7919u);
    std::normal_distribution<double> g(0.0, 1.0);
    const double offset = std::clamp(g(rng), -2.0, 2.0) * 3.0 * amount;  // a slightly out-of-tune guitar
    const double stretch = 0.12 * amount * std::max(0, fret);            // pressing the string onto a fret
    return offset + stretch;
}

std::vector<PerformanceNote> humanize(std::vector<PerformanceNote> notes, const ToneSettings& tone, unsigned seed) {
    std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.startS < b.startS; });
    const double detune = std::clamp(tone.detune, 0.0, 1.0);
    const double strum = std::clamp(tone.strum, 0.0, 1.0);
    const double timing = std::clamp(tone.timing, 0.0, 1.0);
    std::mt19937 rng(seed * 2654435761u + 17u);
    std::normal_distribution<double> g(0.0, 1.0);
    std::uniform_real_distribution<double> uni(-1.0, 1.0);
    bool lastDown = false;
    double lastStrumS = -10.0;
    for (size_t a = 0; a < notes.size();) {
        size_t b = a + 1;
        while (b < notes.size() && notes[b].startS - notes[a].startS < 0.012) ++b;
        const double groupStart = notes[a].startS;
        // The whole group moves together: one hand.
        const double shift = timing > 0 ? std::clamp(g(rng), -2.5, 2.5) * 0.006 * timing : 0.0;
        std::vector<double> offsets(b - a, 0.0);
        if (b - a >= 3 && strum > 0) {
            // Strum: alternate down/up while the strokes come in quick succession.
            const bool down = groupStart - lastStrumS < 0.6 ? !lastDown : true;
            lastDown = down;
            lastStrumS = groupStart;
            double vel = 0;
            for (size_t i = a; i < b; ++i) vel += notes[i].velocity;
            vel /= static_cast<double>(b - a);
            const double perString = strum * (0.010 + 0.008 * (1.0 - std::clamp(vel, 0.0, 1.0))) * (down ? 1.0 : 0.8);
            // Order: low strings (high numbers) first on a downstroke.
            std::vector<size_t> order(b - a);
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::sort(order.begin(), order.end(), [&](size_t x, size_t y) {
                return down ? notes[a + x].string > notes[a + y].string : notes[a + x].string < notes[a + y].string;
            });
            const double total = perString * static_cast<double>(order.size() - 1);
            for (size_t k = 0; k < order.size(); ++k) {
                const double jitter = 1.0 + 0.25 * uni(rng);
                offsets[order[k]] = (static_cast<double>(k) * perString - 0.25 * total) * jitter;
                if (!down) notes[a + order[k]].velocity *= 0.9;  // upstrokes are lighter
            }
        } else if (b - a == 2 && strum > 0) {
            for (double& o : offsets) o = 0.0015 * strum * uni(rng);  // a pinch: nearly together
        }
        for (size_t i = a; i < b; ++i) {
            PerformanceNote& n = notes[i];
            const double end = n.startS + n.durationS;
            n.startS = std::max(0.0, groupStart + (n.startS - groupStart) + shift + offsets[i - a]);
            n.durationS = std::max(0.01, end - n.startS);
            n.detuneCents = stringDetuneCents(n.string, n.fret, detune, seed) + 0.8 * detune * uni(rng);
        }
        a = b;
    }
    std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.startS < b.startS; });
    return notes;
}

double PitchCurve::at(double t) const {
    double c = glideCents * std::exp(-t / std::max(glideTauS, 1e-4));
    if (driftCents != 0.0) c += driftCents * std::sin(2 * kPi * driftHz * t + driftPhase) * std::min(1.0, t / 0.3);
    return c;
}

PitchCurve pitchCurveFor(double velocity, double amount, unsigned noteSeed) {
    PitchCurve c;
    amount = std::clamp(amount, 0.0, 1.0);
    if (amount <= 0.0) return c;
    std::mt19937 rng(noteSeed * 40503u + 3u);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    c.glideCents = amount * (3.0 + 9.0 * std::clamp(velocity, 0.0, 1.0)) * (0.7 + 0.6 * u(rng));
    c.glideTauS = 0.025 + 0.03 * u(rng);
    c.driftCents = amount * 1.2 * (0.5 + u(rng));
    c.driftHz = 0.3 + 0.6 * u(rng);
    c.driftPhase = 2 * kPi * u(rng);
    return c;
}

void applyPitchCurve(std::vector<double>& x, double sampleRate, const PitchCurve& curve) {
    if (x.empty() || (curve.glideCents == 0.0 && curve.driftCents == 0.0)) return;
    std::vector<double> out(x.size());
    double pos = 0.0;
    constexpr size_t kBlock = 32;  // the curve is smooth: evaluate it at a control rate
    for (size_t i = 0; i < out.size(); i += kBlock) {
        const double rate = std::pow(2.0, curve.at(static_cast<double>(i) / sampleRate) / 1200.0);
        for (size_t j = i; j < std::min(out.size(), i + kBlock); ++j) {
            out[j] = cubic(x, pos);
            pos += rate;
        }
    }
    x.swap(out);
}

}  // namespace fl
