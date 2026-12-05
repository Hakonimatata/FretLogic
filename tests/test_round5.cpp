// Round 5 (Description.md "Runde 4"): unplayable chords, playability, visible-only fingering.
#include <catch_amalgamated.hpp>

#include <cmath>
#include <set>

#include "app/editing.h"
#include "guitar/fingering.h"
#include "guitar/playability.h"
#include "tab/pattern_fill.h"
#include "test_helpers.h"

using namespace fl;
using fltest::tabNote;

namespace {

TabNote pitched(int pitch, Tick start, double confidence, const std::string& id) {
    TabNote n;
    n.id = id;
    n.pitch = pitch;
    n.position = {1, 0};
    n.startTick = start;
    n.durationTicks = kPPQ;
    n.onsetS = static_cast<double>(start) / kPPQ * 0.5;
    n.confidence = confidence;
    return n;
}

}  // namespace

TEST_CASE("an unplayable chord drops its least confident note instead of doubling a string") {
    const Instrument inst;
    // Seven notes on six strings: E2 A2 D3 G3 B3 E4 + A4. The old fallback put each note
    // on its lowest fret, so E4 (1:0) and A4 (1:5) shared string 1.
    std::vector<TabNote> notes;
    const int pitches[] = {40, 45, 50, 55, 59, 64, 69};
    for (int i = 0; i < 7; ++i) notes.push_back(pitched(pitches[i], 0, i == 6 ? 0.3 : 0.9, "c" + std::to_string(i)));
    const FingeringResult r = optimizeFingering(notes, inst, weightsFor(FingeringPreset::Easiest));
    REQUIRE(r.feasible);
    REQUIRE(r.dropped.size() == notes.size());
    CHECK(r.dropped[6] == 1);  // A4 is the least confident
    std::set<int> strings;
    for (size_t i = 0; i < 6; ++i) {
        CHECK(r.dropped[i] == 0);
        CHECK(inst.pitchAt(r.positions[i]) == notes[i].pitch);
        strings.insert(r.positions[i].string);
    }
    CHECK(strings.size() == 6);  // the six kept notes use six different strings

    // Through the project: the dropped note is marked doubtful (and hidden by a filter).
    Project p;
    p.notes = notes;
    reoptimizeFingering(p);
    const TabNote* a4 = findNote(p, "c6");
    REQUIRE(a4);
    CHECK(a4->confidence <= 0.1 + 1e-9);
    setMinConfidence(p, 0.2);  // re-fingers (and re-sorts) the notes
    CHECK_FALSE(isVisible(p, *findNote(p, "c6")));
}

TEST_CASE("playable chords never drop notes") {
    const Instrument inst;
    std::vector<TabNote> notes = {pitched(40, 0, 0.9, "a"), pitched(47, 0, 0.9, "b"), pitched(52, 0, 0.9, "c"),
                                  pitched(56, 0, 0.9, "d"), pitched(59, 0, 0.9, "e"), pitched(64, 0, 0.9, "f")};
    const FingeringResult r = optimizeFingering(notes, inst, weightsFor(FingeringPreset::Easiest));
    REQUIRE(r.feasible);
    for (char d : r.dropped) CHECK(d == 0);
}

TEST_CASE("hidden notes do not move the visible ones") {
    const Instrument inst;
    // A melody in 7th position: B4 (1:7), C#5 (1:9), B4 (1:7).
    Project p;
    p.notes = {tabNote(inst, 1, 7, 0), tabNote(inst, 1, 9, kPPQ), tabNote(inst, 1, 7, 2 * kPPQ)};
    // A doubtful extra note under the middle one that is easiest in open position.
    TabNote extra = tabNote(inst, 4, 0, kPPQ);  // D3 open
    extra.id = "extra";
    extra.confidence = 0.2;
    p.notes.push_back(extra);
    for (TabNote& n : p.notes)
        if (n.id != "extra") n.confidence = 0.95;
    setMinConfidence(p, 0.5);
    Project alone = p;
    std::erase_if(alone.notes, [](const TabNote& n) { return n.id == "extra"; });
    reoptimizeFingering(alone);
    reoptimizeFingering(p);
    for (const TabNote& n : alone.notes) {
        const TabNote* q = findNote(p, n.id);
        REQUIRE(q);
        CHECK(q->position == n.position);  // the same as without the hidden note
    }
    const TabNote* e = findNote(p, "extra");
    REQUIRE(e);
    CHECK(inst.pitchAt(e->position) == e->pitch);  // the hidden note still has a valid position
}

TEST_CASE("playability flags impossible chords, wide stretches, fast jumps and legato string changes") {
    const Instrument inst;
    SECTION("two notes on one string") {
        std::vector<TabNote> n = {tabNote(inst, 1, 0, 0), tabNote(inst, 1, 5, 0)};
        n[1].id = "other";
        const auto d = assessPlayability(n, inst);
        CHECK(d[0].difficulty == 1.0);
        CHECK(d[0].issue == PlayIssue::SameString);
    }
    SECTION("a stretch over six frets in first position") {
        std::vector<TabNote> n = {tabNote(inst, 6, 1, 0), tabNote(inst, 1, 6, 0)};
        const auto d = assessPlayability(n, inst);
        CHECK(d[0].issue == PlayIssue::Stretch);
        CHECK(d[0].difficulty >= kHardNote);
    }
    SECTION("an easy open chord and a slow position change are fine") {
        // E major, then (two seconds later) a note at fret 9.
        std::vector<TabNote> n = {tabNote(inst, 6, 0, 0), tabNote(inst, 5, 2, 0), tabNote(inst, 4, 2, 0),
                                  tabNote(inst, 3, 1, 0), tabNote(inst, 1, 9, 4 * kPPQ)};
        for (const NoteDifficulty& x : assessPlayability(n, inst)) CHECK(x.difficulty < kHardNote);
    }
    SECTION("a fast jump along the neck") {
        // Fret 1 then fret 12 a sixteenth note later at 120 BPM (0.125 s).
        std::vector<TabNote> n = {tabNote(inst, 2, 1, 0), tabNote(inst, 2, 12, kPPQ / 4)};
        const auto d = assessPlayability(n, inst);
        CHECK(d[0].difficulty == 0.0);
        CHECK(d[1].issue == PlayIssue::FastJump);
        CHECK(d[1].difficulty >= kHardNote);
    }
    SECTION("a hammer-on onto another string") {
        std::vector<TabNote> n = {tabNote(inst, 2, 1, 0), tabNote(inst, 1, 3, kPPQ)};
        n[1].technique = Technique::HammerOn;
        const auto d = assessPlayability(n, inst);
        CHECK(d[1].issue == PlayIssue::LegatoString);
    }
}

TEST_CASE("after an analysis, a clearly better capo is suggested and a right one is left alone") {
    const FingeringWeights w = weightsFor(FingeringPreset::Easiest);
    // An open-position pattern played with capo 3, transcribed as sounding pitches.
    Instrument capo3;
    capo3.capo = 3;
    std::vector<TabNote> notes;
    const int seq[][2] = {{6, 0}, {4, 2}, {3, 0}, {2, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 2},
                          {5, 0}, {4, 2}, {3, 2}, {2, 1}, {1, 0}, {2, 1}, {3, 2}, {4, 2}};
    Tick t = 0;
    for (int rep = 0; rep < 2; ++rep)
        for (const auto& s : seq) {
            notes.push_back(tabNote(capo3, s[0], s[1], t, kPPQ / 2));
            t += kPPQ / 2;
        }
    // The project still says "no capo": suggest capo 3.
    const auto s = suggestInstrument(notes, Instrument{}, w);
    REQUIRE(s.has_value());
    CHECK(s->capo == 3);
    CHECK(s->tuning.name == "Standard");
    // With capo 3 already set there is nothing to suggest.
    CHECK_FALSE(suggestInstrument(notes, capo3, w).has_value());
    // Too few notes to judge.
    std::vector<TabNote> few(notes.begin(), notes.begin() + 6);
    CHECK_FALSE(suggestInstrument(few, Instrument{}, w).has_value());
}

namespace {

// Plucked-string-like tones (decaying harmonics) for the given notes, mono at `sr`.
std::vector<float> renderTones(const std::vector<TabNote>& notes, double lengthS, int sr) {
    std::vector<float> out(static_cast<size_t>(lengthS * sr), 0.f);
    for (const TabNote& n : notes) {
        const double f0 = 440.0 * std::pow(2.0, (n.pitch - 69) / 12.0);
        const size_t a = static_cast<size_t>(n.onsetS * sr);
        for (size_t i = a; i < out.size() && i < a + static_cast<size_t>(1.2 * sr); ++i) {
            const double t = static_cast<double>(i - a) / sr;
            double v = 0;
            for (int k = 1; k <= 4; ++k) v += std::sin(2 * 3.141592653589793 * f0 * k * t) / k;
            out[i] += static_cast<float>(0.15 * v * std::exp(-t * 3.0));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("a note missing from one of four repeated bars is suggested only when the audio has it") {
    const Instrument inst;
    Project p;  // 120 BPM, 4/4: a bar is 2 s
    std::vector<TabNote> played;
    const int pattern[][3] = {{5, 0, 0}, {3, 2, 1}, {2, 1, 2}, {1, 0, 3}};  // string, fret, beat
    for (int bar = 0; bar < 4; ++bar)
        for (const auto& q : pattern) {
            TabNote n = tabNote(inst, q[0], q[1], (bar * 4 + q[2]) * kPPQ);
            n.id = "b" + std::to_string(bar) + "s" + std::to_string(q[0]);
            n.confidence = 0.9;
            played.push_back(n);
        }
    // The transcription missed the A3 (string 3, fret 2) in bar 3.
    std::vector<TabNote> transcribed = played;
    std::erase_if(transcribed, [](const TabNote& n) { return n.id == "b2s3"; });
    p.notes = transcribed;
    const int sr = 22050;
    SECTION("the audio has the note") {
        const std::vector<float> audio = renderTones(played, 8.5, sr);
        const auto c = patternCandidates(p.notes, p.tempoMap, audio, sr, 0.0, 0.0, 8.5);
        REQUIRE(c.size() == 1);
        CHECK(c[0].pitch == inst.pitchAt({3, 2}));
        CHECK(c[0].tick == (2 * 4 + 1) * kPPQ);
        CHECK(c[0].with == 3);
        CHECK(c[0].accepted);
        CHECK(fillFromPatterns(p, audio, sr, 0.0, 0.0, 8.5) == 1);
        CHECK(p.notes.size() == played.size());
    }
    SECTION("the audio does not have it (the player left it out)") {
        const std::vector<float> audio = renderTones(transcribed, 8.5, sr);
        const auto c = patternCandidates(p.notes, p.tempoMap, audio, sr, 0.0, 0.0, 8.5);
        REQUIRE(c.size() == 1);
        CHECK_FALSE(c[0].accepted);
        CHECK(fillFromPatterns(p, audio, sr, 0.0, 0.0, 8.5) == 0);
    }
}
