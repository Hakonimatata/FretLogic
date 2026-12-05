// MIDI import (app/midi_import.h): parsing Standard MIDI Files and putting them in the tab.
#include <catch_amalgamated.hpp>

#include "app/editing.h"
#include "app/midi_import.h"
#include "export/midi_export.h"

using namespace fl;

namespace {

void varlen(std::vector<uint8_t>& out, uint32_t v) {
    uint8_t buf[5];
    int n = 0;
    buf[n++] = v & 0x7F;
    while (v >>= 7) buf[n++] = static_cast<uint8_t>((v & 0x7F) | 0x80);
    while (n) out.push_back(buf[--n]);
}

void be(std::vector<uint8_t>& out, uint32_t v, int bytes) {
    for (int s = (bytes - 1) * 8; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>(v >> s));
}

// A track chunk from (delta, bytes...) events; the end-of-track event is added.
std::vector<uint8_t> track(const std::vector<std::pair<uint32_t, std::vector<uint8_t>>>& events) {
    std::vector<uint8_t> body;
    for (const auto& [delta, data] : events) {
        varlen(body, delta);
        body.insert(body.end(), data.begin(), data.end());
    }
    body.insert(body.end(), {0x00, 0xFF, 0x2F, 0x00});
    std::vector<uint8_t> out{'M', 'T', 'r', 'k'};
    be(out, static_cast<uint32_t>(body.size()), 4);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

std::vector<uint8_t> file(int format, int ppq, const std::vector<std::vector<uint8_t>>& tracks) {
    std::vector<uint8_t> out{'M', 'T', 'h', 'd'};
    be(out, 6, 4);
    be(out, static_cast<uint32_t>(format), 2);
    be(out, static_cast<uint32_t>(tracks.size()), 2);
    be(out, static_cast<uint32_t>(ppq), 2);
    for (const auto& t : tracks) out.insert(out.end(), t.begin(), t.end());
    return out;
}

// Format 1, 480 PPQ: 3/4 at 100 BPM, then 150 BPM from beat 3. A melody track that
// uses running status and note-on velocity 0 as note-off, and a drum track.
std::vector<uint8_t> songBytes() {
    const uint32_t us100 = 600000, us150 = 400000;
    auto conductor = track({
        {0, {0xFF, 0x03, 0x04, 'S', 'o', 'n', 'g'}},
        {0, {0xFF, 0x58, 0x04, 3, 2, 24, 8}},
        {0, {0xFF, 0x51, 0x03, static_cast<uint8_t>(us100 >> 16), static_cast<uint8_t>(us100 >> 8), static_cast<uint8_t>(us100)}},
        {960, {0xFF, 0x51, 0x03, static_cast<uint8_t>(us150 >> 16), static_cast<uint8_t>(us150 >> 8), static_cast<uint8_t>(us150)}},
    });
    auto melody = track({
        {0, {0xFF, 0x03, 0x04, 'L', 'e', 'a', 'd'}},
        {0, {0xC0, 24}},
        {0, {0x90, 64, 100}},    // E4, a quarter
        {480, {64, 0}},          // running status, velocity 0 = off
        {0, {67, 80}},           // G4 an eighth
        {240, {0x80, 67, 0}},
        {240, {0x90, 40, 90}},   // E2 from beat 3 (after the tempo change)
        {480, {0x80, 40, 0}},
    });
    auto drums = track({
        {0, {0xFF, 0x03, 0x05, 'D', 'r', 'u', 'm', 's'}},
        {0, {0x99, 36, 100}},
        {240, {0x89, 36, 0}},
    });
    return file(1, 480, {conductor, melody, drums});
}

}  // namespace

TEST_CASE("a MIDI file is read onto the tick grid with tempo, meter and tracks") {
    const MidiSong s = parseMidi(songBytes());
    CHECK(s.title == "Song");
    REQUIRE(s.tracks.size() == 3);
    CHECK(s.tracks[1].name == "Lead");
    CHECK(s.tracks[1].program == 24);
    CHECK(s.tracks[1].noteCount == 3);
    CHECK(s.tracks[1].lowPitch == 40);
    CHECK(s.tracks[1].highPitch == 67);
    CHECK_FALSE(s.tracks[1].drums);
    CHECK(s.tracks[2].drums);
    CHECK(s.hasTimeSignature);
    CHECK(s.timeSignature == TimeSignature{3, 4});
    REQUIRE(s.notes.size() == 4);
    CHECK(s.notes[0].pitch == 36);  // the drum, then E4 at the same tick (sorted by pitch)
    CHECK(s.notes[1].pitch == 64);
    CHECK(s.notes[1].start == 0);
    CHECK(s.notes[1].duration == kPPQ);
    CHECK(s.notes[1].velocity == Catch::Approx(100 / 127.0));
    CHECK(s.notes[2].pitch == 67);
    CHECK(s.notes[2].start == kPPQ);
    CHECK(s.notes[2].duration == kPPQ / 2);
    CHECK(s.notes[3].start == 2 * kPPQ);

    REQUIRE(s.tempos.size() == 2);
    CHECK(s.bpmAtStart() == Catch::Approx(100));
    const TempoMap m = s.tempoMap(10.0);
    CHECK(m.ticksToSeconds(kPPQ) == Catch::Approx(0.6));
    CHECK(m.ticksToSeconds(2 * kPPQ) == Catch::Approx(1.2));
    CHECK(m.ticksToSeconds(3 * kPPQ) == Catch::Approx(1.6));  // 150 BPM after beat 2
    CHECK(m.beatTimes().back() >= 10.0);
    CHECK(m.timeSignature() == TimeSignature{3, 4});
}

TEST_CASE("broken files are refused, a missing tempo is 120 BPM") {
    CHECK_THROWS(parseMidi({}));
    CHECK_THROWS(parseMidi({'R', 'I', 'F', 'F', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}));
    const auto bytes = file(0, 96, {track({{0, {0x90, 60, 64}}, {96, {0x80, 60, 0}}})});
    const MidiSong s = parseMidi(bytes);
    CHECK(s.bpmAtStart() == Catch::Approx(120));
    CHECK_FALSE(s.hasTimeSignature);
    REQUIRE(s.notes.size() == 1);
    CHECK(s.notes[0].duration == kPPQ);
    // A truncated track keeps the notes before the cut.
    auto cut = songBytes();
    cut.resize(cut.size() - 20);
    CHECK_NOTHROW(parseMidi(cut));
}

TEST_CASE("importing replaces the notes and takes the file's tempo; drums are left out") {
    Project p;
    addNote(p, 0, 1, 0, kPPQ);
    const MidiSong s = parseMidi(songBytes());
    const MidiImportReport r = importMidi(p, s, {}, 0.0);
    CHECK(r.ids.size() == 3);
    REQUIRE(p.notes.size() == 3);
    CHECK(p.tempoMap.timeSignature() == TimeSignature{3, 4});
    CHECK(p.tempoMap.ticksToSeconds(kPPQ) == Catch::Approx(0.6));
    for (const TabNote& n : p.notes) {
        CHECK(n.source == NoteSource::Added);
        CHECK_FALSE(n.locked);
        CHECK(p.instrument.pitchAt(n.position) == n.pitch);
    }
    CHECK(p.notes[1].startTick == kPPQ);
    CHECK(p.notes[1].onsetS == Catch::Approx(0.6));
    CHECK(p.notes[2].pitch == 40);
    CHECK(p.notes[2].position == FretPosition{6, 0});  // the open low E
}

TEST_CASE("adding at a position keeps the project's notes and tempo") {
    Project p;
    p.tempoMap = TempoMap::constant(90, 30);
    addNote(p, 0, 1, 0, kPPQ);
    MidiImportOptions o;
    o.replace = false;
    o.atTick = 4 * kPPQ;
    o.tracks = {1};
    const MidiImportReport r = importMidi(p, parseMidi(songBytes()), o, 30.0);
    CHECK(r.ids.size() == 3);
    CHECK(p.notes.size() == 4);
    CHECK(p.tempoMap.averageBpm() == Catch::Approx(90));
    CHECK(findNote(p, r.ids.front())->startTick == 4 * kPPQ);
}

TEST_CASE("pitches outside the guitar are folded by octaves or left out") {
    // C1 (24) and C7 (96) are outside standard tuning with 22 frets (40-86).
    const auto bytes = file(0, 480, {track({{0, {0x90, 24, 90}}, {480, {0x80, 24, 0}},
                                           {0, {0x90, 96, 90}}, {480, {0x80, 96, 0}},
                                           {0, {0x90, 60, 90}}, {480, {0x80, 60, 0}}})});
    const MidiSong s = parseMidi(bytes);
    {
        Project p;
        const MidiImportReport r = importMidi(p, s, {}, 0.0);
        CHECK(r.folded == 2);
        REQUIRE(p.notes.size() == 3);
        CHECK(p.notes[0].pitch == 48);
        CHECK(p.notes[1].pitch == 84);
    }
    {
        Project p;
        MidiImportOptions o;
        o.foldOctaves = false;
        const MidiImportReport r = importMidi(p, s, o, 0.0);
        CHECK(r.skippedRange == 2);
        CHECK(p.notes.size() == 1);
    }
}

TEST_CASE("chords are thinned to the strings and doubled pitches merged") {
    // Eight pitches at once (one of them twice): an open E chord plus two quiet extras.
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> ev;
    const int chord[] = {40, 45, 47, 52, 56, 59, 62, 64};
    for (int k : chord) {
        const int vel = k == 52 ? 127 : (k == 45 || k == 62) ? 30 : 60;
        ev.push_back({0, {0x90, static_cast<uint8_t>(k), static_cast<uint8_t>(vel)}});
    }
    ev.push_back({0, {0x90, 56, 70}});  // the same G#3 again
    ev.push_back({480, {0x80, 56, 0}});
    for (int k : chord) ev.push_back({0, {0x80, static_cast<uint8_t>(k), 0}});
    Project p;
    const MidiImportReport r = importMidi(p, parseMidi(file(0, 480, {track(ev)})), {}, 0.0);
    CHECK(r.merged == 1);
    CHECK(r.thinned == 2);
    REQUIRE(p.notes.size() == 6);
    std::set<int> pitches;
    for (const TabNote& n : p.notes) pitches.insert(n.pitch);
    CHECK(pitches == std::set<int>{40, 47, 52, 56, 59, 64});  // the quiet inner notes went
    std::set<int> stringsUsed;
    for (const TabNote& n : p.notes) stringsUsed.insert(n.position.string);
    CHECK(stringsUsed.size() == 6);
}

TEST_CASE("FretLogic's own MIDI export comes back with the same strings and frets") {
    Project p;
    p.tempoMap = TempoMap::constant(100, 20, 0.0, TimeSignature{6, 8});
    addNote(p, 0, 2, 5, kPPQ);         // E4 on the B string (not the open high E)
    addNote(p, kPPQ, 4, 7, kPPQ);      // A3 on the D string
    addNote(p, 2 * kPPQ, 6, 3, kPPQ);  // G2
    const MidiSong s = parseMidi(buildMidiFile(p));
    CHECK(s.timeSignature == TimeSignature{6, 8});
    CHECK(s.bpmAtStart() == Catch::Approx(100).margin(0.01));
    Project q;
    const MidiImportReport r = importMidi(q, s, {}, 0.0);
    CHECK(r.stringsFromChannels);
    REQUIRE(q.notes.size() == 3);
    for (size_t i = 0; i < 3; ++i) {
        CHECK(q.notes[i].position == p.notes[i].position);
        CHECK(q.notes[i].startTick == p.notes[i].startTick);
        CHECK(q.notes[i].durationTicks == p.notes[i].durationTicks);
        CHECK(q.notes[i].locked);
    }
    MidiImportOptions o;
    o.keepStrings = false;
    Project q2;
    CHECK_FALSE(importMidi(q2, s, o, 0.0).stringsFromChannels);
}
