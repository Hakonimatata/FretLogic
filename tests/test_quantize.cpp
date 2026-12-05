#include <catch_amalgamated.hpp>

#include "core/notes.h"
#include "tab/quantize.h"
#include "tab/rhythm.h"
#include "test_helpers.h"

using namespace fl;

namespace {
DetectedNote det(double on, double off, int pitch, double conf = 0.8) {
    DetectedNote d;
    d.id = newId();
    d.onsetS = on;
    d.offsetS = off;
    d.pitch = pitch;
    d.confidence = conf;
    d.amplitude = 0.5;
    return d;
}
}  // namespace

TEST_CASE("quantizeTick snaps to the grid") {
    CHECK(quantizeTick(0, 240) == 0);
    CHECK(quantizeTick(119, 240) == 0);
    CHECK(quantizeTick(121, 240) == 240);
    CHECK(quantizeTick(-130, 240) == -240);
    CHECK(quantizeTick(1000, 320) == 960);  // eighth triplet grid
}

TEST_CASE("detected notes become quantized tab notes") {
    Instrument g;
    TempoMap tm = TempoMap::constant(120, 10, 0.1);  // beat = 0.5 s, bar 1 at 0.1 s
    std::vector<DetectedNote> d{det(0.11, 0.35, 64), det(0.36, 0.6, 67), det(0.59, 1.1, 69), det(0.2, 0.3, 20)};
    auto notes = tabNotesFromDetected(d, tm, gridTicks(Subdivision::Sixteenth), g, AnalysisMode::Monophonic);
    REQUIRE(notes.size() == 3);  // pitch 20 is outside the guitar's range
    CHECK(notes[0].startTick == 0);
    CHECK(notes[1].startTick == 480);
    CHECK(notes[2].startTick == 960);
    CHECK(notes[0].durationTicks == 480);
    CHECK(notes[2].durationTicks == 960);
    for (const auto& n : notes) {
        CHECK(g.pitchAt(n.position) == n.pitch);
        CHECK(n.source == NoteSource::Detected);
        CHECK_FALSE(n.detectedId.empty());
        CHECK(n.velocity >= 0.3);
    }
    CHECK(notes[0].onsetS == Catch::Approx(0.11));  // measured time kept
}

TEST_CASE("monophonic mode trims overlaps, duplicates are merged") {
    Instrument g;
    TempoMap tm = TempoMap::constant(120, 10);
    std::vector<DetectedNote> d{det(0.0, 1.0, 60), det(0.5, 1.0, 62), det(0.51, 0.9, 62, 0.4)};
    auto notes = tabNotesFromDetected(d, tm, gridTicks(Subdivision::Eighth), g, AnalysisMode::Monophonic);
    REQUIRE(notes.size() == 2);
    CHECK(notes[0].endTick() <= notes[1].startTick);
    CHECK(notes[1].confidence == Catch::Approx(0.8));
    auto poly = tabNotesFromDetected(d, tm, gridTicks(Subdivision::Eighth), g, AnalysisMode::Polyphonic);
    REQUIRE(poly.size() == 2);
    CHECK(poly[0].durationTicks == 2 * kPPQ);  // allowed to ring over
}

TEST_CASE("requantize follows a new grid") {
    Instrument g;
    TempoMap tm = TempoMap::constant(120, 10);
    std::vector<DetectedNote> d{det(0.0, 0.2, 60), det(0.16, 0.4, 62)};  // 0.16 s = 307 ticks
    auto notes = tabNotesFromDetected(d, tm, gridTicks(Subdivision::Sixteenth), g, AnalysisMode::Polyphonic);
    CHECK(notes[1].startTick == 240);
    requantize(notes, tm, gridTicks(Subdivision::EighthTriplet), AnalysisMode::Polyphonic);
    CHECK(notes[1].startTick == 320);
}

TEST_CASE("note values") {
    CHECK(noteValueFor(kPPQ).base == 4);
    CHECK(noteValueFor(kPPQ / 2).base == 8);
    CHECK(noteValueFor(kPPQ * 3 / 2).dotted);
    CHECK(noteValueFor(kPPQ * 3 / 2).base == 4);
    CHECK(noteValueFor(kPPQ / 3).triplet);
    CHECK(noteValueFor(kPPQ / 3).base == 8);
    CHECK(noteValueFor(4 * kPPQ).base == 1);
    for (Tick t : {kPPQ / 4, kPPQ / 2, kPPQ, 2 * kPPQ, kPPQ * 3 / 4}) CHECK(noteValueFor(t).ticks() == t);
}

TEST_CASE("measures fill with notes and rests, eighths are beamed per beat") {
    Instrument g;
    std::vector<TabNote> notes{fltest::tabNote(g, 1, 0, 0, kPPQ / 2), fltest::tabNote(g, 1, 1, kPPQ / 2, kPPQ / 2),
                               fltest::tabNote(g, 2, 0, kPPQ, kPPQ), fltest::tabNote(g, 3, 0, 3 * kPPQ, kPPQ),
                               fltest::tabNote(g, 4, 2, 3 * kPPQ, kPPQ)};
    auto ms = buildMeasures(notes, TimeSignature{4, 4}, 0);
    REQUIRE(ms.size() == 1);
    const auto& ev = ms[0].events;
    REQUIRE(ev.size() == 5);  // 8th 8th q rest(q) chord(q)
    CHECK(ev[0].beamGroup >= 0);
    CHECK(ev[0].beamGroup == ev[1].beamGroup);
    CHECK(ev[3].rest);
    CHECK(ev[3].value.base == 4);
    CHECK(ev[4].notes.size() == 2);
    Tick total = 0;
    for (const auto& e : ev) total += e.duration;
    CHECK(total == TimeSignature{4, 4}.ticksPerBar());
    // Notes beyond the first bar create more measures; minEnd extends with empty bars.
    auto more = buildMeasures(notes, TimeSignature{3, 4}, 0);
    CHECK(more.size() == 2);
    CHECK(buildMeasures({}, TimeSignature{4, 4}, 8 * kPPQ).size() == 2);
}
