// Round 11 (Description.md "Runde 11"): timeline lanes as channels (volume, mute, reference
// only), analysis of one clip or lane, and notes that remember the lane they came from.
#include <catch_amalgamated.hpp>

#include <algorithm>

#include "app/clips.h"
#include "app/editing.h"
#include "audio/clip_mix.h"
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

AudioTake take(const std::string& id, double seconds) {
    AudioTake t;
    t.id = id;
    t.ref.path = id + ".wav";
    t.ref.sampleRate = 1000;
    t.ref.channels = 1;
    t.ref.durationS = seconds;
    return t;
}

std::shared_ptr<const AudioData> constant(float v, double seconds) {
    auto a = std::make_shared<AudioData>();
    a->sampleRate = 1000;
    a->channels = 1;
    a->interleaved.assign(static_cast<size_t>(seconds * 1000), v);
    return a;
}

DetectedNote detected(const std::string& id, double on, int pitch) {
    DetectedNote d;
    d.id = id;
    d.onsetS = on;
    d.offsetS = on + 0.4;
    d.pitch = pitch;
    d.confidence = 0.9;
    d.amplitude = 0.7;
    d.onsetStrength = 0.9;
    return d;
}

AnalysisResult result(std::vector<DetectedNote> notes, double from, double to) {
    AnalysisResult r;
    r.notes = std::move(notes);
    r.tempo.bpm = 120;
    r.tempo.confidence = 0.8;
    for (double t = 0; t < 20; t += 0.5) r.tempo.beatTimes.push_back(t);
    r.analysedStartS = from;
    r.analysedEndS = to;
    return r;
}

int countLane(const Project& p, int lane) {
    return static_cast<int>(std::count_if(p.notes.begin(), p.notes.end(), [&](const TabNote& n) { return n.sourceLane == lane; }));
}

}  // namespace

TEST_CASE("lane settings default, trim and survive the project file") {
    Project p = withRecording(10);
    CHECK(laneSettings(p, 3) == LaneSettings{});
    CHECK(laneName(p, 0) == "Recording");
    CHECK(laneName(p, 2) == "Lane 3");
    LaneSettings s;
    s.gain = 0.5;
    s.reference = true;
    s.name = "Backing";
    setLaneSettings(p, 2, s);
    REQUIRE(p.lanes.size() == 3);
    CHECK(laneName(p, 2) == "Backing");
    // Back to defaults: the list shrinks again (no noise in the file).
    setLaneSettings(p, 2, LaneSettings{});
    CHECK(p.lanes.empty());

    setLaneSettings(p, 1, s);
    TabNote n;
    n.id = "n1";
    n.pitch = 45;
    n.sourceLane = 1;
    n.position = {5, 0};
    n.durationTicks = 480;
    p.notes.push_back(n);
    const Project back = projectFromJson(projectToJson(p), kProjectFormatVersion);
    REQUIRE(back.lanes.size() == 2);
    CHECK(back.lanes[1] == s);
    REQUIRE(back.notes.size() == 1);
    CHECK(back.notes[0].sourceLane == 1);
    // Old files without the fields: no lanes, notes from no lane.
    Project plain = withRecording(10);
    plain.notes.push_back(TabNote{});
    plain.notes.back().id = "x";
    plain.notes.back().durationTicks = 480;
    plain.notes.back().pitch = 64;  // string 1, open
    const Project plainBack = projectFromJson(projectToJson(plain), kProjectFormatVersion);
    CHECK(plainBack.lanes.empty());
    CHECK(plainBack.notes[0].sourceLane == -1);
}

TEST_CASE("audible clips apply lane volume and mute; the mix follows") {
    Project p = withRecording(4);
    const std::string clip = addTakeClip(p, take("t1", 2), 1.0, TakeMode::Layer);
    const int lane = findClip(p, clip)->lane;
    REQUIRE(lane == 1);
    std::map<std::string, std::shared_ptr<const AudioData>> sources{{"", constant(0.1f, 4)}, {"t1", constant(0.2f, 2)}};

    LaneSettings s;
    s.gain = 0.5;
    setLaneSettings(p, lane, s);
    AudioData mix = mixClips(audibleClips(p), sources, 1000, 1);
    CHECK(mix.interleaved[1500] == Approx(0.1f + 0.5f * 0.2f));
    s.muted = true;
    setLaneSettings(p, lane, s);
    mix = mixClips(audibleClips(p), sources, 1000, 1);
    CHECK(mix.interleaved[1500] == Approx(0.1f));
    // Lane 0 at -6 dB with nothing edited: the implicit clip follows too.
    Project q = withRecording(4);
    LaneSettings half;
    half.gain = 0.5;
    setLaneSettings(q, 0, half);
    REQUIRE(audibleClips(q).size() == 1);
    CHECK(audibleClips(q)[0].gain == Approx(0.5));
}

TEST_CASE("analysis scopes: the mix skips reference and muted lanes; a lane or clip is heard alone") {
    Project p = withRecording(10);
    const std::string ref = addTakeClip(p, take("ref", 6), 2.0, TakeMode::Layer);
    const int refLane = findClip(p, ref)->lane;
    const std::string other = addTakeClip(p, take("gtr", 3), 12.0, TakeMode::Layer);
    const int gtrLane = findClip(p, other)->lane;
    LaneSettings r;
    r.reference = true;
    r.gain = 0.25;
    setLaneSettings(p, refLane, r);

    AnalysisScope mix;
    auto clips = scopeClips(p, mix);
    CHECK(std::none_of(clips.begin(), clips.end(), [&](const AudioClip& c) { return c.lane == refLane; }));
    CHECK(clips.size() == 2);
    CHECK(scopeLane(p, mix) == -1);  // two lanes: the notes belong to no single lane
    CHECK(scopeSpan(p, mix)->second == Approx(15.0));

    AnalysisScope lane;
    lane.kind = AnalysisScope::Kind::Lane;
    lane.lane = refLane;
    clips = scopeClips(p, lane);
    REQUIRE(clips.size() == 1);
    CHECK(clips[0].gain == Approx(1.0));  // asked for exactly that audio: full volume
    CHECK(scopeLane(p, lane) == refLane);
    CHECK(scopeSpan(p, lane)->first == Approx(2.0));
    CHECK(scopeSpan(p, lane)->second == Approx(8.0));

    // A split clip: only the part you cut out.
    REQUIRE(splitClip(p, other, 13.0));
    AnalysisScope one;
    one.kind = AnalysisScope::Kind::Clip;
    one.clip = other;
    CHECK(scopeSpan(p, one)->first == Approx(12.0));
    CHECK(scopeSpan(p, one)->second == Approx(13.0));
    CHECK(scopeLane(p, one) == gtrLane);

    // A muted clip is never analysed; a muted lane is, when you pick it.
    setClipMuted(p, ref, true);
    CHECK_FALSE(scopeSpan(p, lane).has_value());
}

TEST_CASE("analysing a lane replaces only that lane's notes and keeps the tempo") {
    Project p = withRecording(20);
    applyAnalysis(p, result({detected("a1", 1.0, 52), detected("a2", 3.0, 55), detected("a3", 9.0, 57)}, 0, 20), 20);
    REQUIRE(p.notes.size() == 3);
    CHECK(countLane(p, -1) == 3);
    const TempoMap tempo = p.tempoMap;

    // Lane 2 over 0–10 s: its notes are added and tagged; the mix notes stay.
    applyAnalysis(p, result({detected("b1", 2.0, 64), detected("b2", 4.0, 67)}, 0, 10), 20, 2, true);
    CHECK(countLane(p, 2) == 2);
    CHECK(countLane(p, -1) == 3);
    CHECK(p.tempoMap.averageBpm() == Approx(tempo.averageBpm()));
    CHECK(std::any_of(p.detectedNotes.begin(), p.detectedNotes.end(), [](const DetectedNote& d) { return d.id == "a1"; }));

    // Again: lane 2's notes are replaced, not doubled.
    applyAnalysis(p, result({detected("c1", 2.5, 62)}, 0, 10), 20, 2, true);
    CHECK(countLane(p, 2) == 1);
    CHECK(countLane(p, -1) == 3);
    CHECK_FALSE(std::any_of(p.detectedNotes.begin(), p.detectedNotes.end(), [](const DetectedNote& d) { return d.id == "b1"; }));

    // The whole mix again with lane 2 as a reference keeps lane 2's notes ...
    LaneSettings r;
    r.reference = true;
    setLaneSettings(p, 2, r);
    applyAnalysis(p, result({detected("d1", 1.0, 52)}, 0, 20), 20);
    CHECK(countLane(p, 2) == 1);
    CHECK(countLane(p, -1) == 1);
    // ... and without it, the mix replaces them (that lane was listened to).
    setLaneSettings(p, 2, LaneSettings{});
    applyAnalysis(p, result({detected("e1", 1.0, 52)}, 0, 20), 20);
    CHECK(countLane(p, 2) == 0);
    // Edited notes always stay.
}
