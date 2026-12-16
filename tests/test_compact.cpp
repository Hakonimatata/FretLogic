// Compact repeats and alike notes: long passages fold first (with endings of several bars),
// sections that come back later are marked or referred to, nearly alike bars are found and
// can be made alike, and Select Alike finds a pattern at the same place in other bars.
#include <catch_amalgamated.hpp>
#include <QImage>
#include <QPainter>

#include "app/alike.h"
#include "app/editing.h"
#include "export/tab_layout.h"
#include "tab/repeats.h"
#include "tab/rhythm.h"

using namespace fl;

namespace {

// One bar of four quarter notes on string 1 at the given frets, at bar index `bar`.
void addBar(Project& p, int bar, std::initializer_list<int> frets) {
    int i = 0;
    for (int f : frets) addNote(p, bar * 4 * kPPQ + (i++) * kPPQ, 1, f, kPPQ);
}

// A bar of its own: four notes that all differ from those of any other id (0..33), so even a
// tolerance of two notes never takes two ids for alike.
void uniqueBar(Project& p, int bar, int id) {
    const int string = 1 + id / 17, k = id % 17;
    for (int i = 0; i < 4; ++i) addNote(p, bar * 4 * kPPQ + i * kPPQ, string, (k + 4 * i) % 17, kPPQ);
}

Project song() {
    Project p;
    p.tempoMap = TempoMap::constant(120, 512);
    return p;
}

std::vector<PrintedBar> fold(const Project& p, RepeatOptions o) {
    std::vector<TabNote> notes = p.notes;
    std::stable_sort(notes.begin(), notes.end(), [](const TabNote& a, const TabNote& b) { return a.startTick < b.startTick; });
    const auto measures = buildMeasures(notes, p.tempoMap.timeSignature());
    o.condense = true;
    return printedBars(measures, notes, 0, static_cast<int>(measures.size()) - 1, o);
}

std::vector<NearlyAlikeBar> nearly(const Project& p, RepeatOptions o = {}) {
    std::vector<TabNote> notes = p.notes;
    std::stable_sort(notes.begin(), notes.end(), [](const TabNote& a, const TabNote& b) { return a.startTick < b.startTick; });
    const auto measures = buildMeasures(notes, p.tempoMap.timeSignature());
    return nearlyAlikeBars(measures, notes, 0, static_cast<int>(measures.size()) - 1, o);
}

}  // namespace

TEST_CASE("compact: a 16-bar section played twice with a 2-bar new ending folds whole") {
    // As in "Bloom": bars 1-16, then 17-32 the same with other last two bars.
    Project p = song();
    for (int b = 0; b < 14; ++b) {
        uniqueBar(p, b, b);
        uniqueBar(p, b + 16, b);
    }
    uniqueBar(p, 14, 20);
    uniqueBar(p, 15, 21);
    uniqueBar(p, 30, 22);
    uniqueBar(p, 31, 23);
    const auto bars = fold(p, {});
    REQUIRE(bars.size() == 18);  // 14 in common + first ending (2) + second ending (2)
    CHECK(bars[0].repeatStart);
    CHECK(bars[0].plays == std::vector<int>{0, 16});
    CHECK(bars[14].ending == 1);
    CHECK(bars[15].ending == 1);
    CHECK(bars[15].repeatEnd);
    CHECK(bars[14].plays == std::vector<int>{14});
    CHECK(bars[16].measure == 30);
    CHECK(bars[16].ending == 2);
    CHECK(bars[17].measure == 31);
    CHECK(bars[17].ending == 2);
}

TEST_CASE("compact: the longest passage wins over small repeats inside it") {
    // [A B A B C D E F] twice: one 8-bar fold, not |: A B :| pieces.
    Project p = song();
    const int ids[8] = {0, 1, 0, 1, 2, 3, 4, 5};
    for (int r = 0; r < 2; ++r)
        for (int b = 0; b < 8; ++b) uniqueBar(p, r * 8 + b, ids[b]);
    const auto bars = fold(p, {});
    REQUIRE(bars.size() == 8);
    CHECK(bars[0].repeatStart);
    CHECK(bars[7].repeatEnd);
    CHECK(bars[7].times == 2);
    for (int b = 1; b < 7; ++b) CHECK_FALSE(bars[static_cast<size_t>(b)].repeatEnd);
}

TEST_CASE("compact: a single bar is never folded on its own") {
    Project p = song();
    uniqueBar(p, 0, 1);
    uniqueBar(p, 1, 1);
    uniqueBar(p, 2, 2);
    uniqueBar(p, 3, 3);
    CHECK(fold(p, {}).size() == 4);
    // Four alike bars: two of them between repeat signs, twice.
    Project same = song();
    for (int b = 0; b < 4; ++b) uniqueBar(same, b, 7);
    const auto bars = fold(same, {});
    REQUIRE(bars.size() == 2);
    CHECK(bars[1].repeatEnd);
}

TEST_CASE("compact: a section that comes back later is written out, marked or referred to") {
    // X (4 bars), Y (4 other bars), X again.
    Project p = song();
    for (int b = 0; b < 4; ++b) {
        uniqueBar(p, b, b);
        uniqueBar(p, 4 + b, 10 + b);
        uniqueBar(p, 8 + b, b);
    }
    RepeatOptions o;
    o.earlier = EarlierSections::WriteOut;
    CHECK(fold(p, o).size() == 12);
    o.earlier = EarlierSections::Mark;
    const auto marked = fold(p, o);
    REQUIRE(marked.size() == 12);
    CHECK(marked[8].sameAs == 0);
    CHECK(marked[11].sameAs == 3);
    CHECK(marked[4].sameAs == -1);
    o.earlier = EarlierSections::Refer;
    const auto referred = fold(p, o);
    REQUIRE(referred.size() == 9);
    CHECK(referred[8].isReference());
    CHECK(referred[8].referFirst == 0);
    CHECK(referred[8].referLast == 3);
    CHECK(referred[8].plays == std::vector<int>{8, 9, 10, 11});

    SECTION("on the page") {
        LayoutOptions lo;
        lo.condenseRepeats = true;
        lo.earlierSections = EarlierSections::Mark;
        const TabLayout markedPage(p, p.notes, lo);
        REQUIRE(markedPage.sectionMarks().size() >= 1);
        CHECK(markedPage.sectionMarks().front().ofFirst == 0);
        CHECK(markedPage.sectionMarks().back().ofLast == 3);
        lo.earlierSections = EarlierSections::Refer;
        const TabLayout page(p, p.notes, lo);
        CHECK(page.barCount() == 9);
        CHECK(page.songBarCount() == 12);
        CHECK(page.noteBoxes().size() == 8 * 4);  // no notes are drawn in the reference bar
        // The playhead goes across the reference bar through its four bars.
        const double bar = 4.0 * kPPQ;
        const auto a = page.position(8 * bar + 10), b = page.position(11 * bar + 10);
        REQUIRE(a);
        REQUIRE(b);
        CHECK(b->x > a->x);
        CHECK(page.printedTicks(9 * bar) == Catch::Approx(9 * bar));  // the song's own time
        QImage img(420, 594, QImage::Format_ARGB32);
        QPainter painter(&img);
        page.paintPage(painter, 0, 2.0, EngraveStyle{});
        markedPage.paintPage(painter, 0, 2.0, EngraveStyle{});
    }
}

TEST_CASE("compact: nearly alike bars are found and can be made alike") {
    // A 4-bar passage twice; its second pass has one other note in bar 7 (index 6).
    Project p = song();
    for (int b = 0; b < 4; ++b) {
        uniqueBar(p, b, b);
        uniqueBar(p, 4 + b, b);
    }
    for (TabNote& n : p.notes)
        if (n.startTick == 6 * 4 * kPPQ + kPPQ) {
            n.position.fret = 9;
            n.pitch = p.instrument.pitchAt(n.position);
        }
    REQUIRE(fold(p, {}).size() == 6);  // exact: only bars 1-2 fold, with endings
    const auto near = nearly(p);
    REQUIRE(near.size() == 1);
    CHECK(near[0].bar == 6);
    CHECK(near[0].like == 2);
    CHECK(near[0].difference.count() == 1);
    CHECK(near[0].difference.onlyA.size() == 1);

    SECTION("the page tags the bar") {
        LayoutOptions lo;
        lo.condenseRepeats = true;
        lo.alikeTags = true;
        const TabLayout page(p, p.notes, lo);
        REQUIRE(page.alikeTags().size() == 1);
        CHECK(page.alikeTags()[0].bar == 6);
        CHECK(page.alikeTags()[0].like == 2);
        CHECK(page.alikeTags()[0].differs.size() == 1);
        lo.alikeTags = false;
        CHECK(TabLayout(p, p.notes, lo).alikeTags().empty());
    }
    SECTION("made alike, the whole passage folds") {
        const auto copies = makeBarLike(p, 2, 6);
        CHECK(copies.size() == 4);
        CHECK(fold(p, {}).size() == 4);
        CHECK(nearly(p).empty());
        CHECK_THROWS_AS(makeBarLike(p, 2, 6), EditError);  // alike already
    }
}

TEST_CASE("make a bar like another: a note ringing into it stops where a copy starts") {
    Project p = song();
    const std::string ringing = addNote(p, 4 * kPPQ - kPPQ / 2, 1, 7, kPPQ);  // rings half a beat into bar 2
    addBar(p, 2, {5, 6, 7, 8});
    makeBarLike(p, 2, 1);
    CHECK(findNote(p, ringing)->endTick() == 4 * kPPQ);
    int inBar2 = 0;
    for (const TabNote& n : p.notes)
        if (n.startTick >= 4 * kPPQ && n.startTick < 8 * kPPQ) {
            ++inBar2;
            CHECK(n.source == NoteSource::Added);
        }
    CHECK(inBar2 == 4);
    CHECK_THROWS_AS(makeBarLike(p, 1, 1), EditError);
}

TEST_CASE("select alike: the same notes at the same place in other bars") {
    Project p = song();
    // In bars 1, 3 and 4: a 2-3 hammer-on on string 5 on beat 1 (then a note on string 1).
    // In bar 2 the same notes come a beat later: another place in the bar.
    std::vector<std::pair<std::string, std::string>> runs;
    for (int bar : {0, 2, 3, 1}) {
        const Tick at = bar * 4 * kPPQ + (bar == 1 ? kPPQ : 0);
        const std::string a = addNote(p, at, 5, 2, kPPQ / 2);
        const std::string b = addNote(p, at + kPPQ / 2, 5, 3, kPPQ / 2);
        setTechnique(p, {b}, Technique::HammerOn);
        addNote(p, at + kPPQ, 1, 0, kPPQ);
        runs.push_back({a, b});
    }
    const auto occ = findAlike(p, {runs[0].first, runs[0].second});
    REQUIRE(occ.size() == 3);  // the selection, bar 3 and bar 4
    CHECK(occ[0] == std::vector<std::string>{runs[0].first, runs[0].second});
    const IdSet all = alikeIds(occ);
    CHECK(all.size() == 6);
    CHECK_FALSE(all.count(runs[3].first));  // bar 2: another place in the bar
    // A fret typed on the 3 goes to the 3 in each place.
    const auto role = sameRole(occ, runs[0].second);
    CHECK(role == std::vector<std::string>{runs[0].second, runs[1].second, runs[2].second});
    CHECK(sameRole(occ, "not-there") == std::vector<std::string>{"not-there"});

    // A slide on the alike places goes on the 3s; a 2 is not tied to the note before it, not even
    // to the 3 in the bar before (bars 3 and 4 follow each other).
    setTechnique(p, occ, Technique::Slide);
    for (int r = 0; r < 3; ++r) {
        INFO("run " << r);
        CHECK(findNote(p, runs[static_cast<size_t>(r)].second)->technique == Technique::Slide);
        CHECK(findNote(p, runs[static_cast<size_t>(r)].first)->technique == Technique::None);
    }
    CHECK(findNote(p, runs[3].second)->technique == Technique::HammerOn);  // not selected
    // Again: they all have it, so it is removed.
    setTechnique(p, occ, Technique::Slide);
    CHECK(findNote(p, runs[0].second)->technique == Technique::None);
    CHECK(findAlike(p, {}).empty());
}
