#include <catch_amalgamated.hpp>
#include <cmath>
#include <fstream>
#include <numbers>

#include "audio/audio_file.h"
#include "dsp/onset.h"
#include "dsp/peaks.h"
#include "dsp/resample.h"
#include "dsp/timestretch.h"
#include "test_helpers.h"

using namespace fl;
using Catch::Approx;

namespace {
std::vector<float> sine(double hz, int sr, double seconds, float amp = 0.5f) {
    std::vector<float> x(static_cast<size_t>(seconds * sr));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = amp * static_cast<float>(std::sin(2 * std::numbers::pi * hz * static_cast<double>(i) / sr));
    return x;
}
double rms(const std::vector<float>& x, size_t from, size_t to) {
    double s = 0;
    for (size_t i = from; i < to; ++i) s += x[i] * x[i];
    return std::sqrt(s / static_cast<double>(to - from));
}
}  // namespace

TEST_CASE("resampling keeps length, frequency and level") {
    auto x = sine(440, 44100, 1.0);
    auto y = resampleMono(x, 44100, 22050);
    CHECK(static_cast<double>(y.size()) == Approx(22050).margin(2));
    CHECK(rms(y, 2000, 20000) == Approx(0.5 / std::sqrt(2)).epsilon(0.01));
    int zc = 0;
    for (size_t i = 1; i < y.size(); ++i) zc += (y[i - 1] < 0) != (y[i] < 0);
    CHECK(zc / 2.0 == Approx(440).margin(2));
    // A tone above the new Nyquist is removed.
    auto hi = resampleMono(sine(15000, 44100, 0.5), 44100, 22050);
    CHECK(rms(hi, 1000, hi.size() - 1000) < 0.01);
    CHECK(resampleMono(x, 44100, 44100) == x);
    std::vector<float> st(2 * 48000);
    for (size_t i = 0; i < 48000; ++i) st[2 * i] = st[2 * i + 1] = x[i % x.size()];
    auto st2 = resampleInterleaved(st, 2, 48000, 44100);
    CHECK(static_cast<double>(st2.size()) == Approx(2 * 44100).margin(4));
}

TEST_CASE("waveform peaks bound the brute-force min/max") {
    std::vector<float> x(100000);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(std::sin(static_cast<double>(i) * 0.001) * std::cos(static_cast<double>(i) * 0.0173));
    WaveformPeaks p(x, 10000);
    CHECK(p.durationS() == Approx(10.0));
    std::vector<float> mins, maxs;
    const int n = 100;
    p.columns(0.0, 0.1, n, mins, maxs);  // 1000 samples per column
    REQUIRE(mins.size() == static_cast<size_t>(n));
    for (int c = 0; c < n; ++c) {
        float lo = 1, hi = -1;
        for (int i = c * 1000; i < (c + 1) * 1000; ++i) {
            lo = std::min(lo, x[static_cast<size_t>(i)]);
            hi = std::max(hi, x[static_cast<size_t>(i)]);
        }
        CHECK(mins[static_cast<size_t>(c)] <= lo + 1e-6f);
        CHECK(maxs[static_cast<size_t>(c)] >= hi - 1e-6f);
        // Never wider than the column plus one pyramid bucket on each side.
        float elo = 1, ehi = -1;
        for (int i = std::max(0, c * 1000 - 512); i < std::min(100000, (c + 1) * 1000 + 512); ++i) {
            elo = std::min(elo, x[static_cast<size_t>(i)]);
            ehi = std::max(ehi, x[static_cast<size_t>(i)]);
        }
        CHECK(mins[static_cast<size_t>(c)] >= elo - 1e-6f);
        CHECK(maxs[static_cast<size_t>(c)] <= ehi + 1e-6f);
    }
    p.columns(20.0, 0.1, 5, mins, maxs);  // past the end -> empty columns
    for (float v : maxs) CHECK(v == 0.f);
}

TEST_CASE("onset envelope peaks at note starts") {
    const int sr = 22050;
    std::vector<float> x(static_cast<size_t>(sr * 2), 0.f);
    for (double t0 : {0.25, 0.75, 1.25}) {
        for (size_t i = 0; i < static_cast<size_t>(0.3 * sr); ++i) {
            const double t = static_cast<double>(i) / sr;
            x[static_cast<size_t>(t0 * sr) + i] +=
                static_cast<float>(0.6 * std::exp(-t * 8) * std::sin(2 * std::numbers::pi * 330 * t));
        }
    }
    auto env = onsetEnvelope(x, sr);
    REQUIRE(env.frameRate > 0);
    for (double t0 : {0.25, 0.75, 1.25}) {
        size_t best = 0;
        float bv = -1;
        for (size_t f = 0; f < env.values.size(); ++f)
            if (std::abs(env.timeOf(f) - t0) < 0.08 && env.values[f] > bv) {
                bv = env.values[f];
                best = f;
            }
        CHECK(std::abs(env.timeOf(best) - t0) < 0.04);
        CHECK(bv > 2.0f);
    }
}

TEST_CASE("audio file round-trip and errors") {
    auto dir = fltest::tempDir("audio");
    std::vector<float> st;
    for (float v : sine(220, 44100, 0.5)) {
        st.push_back(v);
        st.push_back(-v);
    }
    writeWav16(dir / "t.wav", st, 2, 44100);
    AudioData a = loadAudioFile(dir / "t.wav");
    CHECK(a.channels == 2);
    CHECK(a.sampleRate == 44100);
    CHECK(a.frames() == st.size() / 2);
    for (size_t i = 0; i < 1000; ++i) CHECK(a.interleaved[i] == Approx(st[i]).margin(1.0 / 16000));
    auto mono = a.mono();
    CHECK(rms(mono, 0, mono.size()) < 1e-3);  // L and R cancel
    CHECK(isSupportedAudioFile("x.WAV"));
    CHECK(isSupportedAudioFile("x.flac"));
    CHECK_FALSE(isSupportedAudioFile("x.txt"));
    CHECK_THROWS_AS(loadAudioFile(dir / "missing.wav"), AudioError);
    {
        std::ofstream f(dir / "junk.wav", std::ios::binary);
        f << "definitely not audio";
    }
    CHECK_THROWS_AS(loadAudioFile(dir / "junk.wav"), AudioError);
}

TEST_CASE("time stretch keeps pitch and level, changes length") {
    auto x = sine(440, 44100, 2.0);
    for (double speed : {0.5, 0.75, 1.25}) {
        auto y = timeStretch(x, 1, 44100, speed);
        CHECK(static_cast<double>(y.size()) == Approx(x.size() / speed).margin(2));
        int zc = 0;
        const size_t a = 4410, b = y.size() - 4410;
        for (size_t i = a + 1; i < b; ++i) zc += (y[i - 1] < 0) != (y[i] < 0);
        const double hz = zc / 2.0 / (static_cast<double>(b - a) / 44100);
        INFO("speed " << speed << " -> " << hz << " Hz");
        CHECK(hz == Approx(440).epsilon(0.01));
        CHECK(rms(y, a, b) == Approx(0.5 / std::sqrt(2)).epsilon(0.08));
    }
    CHECK(timeStretch(x, 1, 44100, 1.0) == x);
    std::atomic<bool> cancel{true};
    CHECK(timeStretch(x, 1, 44100, 0.5, &cancel).empty());
}
