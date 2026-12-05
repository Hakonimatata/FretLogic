#include <catch_amalgamated.hpp>

#include "core/timing.h"

using namespace fl;
using Catch::Approx;

TEST_CASE("constant tempo map") {
    TempoMap m = TempoMap::constant(120, 10, 0.5);
    CHECK(m.isConstant());
    CHECK(m.averageBpm() == Approx(120));
    CHECK(m.secondsToTicks(0.5) == Approx(0));
    CHECK(m.secondsToTicks(1.0) == Approx(kPPQ));
    CHECK(m.ticksToSeconds(4 * kPPQ) == Approx(2.5));
    // Extrapolation before the first beat and after the last.
    CHECK(m.secondsToTicks(0.25) == Approx(-kPPQ / 2.0));
    CHECK(m.ticksToSeconds(1000 * kPPQ) == Approx(0.5 + 500));
}

TEST_CASE("variable tempo map round-trips") {
    TempoMap m({0.0, 0.5, 1.0, 1.6, 2.3, 3.1});
    CHECK_FALSE(m.isConstant());
    CHECK(m.secondsToTicks(1.3) == Approx(2.5 * kPPQ));
    for (double s = 0; s < 5; s += 0.137) CHECK(m.ticksToSeconds(m.secondsToTicks(s)) == Approx(s).margin(1e-9));
    CHECK(m.bpmAt(0.2) == Approx(120));
    CHECK(m.bpmAt(1.2) == Approx(100));
}

TEST_CASE("time signatures") {
    TimeSignature ts{3, 4};
    CHECK(ts.ticksPerBar() == 3 * kPPQ);
    TimeSignature six8{6, 8};
    CHECK(six8.ticksPerBar() == 3 * kPPQ);
    CHECK(six8.ticksPerBeat() == kPPQ / 2);
    CHECK_THROWS(TimeSignature{0, 4}.validate());
    CHECK_THROWS(TimeSignature{4, 5}.validate());
    CHECK_THROWS(TempoMap(std::vector<double>{1.0, 0.5}));
}
