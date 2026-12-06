// Analysing a recording clip by clip (bug report 2026-12-06): one tempo and one set of bar
// lines for the whole song, whichever clip is analysed first, and notes that stay where
// they were played.

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cmath>
#include <set>

#include "app/editing.h"
#include "project/project_file.h"

using namespace fl;
using Catch::Approx;

namespace {

Project withRecording(double seconds) {
    Project p;
    AudioReference a;
    a.path = "song.wav";
    a.sampleRate = 1000;
    a.channels = 1;
    a.durationS = seconds;
    p.audio = a;
    return p;
}

// A steady fingerstyle pattern from `from` to `to`: a bass note on every bar line and a
// melody note on every other beat.
std::vector<DetectedNote> pattern(const std::string& prefix, double from, double to, double beatS) {
    std::vector<DetectedNote> out;
    int i = 0;
    for (double t = from; t < to - 1e-9; t += beatS, ++i) {
        DetectedNote d;
        d.id = prefix + std::to_string(i);
        d.onsetS = t;
        d.offsetS = t + 0.8 * beatS;
        d.pitch = i % 4 == 0 ? 40 : (i % 2 ? 64 : 67);
        d.confidence = 0.9;
        d.amplitude = i % 4 == 0 ? 0.9 : 0.5;
        d.onsetStrength = 0.9;
        out.push_back(d);
    }
    return out;
}

// What the pipeline returns for a section: notes and beats in recording time.
AnalysisResult section(std::vector<DetectedNote> notes, double from, double to, double beatS) {
    AnalysisResult r;
    r.notes = std::move(notes);
    r.tempo.bpm = 60.0 / beatS;
    r.tempo.confidence = 0.8;
    for (double t = from; t < to; t += beatS) r.tempo.beatTimes.push_back(t);
    r.analysedStartS = from;
    r.analysedEndS = to;
    return r;
}

// Ticks of one 0.5 s pulse: the meter may call the pattern 120 BPM or 60 BPM in eighths.
Tick pulseTicks(const TempoMap& m) { return m.averageBpm() > 90 ? kPPQ : kPPQ / 2; }

double longestBeat(const TempoMap& m, double untilS) {
    double longest = 0;
    const auto& b = m.beatTimes();
    for (size_t i = 1; i < b.size() && b[i - 1] < untilS; ++i) longest = std::max(longest, b[i] - b[i - 1]);
    return longest;
}

// Every note sits on the grid position nearest to where it was played (half a 1/16 at most).
void checkTiming(const Project& p, double beatS) {
    for (const TabNote& n : p.notes) {
        INFO("note at " << n.onsetS << " s");
        CHECK(std::abs(p.tempoMap.ticksToSeconds(static_cast<double>(n.startTick)) - n.onsetS) <= beatS / 8 + 0.01);
    }
}

}  // namespace

TEST_CASE("a clip analysed first gives a tempo for the whole recording, not one long first beat") {
    Project p = withRecording(40);
    applyAnalysis(p, section(pattern("b", 20.0, 30.0, 0.5), 20.0, 30.0, 0.5), 40, 0, true);
    REQUIRE(p.notes.size() == 20);
    CHECK(p.analysis.tempoFromSections);
    CHECK(longestBeat(p.tempoMap, 40) < 1.05);
    const double bpm = p.tempoMap.averageBpm();
    CHECK((bpm == Approx(120).epsilon(0.05) || bpm == Approx(60).epsilon(0.05)));
    checkTiming(p, 0.5);
    // The notes are on the pulse.
    for (const TabNote& n : p.notes) CHECK(n.startTick % pulseTicks(p.tempoMap) == 0);
}

TEST_CASE("the next clip tracks the tempo again from every section; earlier notes follow") {
    Project p = withRecording(40);
    // The later clip first, then the start of the song a fifth of a beat out of phase with
    // where the first clip's beats would have continued (the player sped up and slowed down
    // in between, in the part nobody analysed).
    applyAnalysis(p, section(pattern("b", 20.0, 30.0, 0.5), 20.0, 30.0, 0.5), 40, 0, true);
    applyAnalysis(p, section(pattern("a", 0.1, 10.1, 0.5), 0.0, 10.15, 0.5), 40, 0, true);
    REQUIRE(p.notes.size() == 40);
    CHECK(p.analysis.tempoFromSections);
    CHECK(longestBeat(p.tempoMap, 40) < 1.05);
    checkTiming(p, 0.5);
    // Both sections on the beat, and no two notes of the start squeezed onto one position.
    std::set<Tick> ticks;
    for (const TabNote& n : p.notes) {
        INFO("note at " << n.onsetS << " s");
        CHECK(n.startTick % pulseTicks(p.tempoMap) == 0);
        ticks.insert(n.startTick);
    }
    CHECK(ticks.size() == p.notes.size());
    // Bar 1 is at the first note of the song.
    CHECK(p.tempoMap.firstBeat() == Approx(0.1).margin(0.03));
}

TEST_CASE("a tempo from the whole recording or from the user is kept by a clip analysis") {
    Project p = withRecording(40);
    applyAnalysis(p, section(pattern("w", 0.0, 40.0, 0.5), 0.0, 40.0, 0.5), 40);
    CHECK_FALSE(p.analysis.tempoFromSections);
    const TempoMap whole = p.tempoMap;
    applyAnalysis(p, section(pattern("c", 10.05, 14.05, 0.52), 10.0, 14.0, 0.52), 40, 0, true);
    CHECK(p.tempoMap == whole);

    Project q = withRecording(40);
    applyAnalysis(q, section(pattern("b", 20.0, 30.0, 0.5), 20.0, 30.0, 0.5), 40, 0, true);
    setTempo(q, 100, 40);
    CHECK_FALSE(q.analysis.tempoFromSections);
    applyAnalysis(q, section(pattern("a", 0.1, 10.1, 0.5), 0.0, 10.15, 0.5), 40, 0, true);
    CHECK(q.tempoMap.averageBpm() == Approx(100).epsilon(0.001));
    checkTiming(q, 0.6);
}

TEST_CASE("the whole recording after clips: the tempo is the whole recording's again") {
    Project p = withRecording(40);
    applyAnalysis(p, section(pattern("b", 20.0, 30.0, 0.5), 20.0, 30.0, 0.5), 40, 0, true);
    applyAnalysis(p, section(pattern("w", 0.0, 40.0, 0.5), 0.0, 40.0, 0.5), 40);
    CHECK_FALSE(p.analysis.tempoFromSections);
    CHECK(longestBeat(p.tempoMap, 40) < 1.05);
}

TEST_CASE("bar 1 moved long before the first tracked beat gets even beats in between") {
    Project p = withRecording(40);
    std::vector<double> beats;
    for (int i = 0; i < 40; ++i) beats.push_back(17.9 + 0.46 * i + (i % 2 ? 0.01 : 0.0));
    p.tempoMap = TempoMap(beats);
    p.analysis.trackedBeats = beats;
    p.tempoFromAnalysis = true;
    setDownbeat(p, 0.0, 40);
    CHECK(p.tempoMap.firstBeat() == Approx(0.0));
    CHECK(longestBeat(p.tempoMap, 40) < 0.7);
}

TEST_CASE("the section flag survives the project file; old files infer it from the range") {
    Project p = withRecording(40);
    applyAnalysis(p, section(pattern("b", 20.0, 30.0, 0.5), 20.0, 30.0, 0.5), 40, 0, true);
    REQUIRE(p.analysis.tempoFromSections);
    CHECK(projectFromJson(projectToJson(p), kProjectFormatVersion).analysis.tempoFromSections);

    std::string old = projectToJson(p);
    const std::string key = "\"tempoFromSections\": true,";
    const auto at = old.find(key);
    REQUIRE(at != std::string::npos);
    old.erase(at, key.size());
    CHECK(projectFromJson(old, kProjectFormatVersion).analysis.tempoFromSections);  // range = a section

    Project w = withRecording(40);
    applyAnalysis(w, section(pattern("w", 0.0, 40.0, 0.5), 0.0, 40.0, 0.5), 40);
    CHECK_FALSE(projectFromJson(projectToJson(w), kProjectFormatVersion).analysis.tempoFromSections);
}
