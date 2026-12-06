#include <catch_amalgamated.hpp>

#include "playback/transport.h"

using namespace fl;

namespace {
std::shared_ptr<const TrackBuffer> ramp(size_t frames, float scale = 1.f) {
    auto b = std::make_shared<TrackBuffer>();
    b->channels = 1;
    b->samples.resize(frames);
    for (size_t i = 0; i < frames; ++i) b->samples[i] = scale * static_cast<float>(i);
    return b;
}
}  // namespace

TEST_CASE("transport mixes, mutes and solos") {
    Transport t(1000, 2);
    t.setTrack(track::kOriginal, ramp(100));
    t.setTrack(track::kTab, ramp(50, 10.f));
    CHECK(t.lengthFrames() == 100);
    std::vector<float> out(2 * 10);
    t.render(out.data(), 10);  // not playing -> silence
    CHECK(out[2] == 0.f);
    t.play();
    t.render(out.data(), 10);
    CHECK(out[2 * 3] == 3.f + 30.f);
    CHECK(out[2 * 3 + 1] == 3.f + 30.f);  // mono -> both channels
    CHECK(t.position() == 10);
    t.setMuted(track::kTab, true);
    t.render(out.data(), 10);
    CHECK(out[0] == 10.f);
    t.setMuted(track::kTab, false);
    t.setSoloed(track::kTab, true);
    t.render(out.data(), 10);
    CHECK(out[0] == 200.f);
    t.setSoloed(track::kTab, false);
    t.setGain(track::kOriginal, 0.5f);
    t.render(out.data(), 1);
    CHECK(out[0] == 15.f + 300.f);
}

TEST_CASE("transport stops at the end, seeks and loops") {
    Transport t(1000, 1);
    t.setTrack(track::kOriginal, ramp(100));
    t.setTrack(track::kMetronome, ramp(1000));
    CHECK(t.lengthFrames() == 100);  // metronome does not extend the length
    std::vector<float> out(64);
    t.seek(90);
    t.play();
    t.render(out.data(), 64);
    CHECK_FALSE(t.playing());
    CHECK(out[9] == 99.f + 99.f);
    CHECK(out[10] == 0.f);

    t.setLoop(20, 30);
    t.setLoopEnabled(true);
    t.play();  // outside the loop -> jumps to its start
    CHECK(t.position() == 20);
    t.render(out.data(), 25);
    CHECK(out[0] == 40.f);
    CHECK(out[9] == 58.f);
    CHECK(out[10] == 40.f);  // wrapped
    CHECK(t.position() == 25);
    t.stop();
    CHECK(t.position() == 20);
    t.setLoopEnabled(false);
    t.stop();
    CHECK(t.position() == 0);
    t.seek(-5);
    CHECK(t.position() == 0);
    t.seek(1000000);
    CHECK(t.position() == 100);
    t.setLengthOverride(500);
    CHECK(t.lengthFrames() == 500);
}

TEST_CASE("a recording plays a count-in first and runs past the end") {
    Transport t(1000, 1);
    t.setTrack(track::kOriginal, ramp(100));
    t.seek(40);
    auto clicks = std::make_shared<TrackBuffer>();
    clicks->channels = 1;
    clicks->samples.assign(30, 0.25f);
    t.setFreeRun(true);
    t.playWithCountIn(clicks);
    CHECK(t.countingIn());
    std::vector<float> out(50);
    t.render(out.data(), 20);  // all count-in: the song waits at 40
    CHECK(out[0] == 0.25f);
    CHECK(t.position() == 40);
    t.render(out.data(), 20);  // 10 more clicks, then the song from 40 in the same buffer
    CHECK(out[9] == 0.25f);
    CHECK(out[10] == 40.f);
    CHECK_FALSE(t.countingIn());
    CHECK(t.position() == 50);
    t.render(out.data(), 50);  // free run: on past the end (100) with silence
    t.render(out.data(), 50);
    CHECK(t.playing());
    CHECK(t.position() == 150);
    CHECK(out[49] == 0.f);
    t.pause();
    t.setFreeRun(false);
    t.seek(1000000);
    CHECK(t.position() == 100);  // clamped again
}

TEST_CASE("removing a track keeps its volume, mute and solo") {
    Transport t(1000, 1);
    t.setTrack(track::kOriginal, ramp(10));
    t.setGain(track::kOriginal, 0.5f);
    t.setMuted(track::kTab, true);
    t.removeTrack(track::kOriginal);  // a new project: the recording goes, the fader stays
    CHECK_FALSE(t.hasTrack(track::kOriginal));
    t.setTrack(track::kOriginal, ramp(10));
    t.setTrack(track::kTab, ramp(10));
    t.play();
    std::vector<float> out(4);
    t.render(out.data(), 4);
    CHECK(out[2] == 1.f);  // 2 * 0.5, the tab still muted
}
