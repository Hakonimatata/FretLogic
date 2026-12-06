// Round 9 (Description.md "Runde 9"): the Release control and the reverb's decay display.
#include <catch_amalgamated.hpp>

#include <cmath>
#include <filesystem>

#include "playback/karplus.h"
#include "playback/sound.h"
#include "playback/voices.h"

using namespace fl;

namespace {

// Energy of the audio more than 30 ms after the note ends.
double tailEnergy(const std::vector<float>& mono, double heldS, int rate) {
    double e = 0.0;
    for (size_t i = static_cast<size_t>((heldS + 0.03) * rate); i < mono.size(); ++i) e += double(mono[i]) * mono[i];
    return e;
}

PerformanceNote heldA3(double heldS) {
    PerformanceNote n;
    n.string = 3;
    n.fret = 2;
    n.pitch = 57;
    n.durationS = heldS;
    n.velocity = 0.8;
    return n;
}

}  // namespace

TEST_CASE("Release lengthens or shortens the synth's ring after the note ends") {
    auto render = [](double release) {
        ToneSettings t;
        t.release = release;
        t.variation = 0.0;
        KarplusStrongGuitar v(guitarProfiles().front(), 44100, 7, t);
        return v.renderNote(heldA3(0.5), 6);
    };
    const auto shortR = render(0.25), normal = render(1.0), longR = render(4.0);
    CHECK(tailEnergy(shortR, 0.5, 44100) < 0.5 * tailEnergy(normal, 0.5, 44100));
    CHECK(tailEnergy(longR, 0.5, 44100) > 2.0 * tailEnergy(normal, 0.5, 44100));
    // The held part is the same: Release only acts after the note ends.
    double diff = 0.0, ref = 0.0;
    for (size_t i = 0; i < static_cast<size_t>(0.45 * 44100); ++i) {
        diff += std::abs(normal[i] - longR[i]);
        ref += std::abs(normal[i]);
    }
    CHECK(diff < 1e-3 * ref);
}

TEST_CASE("Release also acts on the sampled guitars", "[soundfont]") {
    const std::filesystem::path sf2 = "soundfonts/GeneralUser-GS.sf2";
    if (!std::filesystem::exists(sf2)) SKIP("GeneralUser GS not installed");
    const auto font = loadSoundFont(sf2);
    const VoiceEntry entry = voiceCatalog(true).front();
    REQUIRE(entry.sampled());
    auto render = [&](double release) {
        ToneSettings t;
        t.release = release;
        t.variation = 0.0;
        return makeVoice(entry, font, 44100, t)->renderNote(heldA3(0.5), 6);
    };
    const double normal = tailEnergy(render(1.0), 0.5, 44100);
    CHECK(tailEnergy(render(0.25), 0.5, 44100) < 0.6 * normal);
    CHECK(tailEnergy(render(4.0), 0.5, 44100) > 1.5 * normal);
}

TEST_CASE("the reverb's decay time follows the room size and is zero when off") {
    ReverbSettings r;
    r.size = 0.2;
    const double small = reverbDecayS(r);
    r.size = 0.9;
    const double large = reverbDecayS(r);
    CHECK(small > 0.2);
    CHECK(large > 1.8 * small);
    r.mix = 0.0;
    CHECK(reverbDecayS(r) == 0.0);
}

TEST_CASE("the impulse response starts with the dry click and the tail waits for the pre-delay") {
    ReverbSettings r;
    r.preDelayMs = 50.0;
    const int rate = 22050;
    const auto ir = reverbImpulseResponse(r, rate);
    REQUIRE(ir.size() > static_cast<size_t>(rate));
    CHECK(ir[0] == Catch::Approx(1.0 - 0.35 * r.mix).margin(1e-6));
    double before = 0.0, after = 0.0;
    for (size_t i = 1; i < static_cast<size_t>(0.049 * rate); ++i) before += std::abs(ir[2 * i]) + std::abs(ir[2 * i + 1]);
    for (size_t i = static_cast<size_t>(0.05 * rate); i < static_cast<size_t>(0.3 * rate); ++i)
        after += std::abs(ir[2 * i]) + std::abs(ir[2 * i + 1]);
    CHECK(before == 0.0);
    CHECK(after > 0.0);
}
