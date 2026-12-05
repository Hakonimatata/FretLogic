#include <catch_amalgamated.hpp>
#include <set>

#include "guitar/fingering.h"
#include "test_helpers.h"

using namespace fl;

namespace {
std::vector<TabNote> melody(const Instrument& g, const std::vector<int>& pitches, Tick step = kPPQ / 2) {
    std::vector<TabNote> out;
    Tick t = 0;
    for (int p : pitches) {
        TabNote n;
        n.id = std::to_string(t);
        n.pitch = p;
        n.position = {1, 0};
        n.startTick = t;
        n.durationTicks = step;
        n.onsetS = static_cast<double>(t) / kPPQ * 0.5;
        n.durationS = static_cast<double>(step) / kPPQ * 0.5;
        out.push_back(n);
        t += step;
    }
    (void)g;
    return out;
}
}  // namespace

TEST_CASE("optimizer returns playable positions for the right pitches") {
    Instrument g;
    auto notes = melody(g, {40, 43, 45, 47, 50, 52, 55, 57, 59, 62, 64, 67});
    auto r = optimizeFingering(notes, g, weightsFor(FingeringPreset::Easiest));
    REQUIRE(r.feasible);
    REQUIRE(r.positions.size() == notes.size());
    for (size_t i = 0; i < notes.size(); ++i) {
        CHECK(g.isValid(r.positions[i]));
        CHECK(g.pitchAt(r.positions[i]) == notes[i].pitch);
    }
}

TEST_CASE("open position scale stays in first position") {
    Instrument g;
    // C major scale C3..C4 (first position: 5/3 4/0 4/2 4/3 3/0 3/2 2/0 2/1)
    auto notes = melody(g, {48, 50, 52, 53, 55, 57, 59, 60});
    auto r = optimizeFingering(notes, g, weightsFor(FingeringPreset::Easiest));
    REQUIRE(r.feasible);
    for (auto p : r.positions) CHECK(p.fret <= 3);
}

TEST_CASE("high melody uses a compact position, not leaps") {
    Instrument g;
    // A minor pentatonic around the 5th position
    auto notes = melody(g, {57, 60, 62, 64, 67, 69, 72, 69, 67, 64, 62, 60, 57});
    auto r = optimizeFingering(notes, g, weightsFor(FingeringPreset::MinimumMovement));
    REQUIRE(r.feasible);
    int lo = 99, hi = 0;
    for (auto p : r.positions)
        if (p.fret > 0) {
            lo = std::min(lo, p.fret);
            hi = std::max(hi, p.fret);
        }
    CHECK(hi - lo <= 5);
}

TEST_CASE("near-position preset pulls towards the target") {
    Instrument g;
    auto notes = melody(g, {64, 67, 69, 67, 64});
    auto easy = optimizeFingering(notes, g, weightsFor(FingeringPreset::Easiest));
    auto near12 = optimizeFingering(notes, g, weightsFor(FingeringPreset::NearPosition, 12));
    REQUIRE(easy.feasible);
    REQUIRE(near12.feasible);
    double avgEasy = 0, avgNear = 0;
    for (size_t i = 0; i < notes.size(); ++i) {
        avgEasy += easy.positions[i].fret;
        avgNear += near12.positions[i].fret;
    }
    CHECK(avgNear > avgEasy + 3 * static_cast<double>(notes.size()));
}

TEST_CASE("chords get distinct strings and a playable span") {
    Instrument g;
    std::vector<TabNote> notes;
    // G major open chord: G2 B2 D3 G3 B3 G4
    for (int p : {43, 47, 50, 55, 59, 67}) {
        TabNote n;
        n.id = std::to_string(p);
        n.pitch = p;
        n.startTick = 0;
        n.durationTicks = kPPQ * 2;
        notes.push_back(n);
    }
    auto r = optimizeFingering(notes, g, weightsFor(FingeringPreset::Easiest));
    REQUIRE(r.feasible);
    std::set<int> strings;
    int lo = 99, hi = 0;
    for (size_t i = 0; i < notes.size(); ++i) {
        strings.insert(r.positions[i].string);
        CHECK(g.pitchAt(r.positions[i]) == notes[i].pitch);
        if (r.positions[i].fret > 0) {
            lo = std::min(lo, r.positions[i].fret);
            hi = std::max(hi, r.positions[i].fret);
        }
    }
    CHECK(strings.size() == 6);
    CHECK(hi - lo <= 4);
}

TEST_CASE("locked notes are respected") {
    Instrument g;
    auto notes = melody(g, {64, 65, 67});
    notes[1].position = {2, 6};  // F4 on the B string
    notes[1].locked = true;
    auto r = optimizeFingering(notes, g, weightsFor(FingeringPreset::Easiest));
    REQUIRE(r.feasible);
    CHECK(r.positions[1] == FretPosition{2, 6});
}

TEST_CASE("unplayable pitch makes the problem infeasible") {
    Instrument g;
    auto notes = melody(g, {30, 40});
    CHECK_FALSE(optimizeFingering(notes, g, weightsFor(FingeringPreset::Easiest)).feasible);
}

TEST_CASE("alternatives are ranked with cost deltas") {
    Instrument g;
    auto notes = melody(g, {55, 57, 59, 60});
    auto alts = alternativesForNote(notes, 1, g, weightsFor(FingeringPreset::Easiest));
    REQUIRE(alts.size() >= 3);  // A3 on strings 3,4,5,6
    CHECK(alts.front().optimal);
    CHECK(alts.front().costDelta == Catch::Approx(0).margin(1e-9));
    for (size_t i = 1; i < alts.size(); ++i) {
        CHECK(alts[i].costDelta >= alts[i - 1].costDelta);
        CHECK(g.pitchAt(alts[i].position) == 57);
    }
}

TEST_CASE("capo suggestion favours open strings for a song in B") {
    Instrument g;
    // A riff that is open-string friendly when transposed down 2 semitones (A shapes with capo 2).
    auto notes = melody(g, {47, 54, 59, 63, 66, 59, 54, 47, 52, 59, 64, 56});
    auto sugg = suggestCapo(notes, g, weightsFor(FingeringPreset::Easiest), 7);
    REQUIRE_FALSE(sugg.empty());
    CHECK(sugg.front().allPlayable);
    for (size_t i = 1; i < sugg.size(); ++i) CHECK(sugg[i].costPerNote >= sugg[i - 1].costPerNote);
    bool hasZero = false;
    for (auto& s : sugg) hasZero |= s.capo == 0;
    CHECK(hasZero);
}
