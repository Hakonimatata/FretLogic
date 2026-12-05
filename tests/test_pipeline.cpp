// End-to-end: render a known guitar phrase with the built-in voice, transcribe it,
// build the tab, and measure pitch / onset / BPM / string-fret accuracy.
#include <catch_amalgamated.hpp>
#include <cmath>
#include <cstdio>

#include "analysis/pipeline.h"
#include "app/editing.h"
#include "playback/karplus.h"
#include "playback/performance.h"
#include "test_helpers.h"

using namespace fl;

namespace {

struct Phrase {
    std::vector<TabNote> tab;
    TempoMap tempo;
    std::vector<float> audio;
    int sr = 44100;
};

Phrase renderPhrase(double bpm, double leadIn) {
    Phrase ph;
    Instrument g;
    // Two bars of a first-position melody in eighths and quarters, then a repeat.
    const int seq[][3] = {{5, 3, 2}, {4, 2, 2}, {4, 0, 2}, {3, 2, 2}, {3, 0, 4}, {2, 1, 4},
                          {2, 3, 2}, {2, 1, 2}, {3, 2, 2}, {3, 0, 2}, {4, 2, 4}, {5, 3, 4}};
    Tick t = 0;
    for (int rep = 0; rep < 2; ++rep)
        for (const auto& s : seq) {
            const Tick dur = s[2] == 2 ? kPPQ / 2 : kPPQ;
            ph.tab.push_back(fltest::tabNote(g, s[0], s[1], t, dur));
            t += dur;
        }
    const double total = leadIn + static_cast<double>(t) / kPPQ * 60.0 / bpm + 2.0;
    ph.tempo = TempoMap::constant(bpm, total, leadIn);
    auto perf = tabToPerformance(ph.tab, g, ph.tempo);
    KarplusStrongGuitar voice(guitarProfiles().front(), ph.sr);
    ph.audio = renderPerformance(applyStringChoking(perf), voice, 6, total);
    return ph;
}

}  // namespace

TEST_CASE("transcription pipeline accuracy on a rendered phrase") {
    const double bpm = 100.0, leadIn = 0.6;
    Phrase ph = renderPhrase(bpm, leadIn);
    BasicPitchModel model(fltest::modelPath());
    AnalysisRequest req;
    req.mono = ph.audio;
    req.sampleRate = ph.sr;
    req.modelPath = fltest::modelPath();
    double lastProgress = 0;
    AnalysisResult res = analyzeRecording(req, model, [&](double p) {
        CHECK(p >= lastProgress);
        lastProgress = p;
    });
    CHECK(lastProgress == Catch::Approx(1.0));

    // Note-level matching: same pitch, onset within 50 ms.
    std::vector<bool> used(res.notes.size(), false);
    int hits = 0;
    double onsetErr = 0;
    for (const TabNote& ref : ph.tab) {
        const double on = ph.tempo.ticksToSeconds(static_cast<double>(ref.startTick));
        for (size_t i = 0; i < res.notes.size(); ++i) {
            if (used[i] || res.notes[i].pitch != ref.pitch || std::abs(res.notes[i].onsetS - on) > 0.05) continue;
            used[i] = true;
            ++hits;
            onsetErr += std::abs(res.notes[i].onsetS - on);
            break;
        }
    }
    const double recall = static_cast<double>(hits) / static_cast<double>(ph.tab.size());
    const double precision = res.notes.empty() ? 0 : static_cast<double>(hits) / static_cast<double>(res.notes.size());
    std::printf("[pipeline] notes ref=%zu detected=%zu recall=%.2f precision=%.2f mean onset err=%.1f ms bpm=%.1f (notes %.1f)\n",
                ph.tab.size(), res.notes.size(), recall, precision, hits ? 1000 * onsetErr / hits : 0.0, res.tempo.bpm,
                res.tempoFromNotes);
    CHECK(recall >= 0.9);
    CHECK(precision >= 0.85);
    CHECK(onsetErr / std::max(1, hits) < 0.025);

    // Build the tab like the application does.
    Project p;
    p.settings.grid = Subdivision::Eighth;
    applyAnalysis(p, res, static_cast<double>(ph.audio.size()) / ph.sr);
    const double gotBpm = p.tempoMap.averageBpm();
    std::printf("[pipeline] chosen tempo %.2f BPM, downbeat %.3f s\n", gotBpm, p.tempoMap.firstBeat());
    CHECK(gotBpm == Catch::Approx(bpm).epsilon(0.03));
    CHECK(std::abs(p.tempoMap.firstBeat() - leadIn) < 0.06);

    // Rhythm + string/fret agreement with the reference tab.
    int timingOk = 0, posOk = 0, compared = 0;
    for (const TabNote& ref : ph.tab) {
        for (const TabNote& n : p.notes) {
            if (n.pitch != ref.pitch || n.startTick != ref.startTick) continue;
            ++timingOk;
            ++compared;
            if (n.position == ref.position) ++posOk;
            break;
        }
    }
    std::printf("[pipeline] tab notes=%zu, rhythm correct=%d/%zu, same string/fret as reference=%d/%d\n", p.notes.size(),
                timingOk, ph.tab.size(), posOk, compared);
    CHECK(timingOk >= static_cast<int>(0.85 * static_cast<double>(ph.tab.size())));
    CHECK(posOk >= static_cast<int>(0.85 * compared));
    for (const TabNote& n : p.notes) CHECK(p.instrument.pitchAt(n.position) == n.pitch);
}

TEST_CASE("section re-analysis keeps user edits outside and inside the range") {
    Phrase ph = renderPhrase(100.0, 0.6);
    BasicPitchModel model(fltest::modelPath());
    AnalysisRequest req;
    req.mono = ph.audio;
    req.sampleRate = ph.sr;
    Project p;
    const double dur = static_cast<double>(ph.audio.size()) / ph.sr;
    applyAnalysis(p, analyzeRecording(req, model), dur);
    const size_t before = p.notes.size();
    REQUIRE(before > 10);
    // User edits a note in the section, then re-analyses the section.
    const std::string edited = p.notes[3].id;
    const auto alt = p.notes[3].position.string < 6 ? p.notes[3].position.string + 1 : p.notes[3].position.string - 1;
    try {
        moveToAdjacentString(p, edited, alt > p.notes[3].position.string ? 1 : -1);
    } catch (const EditError&) {
        setLocked(p, {edited}, true);
        findNote(p, edited)->source = NoteSource::Edited;
    }
    req.range = std::make_pair(1.5, 4.0);
    AnalysisResult part = analyzeRecording(req, model);
    for (const auto& n : part.notes) {
        CHECK(n.onsetS >= 1.5 - 0.05);
        CHECK(n.onsetS <= 4.0);
    }
    applyAnalysis(p, part, dur);
    CHECK(findNote(p, edited) != nullptr);
    CHECK(p.analysis.range.has_value());
    CHECK(std::abs(static_cast<double>(p.notes.size()) - static_cast<double>(before)) <= 3);
}
