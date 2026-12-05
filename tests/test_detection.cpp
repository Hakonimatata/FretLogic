// Tests for detection round 2: meter / tempo octave, clean-up rules (re-plucks,
// onset-less notes, overtones absorbing re-plucks) and quantisation of rolled
// chords and fast legato figures.
#include <catch_amalgamated.hpp>
#include <map>
#include <set>

#include "analysis/basic_pitch.h"
#include "analysis/note_cleanup.h"
#include "analysis/pipeline.h"
#include "app/editing.h"
#include "tab/meter.h"
#include "tab/quantize.h"
#include "test_helpers.h"

using namespace fl;

namespace {
DetectedNote note(double on, double dur, int pitch, double amp = 0.7, double onset = 0.9) {
    DetectedNote d;
    static int id = 0;
    d.id = "m" + std::to_string(++id);
    d.onsetS = on;
    d.offsetS = on + dur;
    d.pitch = pitch;
    d.amplitude = amp;
    d.onsetStrength = onset;
    d.confidence = 0.9;
    return d;
}

std::vector<double> pulses(double start, double bpm, int n) {
    std::vector<double> p;
    for (int i = 0; i < n; ++i) p.push_back(start + i * 60.0 / bpm);
    return p;
}

// A waltz in eighth notes: pulse 132 BPM, bass held on beat 1 (every 6 pulses), a
// shorter bass on the 4th eighth, treble on every pulse.
std::vector<DetectedNote> waltz(const std::vector<double>& p) {
    std::vector<DetectedNote> notes;
    for (size_t i = 0; i < p.size(); ++i) {
        notes.push_back(note(p[i], 0.3, 64, 0.6));
        if (i % 6 == 0) notes.push_back(note(p[i], 1.5, 40, 0.9));
        if (i % 6 == 3) notes.push_back(note(p[i], 0.5, 45, 0.5));
    }
    return notes;
}

Activations emptyActs(int frames) {
    Activations a;
    a.frames = frames;
    a.note.assign(static_cast<size_t>(frames) * kBasicPitchPitches, 0.f);
    a.onset.assign(static_cast<size_t>(frames) * kBasicPitchPitches, 0.f);
    for (int i = 0; i < frames; ++i) a.times.push_back(i * 256.0 / 22050);
    return a;
}

void fill(Activations& a, int pitch, int f0, int f1, float v) {
    for (int i = f0; i < f1; ++i) a.note[static_cast<size_t>(i * kBasicPitchPitches + pitch - kBasicPitchMidiOffset)] = v;
}
}  // namespace

TEST_CASE("meter: an eighth-note pulse with a bass every six pulses is 3/4 at half tempo") {
    const auto p = pulses(0.5, 132, 60);
    const MeterEstimate m = estimateMeter(p, waltz(p), 40);
    REQUIRE(m.confident);
    CHECK(m.timeSignature.numerator == 3);
    CHECK(m.timeSignature.denominator == 4);
    CHECK(m.pulsesPerBar == 6);
    CHECK(m.pulsesPerBeat == 2);
    CHECK(m.downbeatS == Catch::Approx(0.5));
    REQUIRE(m.beats.size() >= 10);
    CHECK(m.beats[1] - m.beats[0] == Catch::Approx(2 * 60.0 / 132));
}

TEST_CASE("meter: a quarter-note pulse in 4/4 keeps its tempo and finds a pickup") {
    // Bass on pulse 1, 5, 9, ...: the first pulse is a pickup; bar 1 starts one bar earlier.
    const auto p = pulses(2.0, 100, 48);
    std::vector<DetectedNote> notes;
    for (size_t i = 0; i < p.size(); ++i) {
        notes.push_back(note(p[i], 0.25, 67, 0.6));
        if (i % 4 == 1) notes.push_back(note(p[i], 1.8, 43, 0.9));
    }
    const MeterEstimate m = estimateMeter(p, notes, 40);
    REQUIRE(m.confident);
    CHECK(m.timeSignature.numerator == 4);
    CHECK(m.pulsesPerBeat == 1);
    CHECK(m.downbeatS == Catch::Approx(2.0 + 0.6 - 4 * 0.6).margin(1e-6));
    CHECK(m.downbeatS <= notes.front().onsetS);
}

TEST_CASE("meter: no accent pattern means no decision") {
    const auto p = pulses(0.5, 120, 40);
    std::vector<DetectedNote> notes;
    for (double t : p) notes.push_back(note(t, 0.3, 60, 0.6));
    CHECK_FALSE(estimateMeter(p, notes, 40).confident);
    CHECK_FALSE(estimateMeter(pulses(0.5, 120, 8), notes, 40).confident);  // too short
}

TEST_CASE("analysis applies the detected meter and following the performance keeps it") {
    const auto p = pulses(0.5, 132, 80);
    Project proj;
    AnalysisResult r;
    r.notes = waltz(p);
    std::sort(r.notes.begin(), r.notes.end(), [](const auto& a, const auto& b) { return a.onsetS < b.onsetS; });
    r.tempo.bpm = 132;
    r.tempo.confidence = 0.8;
    r.tempo.beatTimes = p;
    r.analysedStartS = 0;
    r.analysedEndS = 40;
    applyAnalysis(proj, r, 40);
    CHECK(proj.tempoMap.timeSignature().numerator == 3);
    CHECK(proj.tempoMap.averageBpm() == Catch::Approx(66).epsilon(0.02));
    CHECK(proj.tempoMap.firstBeat() == Catch::Approx(0.5));
    // Bar lines on every 6th pulse.
    CHECK(proj.tempoMap.ticksToSeconds(static_cast<double>(proj.tempoMap.barStartTick(3))) == Catch::Approx(p[18]).margin(0.01));
    makeTempoConstant(proj, 40);
    followPerformanceTempo(proj, 40);
    CHECK(proj.tempoMap.averageBpm() == Catch::Approx(66).epsilon(0.05));
}

TEST_CASE("clean-up keeps strong re-plucks of a ringing note and merges weak re-onsets") {
    Activations acts = emptyActs(300);
    fill(acts, 57, 10, 280, 0.8f);
    fill(acts, 64, 80, 120, 0.7f);
    fill(acts, 64, 180, 220, 0.7f);
    const auto t = [&](int f) { return acts.times[static_cast<size_t>(f)]; };
    // A3 rings; E4 is plucked twice. With the first E4 the model fires a weak A3
    // re-onset (spurious), with the second a strong one (a real re-pluck).
    std::vector<RawNote> raw{{t(10), t(80), 57, 0.8, 0.9},   {t(80), t(180), 57, 0.8, 0.7},
                             {t(180), t(280), 57, 0.8, 0.86}, {t(80), t(120), 64, 0.7, 0.9},
                             {t(180), t(220), 64, 0.7, 0.9}};
    CleanupSettings cs;
    cs.mode = AnalysisMode::Polyphonic;
    std::vector<RemovedNote> removed;
    const auto notes = cleanupNotes(raw, acts, cs, nullptr, &removed);
    int a3 = 0;
    for (const auto& n : notes) a3 += n.pitch == 57;
    CHECK(a3 == 2);  // first pluck (absorbing the weak re-onset) + the strong re-pluck
    REQUIRE(removed.size() == 1);
    CHECK(removed[0].reason == RemovedNote::Reason::ReOnset);
    CHECK(removed[0].note.onsetStrength == Catch::Approx(0.7));
}

TEST_CASE("clean-up drops weak onset-less notes but keeps legato take-overs") {
    Activations acts = emptyActs(300);
    const auto t = [&](int f) { return acts.times[static_cast<size_t>(f)]; };
    // A plucked G3, a weak onset-less ghost far from it, and an onset-less A3 that
    // takes over from the G3 (a hammer-on without a model onset).
    std::vector<RawNote> raw{{t(10), t(60), 55, 0.8, 0.9}, {t(100), t(150), 50, 0.3, 0.0},
                             {t(58), t(110), 57, 0.35, 0.0}, {t(200), t(260), 62, 0.7, 0.0}};
    CleanupSettings cs;
    cs.mode = AnalysisMode::Polyphonic;
    std::vector<RemovedNote> removed;
    const auto notes = cleanupNotes(raw, acts, cs, nullptr, &removed);
    std::set<int> kept;
    for (const auto& n : notes) kept.insert(n.pitch);
    CHECK(kept == std::set<int>{55, 57, 62});  // the loud onset-less D4 (0.7) stays too
    REQUIRE(removed.size() == 1);
    CHECK(removed[0].reason == RemovedNote::Reason::NoOnset);
    CHECK(removed[0].note.pitch == 50);
    // Single-note mode keeps the old behaviour.
    cs.mode = AnalysisMode::Monophonic;
    CHECK(cleanupNotes(raw, acts, cs).size() >= 3);
}

TEST_CASE("an overtone does not swallow a real re-pluck of its pitch") {
    // E2 bass plucked with its E3 overtone; the E3 string is really plucked 0.45 s later
    // (with a B3) while the bass and its overtone still ring.
    Activations acts = emptyActs(300);
    const auto t = [&](int f) { return acts.times[static_cast<size_t>(f)]; };
    fill(acts, 52, 10, 200, 0.5f);
    std::vector<RawNote> raw{{t(10), t(250), 40, 0.9, 0.9},
                             {t(10), t(90), 52, 0.5, 0.85},  // overtone (ratio 0.56)
                             {t(88), t(200), 52, 0.5, 0.75},  // real re-pluck
                             {t(88), t(200), 59, 0.6, 0.9}};
    CleanupSettings cs;
    cs.mode = AnalysisMode::Polyphonic;
    const auto notes = cleanupNotes(raw, acts, cs);
    int e3 = 0;
    double e3Onset = 0;
    for (const auto& n : notes)
        if (n.pitch == 52) {
            ++e3;
            e3Onset = n.onsetS;
        }
    CHECK(e3 == 1);
    CHECK(e3Onset == Catch::Approx(t(88)));
}

TEST_CASE("rolled chords snap together, fast runs do not") {
    const TempoMap tm = TempoMap::constant(120, 10);
    auto ticksOf = [&](std::vector<DetectedNote> det) {
        const auto notes = tabNotesFromDetected(det, tm, kPPQ / 8, Instrument{}, AnalysisMode::Polyphonic);
        std::map<int, Tick> out;
        for (const auto& n : notes) out[n.pitch] = n.startTick;
        return out;
    };
    // Thumb 55 ms before the finger, an octave apart: one chord.
    auto roll = ticksOf({note(1.0, 0.5, 50), note(1.055, 0.5, 62)});
    CHECK(roll[50] == roll[62]);
    // The same gap between neighbouring pitches is a run: two positions.
    auto run = ticksOf({note(1.0, 0.5, 60), note(1.055, 0.5, 62)});
    CHECK(run[60] != run[62]);
    // Within 45 ms everything is a chord.
    auto tight = ticksOf({note(1.0, 0.5, 60), note(1.03, 0.5, 62)});
    CHECK(tight[60] == tight[62]);
}

TEST_CASE("fast melodic steps faster than the grid keep their order") {
    // 60 BPM, 16th grid = 0.25 s: two notes 0.1 s apart land on the same 16th.
    const TempoMap tm = TempoMap::constant(60, 10);
    std::vector<DetectedNote> det{note(1.0, 0.1, 57), note(1.1, 0.3, 59)};
    auto notes = tabNotesFromDetected(det, tm, kPPQ / 4, Instrument{}, AnalysisMode::Polyphonic);
    REQUIRE(notes.size() == 2);
    CHECK(notes[0].pitch == 57);
    CHECK(notes[1].startTick == notes[0].startTick + kPPQ / 8);  // a 32nd later
    // An octave 0.1 s apart is quantised as one event (not a melodic step).
    std::vector<DetectedNote> oct{note(1.0, 0.3, 50), note(1.1, 0.3, 62)};
    notes = tabNotesFromDetected(oct, tm, kPPQ / 4, Instrument{}, AnalysisMode::Polyphonic);
    REQUIRE(notes.size() == 2);
    CHECK(notes[0].startTick == notes[1].startTick);
    // A legato note always moves off its source's position.
    std::vector<DetectedNote> leg{note(1.0, 0.1, 50), note(1.1, 0.3, 62)};
    leg[1].technique = Technique::Slide;
    notes = tabNotesFromDetected(leg, tm, kPPQ / 4, Instrument{}, AnalysisMode::Polyphonic);
    CHECK(notes[0].startTick != notes[1].startTick);
}
