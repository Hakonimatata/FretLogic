// Round 19: faster sound changes.

#include <catch_amalgamated.hpp>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <xmmintrin.h>

#include "app/editing.h"
#include "playback/effects.h"
#include "playback/humanize.h"
#include "playback/performance.h"
#include "playback/soundfont.h"
#include "playback/tab_render.h"
#include "playback/voices.h"
#include "project/project_file.h"

using namespace fl;
using Catch::Approx;

namespace {

double msSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

}  // namespace

// Where a sound change spends its time, on a real song (hidden: a measurement, not a check).
TEST_CASE("render timing: the stages of a tab render", "[.render-timing]") {
    const auto file = std::filesystem::path(FL_SOURCE_DIR) / "benchmark/out/army_dreamers.fretlogic";
    if (!std::filesystem::exists(file)) {
        WARN("no benchmark project");
        return;
    }
    const Project p = readProjectFile(file).project;
    const std::vector<TabNote> notes = soundingNotes(p);
    const int rate = 48000;
    const auto fontFile = std::filesystem::path(FL_SOURCE_DIR) / "resources/soundfonts" / kGeneralUserFont;
    const auto font = std::filesystem::exists(fontFile) ? loadSoundFont(fontFile) : nullptr;
    SoundSettings s;
    for (const VoiceEntry& e : voiceCatalog(font != nullptr)) {
        if (e.name.find("nylon") == std::string::npos && e.name.find("Steel") == std::string::npos) continue;
        auto t0 = std::chrono::steady_clock::now();
        const auto perf = humanize(tabToPerformance(notes, p.instrument, p.tempoMap), s.tone);
        const double tPerf = msSince(t0);
        t0 = std::chrono::steady_clock::now();
        auto v = makeVoice(e, e.sampled() ? font : nullptr, rate, s.tone);
        if (!v) continue;
        const std::vector<float> mono = renderPerformance(perf, *v, p.instrument.stringCount(), 0.0);
        const double tVoice = msSince(t0);
        t0 = std::chrono::steady_clock::now();
        const auto dry = processTabSound(mono, rate, s, 120);
        const double tFx = msSince(t0);
        SoundSettings all = s;
        all.effects.vibrato = all.effects.tremolo = all.effects.phaser = all.effects.chorus = all.effects.delay = true;
        t0 = std::chrono::steady_clock::now();
        const auto wet = processTabSound(mono, rate, all, 120);
        const double tAll = msSince(t0);
        t0 = std::chrono::steady_clock::now();
        const auto w1 = renderTabWindow(perf, *v, p.instrument.stringCount(), &mono, all, 120, {30.0, 36.0});
        const double tWinDry = msSince(t0);
        t0 = std::chrono::steady_clock::now();
        const auto w2 = renderTabWindow(perf, *v, p.instrument.stringCount(), nullptr, all, 120, {30.0, 36.0});
        const double tWinNotes = msSince(t0);
        {
            const unsigned csr = _mm_getcsr();
            _mm_setcsr(csr | 0x8040);  // flush denormals to zero (FTZ | DAZ)
            t0 = std::chrono::steady_clock::now();
            const auto ftzRev = processTabSound(mono, rate, s, 120);
            const double tRevFtz = msSince(t0);
            t0 = std::chrono::steady_clock::now();
            const auto ftzAll = processTabSound(mono, rate, all, 120);
            const double tAllFtz = msSince(t0);
            _mm_setcsr(csr);
            WARN(e.name << ": with FTZ: reverb only " << tRevFtz << " ms, all effects " << tAllFtz << " ms");
        }
        {
            std::string line;
            for (int k = 0; k < 5; ++k) {
                EffectSettings one;
                bool* flags[] = {&one.vibrato, &one.tremolo, &one.phaser, &one.chorus, &one.delay};
                *flags[k] = true;
                t0 = std::chrono::steady_clock::now();
                const auto x = applyEffects(mono, rate, one, 120);
                line += std::to_string(k) + ": " + std::to_string(msSince(t0)) + " ms  ";
            }
            WARN("each effect alone (vibrato, tremolo, phaser, chorus, delay): " << line);
        }
        WARN(e.name << ": 6 s window with every effect: " << tWinDry << " ms from the dry guitar, " << tWinNotes
                    << " ms from the notes");
        WARN(e.name << ": " << notes.size() << " notes, " << mono.size() / double(rate) << " s; performance " << tPerf
                    << " ms, voice " << tVoice << " ms, reverb only " << tFx << " ms, all effects " << tAll << " ms");
    }
}

namespace {

// Short plucks every 0.4 s over 20 s, on all six strings.
std::vector<PerformanceNote> plucks() {
    std::vector<PerformanceNote> v;
    for (int i = 0; i < 50; ++i) {
        PerformanceNote n;
        n.string = 1 + i % 6;
        n.fret = (i * 3) % 7;
        n.pitch = 40 + 5 * (6 - n.string) + n.fret;
        n.startS = 0.4 * i;
        n.durationS = 0.3;
        n.velocity = 0.7;
        v.push_back(n);
    }
    return v;
}

// RMS of the difference over RMS of `full`, frames [from, from + n) of two interleaved buffers.
double relativeError(const std::vector<float>& full, size_t from, const std::vector<float>& part) {
    double diff = 0, ref = 0;
    for (size_t i = 0; i < part.size(); ++i) {
        const double a = 2 * from + i < full.size() ? full[2 * from + i] : 0.0;
        diff += (a - part[i]) * (a - part[i]);
        ref += a * a;
    }
    return std::sqrt(diff / std::max(ref, 1e-12));
}

SoundSettings everyEffect() {
    SoundSettings s;
    s.effects.vibrato = s.effects.tremolo = s.effects.phaser = s.effects.chorus = s.effects.delay = true;
    s.effects.delayMode = 3;  // tape: its wobble keeps the song's time too
    return s;
}

}  // namespace

TEST_CASE("tab window: a part rendered alone sounds as the same part of the whole song") {
    const int rate = 32000;
    const auto voice = makeVoice(VoiceEntry{"", 0}, nullptr, rate, ToneSettings{});  // the built-in synth
    REQUIRE(voice);
    const std::vector<PerformanceNote> perf = plucks();
    const std::vector<float> dry = renderPerformance(perf, *voice, 6, 0.0);
    for (const SoundSettings& s : {SoundSettings{}, everyEffect()}) {
        INFO("effects on: " << s.effects.any());
        const std::vector<float> whole = processTabSound(dry, rate, s, 120);
        const TabWindow w{9.3, 15.3};
        const size_t from = static_cast<size_t>(std::lround(w.fromS * rate));
        const std::vector<float> fromDry = renderTabWindow(perf, *voice, 6, &dry, s, 120, w);
        REQUIRE(fromDry.size() == 2 * static_cast<size_t>(6.0 * rate));
        CHECK(relativeError(whole, from, fromDry) < 0.02);
        // With no dry guitar the notes around the window are rendered.
        const std::vector<float> fromNotes = renderTabWindow(perf, *voice, 6, nullptr, s, 120, w);
        CHECK(relativeError(whole, from, fromNotes) < 0.03);
    }
    {  // at the very start and past the end
        const SoundSettings s = everyEffect();
        const std::vector<float> whole = processTabSound(dry, rate, s, 120);
        const std::vector<float> start = renderTabWindow(perf, *voice, 6, &dry, s, 120, {0.0, 3.0});
        CHECK(relativeError(whole, 0, start) < 1e-4);  // no pre-roll there: exactly the same
        const std::vector<float> late = renderTabWindow(perf, *voice, 6, &dry, s, 120, {40.0, 42.0});
        REQUIRE(late.size() == 2 * static_cast<size_t>(2 * rate));
        float peak = 0;
        for (float x : late) peak = std::max(peak, std::abs(x));
        CHECK(peak < 1e-3f);  // nothing plays there
    }
}

TEST_CASE("tab window: the part is laid in with short crossfades") {
    std::vector<float> base(2 * 1000, 1.f);
    const std::vector<float> part(2 * 100, 3.f);
    const std::vector<float> out = spliceStereo(base, part, 400, 10);
    REQUIRE(out.size() == base.size());
    CHECK(out[2 * 399] == 1.f);
    CHECK(out[2 * 400] > 1.f);
    CHECK(out[2 * 400] < 1.5f);                    // fading in
    CHECK(out[2 * 450] == Approx(3.f));          // the middle is the new part
    CHECK(out[2 * 450 + 1] == Approx(3.f));
    CHECK(out[2 * 499] < 1.5f);                   // fading back out
    CHECK(out[2 * 500] == 1.f);
    // A part past the end makes the track longer.
    const std::vector<float> longer = spliceStereo(base, part, 950, 10);
    CHECK(longer.size() == 2 * 1050);
    CHECK(longer[2 * 1000] == Approx(3.f));
}
