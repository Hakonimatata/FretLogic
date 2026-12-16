// Round 21: a take recorded round a loop (one clip per pass) and warp markers that fix the
// timing of a take (app/clips.h addLoopTakeClips, core/warp.h, app/warp.h, audio/clip_mix.h).

#include <catch_amalgamated.hpp>

#include <cmath>

#include "app/clips.h"
#include "app/editing.h"
#include "app/warp.h"
#include "audio/clip_mix.h"
#include "core/warp.h"
#include "playback/transport.h"
#include "project/project_file.h"

using namespace fl;
using Catch::Approx;

namespace {

AudioTake take(const std::string& id, double seconds) {
    AudioTake t;
    t.id = id;
    t.ref.path = id + ".wav";
    t.ref.sampleRate = 8000;
    t.ref.channels = 1;
    t.ref.durationS = seconds;
    return t;
}

Project withClip(double lengthS) {
    Project p;
    p.tempoMap = TempoMap::constant(120, 30);
    addTakeClip(p, take("t", lengthS), 0.0, TakeMode::Overwrite, 0);
    return p;
}

const AudioClip& only(const Project& p) { return p.clips.front(); }

// 8 kHz mono: a short 1 kHz burst at each of `times`.
std::shared_ptr<const AudioData> bursts(double lengthS, std::initializer_list<double> times) {
    auto a = std::make_shared<AudioData>();
    a->sampleRate = 8000;
    a->channels = 1;
    a->interleaved.assign(static_cast<size_t>(lengthS * 8000), 0.f);
    for (double t : times)
        for (int i = 0; i < 160; ++i) {  // 20 ms
            const size_t at = static_cast<size_t>(t * 8000) + static_cast<size_t>(i);
            if (at < a->interleaved.size())
                a->interleaved[at] = 0.8f * static_cast<float>(std::sin(2 * 3.14159265358979 * 1000.0 * i / 8000.0));
        }
    return a;
}

// Where the loudest 20 ms of the mix around `near` starts (seconds).
double burstNear(const AudioData& mix, double near) {
    const int rate = mix.sampleRate;
    const long from = static_cast<long>((near - 0.4) * rate), to = static_cast<long>((near + 0.4) * rate);
    double best = -1;
    long bestAt = from;
    for (long s = std::max(0L, from); s + 160 < std::min<long>(to, static_cast<long>(mix.frames())); s += 4) {
        double e = 0;
        for (long i = 0; i < 160; i += 2) e += mix.interleaved[static_cast<size_t>(s + i)] * mix.interleaved[static_cast<size_t>(s + i)];
        if (e > best) {
            best = e;
            bestAt = s;
        }
    }
    return static_cast<double>(bestAt) / rate;
}

}  // namespace

TEST_CASE("loop takes: one clip per pass, each later pass on its own lane", "[round21]") {
    Project p;
    const auto ids = addLoopTakeClips(p, take("t", 10.5), 2.0, 4.0, 0);
    REQUIRE(ids.size() == 3);  // 4 + 4 + 2.5 s (the part is long enough to keep)
    const AudioClip* a = findClip(p, ids[0]);
    const AudioClip* b = findClip(p, ids[1]);
    const AudioClip* c = findClip(p, ids[2]);
    REQUIRE((a && b && c));
    CHECK(a->lane == 0);
    CHECK(b->lane == 1);
    CHECK(c->lane == 2);
    for (const AudioClip* x : {a, b, c}) CHECK(x->startS == Approx(2.0));  // all at the loop's start
    CHECK(a->sourceStartS == Approx(0.0));
    CHECK(b->sourceStartS == Approx(4.0));
    CHECK(c->sourceStartS == Approx(8.0));
    CHECK(a->lengthS == Approx(4.0));
    CHECK(c->lengthS == Approx(2.5));
    // The last full pass is heard; the others are muted to compare.
    CHECK(a->muted);
    CHECK_FALSE(b->muted);
    CHECK(c->muted);
    CHECK(laneName(p, 1) == "Pass 2");
    CHECK(laneName(p, 2) == "Pass 3");
    CHECK(p.takes.size() == 1);  // one recording, several clips of it
}

TEST_CASE("loop takes: a short last part is dropped, one pass is just a take", "[round21]") {
    Project p;
    auto ids = addLoopTakeClips(p, take("t", 8.5), 0.0, 4.0, 0);
    REQUIRE(ids.size() == 2);
    CHECK_FALSE(findClip(p, ids[1])->muted);
    CHECK(findClip(p, ids[0])->muted);

    Project q;
    ids = addLoopTakeClips(q, take("t", 3.0), 0.0, 4.0, 1);  // stopped in the first pass
    REQUIRE(ids.size() == 1);
    CHECK(findClip(q, ids[0])->lane == 1);
    CHECK_FALSE(findClip(q, ids[0])->muted);
    CHECK(findClip(q, ids[0])->lengthS == Approx(3.0));
}

TEST_CASE("warp: a marker moved between two others squeezes one side and stretches the other", "[round21]") {
    Project p = withClip(10.0);
    const std::string id = only(p).id;
    REQUIRE(addWarpMarker(p, id, 2.0) == 0);
    REQUIRE(addWarpMarker(p, id, 6.0) == 1);
    REQUIRE(addWarpMarker(p, id, 4.0) == 1);  // kept in time order
    CHECK(only(p).warp.size() == 3);
    // Adding moves nothing.
    for (double t : {1.0, 3.0, 5.0, 8.0}) CHECK(sourceAt(only(p), t) == Approx(t));
    REQUIRE(moveWarpMarker(p, id, 1, 5.0));
    const AudioClip& c = only(p);
    CHECK(sourceAt(c, 5.0) == Approx(4.0));   // the marked audio now plays at 5 s
    CHECK(sourceAt(c, 3.5) == Approx(3.0));   // 2..5 s plays 2..4 s: slower
    CHECK(sourceAt(c, 5.5) == Approx(5.0));   // 5..6 s plays 4..6 s: faster
    CHECK(sourceAt(c, 1.0) == Approx(1.0));   // outside the outer markers: as recorded
    CHECK(sourceAt(c, 8.0) == Approx(8.0));
    for (double t : {0.5, 2.7, 4.9, 5.2, 9.0}) CHECK(timelineAt(c, sourceAt(c, t)) == Approx(t));
    const auto segs = warpSegments(c);
    REQUIRE(segs.size() == 4);
    CHECK(segs[1].speed() == Approx(2.0 / 3.0));
    CHECK(segs[2].speed() == Approx(2.0));
}

TEST_CASE("warp: a marker stays between its neighbours and within 4x speed", "[round21]") {
    Project p = withClip(10.0);
    const std::string id = only(p).id;
    addWarpMarker(p, id, 2.0);
    addWarpMarker(p, id, 4.0);
    addWarpMarker(p, id, 6.0);
    CHECK_FALSE(addWarpMarker(p, id, 4.01).has_value());  // too near another one
    moveWarpMarker(p, id, 1, 2.1);  // 2 s of audio in 0.1 s: at most 4x
    CHECK(only(p).warp[1].timeS == Approx(2.5));
    moveWarpMarker(p, id, 1, 9.0);  // not past the next marker (and 2 s in at most 4x: fine)
    CHECK(only(p).warp[1].timeS == Approx(5.5));  // 6 - 2/4
    const auto [lo, hi] = warpMarkerRoom(only(p), 1);
    CHECK(lo == Approx(2.5));
    CHECK(hi == Approx(5.5));
    // The last marker: the audio after it shifts (it plays at its own speed).
    moveWarpMarker(p, id, 2, 6.5);
    CHECK(sourceAt(only(p), 8.0) == Approx(7.5));
    CHECK(removeWarpMarker(p, id, 1));
    CHECK(only(p).warp.size() == 2);
    CHECK(clearWarp(p, id));
    CHECK(only(p).warp.empty());
    CHECK_FALSE(clearWarp(p, id));
}

TEST_CASE("warp: splitting, trimming and cutting a warped clip keeps the map", "[round21]") {
    Project p = withClip(10.0);
    const std::string id = only(p).id;
    addWarpMarker(p, id, 2.0);
    addWarpMarker(p, id, 4.0);
    addWarpMarker(p, id, 6.0);
    moveWarpMarker(p, id, 1, 5.0);
    const AudioClip whole = only(p);
    auto same = [&](const Project& q) {
        for (const AudioClip& c : q.clips)
            for (double t = c.startS + 0.01; t < c.endS(); t += 0.37) CHECK(sourceAt(c, t) == Approx(sourceAt(whole, t)));
    };
    Project s = p;
    REQUIRE(splitClip(s, id, 3.0));  // in the stretched piece
    REQUIRE(s.clips.size() == 2);
    same(s);
    Project t = p;
    REQUIRE(trimClip(t, id, 4.4, 9.0));
    CHECK(only(t).startS == Approx(4.4));
    same(t);
    Project u = p;
    REQUIRE(cutRange(u, 4.5, 5.5) == 1);
    REQUIRE(u.clips.size() == 2);
    same(u);
}

TEST_CASE("warp: the notes from the clip's lane follow the audio", "[round21]") {
    Project p = withClip(10.0);
    const std::string id = only(p).id;
    TabNote n;
    n.id = "n1";
    n.pitch = 52;
    n.position = {6, 0};
    n.onsetS = 4.0;
    n.durationS = 0.25;
    n.startTick = static_cast<Tick>(p.tempoMap.secondsToTicks(4.0));
    n.durationTicks = kPPQ / 2;
    n.sourceLane = 0;
    TabNote other = n;  // from another lane: stays
    other.id = "n2";
    other.sourceLane = 1;
    p.notes = {n, other};
    addWarpMarker(p, id, 2.0);
    addWarpMarker(p, id, 4.0);
    addWarpMarker(p, id, 6.0);
    moveWarpMarker(p, id, 1, 4.5);  // 120 BPM: 4.5 s is beat 9
    const TabNote* a = findNote(p, "n1");
    const TabNote* b = findNote(p, "n2");
    CHECK(a->onsetS == Approx(4.5));
    CHECK(a->startTick == 9 * kPPQ);
    CHECK(b->onsetS == Approx(4.0));
    CHECK(b->startTick == 8 * kPPQ);
}

TEST_CASE("warp: the mix plays the marked audio where the marker is, pitch kept", "[round21]") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 30);
    addTakeClip(p, take("t", 6.0), 0.0, TakeMode::Overwrite, 0);
    const std::string id = only(p).id;
    addWarpMarker(p, id, 1.0);
    addWarpMarker(p, id, 2.0);
    addWarpMarker(p, id, 3.0);
    moveWarpMarker(p, id, 1, 2.3);
    std::map<std::string, std::shared_ptr<const AudioData>> sources{{"t", bursts(6.0, {1.0, 2.0, 3.0, 4.5})}};
    const AudioData mix = mixClips(p.clips, sources, 8000, 1);
    REQUIRE(mix.frames() == 6 * 8000);
    CHECK(burstNear(mix, 1.0) == Approx(1.0).margin(0.02));
    CHECK(burstNear(mix, 2.3) == Approx(2.3).margin(0.02));  // the middle burst moved with its marker
    CHECK(burstNear(mix, 3.0) == Approx(3.0).margin(0.02));
    CHECK(burstNear(mix, 4.5) == Approx(4.5).margin(0.02));
    // Pitch kept: the moved (squeezed) burst is still 1 kHz, by its zero crossings.
    const size_t at = static_cast<size_t>(burstNear(mix, 2.3) * 8000);
    std::vector<size_t> zc;
    for (size_t i = at + 1; i < at + 240; ++i)
        if ((mix.interleaved[i - 1] < 0) != (mix.interleaved[i] < 0) &&
            std::abs(mix.interleaved[i - 1] - mix.interleaved[i]) > 0.1f)
            zc.push_back(i);
    REQUIRE(zc.size() >= 8);
    const double hz = (zc.size() - 1) / 2.0 / ((zc.back() - zc.front()) / 8000.0);
    CHECK(hz == Approx(1000).margin(80));
}

TEST_CASE("warp: markers are saved with the project", "[round21]") {
    Project p = withClip(10.0);
    const std::string id = only(p).id;
    addWarpMarker(p, id, 2.0);
    addWarpMarker(p, id, 4.0);
    moveWarpMarker(p, id, 1, 4.6);
    const Project q = projectFromJson(projectToJson(p), kProjectFormatVersion);
    REQUIRE(q.clips.size() == 1);
    CHECK(q.clips.front().warp == p.clips.front().warp);
}

TEST_CASE("transport: a take round a loop keeps looping in free run", "[round21]") {
    Transport t(1000, 1);
    auto ramp = std::make_shared<TrackBuffer>();
    ramp->channels = 1;
    for (int i = 0; i < 100; ++i) ramp->samples.push_back(static_cast<float>(i));
    t.setTrack(track::kOriginal, ramp);
    t.setLoop(20, 60);
    t.setLoopEnabled(true);
    t.seek(20);
    t.setFreeRun(true, true);  // recording round the loop
    t.playWithCountIn(nullptr);
    std::vector<float> out(100);
    t.render(out.data(), 100);
    CHECK(out[39] == 59.f);
    CHECK(out[40] == 20.f);  // round again
    CHECK(t.position() == 40);
    t.pause();
    t.setFreeRun(true);  // a plain take ignores the loop and runs past the end
    t.seek(50);
    t.playWithCountIn(nullptr);
    t.render(out.data(), 100);
    CHECK(out[9] == 59.f);
    CHECK(out[10] == 60.f);
    CHECK(t.position() == 150);
}

TEST_CASE("Lane switches: mute several in one go, solo and back", "[round21][lanes]") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 30);
    for (int lane = 0; lane < 3; ++lane) addTakeClip(p, take("t" + std::to_string(lane), 4.0), 0.0, TakeMode::Overwrite, lane);
    REQUIRE(laneCount(p) == 3);

    // A drag over two switches mutes both; lanes already muted are not counted.
    CHECK(setLanesMuted(p, {1, 2}, true) == 2);
    CHECK(laneSettings(p, 1).muted);
    CHECK(laneSettings(p, 2).muted);
    CHECK(setLanesMuted(p, {1, 2}, true) == 0);
    CHECK(laneSoloed(p, 0));  // the only lane heard counts as soloed
    const std::vector<AudioClip> heard = audibleClips(p);
    CHECK(std::count_if(heard.begin(), heard.end(), [](const AudioClip& c) { return !c.muted; }) == 1);
    CHECK(setLanesMuted(p, {0, 1, 2}, false) == 2);
    CHECK_FALSE(laneSoloed(p, 0));
    CHECK(p.lanes.empty());  // back to the defaults: nothing stored

    // Solo lane 2: the others muted; solo it again: every lane heard.
    CHECK(soloLane(p, 2));
    CHECK(laneSettings(p, 0).muted);
    CHECK(laneSettings(p, 1).muted);
    CHECK_FALSE(laneSettings(p, 2).muted);
    CHECK(laneSoloed(p, 2));
    CHECK_FALSE(soloLane(p, 2));
    for (int lane = 0; lane < 3; ++lane) CHECK_FALSE(laneSettings(p, lane).muted);

    // Solo a muted lane: it is heard, the rest muted; then another lane takes the solo.
    setLanesMuted(p, {1}, true);
    CHECK(soloLane(p, 1));
    CHECK_FALSE(laneSettings(p, 1).muted);
    CHECK(laneSettings(p, 0).muted);
    CHECK(soloLane(p, 0));
    CHECK(laneSoloed(p, 0));
    CHECK(laneSettings(p, 1).muted);

    // Other settings (name, volume) survive muting; out of range does nothing.
    LaneSettings named = laneSettings(p, 2);
    named.name = "Lead";
    named.gain = 0.5;
    setLaneSettings(p, 2, named);
    setLanesMuted(p, {2, -1, 99}, false);
    CHECK(laneSettings(p, 2).name == "Lead");
    CHECK(laneSettings(p, 2).gain == Approx(0.5));
    CHECK_FALSE(soloLane(p, 7));

    // One lane alone is never "soloed".
    Project single;
    addTakeClip(single, take("s", 2.0), 0.0, TakeMode::Overwrite, 0);
    CHECK_FALSE(laneSoloed(single, 0));
}

TEST_CASE("Clips: copy, paste and duplicate never cover another clip", "[round21][clips]") {
    Project p = withClip(4.0);  // lane 0: 0-4 s
    const std::string first = only(p).id;
    REQUIRE(setClipGain(p, first, 0.5));
    REQUIRE(addWarpMarker(p, first, 2.0));

    // Duplicate: right after itself, the same audio, gain and warp map.
    const auto dup = duplicateClip(p, first);
    REQUIRE(dup);
    const AudioClip* d = findClip(p, *dup);
    REQUIRE(d);
    CHECK(d->id != first);
    CHECK(d->lane == 0);
    CHECK(d->startS == Approx(4.0));
    CHECK(d->lengthS == Approx(4.0));
    CHECK(d->take == "t");
    CHECK(d->gain == Approx(0.5));
    CHECK(d->warp == findClip(p, first)->warp);

    // Duplicating the first again: 4-8 s is taken, so the copy goes after it (8 s).
    const auto dup2 = duplicateClip(p, first);
    REQUIRE(dup2);
    CHECK(findClip(p, *dup2)->startS == Approx(8.0));

    // Paste at 1 s on lane 0: everything there is busy up to 12 s.
    const AudioClip copied = *findClip(p, first);
    const std::string pasted = pasteClip(p, copied, 1.0, 0);
    CHECK(findClip(p, pasted)->startS == Approx(12.0));
    // On an empty lane it lands where asked.
    const std::string other = pasteClip(p, copied, 1.5, 2);
    CHECK(findClip(p, other)->lane == 2);
    CHECK(findClip(p, other)->startS == Approx(1.5));
    // In a gap that is big enough it lands there; too small a gap is skipped.
    CHECK(freeStartFrom(p, 2, 6.0, 2.0) == Approx(6.0));
    CHECK(freeStartFrom(p, 2, 0.0, 1.0) == Approx(0.0));
    CHECK(freeStartFrom(p, 2, 0.5, 1.5) == Approx(5.5));
    CHECK(p.clips.size() == 5);

    // The implicit clip of an untouched recording can be duplicated too.
    Project q;
    q.audio = AudioReference{};
    q.audio->durationS = 3.0;
    REQUIRE(clipsAreImplicit(q));
    const auto qd = duplicateClip(q, "main");
    REQUIRE(qd);
    CHECK(q.clips.size() == 2);
    CHECK(findClip(q, *qd)->startS == Approx(3.0));
    CHECK_FALSE(duplicateClip(q, "nope"));
}

TEST_CASE("Piano roll: Shift+drag where notes meet moves that point", "[round21][junction]") {
    Project p;
    const std::string a = addPitchNote(p, 0, 60, 2 * kPPQ);         // ends at beat 2
    const std::string b = addPitchNote(p, 2 * kPPQ, 64, 2 * kPPQ);   // starts there, ends at 4
    const std::string c = addPitchNote(p, 2 * kPPQ, 67, kPPQ);       // a chord note starting there too
    const std::string far = addPitchNote(p, 8 * kPPQ, 52, kPPQ);
    const std::string gap = addPitchNote(p, 9 * kPPQ + 1, 55, kPPQ);  // one tick after `far` ends
    IdSet all;
    for (const TabNote& n : p.notes) all.insert(n.id);

    const NoteJunction j = findJunction(p, 2 * kPPQ, all);
    REQUIRE(j.valid());
    CHECK(j.ending == std::vector<std::string>{a});
    CHECK(j.starting.size() == 2);
    CHECK_FALSE(findJunction(p, 9 * kPPQ, all).valid());  // a one-tick gap is not a meeting point
    CHECK_FALSE(findJunction(p, 6 * kPPQ, all).valid());
    // Only the notes taking part (a selection) count.
    CHECK(findJunction(p, 2 * kPPQ, IdSet{a, b}).starting == std::vector<std::string>{b});

    // Earlier: the first note gets shorter, the next ones start earlier and keep their end.
    const Tick minLen = kPPQ / 4;
    auto spanOf = [](const std::vector<NoteSpan>& spans, const std::string& id) {
        for (const NoteSpan& s : spans)
            if (s.id == id) return std::make_pair(s.start, s.durationTicks);
        return std::make_pair(Tick(-1), Tick(-1));
    };
    std::vector<NoteSpan> s = junctionSpans(p, j, kPPQ, minLen);
    CHECK(spanOf(s, a) == std::make_pair(Tick(0), Tick(kPPQ)));
    CHECK(spanOf(s, b) == std::make_pair(Tick(kPPQ), Tick(3 * kPPQ)));
    CHECK(spanOf(s, c) == std::make_pair(Tick(kPPQ), Tick(2 * kPPQ)));
    // Later: clamped so the shortest starting note keeps minLen (c ends at beat 3).
    s = junctionSpans(p, j, 4 * kPPQ, minLen);
    CHECK(spanOf(s, a).second == 3 * kPPQ - minLen);
    CHECK(spanOf(s, c) == std::make_pair(Tick(3 * kPPQ - minLen), minLen));
    CHECK(spanOf(s, b) == std::make_pair(Tick(3 * kPPQ - minLen), Tick(kPPQ + minLen)));
    // Before the first note's start: clamped so it keeps minLen.
    s = junctionSpans(p, j, -kPPQ, minLen);
    CHECK(spanOf(s, a) == std::make_pair(Tick(0), minLen));
    // Not moved: nothing changes.
    CHECK(junctionSpans(p, j, 2 * kPPQ, minLen).empty());

    // Applied: the ends stay, the meeting point moved; the others are untouched.
    setNoteSpans(p, junctionSpans(p, j, kPPQ + kPPQ / 2, minLen));
    CHECK(findNote(p, a)->endTick() == kPPQ + kPPQ / 2);
    CHECK(findNote(p, b)->startTick == kPPQ + kPPQ / 2);
    CHECK(findNote(p, b)->endTick() == 4 * kPPQ);
    CHECK(findNote(p, c)->endTick() == 3 * kPPQ);
    CHECK(findNote(p, far)->startTick == 8 * kPPQ);
    CHECK(findNote(p, gap)->startTick == 9 * kPPQ + 1);
}
