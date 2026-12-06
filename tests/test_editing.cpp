#include <catch_amalgamated.hpp>

#include "app/edit_history.h"
#include "app/editing.h"
#include "test_helpers.h"

using namespace fl;

namespace {
Project sample() {
    Project p;
    p.tempoMap = TempoMap::constant(120, 8);
    for (int i = 0; i < 4; ++i) addNote(p, i * kPPQ, 1 + i % 2, 3, kPPQ);
    for (auto& n : p.notes) {
        n.locked = false;
        n.source = NoteSource::Detected;
    }
    return p;
}
}  // namespace

TEST_CASE("set fret and string keep the model consistent") {
    Project p = sample();
    const std::string id = p.notes[0].id;
    setFret(p, id, 5);
    const TabNote* n = findNote(p, id);
    CHECK(n->position.fret == 5);
    CHECK(n->pitch == p.instrument.pitchAt(n->position));
    CHECK(n->locked);
    CHECK(n->source == NoteSource::Edited);
    CHECK_THROWS_AS(setFret(p, id, 40), EditError);
    const int pitch = n->pitch;
    moveToAdjacentString(p, id, +1);
    n = findNote(p, id);
    CHECK(n->position.string == 2);
    CHECK(n->pitch == pitch);
    CHECK(p.instrument.pitchAt(n->position) == pitch);
}

TEST_CASE("a chord cannot use one string twice") {
    Project p;
    addNote(p, 0, 1, 0, kPPQ);
    const std::string b = addNote(p, 0, 2, 1, kPPQ);
    CHECK_THROWS_AS(addNote(p, 0, 1, 3, kPPQ), EditError);
    CHECK_THROWS_AS(setPosition(p, b, {1, 5}), EditError);
}

TEST_CASE("transpose, duration, move, delete") {
    Project p = sample();
    const IdSet all = notesInRange(p, 0, 100);
    REQUIRE(all.size() == 4);
    std::vector<int> before;
    for (auto& n : p.notes) before.push_back(n.pitch);
    transpose(p, all, 2);
    for (size_t i = 0; i < p.notes.size(); ++i) {
        CHECK(p.notes[i].pitch == before[i] + 2);
        CHECK(p.instrument.pitchAt(p.notes[i].position) == p.notes[i].pitch);
    }
    setDurationTicks(p, {p.notes[0].id}, kPPQ / 2);
    CHECK(p.notes[0].durationTicks == kPPQ / 2);
    CHECK(p.notes[0].durationS == Catch::Approx(0.25));
    CHECK_THROWS_AS(setDurationTicks(p, {p.notes[0].id}, 0), EditError);
    const std::string last = p.notes.back().id;
    moveNotes(p, {last}, kPPQ);
    CHECK(findNote(p, last)->startTick == 4 * kPPQ);
    CHECK(findNote(p, last)->onsetS == Catch::Approx(2.0));
    deleteNotes(p, {last});
    CHECK(p.notes.size() == 3);
    CHECK(findNote(p, last) == nullptr);
}

TEST_CASE("split and merge are inverse") {
    Project p = sample();
    const std::string id = p.notes[0].id;
    const std::string second = splitNote(p, id);
    CHECK(p.notes.size() == 5);
    CHECK(findNote(p, id)->durationTicks == kPPQ / 2);
    CHECK(findNote(p, second)->startTick == kPPQ / 2);
    mergeNotes(p, {id, second});
    CHECK(p.notes.size() == 4);
    CHECK(findNote(p, id)->durationTicks == kPPQ);
    CHECK_THROWS_AS(mergeNotes(p, {p.notes[0].id, p.notes[1].id}), EditError);  // different pitches
}

TEST_CASE("capo change keeps pitches and refingers") {
    Project p = sample();
    std::vector<int> pitches;
    for (auto& n : p.notes) pitches.push_back(n.pitch);
    setCapo(p, 2);
    REQUIRE(p.notes.size() == pitches.size());
    for (size_t i = 0; i < p.notes.size(); ++i) {
        CHECK(p.notes[i].pitch == pitches[i]);
        CHECK(p.instrument.pitchAt(p.notes[i].position) == pitches[i]);
    }
    CHECK_THROWS(setCapo(p, 40));
    setTuning(p, presetTunings()[1]);
    for (auto& n : p.notes) CHECK(p.instrument.pitchAt(n.position) == n.pitch);
}

TEST_CASE("tempo and grid changes requantize from measured times") {
    Project p = sample();
    for (auto& n : p.notes) n.onsetS += 0.02;  // slightly late playing
    setTempo(p, 60, 8.0);
    CHECK(p.tempoMap.averageBpm() == Catch::Approx(60));
    CHECK(p.notes[1].startTick == kPPQ / 2);  // 0.52 s at 60 BPM -> an eighth
    CHECK_THROWS_AS(setTempo(p, 5, 8.0), EditError);
    setGrid(p, Subdivision::Quarter);
    for (auto& n : p.notes) CHECK(n.startTick % kPPQ == 0);
}

TEST_CASE("paste places a copy at the target") {
    Project p = sample();
    std::vector<TabNote> clip{p.notes[0], p.notes[1]};
    auto ids = pasteNotes(p, clip, 8 * kPPQ);
    REQUIRE(ids.size() == 2);
    CHECK(findNote(p, ids[0])->startTick == 8 * kPPQ);
    CHECK(findNote(p, ids[1])->startTick == 9 * kPPQ);
    CHECK(p.notes.size() == 6);
}

TEST_CASE("undo/redo history") {
    EditHistory h;
    Project p = sample();
    CHECK(h.isClean());
    h.record("Set fret", p);
    const Project before = p;
    setFret(p, p.notes[0].id, 7);
    CHECK_FALSE(h.isClean());
    CHECK(h.canUndo());
    CHECK(h.undoLabel() == "Set fret");
    const Project after = p;
    p = h.undo(p);
    CHECK(p == before);
    CHECK(h.canRedo());
    CHECK(h.isClean());
    p = h.redo(p);
    CHECK(p == after);
    h.record("Delete", p);
    deleteNotes(p, {p.notes[0].id});
    p = h.undo(p);
    CHECK(p == after);
    h.record("Other", p);  // a new edit after undo drops the redo branch
    CHECK_FALSE(h.canRedo());
    EditHistory small(3);
    for (int i = 0; i < 10; ++i) small.record("x", p);
    int undos = 0;
    while (small.canUndo()) {
        p = small.undo(p);
        ++undos;
    }
    CHECK(undos == 3);
}

TEST_CASE("edits with the same merge key are one undo step") {
    EditHistory h;
    Project p = sample();
    const Project start = p;
    const std::string id = p.notes[0].id;
    for (int i = 1; i <= 4; ++i) {  // one velocity gesture: four wheel notches
        h.record("Velocity", p, "vel:1");
        setVelocity(p, {id}, 0.5 + 0.1 * i);
    }
    CHECK(findNote(p, id)->velocity == Catch::Approx(0.9));
    p = h.undo(p);
    CHECK(p == start);  // the whole gesture is undone at once
    CHECK_FALSE(h.canUndo());
    p = h.redo(p);
    CHECK(findNote(p, id)->velocity == Catch::Approx(0.9));

    // Another edit, a save or an undo in between starts a new step.
    h.record("Velocity", p, "vel:2");
    setVelocity(p, {id}, 0.3);
    h.markClean();
    h.record("Velocity", p, "vel:2");
    setVelocity(p, {id}, 0.2);
    p = h.undo(p);
    CHECK(findNote(p, id)->velocity == Catch::Approx(0.3));
    h.record("Velocity", p, "vel:2");  // after an undo: a new entry, not merged into the previous one
    setVelocity(p, {id}, 0.25);
    p = h.undo(p);
    CHECK(findNote(p, id)->velocity == Catch::Approx(0.3));
    p = h.undo(p);
    CHECK(findNote(p, id)->velocity == Catch::Approx(0.9));
}

TEST_CASE("drawing below the tuning picks the preset tuning that reaches the note") {
    Project p;  // an empty project, standard tuning
    p.tempoMap = TempoMap::constant(120, 8);
    const int e2 = p.instrument.lowestPitch();
    CHECK(lowestPresetPitch(p.instrument) == e2 - 2);  // D2 (Drop D and friends) on six strings
    CHECK(tuningReaching(p.instrument, e2)->openPitches == p.instrument.tuning.openPitches);  // already playable
    CHECK(tuningReaching(p.instrument, e2 - 1)->name == "Drop D");  // D#2: fret 1 on the low D
    CHECK(tuningReaching(p.instrument, e2 - 2)->name == "Drop D");
    CHECK_FALSE(tuningReaching(p.instrument, e2 - 3).has_value());

    // What the piano roll does: switch the tuning and add the note in one edit; earlier notes keep their pitch.
    const std::string a = addPitchNote(p, 0, e2 + 7, kPPQ);  // B2
    const int before = findNote(p, a)->pitch;
    const Tuning t = *tuningReaching(p.instrument, e2 - 2);
    setTuning(p, t);
    const std::string d = addPitchNote(p, kPPQ, e2 - 2, kPPQ);
    CHECK(findNote(p, a)->pitch == before);
    CHECK(findNote(p, d)->position.string == 6);
    CHECK(findNote(p, d)->position.fret == 0);
}

TEST_CASE("muted notes are kept but do not sound") {
    Project p = sample();
    const std::string id = p.notes[1].id;
    CHECK(toggleMuted(p, {id}));
    CHECK(soundingNotes(p).size() == p.notes.size() - 1);
    CHECK_FALSE(toggleMuted(p, {id}));
    CHECK(soundingNotes(p).size() == p.notes.size());
}
