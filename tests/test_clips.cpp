// Audio clips and lanes on the timeline (app/clips.h, audio/clip_mix.h).
#include <catch_amalgamated.hpp>

#include "app/clips.h"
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
    t.ref.sampleRate = 2000;
    t.ref.channels = 1;
    t.ref.durationS = seconds;
    return t;
}

std::shared_ptr<const AudioData> constant(float v, double seconds, int rate) {
    auto a = std::make_shared<AudioData>();
    a->sampleRate = rate;
    a->channels = 1;
    a->interleaved.assign(static_cast<size_t>(seconds * rate), v);
    return a;
}

float at(const AudioData& a, double t) { return a.interleaved[static_cast<size_t>(t * a.sampleRate)]; }

}  // namespace

TEST_CASE("a project starts with one implicit clip: the whole recording") {
    Project p = withRecording(10);
    CHECK(clipsAreImplicit(p));
    const auto c = effectiveClips(p);
    REQUIRE(c.size() == 1);
    CHECK(c[0].startS == 0);
    CHECK(c[0].lengthS == 10);
    CHECK(c[0].take.empty());
    CHECK(laneCount(p) == 1);
    CHECK(clipAt(p, 5.0, 0).has_value());
    CHECK_FALSE(clipAt(p, 5.0, 1).has_value());
    CHECK(effectiveClips(Project{}).empty());
}

TEST_CASE("split, cut, trim, move and delete clips") {
    Project p = withRecording(10);
    SECTION("split") {
        const auto right = splitClip(p, "main", 4.0);
        REQUIRE(right);
        CHECK_FALSE(clipsAreImplicit(p));
        REQUIRE(p.clips.size() == 2);
        const AudioClip* r = findClip(p, *right);
        REQUIRE(r);
        CHECK(r->startS == 4.0);
        CHECK(r->sourceStartS == 4.0);
        CHECK(r->lengthS == Approx(6.0));
        CHECK(findClip(p, "main")->lengthS == Approx(4.0));
        CHECK_FALSE(splitClip(p, "main", 0.001));  // too close to the edge
    }
    SECTION("cut a range out of the middle") {
        CHECK(cutRange(p, 3.0, 5.0) == 1);
        REQUIRE(p.clips.size() == 2);
        const AudioClip& a = p.clips[0];
        const AudioClip& b = p.clips[1];
        CHECK(a.endS() == Approx(3.0));
        CHECK(b.startS == Approx(5.0));
        CHECK(b.sourceStartS == Approx(5.0));
        CHECK(b.endS() == Approx(10.0));
        CHECK(a.id != b.id);
    }
    SECTION("trim stays inside the source") {
        splitClip(p, "main", 4.0);
        CHECK(trimClip(p, "main", -2.0, 3.0));  // cannot start before the source does
        CHECK(findClip(p, "main")->startS == 0.0);
        CHECK(findClip(p, "main")->lengthS == Approx(3.0));
        const std::string right = p.clips[1].id;
        // The right part grows back to 10 s, and on the left until it meets "main" at 3 s
        // (clips never overlap on a lane; the source alone would allow 0 s).
        CHECK(trimClip(p, right, 0.0, 20.0));
        CHECK(findClip(p, right)->startS == Approx(3.0));
        CHECK(findClip(p, right)->sourceStartS == Approx(3.0));
        CHECK(findClip(p, right)->endS() == Approx(10.0));
    }
    SECTION("move to another lane; delete everything stays deleted") {
        CHECK(moveClip(p, "main", -3.0, 2));
        CHECK(findClip(p, "main")->startS == 0.0);
        CHECK(laneCount(p) == 3);
        CHECK(removeClip(p, "main"));
        CHECK(effectiveClips(p).empty());  // not the implicit clip again
        CHECK(laneCount(p) == 1);
    }
    SECTION("mute and gain") {
        CHECK(setClipMuted(p, "main", true));
        CHECK_FALSE(setClipMuted(p, "main", true));
        CHECK(setClipGain(p, "main", 30.0));  // capped at +24 dB
        CHECK(findClip(p, "main")->gain == 16.0);
    }
}

TEST_CASE("a recorded take as a layer or over the recording") {
    SECTION("layer: a new lane, the recording untouched") {
        Project p = withRecording(10);
        const std::string id = addTakeClip(p, take("t1", 2.0), 3.0, TakeMode::Layer);
        const AudioClip* c = findClip(p, id);
        REQUIRE(c);
        CHECK(c->lane == 1);
        CHECK(c->startS == 3.0);
        CHECK(c->lengthS == 2.0);
        CHECK(p.takes.size() == 1);
        CHECK(findClip(p, "main")->lengthS == 10.0);
        const std::string second = addTakeClip(p, take("t2", 1.0), 0.0, TakeMode::Layer);
        CHECK(findClip(p, second)->lane == 2);
    }
    SECTION("overwrite: replaces lane 0 in the take's range") {
        Project p = withRecording(10);
        const std::string id = addTakeClip(p, take("t1", 2.0), 3.0, TakeMode::Overwrite);
        CHECK(findClip(p, id)->lane == 0);
        double covered = 0;
        for (const AudioClip& c : p.clips)
            if (c.take.empty()) {
                CHECK((c.endS() <= 3.0 + 1e-9 || c.startS >= 5.0 - 1e-9));
                covered += c.lengthS;
            }
        CHECK(covered == Approx(8.0));
    }
}

TEST_CASE("clips are mixed: layers add, muted clips and cut ranges are silent") {
    Project p = withRecording(1.0);
    std::map<std::string, std::shared_ptr<const AudioData>> sources{{"", constant(0.5f, 1.0, 1000)},
                                                                    {"t1", constant(0.25f, 0.4, 2000)}};
    addTakeClip(p, take("t1", 0.4), 0.5, TakeMode::Layer);
    const AudioData mix = mixClips(effectiveClips(p), sources, 1000, 1);
    CHECK(mix.durationS() == Approx(1.0).margin(0.002));
    CHECK(at(mix, 0.2) == Approx(0.5f));
    CHECK(at(mix, 0.7) == Approx(0.75f).margin(0.01));  // the take was resampled from 2 kHz
    // Muted take
    for (AudioClip& c : p.clips)
        if (!c.take.empty()) c.muted = true;
    CHECK(at(mixClips(p.clips, sources, 1000, 1), 0.7) == Approx(0.5f));
    // A cut leaves silence, with short fades at its edges
    cutRange(p, 0.2, 0.4);
    const AudioData cut = mixClips(p.clips, sources, 1000, 1);
    CHECK(at(cut, 0.3) == 0.f);
    CHECK(at(cut, 0.1) == Approx(0.5f));
    CHECK(at(cut, 0.199) < 0.5f);  // faded out
    // Stereo output from a mono source: both channels
    const AudioData st = mixClips(p.clips, sources, 1000, 2);
    CHECK(st.channels == 2);
    CHECK(st.interleaved[200] == Approx(0.5f));
    CHECK(st.interleaved[201] == Approx(0.5f));
}

TEST_CASE("takes and clips are saved in the project file") {
    Project p = withRecording(10);
    addTakeClip(p, take("t1", 2.0), 3.0, TakeMode::Layer);
    splitClip(p, "main", 4.0);
    setClipMuted(p, "main", true);
    const Project back = projectFromJson(projectToJson(p), kProjectFormatVersion);
    CHECK(back.takes == p.takes);
    CHECK(back.clips == p.clips);
    CHECK(back.clipsEdited);
    Project empty = withRecording(10);
    removeClip(empty, "main");
    const Project emptyBack = projectFromJson(projectToJson(empty), kProjectFormatVersion);
    CHECK(emptyBack.clipsEdited);
    CHECK(effectiveClips(emptyBack).empty());
    CHECK_FALSE(projectFromJson(projectToJson(withRecording(10)), kProjectFormatVersion).clipsEdited);
}

TEST_CASE("a take that began before the song starts is trimmed at 0 s") {
    Project p = withRecording(10);
    const std::string id = addTakeClip(p, take("t1", 3.0), -0.25, TakeMode::Layer);
    const AudioClip* c = findClip(p, id);
    REQUIRE(c);
    CHECK(c->startS == 0.0);
    CHECK(c->sourceStartS == Approx(0.25));
    CHECK(c->lengthS == Approx(2.75));
}

TEST_CASE("a take recorded on an armed lane replaces only that lane") {
    Project p = withRecording(10);
    const std::string layer = addTakeClip(p, take("t1", 6.0), 2.0, TakeMode::Layer);  // lane 1: 2-8 s
    REQUIRE(findClip(p, layer)->lane == 1);
    // Punch in on lane 1 from 4 s for 2 s: lane 1 keeps 2-4 and 6-8, lane 0 is untouched.
    const std::string punch = addTakeClip(p, take("t2", 2.0), 4.0, TakeMode::Overwrite, 1);
    CHECK(findClip(p, punch)->lane == 1);
    double lane0 = 0, lane1 = 0;
    for (const AudioClip& c : p.clips) {
        if (c.lane == 0) lane0 += c.lengthS;
        if (c.lane == 1 && c.id != punch) {
            lane1 += c.lengthS;
            CHECK((c.endS() <= 4.0 + 1e-9 || c.startS >= 6.0 - 1e-9));
        }
    }
    CHECK(lane0 == Approx(10.0));
    CHECK(lane1 == Approx(4.0));
    // Armed on a new lane (the lane count): the take goes there; far past it is clamped.
    const std::string fresh = addTakeClip(p, take("t3", 1.0), 0.0, TakeMode::Overwrite, laneCount(p));
    CHECK(findClip(p, fresh)->lane == 2);
    CHECK(laneCount(p) == 3);
}
