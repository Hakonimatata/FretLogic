// Round 7 (Description.md "Runde 6"): pull-offs without a transient, clip gain, piano roll editing.
#include <catch_amalgamated.hpp>

#include <cmath>

#include "analysis/techniques.h"
#include "app/clips.h"
#include "app/editing.h"
#include "dsp/onset.h"

using namespace fl;

namespace {

constexpr int kSr = 22050;
constexpr double kTwoPi = 2 * 3.141592653589793;

double hz(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }

// A plucked tone: noise burst plus a decaying sine.
void pluck(std::vector<float>& x, int midi, double t0, double t1, double amp, unsigned seed) {
    const size_t a = static_cast<size_t>(t0 * kSr), b = std::min(x.size(), static_cast<size_t>(t1 * kSr));
    unsigned s = seed;
    for (size_t i = a; i < b; ++i) {
        const double t = static_cast<double>(i - a) / kSr;
        s = s * 1664525u + 1013904223u;
        const double noise = (static_cast<double>(s >> 8) / 16777216.0 - 0.5) * std::exp(-t / 0.004);
        x[i] += static_cast<float>(amp * (std::exp(-t / 0.8) * std::sin(kTwoPi * hz(midi) * t) + 0.8 * noise));
    }
}

DetectedNote det(const char* id, int pitch, double on, double off) {
    DetectedNote d;
    d.id = id;
    d.pitch = pitch;
    d.onsetS = on;
    d.offsetS = off;
    d.onsetStrength = 0.8;
    return d;
}

}  // namespace

TEST_CASE("a pull-off without a transient is found even when the model ended the source early") {
    std::vector<float> x(static_cast<size_t>(3.0 * kSr), 0.f);
    pluck(x, 60, 0.0, 0.6, 0.5, 1);
    pluck(x, 67, 0.6, 1.2, 0.5, 2);
    // E4 plucked at 1.2 s; at 1.6 s the pitch drops to D4 with no attack (a pull-off: the
    // string keeps sounding, a little quieter, phase-continuous).
    double phase = 0.0;
    for (size_t i = static_cast<size_t>(1.2 * kSr); i < static_cast<size_t>(2.2 * kSr); ++i) {
        const double t = static_cast<double>(i) / kSr - 1.2;
        const bool after = t >= 0.4;
        phase += kTwoPi * hz(after ? 62 : 64) / kSr;
        const double env = 0.5 * std::exp(-t / 0.8) * (after ? 0.5 : 1.0);
        x[i] += static_cast<float>(env * std::sin(phase));
    }
    pluck(x, 60, 1.2, 1.205, 0.5, 3);  // the E4's own pluck transient
    pluck(x, 55, 2.4, 3.0, 0.5, 4);
    const OnsetEnvelope env = onsetEnvelope(x, kSr);
    // The note model ended E4 at 1.40 s, 0.2 s before the pull-off.
    const std::vector<DetectedNote> notes = {det("a", 60, 0.0, 0.55), det("b", 67, 0.6, 1.15), det("c", 64, 1.2, 1.40),
                                             det("d", 62, 1.6, 2.1), det("e", 55, 2.4, 2.9)};
    const Activations acts;
    auto techniqueOf = [&](const TechniqueSettings& st) {
        std::vector<DetectedNote> n = notes;
        detectTechniques(n, acts, env, st, &x);
        for (const DetectedNote& d : n)
            if (d.id == "d") return std::make_pair(d.technique, d.fromPitch);
        return std::make_pair(Technique::None, 0);
    };
    TechniqueSettings strict;
    strict.looseHandoverS = 0.0;
    CHECK(techniqueOf(strict).first == Technique::None);  // the old rule: no source ends at the onset
    const auto [tech, from] = techniqueOf(TechniqueSettings{});
    CHECK(tech == Technique::PullOff);
    CHECK(from == 64);
}

TEST_CASE("a plucked note after an early-ended neighbour is not called legato") {
    std::vector<float> x(static_cast<size_t>(3.0 * kSr), 0.f);
    pluck(x, 60, 0.0, 0.6, 0.5, 1);
    pluck(x, 67, 0.6, 1.2, 0.5, 2);
    pluck(x, 64, 1.2, 2.2, 0.5, 3);  // E4 rings on (another string) ...
    pluck(x, 62, 1.6, 2.2, 0.5, 5);  // ... while D4 is plucked
    pluck(x, 55, 2.4, 3.0, 0.5, 4);
    const OnsetEnvelope env = onsetEnvelope(x, kSr);
    std::vector<DetectedNote> n = {det("a", 60, 0.0, 0.55), det("b", 67, 0.6, 1.15), det("c", 64, 1.2, 1.40),
                                   det("d", 62, 1.6, 2.1), det("e", 55, 2.4, 2.9)};
    detectTechniques(n, Activations{}, env, TechniqueSettings{}, &x);
    for (const DetectedNote& d : n)
        if (d.id == "d") CHECK(d.technique == Technique::None);
}

TEST_CASE("clip gain reaches +24 dB for a quiet take and can be reset") {
    Project p;
    p.audio = AudioReference{};
    p.audio->durationS = 10.0;
    p.audio->sampleRate = 44100;
    p.audio->channels = 1;
    REQUIRE(setClipGain(p, "main", 100.0));
    REQUIRE(p.clips.size() == 1);
    CHECK(p.clips[0].gain == Catch::Approx(16.0));
    REQUIRE(setClipGain(p, "main", 1.0));
    CHECK(p.clips[0].gain == Catch::Approx(1.0));
}

// ---- piano roll editing: notes by pitch, the fingering is found for them

namespace {
Project rollProject() {
    Project p;
    p.tempoMap = TempoMap::constant(120, 8);
    return p;
}
}  // namespace

TEST_CASE("a note added by pitch gets a playable position and stays unlocked") {
    Project p = rollProject();
    const std::string a = addPitchNote(p, 0, 64, kPPQ);
    const std::string b = addPitchNote(p, 0, 59, kPPQ);
    const std::string c = addPitchNote(p, 0, 55, kPPQ);
    for (const auto& id : {a, b, c}) {
        const TabNote* n = findNote(p, id);
        REQUIRE(n);
        CHECK(p.instrument.isValid(n->position));
        CHECK(p.instrument.pitchAt(n->position) == n->pitch);
        CHECK_FALSE(n->locked);
        CHECK(n->source == NoteSource::Added);
    }
    // A chord: one string each.
    CHECK(findNote(p, a)->position.string != findNote(p, b)->position.string);
    CHECK(findNote(p, b)->position.string != findNote(p, c)->position.string);
    CHECK(findNote(p, a)->position.string != findNote(p, c)->position.string);
    CHECK_THROWS_AS(addPitchNote(p, 0, 20, kPPQ), EditError);  // below the low E
    CHECK(p.notes.size() == 3);
}

TEST_CASE("moving notes by pitch transposes and re-fingers them") {
    Project p = rollProject();
    const std::string a = addPitchNote(p, 0, 52, kPPQ);
    findNote(p, a)->source = NoteSource::Detected;
    findNote(p, a)->locked = true;
    movePitchNotes(p, {a}, kPPQ, 7);
    const TabNote* n = findNote(p, a);
    CHECK(n->pitch == 59);
    CHECK(n->startTick == kPPQ);
    CHECK(p.instrument.pitchAt(n->position) == 59);
    CHECK_FALSE(n->locked);
    CHECK(n->source == NoteSource::Edited);
    CHECK_THROWS_AS(movePitchNotes(p, {a}, 0, 60), EditError);
    CHECK(findNote(p, a)->pitch == 59);  // unchanged after the refused move
    movePitchNotes(p, {a}, -10 * kPPQ, 0);
    CHECK(findNote(p, a)->startTick == 0);  // clamped at the start
}

TEST_CASE("a piano-roll resize sets a note's start and length") {
    Project p = rollProject();
    const std::string a = addPitchNote(p, kPPQ, 60, kPPQ);
    setNoteSpan(p, a, kPPQ / 2, 3 * kPPQ);
    const TabNote* n = findNote(p, a);
    CHECK(n->startTick == kPPQ / 2);
    CHECK(n->durationTicks == 3 * kPPQ);
    CHECK(n->onsetS == Catch::Approx(0.25).margin(1e-6));
    CHECK_THROWS_AS(setNoteSpan(p, a, 0, 0), EditError);
}
