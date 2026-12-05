#include <catch_amalgamated.hpp>
#include <cmath>

#include "core/pitch.h"
#include "playback/karplus.h"
#include "playback/metronome.h"
#include "playback/performance.h"
#include "playback/sound.h"
#include "test_helpers.h"

using namespace fl;
using Catch::Approx;

namespace {
double autocorr(const std::vector<float>& x, size_t from, size_t len, int lag) {
    double s = 0;
    for (size_t i = from; i < from + len; ++i) s += x[i] * x[i + static_cast<size_t>(lag)];
    return s;
}
// Fundamental frequency by normalised autocorrelation with parabolic refinement.
double estimateF0(const std::vector<float>& x, int sr, size_t from, size_t len, double expectedHz) {
    // Search around the expected period (+-1 semitone-ish window wide enough to catch real detuning).
    const int lo = static_cast<int>(sr / (expectedHz * 1.12)), hi = static_cast<int>(sr / (expectedHz / 1.12)) + 1;
    double best = -1e30;
    int bestLag = lo;
    for (int lag = lo; lag <= hi; ++lag) {
        const double v = autocorr(x, from, len, lag);
        if (v > best) {
            best = v;
            bestLag = lag;
        }
    }
    const double a = autocorr(x, from, len, bestLag - 1), b = best, c = autocorr(x, from, len, bestLag + 1);
    const double den = a - 2 * b + c;
    const double off = std::abs(den) > 1e-12 ? 0.5 * (a - c) / den : 0.0;
    return sr / (bestLag + off);
}
double rms(const std::vector<float>& x, size_t from, size_t to) {
    to = std::min(to, x.size());
    double s = 0;
    for (size_t i = from; i < to; ++i) s += x[i] * x[i];
    return std::sqrt(s / static_cast<double>(std::max<size_t>(1, to - from)));
}
}  // namespace

TEST_CASE("Karplus-Strong voice is in tune on every string") {
    for (const auto& profile : guitarProfiles()) {
        KarplusStrongGuitar v(profile, 44100);
        Instrument g;
        for (int s = 1; s <= 6; ++s)
            for (int fret : {0, 5, 12}) {
                PerformanceNote n;
                n.string = s;
                n.fret = fret;
                n.pitch = g.pitchAt({s, fret});
                n.durationS = 1.0;
                auto y = v.renderNote(n, 6);
                REQUIRE(y.size() > 30000);
                const double f0 = estimateF0(y, 44100, 6000, 8192, midiToHz(n.pitch));
                const double cents = 1200 * std::log2(f0 / midiToHz(n.pitch));
                INFO(profile.name << " string " << s << " fret " << fret << " f0 " << f0);
                CHECK(std::abs(cents) < 12.0);
            }
    }
}

TEST_CASE("Karplus-Strong decays, releases, and is bounded") {
    KarplusStrongGuitar v(guitarProfiles().front(), 44100);
    PerformanceNote n;
    n.string = 3;
    n.fret = 2;
    n.pitch = 57;
    n.durationS = 2.0;
    auto y = v.renderNote(n, 6);
    float peak = 0;
    for (float s : y) {
        REQUIRE(std::isfinite(s));
        peak = std::max(peak, std::abs(s));
    }
    CHECK(peak > 0.05f);
    CHECK(peak <= 1.0f);
    CHECK(rms(y, 0, 4410) > rms(y, 60000, 64410));  // decays
    // Short note: the release damps the string quickly.
    n.durationS = 0.2;
    auto s = v.renderNote(n, 6);
    CHECK(rms(s, s.size() - 1323, s.size()) < 0.05 * rms(s, 0, 4410));
    // A high fretted note sustains less than the low open string.
    PerformanceNote low = n, high = n;
    low.string = 6, low.fret = 0, low.pitch = 40, low.durationS = 3;
    high.string = 1, high.fret = 12, high.pitch = 76, high.durationS = 3;
    auto yl = v.renderNote(low, 6), yh = v.renderNote(high, 6);
    const double rl = rms(yl, 88200, 92610) / rms(yl, 0, 4410), rh = rms(yh, 88200, 92610) / rms(yh, 0, 4410);
    CHECK(rl > rh);
}

TEST_CASE("tab -> performance -> render") {
    Instrument g;
    std::vector<TabNote> tab{fltest::tabNote(g, 6, 0, 0), fltest::tabNote(g, 6, 3, kPPQ),
                             fltest::tabNote(g, 1, 0, 2 * kPPQ), fltest::tabNote(g, 2, 1, 2 * kPPQ)};
    TempoMap tm = TempoMap::constant(120, 4);
    auto perf = tabToPerformance(tab, g, tm);
    REQUIRE(perf.size() == 4);
    CHECK(perf[1].startS == Approx(0.5));
    CHECK(perf[1].pitch == 43);
    CHECK(perf[0].durationS == Approx(0.5));
    // Choking: a ringing low E is cut by the next note on the same string.
    perf[0].durationS = 3.0;
    auto choked = applyStringChoking(perf);
    CHECK(choked[0].durationS <= 0.5 + 1e-9);
    KarplusStrongGuitar v(guitarProfiles().front(), 22050);
    auto y = renderPerformance(choked, v, 6, 3.0);
    CHECK(y.size() >= static_cast<size_t>(3.0 * 22050));
    CHECK(rms(y, 0, 2000) > 0.01);
    CHECK(rms(y, static_cast<size_t>(1.0 * 22050), static_cast<size_t>(1.1 * 22050)) > 0.01);
}

TEST_CASE("metronome clicks on beats with accented downbeat") {
    TempoMap tm = TempoMap::constant(120, 4);
    auto m = renderMetronome(tm, 4.0, 44100);
    auto peakNear = [&](double t) {
        float pk = 0;
        for (size_t i = static_cast<size_t>(t * 44100); i < static_cast<size_t>((t + 0.02) * 44100); ++i)
            pk = std::max(pk, std::abs(m[i]));
        return pk;
    };
    CHECK(peakNear(0.0) > peakNear(0.5));
    CHECK(peakNear(0.5) > 0.1f);
    CHECK(peakNear(2.0) > peakNear(2.5));
    CHECK(peakNear(0.25) < 1e-4f);
}

namespace {
// Brightness proxy: energy of the first difference relative to the signal energy.
double brightness(const std::vector<float>& y, size_t from, size_t to) {
    double d = 0, e = 0;
    for (size_t i = from + 1; i < std::min(to, y.size()); ++i) {
        d += double(y[i] - y[i - 1]) * (y[i] - y[i - 1]);
        e += double(y[i]) * y[i];
    }
    return e > 0 ? d / e : 0;
}
PerformanceNote testNote(double startS = 0.0, double velocity = 0.8) {
    PerformanceNote n;
    n.string = 2, n.fret = 1, n.pitch = 60, n.durationS = 1.0, n.startS = startS, n.velocity = velocity;
    return n;
}
}  // namespace

TEST_CASE("tone settings: variation, tone, dynamics") {
    // Same note at different times: identical with variation 0, slightly different otherwise.
    ToneSettings exact;
    exact.variation = 0.0;
    KarplusStrongGuitar ve(guitarProfiles().front(), 44100, 7, exact);
    CHECK(ve.renderNote(testNote(0.0), 6) == ve.renderNote(testNote(3.0), 6));
    KarplusStrongGuitar vv(guitarProfiles().front(), 44100, 7, ToneSettings{});
    const auto a = vv.renderNote(testNote(0.0), 6), b = vv.renderNote(testNote(3.0), 6);
    CHECK(a != b);
    CHECK(a == vv.renderNote(testNote(0.0), 6));  // deterministic
    CHECK(rms(a, 0, 8820) == Approx(rms(b, 0, 8820)).epsilon(0.35));  // a variation, not a different note

    // Round vs bright.
    ToneSettings round = exact, bright = exact;
    round.tone = -1.0, bright.tone = 1.0;
    KarplusStrongGuitar vr(guitarProfiles().front(), 44100, 7, round), vb(guitarProfiles().front(), 44100, 7, bright);
    CHECK(brightness(vr.renderNote(testNote(), 6), 0, 8820) < brightness(vb.renderNote(testNote(), 6), 0, 8820));

    // Dynamics: a soft note is quieter; with dynamics 0 the difference shrinks.
    ToneSettings full = exact, even = exact;
    full.dynamics = 1.0, even.dynamics = 0.0;
    KarplusStrongGuitar vf(guitarProfiles().front(), 44100, 7, full), vn(guitarProfiles().front(), 44100, 7, even);
    const double rf = rms(vf.renderNote(testNote(0, 0.3), 6), 0, 8820) / rms(vf.renderNote(testNote(0, 1.0), 6), 0, 8820);
    const double rn = rms(vn.renderNote(testNote(0, 0.3), 6), 0, 8820) / rms(vn.renderNote(testNote(0, 1.0), 6), 0, 8820);
    CHECK(rf < 0.6);
    CHECK(rn > rf);
}

TEST_CASE("reverb: stereo, dry when off, with a tail") {
    KarplusStrongGuitar v(guitarProfiles().front(), 44100);
    PerformanceNote n = testNote();
    n.durationS = 0.3;
    const auto dry = v.renderNote(n, 6);
    ReverbSettings off;
    off.mix = 0.0;
    const auto st = applyReverb(dry, 44100, off);
    REQUIRE(st.size() == 2 * dry.size());
    for (size_t i = 0; i < dry.size(); i += 97) {
        CHECK(st[2 * i] == dry[i]);
        CHECK(st[2 * i + 1] == dry[i]);
    }
    ReverbSettings hall = reverbPresets()[3].settings;
    const auto wet = applyReverb(dry, 44100, hall);
    REQUIRE(wet.size() > 2 * dry.size() + 44100);  // at least a second of tail
    float peak = 0;
    double tail = 0, lrDiff = 0;
    for (size_t i = 0; i < wet.size(); ++i) {
        REQUIRE(std::isfinite(wet[i]));
        peak = std::max(peak, std::abs(wet[i]));
    }
    for (size_t i = dry.size() + 4410; i < dry.size() + 22050; ++i) {
        tail += std::abs(wet[2 * i]);
        lrDiff += std::abs(wet[2 * i] - wet[2 * i + 1]);
    }
    CHECK(peak < 1.0f);
    CHECK(tail > 1.0);    // the room keeps sounding after the note
    CHECK(lrDiff > 0.1);  // and it is stereo
    // Bigger room -> longer tail.
    ReverbSettings small = reverbPresets()[1].settings;
    CHECK(applyReverb(dry, 44100, small).size() < wet.size());
}
