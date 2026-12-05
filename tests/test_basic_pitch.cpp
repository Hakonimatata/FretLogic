#include <catch_amalgamated.hpp>
#include <cmath>

#include "analysis/basic_pitch.h"
#include "analysis/note_cleanup.h"
#include "dsp/resample.h"
#include "playback/karplus.h"
#include "test_helpers.h"

using namespace fl;
using Catch::Approx;

namespace {
std::vector<float> pluck(int string, int fret, double durationS, int sr = kBasicPitchSampleRate) {
    KarplusStrongGuitar v(guitarProfiles().front(), sr);
    Instrument g;
    PerformanceNote n;
    n.string = string;
    n.fret = fret;
    n.pitch = g.pitchAt({string, fret});
    n.durationS = durationS;
    return v.renderNote(n, 6);
}
}  // namespace

TEST_CASE("Basic Pitch model loads and produces aligned activations") {
    BasicPitchModel model(fltest::modelPath());
    std::vector<float> x(static_cast<size_t>(3.0 * kBasicPitchSampleRate), 0.f);
    auto acts = model.activations(x);
    // ~86.13 frames per second
    CHECK(acts.frames == Approx(3.0 * kBasicPitchSampleRate / 256.0).margin(6));
    CHECK(acts.note.size() == static_cast<size_t>(acts.frames) * kBasicPitchPitches);
    CHECK(acts.times.front() == Approx(0.0).margin(1e-9));
    // Frame times are exact per window: 256-sample steps inside a window, a shorter
    // step where the next window's (overlapping) frames start. Always increasing.
    int regular = 0;
    for (int i = 1; i < acts.frames; ++i) {
        const double d = acts.times[static_cast<size_t>(i)] - acts.times[static_cast<size_t>(i - 1)];
        CHECK(d > 0);
        CHECK(d <= 256.0 / 22050 + 1e-9);
        regular += std::abs(d - 256.0 / 22050) < 1e-9;
    }
    CHECK(regular >= acts.frames - 4);
    CHECK(acts.times.back() < 3.0);
    float mx = 0;
    for (float v : acts.note) mx = std::max(mx, v);
    CHECK(mx < 0.3f);  // silence -> no notes
    CHECK(decodeNotes(acts).empty());
}

TEST_CASE("missing model gives a clear error") {
    CHECK_THROWS_AS(BasicPitchModel(fltest::sourceDir() / "nope.onnx"), ModelError);
}

TEST_CASE("a single plucked note is transcribed with the right pitch and onset") {
    BasicPitchModel model(fltest::modelPath());
    for (auto [s, f] : {std::pair{5, 0}, std::pair{3, 2}, std::pair{1, 5}}) {
        std::vector<float> x(static_cast<size_t>(0.5 * kBasicPitchSampleRate), 0.f);
        auto note = pluck(s, f, 1.0);
        x.insert(x.end(), note.begin(), note.end());
        x.resize(x.size() + kBasicPitchSampleRate / 2, 0.f);
        auto acts = model.activations(x);
        CleanupSettings cs;
        auto notes = cleanupNotes(decodeNotes(acts), acts, cs);
        const int pitch = Instrument{}.pitchAt({s, f});
        INFO("string " << s << " fret " << f << " pitch " << pitch);
        REQUIRE(notes.size() == 1);
        CHECK(notes[0].pitch == pitch);
        CHECK(notes[0].onsetS == Approx(0.5).margin(0.035));
        CHECK(notes[0].durationS() > 0.5);
        CHECK(notes[0].confidence > 0.3);
    }
}

TEST_CASE("analysis can be cancelled") {
    BasicPitchModel model(fltest::modelPath());
    std::atomic<bool> cancel{true};
    std::vector<float> x(static_cast<size_t>(10.0 * kBasicPitchSampleRate), 0.f);
    CHECK_THROWS_AS(model.activations(x, {}, &cancel), AnalysisCancelled);
}

TEST_CASE("note cleanup merges re-onsets and removes overtones") {
    // Synthetic activations: a long A3 note with a spurious re-onset, and a weak octave ghost.
    Activations acts;
    acts.frames = 200;
    acts.note.assign(200 * kBasicPitchPitches, 0.f);
    acts.onset.assign(200 * kBasicPitchPitches, 0.f);
    for (int i = 0; i < 200; ++i) acts.times.push_back(i * 256.0 / 22050);
    const int a3 = 57 - kBasicPitchMidiOffset, a4 = 69 - kBasicPitchMidiOffset, c4 = 60 - kBasicPitchMidiOffset;
    for (int i = 10; i < 150; ++i) acts.note[static_cast<size_t>(i * kBasicPitchPitches + a3)] = 0.8f;
    for (int i = 12; i < 60; ++i) acts.note[static_cast<size_t>(i * kBasicPitchPitches + a4)] = 0.2f;
    for (int i = 80; i < 120; ++i) acts.note[static_cast<size_t>(i * kBasicPitchPitches + c4)] = 0.7f;
    acts.onset[static_cast<size_t>(10 * kBasicPitchPitches + a3)] = 0.9f;
    acts.onset[static_cast<size_t>(80 * kBasicPitchPitches + c4)] = 0.9f;
    acts.onset[static_cast<size_t>(80 * kBasicPitchPitches + a3)] = 0.55f;  // ghost re-onset caused by C4
    std::vector<RawNote> raw{{acts.times[10], acts.times[80], 57, 0.8, 0.9},
                             {acts.times[80], acts.times[149], 57, 0.8, 0.55},
                             {acts.times[12], acts.times[60], 69, 0.2, 0.0},
                             {acts.times[80], acts.times[119], 60, 0.7, 0.9}};
    CleanupSettings cs;
    cs.mode = AnalysisMode::Polyphonic;
    auto notes = cleanupNotes(raw, acts, cs);
    REQUIRE(notes.size() == 2);
    CHECK(notes[0].pitch == 57);
    CHECK(notes[0].offsetS == Approx(acts.times[149]).margin(0.02));
    CHECK(notes[1].pitch == 60);
}
