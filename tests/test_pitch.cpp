#include <catch_amalgamated.hpp>

#include "core/pitch.h"

using namespace fl;
using Catch::Approx;

TEST_CASE("midi <-> Hz") {
    CHECK(midiToHz(69) == Approx(440.0));
    CHECK(midiToHz(57) == Approx(220.0));
    CHECK(midiToHz(40) == Approx(82.4069).epsilon(1e-4));  // low E
    CHECK(hzToMidi(440.0) == Approx(69.0));
    for (int m = 20; m < 110; ++m) CHECK(hzToMidi(midiToHz(m)) == Approx(m));
    CHECK(midiToHz(69, 442.0) == Approx(442.0));
}

TEST_CASE("note names") {
    CHECK(noteName(60) == "C4");
    CHECK(noteName(40) == "E2");
    CHECK(noteName(61) == "C#4");
    CHECK(pitchClassName(64) == "E");
    CHECK(parseNoteName("E2") == 40);
    CHECK(parseNoteName("C#4") == 61);
    CHECK(parseNoteName("Db4") == 61);
    CHECK(parseNoteName("Bb3") == 58);
    CHECK_FALSE(parseNoteName("H2").has_value());
    CHECK_FALSE(parseNoteName("").has_value());
    for (int m = 12; m < 120; ++m) CHECK(parseNoteName(noteName(m)) == m);
}
