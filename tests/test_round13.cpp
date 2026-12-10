// Round 13 (Description.md "Runde 13"): removing a slide always works, repeated bars are
// condensed with repeat signs in the PDF. (Takes on an armed lane: test_clips.cpp; the
// count-in and free run of the transport: test_transport.cpp.)
#include <catch_amalgamated.hpp>
#include <QImage>
#include <QPainter>
#include <cstdio>
#include <cstdlib>

#include "app/clips.h"
#include "app/editing.h"
#include "bench/benchmark.h"
#include "export/tab_layout.h"
#include "project/project_file.h"
#include "tab/repeats.h"
#include "tab/rhythm.h"
#include "test_helpers.h"

using namespace fl;
using Catch::Approx;

namespace {

// Four notes on string 2 (frets 1, 3, 5, 7), one beat apart.
Project scale() {
    Project p;
    p.tempoMap = TempoMap::constant(120, 8);
    for (int i = 0; i < 4; ++i) addNote(p, i * kPPQ, 2, 1 + 2 * i, kPPQ);
    return p;
}

}  // namespace

TEST_CASE("a slide is removed even when the note before it no longer fits") {
    Project p = scale();
    const std::string first = p.notes[0].id, second = p.notes[1].id;
    setTechnique(p, {second}, Technique::Slide);
    REQUIRE(findNote(p, second)->technique == Technique::Slide);
    // The note it slid from is now at the same fret: adding a slide would be refused, but
    // removing the one that is there must still work.
    findNote(p, first)->position.fret = 3;
    findNote(p, first)->pitch = findNote(p, second)->pitch;
    REQUIRE_NOTHROW(setTechnique(p, {second}, Technique::Slide));
    CHECK(findNote(p, second)->technique == Technique::None);
    // With the note before it gone altogether, too.
    findNote(p, first)->position.fret = 1;
    findNote(p, first)->pitch = findNote(p, second)->pitch - 2;
    setTechnique(p, {second}, Technique::Slide);
    deleteNotes(p, {first});
    REQUIRE_NOTHROW(setTechnique(p, {second}, Technique::Slide));
    CHECK(findNote(p, second)->technique == Technique::None);
}

TEST_CASE("a note hidden by the confidence filter does not block a slide") {
    Project p = scale();
    const std::string second = p.notes[1].id, third = p.notes[2].id;
    // A doubtful note (hidden) at the third note's pitch, just before it on the same string.
    const std::string ghost = addNote(p, 2 * kPPQ - kPPQ / 4, 2, 5, kPPQ / 8);
    TabNote* g = findNote(p, ghost);
    g->source = NoteSource::Detected;
    g->confidence = 0.1;
    p.settings.minConfidence = 0.5;
    // The slide is drawn from the second note (the visible one before), so it is allowed.
    REQUIRE_NOTHROW(setTechnique(p, {third}, Technique::Slide));
    CHECK(findNote(p, third)->technique == Technique::Slide);
    (void)second;
}

TEST_CASE("the key on the note a slide starts from removes that slide") {
    Project p = scale();
    const std::string first = p.notes[0].id, second = p.notes[1].id;
    setTechnique(p, {second}, Technique::Slide);
    // The first note has nothing before it, so it cannot get a slide itself: the slide out
    // of it (drawn between the two notes) is removed instead of an error.
    REQUIRE_NOTHROW(setTechnique(p, {first}, Technique::Slide));
    CHECK(findNote(p, second)->technique == Technique::None);
    CHECK(findNote(p, first)->technique == Technique::None);
    // A pull-off on the second note is "the H key" too: H on it removes it.
    setTechnique(p, {second}, Technique::HammerOn);
    REQUIRE(findNote(p, second)->technique == Technique::HammerOn);
    findNote(p, second)->technique = Technique::PullOff;  // e.g. the fingering changed since
    setTechnique(p, {second}, Technique::HammerOn);
    CHECK(findNote(p, second)->technique == Technique::None);
}

TEST_CASE("a mixed selection adds the technique where it is missing") {
    Project p = scale();
    const std::string second = p.notes[1].id, third = p.notes[2].id;
    setTechnique(p, {second}, Technique::Slide);
    setTechnique(p, {second, third}, Technique::Slide);
    CHECK(findNote(p, second)->technique == Technique::Slide);
    CHECK(findNote(p, third)->technique == Technique::Slide);
    setTechnique(p, {second, third}, Technique::Slide);  // all have it: off for all
    CHECK(findNote(p, second)->technique == Technique::None);
    CHECK(findNote(p, third)->technique == Technique::None);
}

// ---- repeats in the printed tab (tab/repeats.h)

namespace {

// One bar of four quarter notes on string 1 at the given frets, at bar index `bar`.
void addBar(Project& p, int bar, std::initializer_list<int> frets) {
    int i = 0;
    for (int f : frets) addNote(p, bar * 4 * kPPQ + (i++) * kPPQ, 1, f, kPPQ);
}

std::vector<PrintedBar> fold(const Project& p, bool condense = true) {
    std::vector<TabNote> notes = p.notes;
    std::stable_sort(notes.begin(), notes.end(), [](const TabNote& a, const TabNote& b) { return a.startTick < b.startTick; });
    const auto measures = buildMeasures(notes, p.tempoMap.timeSignature());
    return printedBars(measures, notes, 0, static_cast<int>(measures.size()) - 1, condense);
}

}  // namespace

TEST_CASE("repeated passages are written once between repeat signs") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 64);
    // A B A B A B C: |: A B :| 3x, then C.
    for (int r = 0; r < 3; ++r) {
        addBar(p, 2 * r, {0, 2, 3, 5});
        addBar(p, 2 * r + 1, {7, 5, 3, 2});
    }
    addBar(p, 6, {12, 10, 8, 7});
    const auto bars = fold(p);
    REQUIRE(bars.size() == 3);
    CHECK(bars[0].measure == 0);
    CHECK(bars[0].repeatStart);
    CHECK(bars[1].measure == 1);
    CHECK(bars[1].repeatEnd);
    CHECK(bars[1].times == 3);
    CHECK(bars[2].measure == 6);
    CHECK_FALSE(bars[2].repeatStart);
    // Without the option every bar is printed.
    CHECK(fold(p, false).size() == 7);
}

TEST_CASE("a repeat with another last bar gets first and second endings") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 64);
    // A B C | A B D: |: A B [1. C :| [2. D
    addBar(p, 0, {0, 2, 3, 5});
    addBar(p, 1, {7, 5, 3, 2});
    addBar(p, 2, {3, 3, 3, 3});
    addBar(p, 3, {0, 2, 3, 5});
    addBar(p, 4, {7, 5, 3, 2});
    addBar(p, 5, {5, 5, 5, 5});
    const auto bars = fold(p);
    REQUIRE(bars.size() == 4);
    CHECK(bars[0].repeatStart);
    CHECK(bars[2].measure == 2);
    CHECK(bars[2].ending == 1);
    CHECK(bars[2].repeatEnd);
    CHECK(bars[3].measure == 5);
    CHECK(bars[3].ending == 2);
}

TEST_CASE("only bars that print exactly alike are folded") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 64);
    addBar(p, 0, {0, 2, 3, 5});
    addBar(p, 1, {0, 2, 3, 5});
    p.notes.back().position.string = 2;  // the same pitch class elsewhere: prints differently
    p.notes.back().position.fret = 10;
    addBar(p, 2, {0, 2, 3, 5});
    findNote(p, p.notes.back().id)->technique = Technique::Slide;  // a slide mark differs too
    CHECK(fold(p).size() == 3);
    // Empty bars are never folded (a long rest is not "repeat 8 times").
    Project rests;
    rests.tempoMap = TempoMap::constant(120, 64);
    addBar(rests, 0, {1, 1, 1, 1});
    addNote(rests, 8 * 4 * kPPQ, 1, 1, kPPQ);  // bars 1-7 empty
    for (const PrintedBar& b : fold(rests)) CHECK_FALSE(b.repeatStart);
}

TEST_CASE("the page layout draws a condensed tab and counts its bars") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 64);
    for (int r = 0; r < 4; ++r) addBar(p, r, {0, 2, 3, 5});
    LayoutOptions lo;
    lo.condenseRepeats = true;
    const TabLayout layout(p, p.notes, lo);
    CHECK(layout.songBarCount() == 4);
    CHECK(layout.barCount() == 1);
    QImage img(420, 594, QImage::Format_ARGB32);
    QPainter painter(&img);
    layout.paintPage(painter, 0, 2.0, EngraveStyle{});
    painter.end();
    CHECK(layout.noteBoxes().size() == 4);  // the printed bar's notes
}

// How much the hand-made references fold (a report, not a check).
TEST_CASE("repeats in the reference tabs", "[.repeats]") {
    for (const char* song : {"army_dreamers", "loneliness", "fireflies", "sadness_and_sorrow", "the_odyssey", "twenty_one_guns"}) {
        const auto file = fltest::sourceDir() / "benchmark" / song / "reference.json";
        if (!std::filesystem::exists(file)) continue;
        const BenchmarkReference ref = loadReference(file);
        if (!ref.hasRhythm) {
            std::printf("%s: no rhythm in the reference\n", song);
            continue;
        }
        std::vector<TabNote> notes;
        for (const RefEvent& e : ref.events) {
            if (e.startBeat < 0 || e.beats <= 0) continue;
            for (const RefNote& rn : e.notes) {
                TabNote n;
                n.id = std::to_string(notes.size());
                n.position = rn.position;
                n.pitch = rn.pitch;
                n.technique = rn.technique;
                n.startTick = static_cast<Tick>(std::lround(e.startBeat * kPPQ));
                n.durationTicks = static_cast<Tick>(std::lround(e.beats * kPPQ));
                notes.push_back(n);
            }
        }
        std::stable_sort(notes.begin(), notes.end(), [](const TabNote& a, const TabNote& b) { return a.startTick < b.startTick; });
        const auto measures = buildMeasures(notes, ref.timeSignature);
        const auto folded = printedBars(measures, notes, 0, static_cast<int>(measures.size()) - 1, true);
        std::printf("%s: %zu bars -> %zu printed\n", song, measures.size(), folded.size());
    }
}

// How much an analysed project folds with each tolerance (a report: FL_PROBE_PROJECT=<file>).
TEST_CASE("repeats in an analysed project", "[.repeats]") {
    const char* file = std::getenv("FL_PROBE_PROJECT");
    if (!file) return;
    const Project p = readProjectFile(std::filesystem::path(file)).project;
    for (int tol : {0, 1, 2, 3}) {
        LayoutOptions lo;
        lo.condenseRepeats = true;
        lo.repeatTolerance = tol;
        const TabLayout layout(p, soundingNotes(p), lo);
        int varies = 0;
        for (const PrintedBar& b : layout.printed()) varies += b.varies;
        std::printf("tolerance %d: %d bars -> %d printed, %d pages (%d bars marked as varying)\n", tol, layout.songBarCount(),
                    layout.barCount(), layout.pageCount(), varies);
    }
}

TEST_CASE("a tolerance folds nearly alike bars and marks them") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 64);
    addBar(p, 0, {0, 2, 3, 5});
    addBar(p, 1, {0, 2, 3, 7});  // one note differs
    addBar(p, 2, {9, 9, 9, 9});
    CHECK(fold(p).size() == 3);  // exact: nothing folds
    std::vector<TabNote> notes = p.notes;
    const auto measures = buildMeasures(notes, p.tempoMap.timeSignature());
    CHECK(barNoteDifference(measures[0], measures[1], notes) == 1);
    const auto bars = printedBars(measures, notes, 0, 2, true, 1);
    REQUIRE(bars.size() == 2);
    CHECK(bars[0].repeatStart);
    CHECK(bars[0].repeatEnd);
    CHECK(bars[0].varies);
    CHECK_FALSE(bars[1].varies);
}

TEST_CASE("quick legato makes each note last until the next one") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 8);
    // A two-note chord at 0, then single notes at 1.5 and 3 beats, all a 16th long.
    const std::string a = addNote(p, 0, 5, 3, kPPQ / 4);
    const std::string b = addNote(p, 0, 3, 2, kPPQ / 4);
    const std::string c = addNote(p, kPPQ + kPPQ / 2, 2, 1, kPPQ / 4);
    const std::string d = addNote(p, 3 * kPPQ, 1, 0, kPPQ / 4);
    CHECK(legatoNotes(p, {a, b, c, d}) == 3);
    CHECK(findNote(p, a)->durationTicks == kPPQ + kPPQ / 2);  // the chord ends together at c
    CHECK(findNote(p, b)->durationTicks == kPPQ + kPPQ / 2);
    CHECK(findNote(p, c)->durationTicks == kPPQ + kPPQ / 2);
    CHECK(findNote(p, d)->durationTicks == kPPQ / 4);  // the last note keeps its length
    CHECK(findNote(p, a)->startTick == 0);
    // Only the given notes count: without c, b reaches d.
    findNote(p, b)->durationTicks = kPPQ / 4;
    legatoNotes(p, {b, d});
    CHECK(findNote(p, b)->durationTicks == 3 * kPPQ);
    // Nothing left to change: refused, so no empty undo step.
    CHECK_THROWS_AS(legatoNotes(p, {b, d}), EditError);
}

TEST_CASE("page layout: bars per row, rhythm off and the playhead in condensed repeats") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 64);
    // A B A B C D E F: |: A B :| then four other bars.
    for (int r = 0; r < 2; ++r) {
        addBar(p, 2 * r, {0, 2, 3, 5});
        addBar(p, 2 * r + 1, {7, 5, 3, 2});
    }
    for (int b = 4; b < 8; ++b) addBar(p, b, {b, b, b, b});
    SECTION("a fixed number of bars per row") {
        LayoutOptions lo;
        lo.barsPerRow = 3;
        const TabLayout layout(p, p.notes, lo);
        CHECK(layout.systemCount() == 3);  // 3 + 3 + 2
        lo.barsPerRow = 0;
        CHECK(TabLayout(p, p.notes, lo).systemCount() < 3);  // flowing: as many as fit
    }
    SECTION("without note values the rows sit closer") {
        LayoutOptions lo;
        lo.barsPerRow = 1;
        const TabLayout with(p, p.notes, lo);
        lo.rhythm = false;
        const TabLayout without(p, p.notes, lo);
        const auto a = with.position(4.0 * 4 * kPPQ), b = without.position(4.0 * 4 * kPPQ);  // bar 5
        REQUIRE(a);
        REQUIRE(b);
        CHECK(b->top < a->top);
    }
    SECTION("the second pass of a repeat is shown in the printed bar") {
        LayoutOptions lo;
        lo.condenseRepeats = true;
        const TabLayout layout(p, p.notes, lo);
        REQUIRE(layout.barCount() == 6);
        const double barTicks = 4.0 * kPPQ;
        CHECK(layout.printedTicks(2 * barTicks + 100) == Approx(100));            // bar 3 = bar 1 again
        CHECK(layout.printedTicks(3 * barTicks + 50) == Approx(barTicks + 50));  // bar 4 = bar 2
        CHECK(layout.printedTicks(5 * barTicks) == Approx(5 * barTicks));         // not repeated
        const auto first = layout.position(100), again = layout.position(2 * barTicks + 100);
        REQUIRE(first);
        REQUIRE(again);
        CHECK(again->x == Approx(first->x));
        CHECK(again->top == Approx(first->top));
    }
    SECTION("written out, the repeats are marked on screen") {
        LayoutOptions lo;
        lo.markRepeats = true;
        const TabLayout layout(p, p.notes, lo);
        REQUIRE(layout.repeatMarks().size() == 2);
        const auto& source = layout.repeatMarks()[0];
        const auto& repeat = layout.repeatMarks()[1];
        CHECK(source.source);
        CHECK(source.times == 2);
        CHECK_FALSE(repeat.source);
        CHECK(repeat.ofFirst == 0);
        CHECK(repeat.ofLast == 1);
        CHECK(repeat.x0 > source.x1 - 1e-6);
        lo.markRepeats = false;
        CHECK(TabLayout(p, p.notes, lo).repeatMarks().empty());
    }
}
