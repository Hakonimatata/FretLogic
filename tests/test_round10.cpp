// Round 10 (Description.md "Runde 10"): Attack and Sustain that are heard and seen, sampled
// notes that start at the pluck, many-note resizes in one step, and the mix meters.
#include <catch_amalgamated.hpp>

#include <cmath>
#include <filesystem>

#include "app/editing.h"
#include "playback/envelope_shape.h"
#include "playback/karplus.h"
#include "playback/sound.h"
#include "playback/transport.h"
#include "playback/voices.h"

using namespace fl;

namespace {

PerformanceNote heldNote(int pitch, double heldS) {
    PerformanceNote n;
    n.string = 3;
    n.fret = 2;
    n.pitch = pitch;
    n.durationS = heldS;
    n.velocity = 0.8;
    return n;
}

// RMS level in dB of [t0, t1).
double levelDb(const std::vector<float>& m, double t0, double t1, int rate = 44100) {
    double e = 0;
    size_t n = 0;
    for (size_t i = static_cast<size_t>(t0 * rate); i < static_cast<size_t>(t1 * rate) && i < m.size(); ++i, ++n)
        e += double(m[i]) * m[i];
    return n ? 10.0 * std::log10(e / n + 1e-20) : -200.0;
}

std::shared_ptr<const SoundFont> font() {
    static std::shared_ptr<const SoundFont> f = [] {
        const std::filesystem::path sf2 = "soundfonts/GeneralUser-GS.sf2";
        return std::filesystem::exists(sf2) ? loadSoundFont(sf2) : nullptr;
    }();
    return f;
}

std::vector<float> render(const VoiceEntry& e, ToneSettings t, int pitch = 57, double held = 1.6) {
    t.variation = 0.0;
    return makeVoice(e, font(), 44100, t)->renderNote(heldNote(pitch, held), 6);
}

}  // namespace

TEST_CASE("the attack shape: soft fingers rise slowly and are held back, a pick snaps, both settle") {
    CHECK(attackGain(0.0, 0.35) == Catch::Approx(1.0));
    CHECK(attackGain(0.05, 0.35) == Catch::Approx(1.0));
    CHECK(attackGain(0.0, 0.0) == Catch::Approx(0.0));          // a 25 ms rise from silence
    CHECK(attackGain(0.03, 0.0) < 0.75);                         // still held back after the rise
    CHECK(attackGain(0.0, 1.0) == Catch::Approx(std::pow(10.0, 6.0 / 20.0)));  // +6 dB snap
    CHECK(attackGain(0.3, 0.0) == Catch::Approx(1.0).margin(0.01));
    CHECK(attackGain(0.3, 1.0) == Catch::Approx(1.0).margin(0.01));
}

TEST_CASE("Attack changes the onset, not the level of the held note, on every voice", "[soundfont]") {
    if (!font()) SKIP("GeneralUser GS not installed");
    for (const VoiceEntry& e : voiceCatalog(true)) {
        INFO(e.name);
        ToneSettings soft, pick;
        soft.attack = 0.0;
        pick.attack = 1.0;
        const auto s = render(e, soft), p = render(e, pick);
        // First 30 ms: the pick is clearly louder (it was the same within 1 dB on the sampled
        // guitars, and quieter on the synth).
        CHECK(levelDb(p, 0.0, 0.03) - levelDb(s, 0.0, 0.03) > 6.0);
        // The held part stays within 2 dB.
        CHECK(std::abs(levelDb(p, 0.3, 1.0) - levelDb(s, 0.3, 1.0)) < 2.0);
    }
}

TEST_CASE("Sustain changes how long a held sampled note rings", "[soundfont]") {
    if (!font()) SKIP("GeneralUser GS not installed");
    for (const VoiceEntry& e : voiceCatalog(true)) {
        if (!e.sampled()) continue;
        INFO(e.name);
        ToneSettings shortS, longS;
        shortS.sustain = 0.5;
        longS.sustain = 1.6;
        const auto a = render(e, shortS), b = render(e, longS);
        // Before: 1-6 dB apart at 1.5 s. Now the short one has clearly died away further.
        CHECK(levelDb(b, 1.3, 1.55) - levelDb(a, 1.3, 1.55) > 10.0);
        // The attack is untouched.
        CHECK(std::abs(levelDb(b, 0.0, 0.06) - levelDb(a, 0.0, 0.06)) < 0.5);
    }
}

TEST_CASE("the sustain tilt follows the note's own decay and never makes a note grow") {
    // A synthetic 'recording' falling 12 dB per second.
    std::vector<double> x(44100 * 2);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = std::pow(10.0, -12.0 * (i / 44100.0) / 20.0) * std::sin(2 * 3.14159265 * 220 * i / 44100.0);
    CHECK(decayRateDbPerS(x, 44100, 4410, 70560) == Catch::Approx(12.0).margin(0.5));
    std::vector<double> slow = x;
    applySustain(slow, 44100, 2.0, x.size());
    CHECK(decayRateDbPerS(slow, 44100, 8820, 70560) == Catch::Approx(6.0).margin(0.6));
    // A steady tone: a longer sustain leaves it alone.
    std::vector<double> flat(44100 * 2);
    for (size_t i = 0; i < flat.size(); ++i) flat[i] = std::sin(2 * 3.14159265 * 220 * i / 44100.0);
    std::vector<double> kept = flat;
    applySustain(kept, 44100, 1.6, flat.size());
    for (size_t i = 0; i < flat.size(); i += 997) CHECK(std::abs(kept[i]) <= std::abs(flat[i]) + 1e-9);
}

TEST_CASE("sampled notes start at the pluck", "[soundfont]") {
    if (!font()) SKIP("GeneralUser GS not installed");
    for (const VoiceEntry& e : voiceCatalog(true)) {
        if (!e.sampled()) continue;
        for (int pitch : {40, 45, 52, 57, 64, 69, 76}) {
            INFO(e.name << " pitch " << pitch);
            const auto m = render(e, ToneSettings{}, pitch, 1.0);
            float peak = 0;
            for (float v : m) peak = std::max(peak, std::abs(v));
            size_t at = 0;
            while (at < m.size() && std::abs(m[at]) < 0.1f * peak) ++at;
            // The nylon samples started up to 46 ms late, the steel ones up to 17 ms.
            CHECK(at / 44.1 < 8.0);
        }
    }
}

TEST_CASE("resizing many notes is one edit with one re-fingering") {
    Project p;
    p.instrument = Instrument{};
    std::vector<std::string> ids;
    for (int i = 0; i < 40; ++i) ids.push_back(addPitchNote(p, i * kPPQ / 2, 52 + (i % 12), kPPQ / 2));
    std::vector<NoteSpan> spans;
    for (const auto& id : ids) {
        const TabNote* n = findNote(p, id);
        spans.push_back({id, n->startTick, n->durationTicks * 2});
    }
    setNoteSpans(p, spans);
    for (const auto& id : ids) {
        const TabNote* n = findNote(p, id);
        CHECK(n->durationTicks == kPPQ);
        CHECK(p.instrument.pitchAt(n->position) == n->pitch);
    }
    // A left-edge resize (a new start, the end kept) works the same way.
    const TabNote first = *findNote(p, ids[1]);
    setNoteSpans(p, {{ids[1], first.startTick - kPPQ / 4, first.durationTicks + kPPQ / 4}});
    CHECK(findNote(p, ids[1])->startTick == first.startTick - kPPQ / 4);
    CHECK(findNote(p, ids[1])->endTick() == first.endTick());
    CHECK_THROWS_AS(setNoteSpans(p, {{"nope", 0, kPPQ}}), EditError);
    CHECK_THROWS_AS(setNoteSpans(p, {{ids[0], 0, 0}}), EditError);
}

TEST_CASE("the mixer's level meter reports what each track put into the mix") {
    Transport t(44100, 2);
    auto loud = std::make_shared<TrackBuffer>();
    loud->samples.assign(4410, 0.5f);
    auto quiet = std::make_shared<TrackBuffer>();
    quiet->samples.assign(4410, 0.1f);
    t.setTrack("a", loud);
    t.setTrack("b", quiet);
    t.setGain("a", 0.5f);
    std::vector<float> out(512 * 2);
    t.play();
    t.render(out.data(), 512);
    CHECK(t.takePeak("a") == Catch::Approx(0.25f));
    CHECK(t.takePeak("b") == Catch::Approx(0.1f));
    CHECK(t.takePeak("a") == 0.f);  // reset by the read
    t.setSoloed("a", true);         // b is not heard: no level
    t.render(out.data(), 512);
    CHECK(t.takePeak("b") == 0.f);
    CHECK(t.takePeak("a") > 0.f);
    CHECK(t.takePeak("missing") == 0.f);
}
