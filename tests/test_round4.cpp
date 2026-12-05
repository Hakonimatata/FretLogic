// Legato score, confidence from repetition, tuning/capo detection.
#include <catch_amalgamated.hpp>

#include "analysis/techniques.h"
#include "guitar/fingering.h"
#include "tab/repetition.h"
#include "test_helpers.h"

using namespace fl;
using Catch::Approx;

namespace {

LegatoCandidate candidate(int interval, double jump, double decay) {
    LegatoCandidate c;
    c.interval = interval;
    c.jump = jump;
    c.sourceDecay = decay;
    return c;
}

}  // namespace

TEST_CASE("legato score: continuing energy and a silenced source mean legato") {
    const double min = TechniqueSettings{}.legatoScoreMin;
    // Typical legato on the benchmark: energy continues (0.5x), the old pitch stops (0.1x).
    CHECK(legatoScore(candidate(2, 0.5, 0.1)) > min);
    // Typical pluck on another string: energy jumps 14x, the old note rings on.
    CHECK(legatoScore(candidate(2, 14.0, 1.0)) < min);
    // A pluck on the same string: the old pitch stops, but the energy jumps.
    CHECK(legatoScore(candidate(2, 20.0, 0.1)) < min);
    // A legato-like jump while the old note rings on (another string): not legato.
    CHECK(legatoScore(candidate(3, 1.0, 1.0)) < min);
    // A semitone: the source decay cannot be measured, the jump decides.
    CHECK(legatoScore(candidate(1, 2.0, 2.0)) > min);
    CHECK(legatoScore(candidate(1, 30.0, 2.0)) < min);
    // Below 0.05 the decay measurement is leakage: an instantly stopped note scores like 0.05.
    CHECK(legatoScore(candidate(2, 1.0, 0.001)) == Approx(legatoScore(candidate(2, 1.0, 0.05))));
}

TEST_CASE("repetition support: notes missing from the repeats of their bar lose confidence") {
    const Instrument g;
    std::vector<TabNote> notes;
    const Tick bar = 4 * kPPQ;
    // Four bars of the same arpeggio (5:3 4:2 3:0 2:1); bar 3 also has a stray 1:1 and lacks 2:1.
    for (int b = 0; b < 4; ++b) {
        notes.push_back(fltest::tabNote(g, 5, 3, b * bar));
        notes.push_back(fltest::tabNote(g, 4, 2, b * bar + kPPQ));
        notes.push_back(fltest::tabNote(g, 3, 0, b * bar + 2 * kPPQ));
        if (b == 2) notes.push_back(fltest::tabNote(g, 1, 1, b * bar + 2 * kPPQ + kPPQ / 2));
        else notes.push_back(fltest::tabNote(g, 2, 1, b * bar + 3 * kPPQ));
    }
    // A bar with too few notes to compare.
    notes.push_back(fltest::tabNote(g, 6, 0, 4 * bar));
    for (TabNote& n : notes) n.confidence = 0.6;
    TempoMap map;  // 4/4
    const auto sup = repetitionSupport(notes, map);
    REQUIRE(sup.size() == notes.size());
    for (size_t i = 0; i < notes.size(); ++i) {
        INFO("note " << i << " pitch " << notes[i].pitch);
        if (notes[i].startTick >= 4 * bar) {
            CHECK(sup[i].repeats == 0);
        } else if (notes[i].position == FretPosition{1, 1}) {
            CHECK(sup[i].repeats == 3);
            CHECK(sup[i].support == Approx(0.0));
        } else if (notes[i].position == FretPosition{2, 1}) {
            CHECK(sup[i].repeats == 3);
            CHECK(sup[i].support == Approx(2.0 / 3.0));  // bar 3 lacks it
        } else {
            CHECK(sup[i].support == Approx(1.0));
        }
    }
    applyRepetitionConfidence(notes, map);
    for (const TabNote& n : notes) {
        if (n.position == FretPosition{1, 1}) CHECK(n.confidence == Approx(0.4));  // 0.6 - 0.2
        else CHECK(n.confidence == Approx(0.6));  // supported (or no repeats): unchanged
    }
    // Added notes keep their confidence.
    for (TabNote& n : notes) {
        n.source = NoteSource::Added;
        n.confidence = 1.0;
    }
    applyRepetitionConfidence(notes, map);
    for (const TabNote& n : notes) CHECK(n.confidence == 1.0);
}

TEST_CASE("tuning and capo detection ranks idiomatic tunings first") {
    const FingeringWeights w = weightsFor(FingeringPreset::Easiest);
    SECTION("open-position piece in standard tuning") {
        const Instrument g;
        std::vector<TabNote> notes;
        const int seq[][2] = {{6, 0}, {4, 2}, {3, 0}, {2, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 2},
                              {5, 0}, {4, 2}, {3, 2}, {2, 1}, {1, 0}, {2, 1}, {3, 2}, {4, 2}};
        Tick t = 0;
        for (int rep = 0; rep < 2; ++rep)
            for (const auto& s : seq) {
                notes.push_back(fltest::tabNote(g, s[0], s[1], t, kPPQ / 2));
                t += kPPQ / 2;
            }
        const auto list = guessInstrument(notes, g, w);
        REQUIRE_FALSE(list.empty());
        CHECK(list.front().tuning.name == "Standard");
        CHECK(list.front().capo == 0);
    }
    SECTION("a low D needs a lowered tuning") {
        Instrument dropD;
        dropD.tuning = presetTunings()[1];
        REQUIRE(dropD.tuning.name == "Drop D");
        std::vector<TabNote> notes;
        const int seq[][2] = {{6, 0}, {4, 0}, {3, 2}, {2, 3}, {6, 0}, {4, 0}, {3, 2}, {1, 2}};
        Tick t = 0;
        for (const auto& s : seq) {
            notes.push_back(fltest::tabNote(dropD, s[0], s[1], t, kPPQ / 2));
            t += kPPQ / 2;
        }
        const auto list = guessInstrument(notes, Instrument{}, w);
        REQUIRE_FALSE(list.empty());
        CHECK(list.front().tuning.openPitches.back() == 38);  // lowest string D2
        for (const auto& g : list) CHECK(g.tuning.openPitches.back() <= 38);  // standard cannot play D2
    }
}
