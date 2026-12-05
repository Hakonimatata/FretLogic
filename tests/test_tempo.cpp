#include <catch_amalgamated.hpp>
#include <cmath>
#include <numbers>
#include <random>

#include "dsp/onset.h"
#include "dsp/tempo.h"
#include "tab/quantize.h"

using namespace fl;
using Catch::Approx;

namespace {
// Plucked-ish clicks on a beat grid; accented every `accentEvery` beats, optional eighth subdivisions.
std::vector<float> clickTrack(double bpm, double seconds, int sr, double offset, bool eighths) {
    std::vector<float> x(static_cast<size_t>(seconds * sr), 0.f);
    const double period = 60.0 / bpm;
    const double step = eighths ? period / 2 : period;
    int k = 0;
    for (double t = offset; t < seconds - 0.3; t += step, ++k) {
        const double amp = (k % (eighths ? 2 : 1) == 0) ? 0.6 : 0.3;
        const double f = 196.0 * std::pow(2.0, (k % 5) / 12.0);
        for (size_t i = 0; i < static_cast<size_t>(0.25 * sr); ++i) {
            const double tt = static_cast<double>(i) / sr;
            const size_t idx = static_cast<size_t>(t * sr) + i;
            if (idx >= x.size()) break;
            x[idx] += static_cast<float>(amp * std::exp(-tt * 12) *
                                         (std::sin(2 * std::numbers::pi * f * tt) + 0.4 * std::sin(4 * std::numbers::pi * f * tt)));
        }
    }
    return x;
}
}  // namespace

TEST_CASE("tempo estimate on steady click tracks") {
    const int sr = 22050;
    for (double bpm : {72.0, 96.0, 120.0, 140.0}) {
        auto x = clickTrack(bpm, 20.0, sr, 0.4, false);
        auto est = estimateTempo(onsetEnvelope(x, sr));
        INFO("bpm " << bpm << " got " << est.bpm);
        // Allow octave errors only within reason: we require the right tempo here.
        CHECK(est.bpm == Approx(bpm).epsilon(0.03));
        CHECK(est.confidence > 0.1);
        REQUIRE(est.beatTimes.size() > 10);
        // Beats line up with clicks (phase).
        const double period = 60.0 / bpm;
        int aligned = 0;
        for (double b : est.beatTimes) {
            const double ph = std::fmod(b - 0.4 + 10 * period, period);
            if (std::min(ph, period - ph) < 0.05) ++aligned;
        }
        CHECK(aligned >= static_cast<int>(est.beatTimes.size() * 0.8));
    }
}

TEST_CASE("eighth-note subdivisions do not double the tempo") {
    const int sr = 22050;
    auto x = clickTrack(100.0, 20.0, sr, 0.2, true);
    auto est = estimateTempo(onsetEnvelope(x, sr));
    CHECK(est.bpm == Approx(100.0).epsilon(0.04));
}

TEST_CASE("tempo from note onsets") {
    std::vector<double> onsets;
    std::mt19937 rng(3);
    std::normal_distribution<double> jitter(0.0, 0.008);
    for (int i = 0; i < 40; ++i) onsets.push_back(1.0 + i * 0.5 + jitter(rng));
    CHECK(tempoFromOnsets(onsets) == Approx(120).epsilon(0.03));
    CHECK(tempoFromOnsets({}) == 0.0);
}

TEST_CASE("constant beat fit and tempo choice") {
    std::vector<double> beats;
    for (int i = 0; i < 20; ++i) beats.push_back(0.3 + i * 0.6 + (i % 2 ? 0.01 : -0.01));
    auto [period, offset] = fitConstantBeats(beats);
    CHECK(period == Approx(0.6).epsilon(0.01));
    CHECK(offset == Approx(0.3).margin(0.02));
    TempoEstimate est{100.0, 0.8, beats};
    TempoChoice c = chooseTempo(est, 0.0, 1.55);
    CHECK(c.bpm == Approx(100).epsilon(0.01));
    CHECK(c.downbeatS == Approx(1.5).margin(0.02));  // beat nearest to the first note
    TempoMap m = buildTempoMap(c, beats, 15.0);
    CHECK(m.secondsToTicks(1.5) == Approx(0).margin(30));
    CHECK(m.ticksToSeconds(kPPQ) == Approx(2.1).margin(0.02));
}
