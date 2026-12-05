#include "tab/meter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace fl {

namespace {
constexpr double kNearS = 0.07;         // a note "starts on" a pulse within this
// Bar duration prior: flat between kBarMinS and kBarMaxS (a slow 4/4 at 55 BPM is
// 4.4 s, a fast 2/4 under 2 s), falling off outside (log-normal, width kBarEdgeWidth).
constexpr double kBarMinS = 1.7;
constexpr double kBarMaxS = 5.0;
constexpr double kBarEdgeWidth = 0.25;
constexpr double kMinScore = 0.6;
constexpr double kMinMargin = 1.15;     // best must beat other bar lengths by this factor
constexpr double kNestedMargin = 1.05;  // ... or this, for a half or double bar length
constexpr int kMinPulses = 16;
constexpr double kHalfTimePulseBpm = 110.0;  // a slower pulse is taken to be the beat itself
constexpr double kChangeWeight = 0.7;   // bass pitch changes (new harmony) vs. bass weight
constexpr double kNoveltyWeight = 0.7;  // harmonic novelty (pitch-class content before vs after)
constexpr double kHoldCost = 4.0;       // one pulse held over or skipped (fermata), in accent sd (loneliness: 4-10 stable)
constexpr double kDurationCapS = 2.0;   // note length counts up to this (benchmarks: 1.0 puts loneliness bar lines on beat 2)
constexpr int kBassRange = 9;           // bass register: up to a major sixth above the lowest string
constexpr double kFirstNoteBonus = 2.0; // the first note is usually on a downbeat (in accent sd)

double param(const char* name, double def) {
    const char* v = std::getenv(name);
    return v ? std::atof(v) : def;
}

struct Candidate {
    int pulses;     // per bar
    int perBeat;    // pulses per beat
    int numerator;  // time signature (denominator 4)
};

// Best bar-position path through the pulses for bars of L pulses. Position 0 is the
// downbeat. Each pulse normally advances the position by one; a pulse may instead
// be "held" (the position does not advance: the previous beat is stretched over it,
// as in a fermata or a ritardando the tracker resolved into an extra pulse) at
// holdCost. Score per pulse: +z on the downbeat, -z / (L - 1) elsewhere.
struct BarPath {
    double score = -std::numeric_limits<double>::infinity();
    std::vector<int> pos;  // per pulse: bar position, or -1 for a held pulse
};

BarPath barPath(const std::vector<double>& z, int L, double holdCost) {
    const int n = static_cast<int>(z.size());
    const double negInf = -std::numeric_limits<double>::infinity();
    // score[i][p]: best path where pulse i is at position p (counted beat) — held pulses
    // keep the position of the previous counted pulse.
    std::vector<double> sc(static_cast<size_t>(n * L), negInf);
    std::vector<int> from(static_cast<size_t>(n * L), -1);     // previous position
    std::vector<char> held(static_cast<size_t>(n * L), 0);    // pulse i held (not counted)
    auto emit = [&](int i, int p) { return p == 0 ? z[static_cast<size_t>(i)] : -z[static_cast<size_t>(i)] / (L - 1); };
    for (int p = 0; p < L; ++p) sc[static_cast<size_t>(p)] = emit(0, p);
    for (int i = 1; i < n; ++i)
        for (int p = 0; p < L; ++p) {
            const size_t at = static_cast<size_t>(i * L + p);
            const int q = (p + L - 1) % L;  // advanced from q
            const double adv = sc[static_cast<size_t>((i - 1) * L + q)] + emit(i, p);
            const double hold = sc[static_cast<size_t>((i - 1) * L + p)] - holdCost;  // pulse i held over
            // A pulse missing (a beat the tracker merged into a long one): skip a position.
            const int q2 = (p + L - 2) % L;
            const double skip = L > 2 ? sc[static_cast<size_t>((i - 1) * L + q2)] + emit(i, p) - holdCost : -1e18;
            if (skip > adv && skip > hold) {
                sc[at] = skip;
                from[at] = q2;
            } else if (adv >= hold) {
                sc[at] = adv;
                from[at] = q;
            } else {
                sc[at] = hold;
                from[at] = p;
                held[at] = 1;
            }
        }
    BarPath out;
    int p = 0;
    for (int k = 0; k < L; ++k)
        if (sc[static_cast<size_t>((n - 1) * L + k)] > sc[static_cast<size_t>((n - 1) * L + p)]) p = k;
    out.score = sc[static_cast<size_t>((n - 1) * L + p)];
    out.pos.assign(static_cast<size_t>(n), 0);
    for (int i = n - 1; i >= 0; --i) {
        const size_t at = static_cast<size_t>(i * L + p);
        out.pos[static_cast<size_t>(i)] = held[at] ? -1 : p;
        if (i > 0) p = from[at];
    }
    return out;
}

}  // namespace

MeterEstimate estimateMeter(const std::vector<double>& pulses, const std::vector<DetectedNote>& notes,
                            int lowestPitch) {
    MeterEstimate out;
    const int n = static_cast<int>(pulses.size());
    if (n < kMinPulses || notes.empty()) return out;
    std::vector<double> iv;
    for (int i = 1; i < n; ++i) iv.push_back(pulses[static_cast<size_t>(i)] - pulses[static_cast<size_t>(i - 1)]);
    std::nth_element(iv.begin(), iv.begin() + static_cast<std::ptrdiff_t>(iv.size() / 2), iv.end());
    const double period = iv[iv.size() / 2];  // median: robust to held/stretched pulses
    if (period <= 0) return out;
    const double pulseBpm = 60.0 / period;

    // Accent per pulse: bass notes that start on it, weighted by activation and length,
    // plus bass notes that change the bass pitch (harmony changes at bar lines).
    std::vector<const DetectedNote*> sorted;
    for (const DetectedNote& d : notes) sorted.push_back(&d);
    std::sort(sorted.begin(), sorted.end(), [](auto* a, auto* b) { return a->onsetS < b->onsetS; });
    std::vector<double> accent(static_cast<size_t>(n), 0.0), change(static_cast<size_t>(n), 0.0);
    int lastBass = -1;
    const double near = std::max(kNearS, 0.2 * period);  // a thumb leading the beat still counts
    const double cap = param("FL_METER_DURCAP", kDurationCapS);
    const int bassTop = lowestPitch + static_cast<int>(param("FL_METER_BASS", kBassRange));
    for (const DetectedNote* d : sorted) {
        const bool bass = d->pitch <= bassTop;
        const auto it = std::lower_bound(pulses.begin(), pulses.end(), d->onsetS);
        size_t i = static_cast<size_t>(it - pulses.begin());
        if (i == pulses.size() || (i > 0 && d->onsetS - pulses[i - 1] < *it - d->onsetS)) i = i == 0 ? 0 : i - 1;
        if (std::abs(pulses[i] - d->onsetS) <= near) {
            accent[i] += (bass ? 1.0 : 0.2) * d->amplitude * std::min(cap, d->durationS());
            if (bass && lastBass >= 0 && d->pitch != lastBass) change[i] = std::max(change[i], d->amplitude);
        }
        if (bass) lastBass = d->pitch;
    }
    auto zscores = [n](std::vector<double>& v) {
        double mean = 0, var = 0;
        for (double a : v) mean += a;
        mean /= n;
        for (double a : v) var += (a - mean) * (a - mean);
        const double sd = std::sqrt(var / n);
        if (sd <= 1e-9) return false;
        for (double& a : v) a = (a - mean) / sd;
        return true;
    };
    // Harmonic novelty: how different the pitch classes sounding in the two pulses after
    // a pulse are from those in the two pulses before (1 - cosine of the chroma).
    std::vector<double> novelty(static_cast<size_t>(n), 0.0);
    {
        auto chroma = [&](double t0, double t1) {
            std::vector<double> c(12, 0.0);
            for (const DetectedNote* d : sorted) {
                if (d->onsetS >= t1) break;
                const double ov = std::min(t1, d->offsetS) - std::max(t0, d->onsetS);
                if (ov > 0) c[static_cast<size_t>(((d->pitch % 12) + 12) % 12)] += d->amplitude * ov;
            }
            return c;
        };
        for (int i = 2; i + 2 < n; ++i) {
            const auto a = chroma(pulses[static_cast<size_t>(i - 2)], pulses[static_cast<size_t>(i)]);
            const auto b = chroma(pulses[static_cast<size_t>(i)], pulses[static_cast<size_t>(i + 2)]);
            double ab = 0, aa = 0, bb = 0;
            for (int k = 0; k < 12; ++k) {
                ab += a[static_cast<size_t>(k)] * b[static_cast<size_t>(k)];
                aa += a[static_cast<size_t>(k)] * a[static_cast<size_t>(k)];
                bb += b[static_cast<size_t>(k)] * b[static_cast<size_t>(k)];
            }
            if (aa > 0 && bb > 0) novelty[static_cast<size_t>(i)] = 1.0 - ab / std::sqrt(aa * bb);
        }
    }
    if (!zscores(accent)) return out;
    const double changeWeight = zscores(change) ? param("FL_METER_CHANGE", kChangeWeight) : 0.0;
    const double noveltyWeight = zscores(novelty) ? param("FL_METER_NOVELTY", kNoveltyWeight) : 0.0;
    std::vector<double> z(static_cast<size_t>(n));
    for (size_t i = 0; i < z.size(); ++i) z[i] = accent[i] + changeWeight * change[i] + noveltyWeight * novelty[i];
    {
        const auto it = std::lower_bound(pulses.begin(), pulses.end(), sorted.front()->onsetS - near);
        if (it != pulses.end() && *it <= sorted.front()->onsetS + near)
            z[static_cast<size_t>(it - pulses.begin())] += param("FL_METER_FIRST", kFirstNoteBonus) * (1.0 + changeWeight + noveltyWeight);
    }
    const double holdCost = param("FL_METER_HOLD", kHoldCost);

    const Candidate cands[] = {{2, 1, 2}, {3, 1, 3}, {4, 1, 4}, {6, 2, 3}, {8, 2, 4}};
    double best = -1e9;
    Candidate bestC{4, 1, 4};
    BarPath bestPath;
    std::vector<double> bestPerLength(9, -1e9);
    for (const Candidate& c : cands) {
        if (c.perBeat == 2 && pulseBpm < kHalfTimePulseBpm) continue;
        if (n < 2 * c.pulses) continue;
        const double barS = c.pulses * period;
        const double zp = barS < kBarMinS   ? std::log(barS / kBarMinS) / kBarEdgeWidth
                          : barS > kBarMaxS ? std::log(barS / kBarMaxS) / kBarEdgeWidth
                                            : 0.0;
        const double prior = std::exp(-0.5 * zp * zp);
        BarPath path = barPath(z, c.pulses, holdCost);
        const double contrast =
            path.score / (static_cast<double>(n) / c.pulses) / (1.0 + changeWeight + noveltyWeight);
        const double score = contrast * prior;
        if (std::getenv("FL_METER_DEBUG"))
            std::fprintf(stderr, "meter L=%d perBeat=%d contrast=%.3f prior=%.3f score=%.3f\n", c.pulses, c.perBeat,
                         contrast, prior, score);
        bestPerLength[static_cast<size_t>(c.pulses)] = std::max(bestPerLength[static_cast<size_t>(c.pulses)], score);
        if (score > best) {
            best = score;
            bestC = c;
            bestPath = std::move(path);
        }
    }
    // A bar length that divides or is a multiple of the best one (4 vs 8 pulses) shares
    // its accents and only needs to lose clearly; an unrelated one (3 vs 4) must lose by
    // kMinMargin, or the meter is ambiguous.
    double runnerUp = -1e9;
    bool ambiguous = false;
    for (int L = 2; L <= 8; ++L) {
        if (L == bestC.pulses) continue;
        const double sc = bestPerLength[static_cast<size_t>(L)];
        runnerUp = std::max(runnerUp, sc);
        const bool nested = L % bestC.pulses == 0 || bestC.pulses % L == 0;
        if (sc > 0 && best < (nested ? kNestedMargin : kMinMargin) * sc) ambiguous = true;
    }
    out.score = best;
    out.runnerUp = runnerUp;
    out.confident = best >= kMinScore && !ambiguous;
    if (!out.confident) return out;

    if (std::getenv("FL_METER_DEBUG"))
        for (int i = 0; i < n; ++i)
            std::fprintf(stderr, "pulse %3d t=%7.2f acc=%5.2f chg=%5.2f nov=%5.2f pos=%d\n", i,
                         pulses[static_cast<size_t>(i)], accent[static_cast<size_t>(i)], change[static_cast<size_t>(i)],
                         novelty[static_cast<size_t>(i)], bestPath.pos[static_cast<size_t>(i)]);
    out.pulsesPerBar = bestC.pulses;
    out.pulsesPerBeat = bestC.perBeat;
    out.timeSignature = TimeSignature{bestC.numerator, 4};

    // Counted pulses (held ones dropped) with their bar positions.
    std::vector<double> ext;
    std::vector<int> pos;
    for (int i = 0; i < n; ++i)
        if (bestPath.pos[static_cast<size_t>(i)] >= 0) {
            ext.push_back(pulses[static_cast<size_t>(i)]);
            pos.push_back(bestPath.pos[static_cast<size_t>(i)]);
        }
    const double firstNote = sorted.front()->onsetS;
    // Bar 1: the last downbeat at or before the first note (the pulse may start long
    // before the music when it is extended over leading silence).
    int start = -1;
    for (size_t i = 0; i < ext.size() && ext[i] <= firstNote + kNearS; ++i)
        if (pos[i] == 0) start = static_cast<int>(i);
    if (start < 0) {
        // Pickup: extrapolate pulses back to the bar line before the first one.
        int need = pos.front();  // pulses back to the bar line
        if (need > 0 && ext.front() - need * period < 0.0) {
            out.confident = false;  // bar 1 would start before the recording
            return out;
        }
        for (; need > 0; --need) {
            ext.insert(ext.begin(), ext.front() - period);
            pos.insert(pos.begin(), (pos.front() + bestC.pulses - 1) % bestC.pulses);
        }
        start = 0;
    }
    out.downbeatS = ext[static_cast<size_t>(start)];
    for (size_t i = static_cast<size_t>(start); i < ext.size(); ++i)
        if (pos[i] % bestC.perBeat == 0) out.beats.push_back(ext[i]);
    return out;
}

}  // namespace fl
