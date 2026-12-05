#include <catch_amalgamated.hpp>

#include <set>

#include "core/instrument.h"
#include "guitar/fretboard.h"

using namespace fl;

TEST_CASE("standard tuning, string 1 is highest") {
    const Tuning& t = standardTuning();
    REQUIRE(t.stringCount() == 6);
    CHECK(t.openPitches.front() == 64);  // E4
    CHECK(t.openPitches.back() == 40);   // E2
}

TEST_CASE("tuning from names") {
    Tuning d = Tuning::fromNames("Drop D", "D2 A2 D3 G3 B3 E4");
    CHECK(d.openPitches == std::vector<int>{64, 59, 55, 50, 45, 38});
    CHECK_THROWS(Tuning::fromNames("bad", "X9 A2"));
    CHECK(presetTunings().size() >= 8);
}

TEST_CASE("pitchAt with capo is capo-relative") {
    Instrument g;
    CHECK(g.pitchAt({6, 0}) == 40);
    CHECK(g.pitchAt({1, 12}) == 76);
    Instrument c = g.withCapo(3);
    CHECK(c.pitchAt({6, 0}) == 43);
    CHECK(c.absoluteFret({6, 2}) == 5);
    CHECK(c.maxRelativeFret() == 19);
    CHECK_FALSE(c.isValid({6, 20}));
    CHECK_FALSE(g.isValid({7, 0}));
    CHECK_FALSE(g.isValid({1, -1}));
    CHECK_THROWS(g.pitchAt({0, 0}));
    CHECK(g.lowestPitch() == 40);
    CHECK(g.highestPitch() == 64 + 22);
}

TEST_CASE("invalid instruments are rejected") {
    Instrument i;
    i.capo = 30;
    CHECK_THROWS(i.validate());
    Instrument j;
    j.fretCount = 0;
    CHECK_THROWS(j.validate());
}

TEST_CASE("candidate positions") {
    Instrument g;
    auto c = candidatePositions(64, g);  // E4
    REQUIRE(c.size() == 5);              // 1/0, 2/5, 3/9, 4/14, 5/19
    for (auto p : c) CHECK(g.pitchAt(p) == 64);
    CHECK(candidatePositions(39, g).empty());  // below low E
    CHECK(candidatePositions(40, g).size() == 1);
}

TEST_CASE("chord candidates use distinct strings") {
    Instrument g;
    auto shapes = chordCandidates({48, 52, 55, 60, 64}, g, 4);  // open C major
    REQUIRE_FALSE(shapes.empty());
    bool foundOpenC = false;
    for (const auto& s : shapes) {
        std::set<int> strings;
        for (auto p : s) strings.insert(p.string);
        CHECK(strings.size() == s.size());
        CHECK(fretSpan(s) <= 4);
        if (s == std::vector<FretPosition>{{5, 3}, {4, 2}, {3, 0}, {2, 1}, {1, 0}}) foundOpenC = true;
    }
    CHECK(foundOpenC);
}

TEST_CASE("fret distance follows the rule of 18") {
    CHECK(fretDistanceMm(12, 648) == Catch::Approx(324).epsilon(1e-6));
    CHECK(fretDistanceMm(1, 648) > fretDistanceMm(13, 648) - fretDistanceMm(12, 648));
}
