#include "tab/beat_track.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace fl {

namespace {

// Tunables (benchmarks: tools/bench.sh [song]; FL_BT_* environment variables
// override them for experiments).
double param(const char* name, double def) {
    const char* v = std::getenv(name);
    return v ? std::atof(v) : def;
}

struct Event {
    double t = 0.0;
    double w = 0.0;  // salience, median event = 1
};

// Onsets closer than this are one event (a chord); the event time is the earliest onset.
constexpr double kChordS = 0.07;

std::vector<Event> events(const std::vector<DetectedNote>& notes) {
    std::vector<const DetectedNote*> sorted;
    for (const auto& n : notes)
        if (!isLegato(n.technique)) sorted.push_back(&n);  // legato notes are not plucked
    std::sort(sorted.begin(), sorted.end(), [](auto* a, auto* b) { return a->onsetS < b->onsetS; });
    if (sorted.empty()) return {};
    // Bass register: the lowest 20 % of pitches plus a fifth.
    std::vector<int> pitches;
    for (auto* n : sorted) pitches.push_back(n->pitch);
    std::nth_element(pitches.begin(), pitches.begin() + static_cast<std::ptrdiff_t>(pitches.size() / 5), pitches.end());
    const int bassTop = pitches[pitches.size() / 5] + 7;

    std::vector<Event> ev;
    double start = -1.0;
    for (auto* n : sorted) {
        const double s = n->amplitude * (0.4 + std::max(0.0, n->onsetStrength)) * (n->pitch <= bassTop ? 1.6 : 1.0);
        if (ev.empty() || n->onsetS - start > kChordS) {
            ev.push_back({n->onsetS, s});
            start = n->onsetS;
        } else {
            ev.back().w += s;
        }
    }
    std::vector<double> ws;
    for (const auto& e : ev) ws.push_back(e.w);
    std::nth_element(ws.begin(), ws.begin() + static_cast<std::ptrdiff_t>(ws.size() / 2), ws.end());
    const double med = std::max(1e-6, ws[ws.size() / 2]);
    for (auto& e : ev) e.w = std::min(3.0, std::sqrt(e.w / med));
    return ev;
}

struct State {
    int a = 0, b = 0, m = 1;
    double interval = 0.0;
    double tempo = 0.0;      // beat length the next step is compared with
    bool stretched = false;  // held/fermata step: slower than the tempo, which carries on
    double score = -std::numeric_limits<double>::infinity();
    int prev = -1;  // predecessor state (-1: path starts at a)
};

}  // namespace

PulseTrack trackPulses(const std::vector<DetectedNote>& notes, double globalPeriodS, double durationS) {
    PulseTrack out;
    const std::vector<Event> ev = events(notes);
    const int K = static_cast<int>(ev.size());
    if (K < 4 || globalPeriodS <= 0.0) return out;

    const double P0 = globalPeriodS;
    const double stretch = param("FL_BT_STRETCH", 1.6);       // beat length within P0/stretch .. P0*stretch
    const double lambda = param("FL_BT_LAMBDA", 30.0);        // cost of a change in beat length (log ratio squared)
    const double nu = param("FL_BT_PRIOR", 2.0);              // pull towards the global pulse
    const double mu = param("FL_BT_EMPTY", 0.15);             // cost per beat without an event on it
    const double inner = param("FL_BT_INNER", 0.8);           // reward for events on interpolated beats
    const double skip = param("FL_BT_SKIP", 0.5);             // cost per salience of events before/after the path
    const double hold = param("FL_BT_HOLD", 2.5);             // fixed cost of a stretched (fermata) step
    const double holdSlope = param("FL_BT_HOLD_SLOPE", 2.0);  // ... plus this x log ratio squared
    const double minI = P0 / stretch, maxI = P0 * stretch, holdMaxI = 3.0 * P0;

    std::vector<double> before(static_cast<size_t>(K) + 1, 0.0);  // salience of events [0, k)
    for (int k = 0; k < K; ++k) before[static_cast<size_t>(k) + 1] = before[static_cast<size_t>(k)] + ev[static_cast<size_t>(k)].w;
    const double total = before.back();

    std::vector<State> st;
    std::vector<std::vector<int>> endingAt(static_cast<size_t>(K));
    for (int b = 1; b < K; ++b) {
        for (int a = b - 1; a >= 0; --a) {
            const double span = ev[static_cast<size_t>(b)].t - ev[static_cast<size_t>(a)].t;
            if (span > 4 * holdMaxI) break;
            for (int m = 1; m <= 4; ++m) {
                const double I = span / m;
                if (I < minI || I > holdMaxI) continue;
                double base = ev[static_cast<size_t>(b)].w - mu * (m - 1);
                // Events on the interpolated beats count too.
                for (int k = 1; k < m; ++k) {
                    const double tau = ev[static_cast<size_t>(a)].t + k * I;
                    double best = 0.0;
                    for (int e = a + 1; e < b; ++e)
                        if (std::abs(ev[static_cast<size_t>(e)].t - tau) < 0.1 * I)
                            best = std::max(best, ev[static_cast<size_t>(e)].w);
                    base += inner * best;
                }
                const size_t nIn = endingAt[static_cast<size_t>(a)].size();
                if (I <= maxI) {  // a normal step: the tempo may drift
                    State s;
                    s.a = a;
                    s.b = b;
                    s.m = m;
                    s.interval = s.tempo = I;
                    const double own = base - nu * std::pow(std::log(I / P0), 2);
                    s.score = own + ev[static_cast<size_t>(a)].w - skip * before[static_cast<size_t>(a)];  // path starts at a
                    for (size_t k = 0; k < nIn; ++k) {
                        const State& p = st[static_cast<size_t>(endingAt[static_cast<size_t>(a)][k])];
                        const double c = p.score + own - lambda * std::pow(std::log(I / p.tempo), 2);
                        if (c > s.score) {
                            s.score = c;
                            s.prev = endingAt[static_cast<size_t>(a)][k];
                        }
                    }
                    endingAt[static_cast<size_t>(b)].push_back(static_cast<int>(st.size()));
                    st.push_back(s);
                }
                // A held step (fermata, a breath): slower than the running tempo at a
                // fixed cost; the tempo after it continues from before it.
                State h;
                h.a = a;
                h.b = b;
                h.m = m;
                h.interval = I;
                h.stretched = true;
                for (size_t k = 0; k < nIn; ++k) {
                    const State& p = st[static_cast<size_t>(endingAt[static_cast<size_t>(a)][k])];
                    if (I < 1.25 * p.tempo) continue;
                    const double c = p.score + base - hold - holdSlope * std::pow(std::log(I / p.tempo), 2);
                    if (c > h.score) {
                        h.score = c;
                        h.prev = endingAt[static_cast<size_t>(a)][k];
                        h.tempo = p.tempo;
                    }
                }
                if (h.prev >= 0) {
                    endingAt[static_cast<size_t>(b)].push_back(static_cast<int>(st.size()));
                    st.push_back(h);
                }
            }
        }
    }
    if (st.empty()) return out;
    int bestEnd = -1;
    double bestScore = -std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < st.size(); ++i) {
        const double sc = st[i].score - skip * (total - before[static_cast<size_t>(st[i].b) + 1]);
        if (sc > bestScore) {
            bestScore = sc;
            bestEnd = static_cast<int>(i);
        }
    }
    std::vector<int> chain;
    for (int x = bestEnd; x >= 0; x = st[static_cast<size_t>(x)].prev) chain.push_back(x);
    std::reverse(chain.begin(), chain.end());

    if (std::getenv("FL_BT_DEBUG")) {
        for (int k = 0; k < K; ++k) std::fprintf(stderr, "event %3d t=%7.3f w=%.2f\n", k, ev[static_cast<size_t>(k)].t, ev[static_cast<size_t>(k)].w);
        for (int x : chain) {
            const State& s = st[static_cast<size_t>(x)];
            std::fprintf(stderr, "step %3d->%3d m=%d I=%.3f%s score=%.2f\n", s.a, s.b, s.m, s.interval,
                         s.stretched ? " held" : "", s.score);
        }
    }
    std::vector<double> p;
    for (int x : chain) {
        const State& s = st[static_cast<size_t>(x)];
        for (int k = 0; k < s.m; ++k) p.push_back(ev[static_cast<size_t>(s.a)].t + k * s.interval);
    }
    p.push_back(ev[static_cast<size_t>(st[static_cast<size_t>(chain.back())].b)].t);
    if (p.size() < 3) return out;

    // Extend with the edge beat lengths to the start and the end of the recording.
    const double first = p[1] - p[0], last = p[p.size() - 1] - p[p.size() - 2];
    std::vector<double> head;
    for (double t = p.front() - first; t > 0.0; t -= first) head.push_back(t);
    std::reverse(head.begin(), head.end());
    p.insert(p.begin(), head.begin(), head.end());
    while (p.back() + last <= durationS + last) p.push_back(p.back() + last);

    std::vector<double> iv, lr;
    for (size_t i = 1; i < p.size(); ++i) iv.push_back(p[i] - p[i - 1]);
    for (size_t i = 1; i < iv.size(); ++i) lr.push_back(std::log(iv[i] / iv[i - 1]));
    std::vector<double> sorted = iv;
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
    out.period = sorted[sorted.size() / 2];
    double var = 0.0;
    for (double x : lr) var += x * x;
    const double sd = lr.empty() ? 0.0 : std::sqrt(var / static_cast<double>(lr.size()));
    out.steadiness = std::clamp(1.0 - 4.0 * sd, 0.0, 1.0);
    out.pulses = std::move(p);
    return out;
}

}  // namespace fl
