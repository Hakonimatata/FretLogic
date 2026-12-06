// Round 12 (Description.md "Runde 12"): clips never overlap on a lane. A clip dragged
// against another stops flush against it; dragged far enough, it jumps to the free side.
#include <catch_amalgamated.hpp>

#include "app/clips.h"

using namespace fl;
using Catch::Approx;

namespace {

AudioClip clip(const std::string& id, int lane, double start, double length, double sourceStart = 0.0) {
    AudioClip c;
    c.id = id;
    c.take = "t";
    c.lane = lane;
    c.startS = start;
    c.lengthS = length;
    c.sourceStartS = sourceStart;
    return c;
}

// Lane 0: A [2, 4] and B [6, 8]. Lane 1: C [0, 3]. The take is 20 s long.
Project lanes() {
    Project p;
    AudioTake t;
    t.id = "t";
    t.ref.path = "t.wav";
    t.ref.sampleRate = 1000;
    t.ref.channels = 1;
    t.ref.durationS = 20;
    p.takes.push_back(t);
    p.clipsEdited = true;
    p.clips = {clip("A", 0, 2, 2, 2), clip("B", 0, 6, 2, 5), clip("C", 1, 0, 3)};
    return p;
}

}  // namespace

TEST_CASE("a moved clip stops flush against its neighbour") {
    Project p = lanes();
    SECTION("dragged into the clip before it") {
        CHECK(moveClip(p, "B", 3.5, 0));
        CHECK(findClip(p, "B")->startS == Approx(4.0));
    }
    SECTION("dragged into the clip after it") {
        CHECK(moveClip(p, "A", 5.0, 0));
        CHECK(findClip(p, "A")->startS == Approx(4.0));
        CHECK(findClip(p, "A")->endS() == Approx(6.0));
    }
    SECTION("dragged far enough past it, it jumps to the free side") {
        CHECK(moveClip(p, "B", 1.5, 0));
        CHECK(findClip(p, "B")->startS == Approx(0.0));
        CHECK(findClip(p, "B")->endS() == Approx(2.0));
    }
    SECTION("moved to another lane onto a clip there") {
        CHECK(moveClip(p, "A", 1.0, 1));
        CHECK(findClip(p, "A")->lane == 1);
        CHECK(findClip(p, "A")->startS == Approx(3.0));
    }
    SECTION("free space is not touched, and other lanes do not block") {
        CHECK(moveClip(p, "C", 2.5, 1));
        CHECK(findClip(p, "C")->startS == Approx(2.5));  // overlaps A and B in time, other lane
        CHECK(moveClip(p, "B", 10.0, 0));
        CHECK(findClip(p, "B")->startS == Approx(10.0));
    }
    SECTION("a gap too small for the clip is skipped") {
        CHECK(moveClip(p, "C", 4.2, 0));  // 3 s does not fit in [4, 6]
        CHECK(findClip(p, "C")->startS == Approx(8.0));
    }
}

TEST_CASE("freeClipStart never goes below zero and fills exact gaps") {
    Project p = lanes();
    CHECK(freeClipStart(p, "X", 0, -5.0, 1.0) == Approx(0.0));
    CHECK(freeClipStart(p, "X", 0, 4.3, 2.0) == Approx(4.0));  // exactly fills [4, 6]
    CHECK(freeClipStart(p, "X", 2, 3.0, 9.0) == Approx(3.0));  // empty lane
}

TEST_CASE("trimming stops at the neighbouring clip") {
    Project p = lanes();
    CHECK(clipRoom(p, "A") == std::pair<double, double>{0.0, 6.0});
    CHECK(trimClip(p, "A", 2.0, 9.0));  // the source would allow 20 s, B starts at 6
    CHECK(findClip(p, "A")->endS() == Approx(6.0));
    CHECK(trimClip(p, "B", 1.0, 8.0));  // the source starts at 1 s, A now ends at 6
    CHECK(findClip(p, "B")->startS == Approx(6.0));
    CHECK(findClip(p, "B")->sourceStartS == Approx(5.0));
}

TEST_CASE("an overlap from an older project is not forced apart by a trim") {
    Project p = lanes();
    p.clips = {clip("A", 0, 0, 4), clip("B", 0, 3, 3, 3)};
    CHECK(trimClip(p, "B", 3.0, 5.0));
    CHECK(findClip(p, "B")->startS == Approx(3.0));
    CHECK(findClip(p, "B")->endS() == Approx(5.0));
    // Moving it resolves the overlap.
    CHECK(moveClip(p, "B", 3.0, 0));
    CHECK(findClip(p, "B")->startS == Approx(4.0));
}
