#include <catch_amalgamated.hpp>
#include <cmath>

#include "analysis/guitar_model.h"
#include "analysis/pipeline.h"
#include "playback/karplus.h"
#include "project/project_file.h"
#include "test_helpers.h"

using namespace fl;
using Catch::Approx;

namespace {

std::filesystem::path guitarModelPath() { return fltest::sourceDir() / "resources" / "models" / "guitar_gaps.onnx"; }

GuitarRolls emptyRolls(int frames) {
    GuitarRolls r;
    r.frames = frames;
    const size_t n = static_cast<size_t>(frames) * kGuitarModelPitches;
    r.onset.assign(n, 0.f);
    r.offset.assign(n, 0.f);
    r.frame.assign(n, 0.f);
    r.velocity.assign(n, 0.7f);
    return r;
}

void put(std::vector<float>& roll, int frame, int bin, float v) {
    roll[static_cast<size_t>(frame) * kGuitarModelPitches + static_cast<size_t>(bin)] = v;
}

// A peak centred on `at`: rises over `half` frames and falls symmetrically (shift 0).
void peak(std::vector<float>& roll, int at, int bin, int half, float top) {
    for (int d = -half; d <= half; ++d) put(roll, at + d, bin, top * (1.0f - std::abs(d) / (half + 1.0f)));
}

std::vector<float> pluck16k(int string, int fret, double durationS) {
    KarplusStrongGuitar v(guitarProfiles().front(), kGuitarModelSampleRate);
    Instrument g;
    PerformanceNote n;
    n.string = string;
    n.fret = fret;
    n.pitch = g.pitchAt({string, fret});
    n.durationS = durationS;
    return v.renderNote(n, 6);
}

}  // namespace

TEST_CASE("guitar model post-processing: regressed onsets, offsets and repeated notes") {
    GuitarRolls r = emptyRolls(400);
    // MIDI 61 (bin 40): onset at frame 50, sounding until the offset peak at frame 120.
    peak(r.onset, 50, 40, 4, 0.95f);
    for (int f = 50; f < 120; ++f) put(r.frame, f, 40, 0.8f);
    peak(r.offset, 120, 40, 4, 0.9f);
    // MIDI 51 (bin 30): plucked again at 200 while still sounding; no offset peak.
    peak(r.onset, 150, 30, 3, 0.9f);
    peak(r.onset, 200, 30, 3, 0.9f);
    for (int f = 150; f <= 260; ++f) put(r.frame, f, 30, 0.8f);
    // MIDI 41 (bin 20): an asymmetric peak; the regression puts the onset a quarter frame late.
    put(r.onset, 248, 20, 0.2f);
    put(r.onset, 249, 20, 0.5f);
    put(r.onset, 250, 20, 0.9f);
    put(r.onset, 251, 20, 0.7f);
    put(r.onset, 252, 20, 0.3f);
    for (int f = 250; f <= 270; ++f) put(r.frame, f, 20, 0.5f);
    // MIDI 71 (bin 50): an onset below the 0.3 threshold is no note.
    peak(r.onset, 300, 50, 3, 0.25f);
    for (int f = 300; f <= 330; ++f) put(r.frame, f, 50, 0.8f);

    const std::vector<RawNote> notes = guitarNotes(r);
    REQUIRE(notes.size() == 4);
    CHECK(notes[0].pitch == 61);
    CHECK(notes[0].startS == Approx(0.50).margin(1e-6));
    CHECK(notes[0].endS == Approx(1.20).margin(1e-6));
    CHECK(notes[0].amplitude == Approx(0.7).margin(1e-6));
    CHECK(notes[1].pitch == 51);
    CHECK(notes[1].startS == Approx(1.50).margin(1e-6));
    CHECK(notes[1].endS == Approx(1.99).margin(1e-6));  // cut by the re-pluck
    CHECK(notes[2].pitch == 51);
    CHECK(notes[2].startS == Approx(2.00).margin(1e-6));
    CHECK(notes[2].endS == Approx(2.61).margin(1e-6));  // where the frame activation ends
    CHECK(notes[3].pitch == 41);
    CHECK(notes[3].startS == Approx(2.5025).margin(1e-6));
    for (const RawNote& n : notes) {
        CHECK(n.onsetStrength == Approx(0.9));
        CHECK(n.confidence > 0.5);
        CHECK(n.confidence <= 1.0);
    }
}

TEST_CASE("the note model setting is saved in the project") {
    Project p;
    p.settings.analysis.noteModel = NoteModel::Guitar;
    CHECK(projectFromJson(projectToJson(p), kProjectFormatVersion).settings.analysis.noteModel == NoteModel::Guitar);
    p.settings.analysis.noteModel = NoteModel::BasicPitch;
    CHECK(projectFromJson(projectToJson(p), kProjectFormatVersion).settings.analysis.noteModel == NoteModel::BasicPitch);
    CHECK(AnalysisSettings{}.noteModel == NoteModel::BasicPitch);  // engine requests stay on Basic Pitch
    CHECK(ProjectSettings{}.analysis.noteModel == NoteModel::Guitar);  // new projects use the guitar model
}

TEST_CASE("missing guitar model gives a clear error") {
    CHECK_THROWS_AS(GuitarModel(fltest::sourceDir() / "nope.onnx"), ModelError);
    AnalysisRequest req;
    req.mono.assign(22050, 0.f);
    req.sampleRate = 22050;
    req.settings.noteModel = NoteModel::Guitar;
    BasicPitchModel bp(fltest::modelPath());
    CHECK_THROWS_AS(computeActivations(req, bp), ModelError);  // no guitar model given
}

TEST_CASE("guitar model transcribes plucked notes across segment joins", "[guitar-model]") {
    if (!std::filesystem::exists(guitarModelPath())) SKIP("guitar model not created (tools/fetch_guitar_model.sh)");
    GuitarModel model(guitarModelPath());
    // 23 s of audio = three 10 s segments with 50 % overlap -> 3000 frames after joining.
    std::vector<float> x(static_cast<size_t>(23.0 * kGuitarModelSampleRate), 0.f);
    struct Placed { double t; int string, fret, pitch; };
    const Instrument g;
    // Synthetic plucks: the model (trained on real guitar) is sure of these two pitches. Two
    // notes sit just before the joins at 7.5 s and 17.5 s.
    std::vector<Placed> placed = {{1.0, 5, 0, 0}, {7.4, 1, 5, 0}, {12.6, 5, 0, 0}, {17.4, 1, 5, 0}};
    for (Placed& p : placed) {
        p.pitch = g.pitchAt({p.string, p.fret});
        const auto note = pluck16k(p.string, p.fret, 1.2);
        const size_t at = static_cast<size_t>(p.t * kGuitarModelSampleRate);
        for (size_t i = 0; i < note.size() && at + i < x.size(); ++i) x[at + i] += note[i];
    }
    double lastProgress = 0.0;
    const GuitarRolls rolls = model.rolls(x, [&](double v) { lastProgress = v; });
    CHECK(rolls.frames == 3000);
    CHECK(lastProgress == Approx(1.0));
    const std::vector<RawNote> notes = guitarNotes(rolls);
    for (const Placed& p : placed) {
        const bool found = std::any_of(notes.begin(), notes.end(), [&](const RawNote& n) {
            return n.pitch == p.pitch && std::abs(n.startS - p.t) < 0.05;
        });
        INFO("pitch " << p.pitch << " at " << p.t << " s");
        CHECK(found);
    }
    // Nothing far from the plucked notes.
    for (const RawNote& n : notes) {
        const bool near = std::any_of(placed.begin(), placed.end(),
                                      [&](const Placed& p) { return n.startS > p.t - 0.1 && n.startS < p.t + 1.5; });
        CHECK(near);
    }
}
