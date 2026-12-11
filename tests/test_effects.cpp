// Round 16: clean effects (vibrato, tremolo, phaser, chorus, delay) before the reverb, and
// the Ichiyanagi nylon guitar as a voice.
#include <catch_amalgamated.hpp>
#include <cmath>
#include <filesystem>

#include "playback/effects.h"
#include "playback/voices.h"

using namespace fl;

namespace {
constexpr int kSr = 44100;
constexpr double kPi = 3.141592653589793;

std::vector<float> sine(double hz, double seconds, double amp = 0.5) {
    std::vector<float> x(static_cast<size_t>(seconds * kSr));
    for (size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(amp * std::sin(2 * kPi * hz * i / kSr));
    return x;
}

std::vector<float> channel(const std::vector<float>& stereo, int ch) {
    std::vector<float> out(stereo.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) out[i] = stereo[2 * i + ch];
    return out;
}

double rms(const std::vector<float>& x, size_t a = 0, size_t b = 0) {
    if (b == 0 || b > x.size()) b = x.size();
    double s = 0;
    for (size_t i = a; i < b; ++i) s += static_cast<double>(x[i]) * x[i];
    return std::sqrt(s / static_cast<double>(std::max<size_t>(1, b - a)));
}
}  // namespace

TEST_CASE("effects: all off is the dry guitar on both sides") {
    const auto x = sine(220, 0.5);
    const auto out = applyEffects(x, kSr, EffectSettings{}, 120);
    REQUIRE(out.size() == 2 * x.size());
    for (size_t i = 0; i < x.size(); i += 97) {
        CHECK(out[2 * i] == x[i]);
        CHECK(out[2 * i + 1] == x[i]);
    }
    // And the chain with effects off is exactly the old mono reverb.
    SoundSettings s;
    CHECK(processTabSound(x, kSr, s, 120) == applyReverb(x, kSr, s.reverb));
}

TEST_CASE("effects: the stereo reverb gives the mono result for a mono input") {
    const auto x = sine(330, 0.3);
    ReverbSettings r;
    r.mix = 0.4;
    CHECK(applyReverbStereo(monoToStereo(x), kSr, r) == applyReverb(x, kSr, r));
}

TEST_CASE("effects: tremolo pulses the level at its rate and depth") {
    EffectSettings e;
    e.tremolo = true;
    e.tremoloRate = 4.0;
    e.tremoloDepth = 0.6;
    const auto out = channel(applyEffects(std::vector<float>(kSr, 0.5f), kSr, e, 120), 0);
    float lo = 1, hi = 0;
    for (float v : out) {
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    CHECK(hi == Catch::Approx(0.5).margin(0.01));
    CHECK(lo == Catch::Approx(0.5 * (1 - 0.6)).margin(0.01));
    // Four minima in one second.
    int minima = 0;
    for (size_t i = 1; i + 1 < out.size(); ++i)
        if (out[i] < out[i - 1] && out[i] <= out[i + 1] && out[i] < 0.25f) ++minima;
    CHECK(minima == 4);
}

TEST_CASE("effects: vibrato swings the pitch by about the set cents, centred on the note") {
    EffectSettings e;
    e.vibrato = true;
    e.vibratoRate = 5.0;
    e.vibratoDepth = 0.6;  // +-30 cents
    const auto out = channel(applyEffects(sine(440, 2.0), kSr, e, 120), 0);
    // Periods between upward zero crossings (interpolated), skipping the edges.
    std::vector<double> crossings;
    for (size_t i = kSr / 10; i + 1 < out.size() - kSr / 10; ++i)
        if (out[i] <= 0 && out[i + 1] > 0) crossings.push_back(i + out[i] / (out[i] - out[i + 1]));
    REQUIRE(crossings.size() > 100);
    double lo = 1e9, hi = 0, sum = 0;
    for (size_t k = 1; k < crossings.size(); ++k) {
        const double f = kSr / (crossings[k] - crossings[k - 1]);
        lo = std::min(lo, f);
        hi = std::max(hi, f);
        sum += f;
    }
    const double mean = sum / static_cast<double>(crossings.size() - 1);
    CHECK(mean == Catch::Approx(440).epsilon(0.005));
    CHECK(1200 * std::log2(hi / 440) == Catch::Approx(30).margin(5));
    CHECK(1200 * std::log2(440 / lo) == Catch::Approx(30).margin(5));
    // No latency: the length is the same.
    CHECK(out.size() == static_cast<size_t>(2.0 * kSr));
}

TEST_CASE("effects: chorus widens (the sides differ) and keeps the level") {
    EffectSettings e;
    e.chorus = true;
    const auto x = sine(196, 1.5);
    const auto out = applyEffects(x, kSr, e, 120);
    const auto l = channel(out, 0), r = channel(out, 1);
    double diff = 0;
    for (size_t i = 0; i < x.size(); ++i) diff += std::abs(l[i] - r[i]);
    CHECK(diff / static_cast<double>(x.size()) > 0.01);
    const double ratio = 20 * std::log10(rms(l, kSr / 4, x.size()) / rms(x, kSr / 4));
    CHECK(std::abs(ratio) < 3.0);
}

TEST_CASE("effects: delay echoes left, then right, each quieter; it follows the tempo") {
    EffectSettings e;
    e.delay = true;
    e.delaySync = 3;  // 1/8 at 120 bpm = 250 ms
    e.delayFeedback = 0.5;
    e.delayMix = 1.0;
    CHECK(delayTimeS(e, 120) == Catch::Approx(0.25));
    CHECK(delayTimeS(e, 60) == Catch::Approx(0.5));
    e.delaySync = 0;
    e.delayMs = 300;
    CHECK(delayTimeS(e, 90) == Catch::Approx(0.3));
    e.delaySync = 3;
    std::vector<float> click(kSr / 10, 0.f);
    click[0] = 1.f;
    const auto out = applyEffects(click, kSr, e, 120);
    const auto l = channel(out, 0), r = channel(out, 1);
    auto peak = [](const std::vector<float>& x, size_t at) {
        float m = 0;
        for (size_t i = at > 50 ? at - 50 : 0; i < std::min(x.size(), at + 50); ++i) m = std::max(m, std::abs(x[i]));
        return m;
    };
    const size_t T = kSr / 4;
    CHECK(peak(l, T) > 0.5f);   // first echo on the left
    CHECK(peak(r, T) < 0.01f);
    CHECK(peak(r, 2 * T) > 0.2f);  // then the right, about half as loud
    CHECK(peak(r, 2 * T) < peak(l, T));
    CHECK(peak(l, 3 * T) < peak(r, 2 * T));
    CHECK(out.size() > 2 * click.size() + 2 * 3 * T);  // the echoes are kept as a tail
}

TEST_CASE("effects: phaser moves the sound but keeps it in range") {
    EffectSettings e;
    e.phaser = true;
    std::vector<float> noise(kSr);
    unsigned s = 1;
    for (float& v : noise) {
        s = s * 1664525u + 1013904223u;
        v = static_cast<float>((s >> 8) / 16777216.0 - 0.5);
    }
    const auto out = applyEffects(noise, kSr, e, 120);
    const auto l = channel(out, 0), r = channel(out, 1);
    double diff = 0, peak = 0;
    for (size_t i = 0; i < l.size(); ++i) {
        diff += std::abs(l[i] - noise[i]);
        peak = std::max(peak, static_cast<double>(std::abs(l[i])));
    }
    CHECK(diff / static_cast<double>(l.size()) > 0.02);
    CHECK(peak < 1.5);
    CHECK(l != r);  // the sides are swept apart
    CHECK(std::abs(20 * std::log10(rms(l) / rms(noise))) < 6.0);
}

TEST_CASE("effects: every preset renders a finite, non-silent stereo signal") {
    const auto x = sine(247, 0.6);
    for (const EffectPreset& p : effectPresets()) {
        const auto out = applyEffects(x, kSr, p.settings, 100);
        INFO(p.name);
        REQUIRE(out.size() >= 2 * x.size());
        bool finite = true;
        for (float v : out) finite = finite && std::isfinite(v);
        CHECK(finite);
        CHECK(rms(out) > 0.05);
    }
    CHECK(effectPresets().front().name == "Clean");
    CHECK_FALSE(effectPresets().front().settings.any());
}

TEST_CASE("voices: the Ichiyanagi nylon guitars when their SoundFont is installed") {
    const auto with = voiceCatalog(true, true);
    const auto without = voiceCatalog(true, false);
    CHECK(with.size() == without.size() + 2);
    int ichiyanagi = 0;
    for (const VoiceEntry& e : with)
        if (e.font == kIchiyanagiFont) ++ichiyanagi;
    CHECK(ichiyanagi == 2);
    const std::filesystem::path file = std::filesystem::path(FL_SOURCE_DIR) / "resources/soundfonts" / kIchiyanagiFont;
    if (!std::filesystem::exists(file)) {
        WARN("Ichiyanagi SoundFont not installed (tools/fetch_soundfont_ichiyanagi.sh): level check skipped");
        return;
    }
    const auto font = loadSoundFont(file);
    for (const VoiceEntry& e : with) {
        if (e.font != kIchiyanagiFont) continue;
        auto v = makeVoice(e, font, 44100, ToneSettings{});
        REQUIRE(v);
        INFO(e.name);
        CHECK(voiceLoudnessDb(*v) == Catch::Approx(-22.0).margin(1.0));  // the common loudness
    }
}
