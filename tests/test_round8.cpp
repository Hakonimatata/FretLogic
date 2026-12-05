// Round 8 (Description.md "Runde 7"): piano-roll selection and quality-of-life edits.
#include <catch_amalgamated.hpp>

#include "app/editing.h"

using namespace fl;

namespace {
Project project34() {
    Project p;
    p.tempoMap = TempoMap::constant(120, 20, 0.0, TimeSignature{3, 4});
    return p;
}
}  // namespace

TEST_CASE("duplicating notes at the same pitch keeps their string and fret") {
    Project p = project34();
    const std::string a = addNote(p, 0, 2, 2, kPPQ);    // B on the A string
    const std::string b = addNote(p, kPPQ, 3, 2, kPPQ);  // E on the D string
    const auto copies = duplicateNotes(p, {a, b}, 3 * kPPQ);
    REQUIRE(copies.size() == 2);
    CHECK(p.notes.size() == 4);
    for (const auto& id : copies) {
        const TabNote* n = findNote(p, id);
        REQUIRE(n);
        CHECK(n->source == NoteSource::Added);
        CHECK(n->startTick >= 3 * kPPQ);
    }
    const TabNote* ca = findNote(p, copies[0]);
    CHECK(ca->position == findNote(p, a)->position);
    CHECK(ca->startTick == 3 * kPPQ);
    CHECK(ca->onsetS == Catch::Approx(1.5).margin(1e-6));
    // Sorted by time after the copy.
    for (size_t i = 1; i < p.notes.size(); ++i) CHECK(p.notes[i - 1].startTick <= p.notes[i].startTick);
}

TEST_CASE("a copy dragged to another pitch is unlocked and fingered, out of range is refused") {
    Project p = project34();
    const std::string a = addNote(p, 0, 6, 3, kPPQ);  // G on the low E string
    findNote(p, a)->technique = Technique::Bend;
    const auto copies = duplicateNotes(p, {a}, kPPQ, 5);
    REQUIRE(copies.size() == 1);
    const TabNote* c = findNote(p, copies[0]);
    CHECK(c->pitch == findNote(p, a)->pitch + 5);
    CHECK(p.instrument.pitchAt(c->position) == c->pitch);
    CHECK_FALSE(c->locked);
    CHECK(c->technique == Technique::None);
    CHECK(findNote(p, a)->locked);  // the original is untouched
    CHECK_THROWS_AS(duplicateNotes(p, {a}, 0, -40), EditError);
    CHECK(p.notes.size() == 2);
    CHECK(duplicateNotes(p, {}, kPPQ).empty());
}

TEST_CASE("Duplicate moves the copies by whole beats, or whole bars for a bar or more") {
    Project p = project34();  // 3/4: a bar is three beats
    const std::string a = addNote(p, 0, 1, 0, kPPQ / 2);
    CHECK(duplicateOffset(p, {a}) == kPPQ);  // an eighth: one beat
    const std::string b = addNote(p, kPPQ, 1, 1, kPPQ);
    CHECK(duplicateOffset(p, {a, b}) == 2 * kPPQ);  // two beats
    const std::string c = addNote(p, 2 * kPPQ, 1, 3, kPPQ);
    CHECK(duplicateOffset(p, {a, b, c}) == 3 * kPPQ);  // exactly a bar
    const std::string d = addNote(p, 3 * kPPQ, 1, 5, kPPQ / 2);
    CHECK(duplicateOffset(p, {a, b, c, d}) == 6 * kPPQ);  // over a bar: two bars
    // Measured from the beat the first note is on, not from the note itself.
    const std::string e = addNote(p, 7 * kPPQ + kPPQ / 2, 1, 7, kPPQ / 2);
    CHECK(duplicateOffset(p, {e}) == kPPQ);
    CHECK(duplicateOffset(p, {}) == 0);
}

TEST_CASE("tap tempo uses the median interval") {
    CHECK(tapTempoBpm({}) == 0.0);
    CHECK(tapTempoBpm({0.0, 0.5}) == 0.0);  // two taps are not enough
    CHECK(tapTempoBpm({0.0, 0.5, 1.0, 1.5}) == Catch::Approx(120.0));
    // One late tap does not drag the tempo.
    CHECK(tapTempoBpm({0.0, 0.6, 1.2, 1.95, 2.4, 3.0}) == Catch::Approx(100.0).margin(0.5));
    CHECK(tapTempoBpm({10.0, 11.0, 12.0}) == Catch::Approx(60.0));
}
