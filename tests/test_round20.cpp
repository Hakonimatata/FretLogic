// Round 20: notes stepped along the grid with Ctrl+Left/Right in the tab.

#include <catch_amalgamated.hpp>

#include "app/editing.h"

using namespace fl;

namespace {

Project empty() {
    Project p;
    p.tempoMap = TempoMap::constant(120, 8);
    return p;
}

Tick startOf(const Project& p, const std::string& id) { return findNote(p, id)->startTick; }

}  // namespace

TEST_CASE("step notes: one grid step at a time, both ways", "[round20]") {
    Project p = empty();
    const Tick g = kPPQ / 4;  // sixteenths
    const std::string a = addNote(p, kPPQ, 2, 3, kPPQ / 2);
    CHECK(stepNotes(p, {a}, +1, g) == g);
    CHECK(startOf(p, a) == kPPQ + g);
    CHECK(stepNotes(p, {a}, -1, g) == -g);
    CHECK(stepNotes(p, {a}, -1, g) == -g);
    CHECK(startOf(p, a) == kPPQ - g);
    // The seconds follow the ticks (120 BPM: a beat is 0.5 s), and the note counts as edited.
    const TabNote* n = findNote(p, a);
    CHECK(n->onsetS == Catch::Approx((kPPQ - g) / static_cast<double>(kPPQ) * 0.5));
    CHECK(n->durationTicks == kPPQ / 2);
    CHECK(n->locked);
}

TEST_CASE("step notes: a note off the grid snaps to the next line that way", "[round20]") {
    Project p = empty();
    const Tick g = kPPQ / 2;  // eighths
    const std::string a = addNote(p, kPPQ + 7, 1, 0, kPPQ);
    Project q = p;
    CHECK(stepNotes(p, {a}, +1, g) == g - 7);
    CHECK(startOf(p, a) == kPPQ + g);
    CHECK(stepNotes(q, {a}, -1, g) == -7);
    CHECK(startOf(q, a) == kPPQ);
    // Triplets: the lines are thirds of a beat.
    Project t = empty();
    const std::string b = addNote(t, kPPQ, 1, 0, kPPQ / 3);
    stepNotes(t, {b}, +1, kPPQ / 3);
    stepNotes(t, {b}, +1, kPPQ / 3);
    CHECK(startOf(t, b) == kPPQ + 2 * (kPPQ / 3));
}

TEST_CASE("step notes: a selection moves together from its first note", "[round20]") {
    Project p = empty();
    const Tick g = kPPQ / 4;
    const std::string a = addNote(p, kPPQ + 5, 1, 0, kPPQ / 4);   // off the grid
    const std::string b = addNote(p, kPPQ + 5, 2, 1, kPPQ / 4);   // same chord
    const std::string c = addNote(p, 2 * kPPQ + 13, 3, 2, kPPQ / 4);
    CHECK(stepNotes(p, {a, b, c}, +1, g) == g - 5);
    CHECK(startOf(p, a) == kPPQ + g);
    CHECK(startOf(p, b) == kPPQ + g);
    CHECK(startOf(p, c) - startOf(p, a) == kPPQ + 8);  // the distances are kept
}

TEST_CASE("step notes: not past the start, not onto another note's start", "[round20]") {
    Project p = empty();
    const Tick g = kPPQ / 4;
    const std::string a = addNote(p, 0, 1, 0, kPPQ / 4);
    const std::string b = addNote(p, g, 1, 2, kPPQ / 4);
    const std::string c = addNote(p, 3 * g, 2, 3, kPPQ / 4);
    CHECK(stepNotes(p, {a}, -1, g) == 0);
    CHECK(startOf(p, a) == 0);
    // a onto b (the same string) is refused and changes nothing.
    const Project before = p;
    CHECK_THROWS_AS(stepNotes(p, {a}, +1, g), EditError);
    CHECK(p.notes == before.notes);
    // Both together move: b leaves the place a moves into.
    CHECK(stepNotes(p, {a, b}, +1, g) == g);
    CHECK(startOf(p, a) == g);
    CHECK(startOf(p, b) == 2 * g);
    // Another string at that time is fine (a chord).
    CHECK(stepNotes(p, {b}, +1, g) == g);
    CHECK(startOf(p, b) == startOf(p, c));
}
