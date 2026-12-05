// Round 6 (Description.md "Runde 5"): analysis by synthesis, combined confidence, voice levels.
#include <catch_amalgamated.hpp>

#include <cmath>

#include "analysis/confidence_model.h"
#include "analysis/resynth.h"
#include "playback/karplus.h"

using namespace fl;

namespace {

constexpr int kSr = 22050;

// Standard tuning, string 1 = high E.
ResynthNote rn(int string, int fret, double onsetS, bool candidate = false) {
    static const int open[7] = {0, 64, 59, 55, 50, 45, 40};
    ResynthNote n;
    n.pitch = open[string] + fret;
    n.onsetS = onsetS;
    n.durationS = 0.8;
    n.position = {string, fret};
    n.candidate = candidate;
    return n;
}

PerformanceNote perf(const ResynthNote& n) {
    PerformanceNote p;
    p.string = n.position.string;
    p.fret = n.position.fret;
    p.pitch = n.pitch;
    p.startS = n.onsetS;
    p.durationS = n.durationS;
    p.velocity = 0.8;
    return p;
}

}  // namespace

TEST_CASE("the semitone spectrogram puts a tone in its semitone") {
    std::vector<float> x(kSr);
    for (size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(0.5 * std::sin(2 * 3.141592653589793 * 440.0 * i / kSr));
    const SemitoneGram g = semitoneGram(x, kSr);
    REQUIRE(g.frames > 20);
    const int f = g.frames / 2;
    int best = 0;
    for (int b = 1; b < SemitoneGram::kBins; ++b)
        if (g.at(f, b) > g.at(f, best)) best = b;
    CHECK(best + SemitoneGram::kLo == 69);
}

TEST_CASE("analysis by synthesis: a missing note is wanted, a false note and an overtone are not") {
    const KarplusStrongGuitar voice(guitarProfiles().front(), kSr, 3);
    // The recording: three notes, the tab got two of them and one that is not there.
    const ResynthNote a = rn(5, 2, 0.3), b = rn(3, 2, 1.2), missing = rn(4, 2, 2.1);
    std::vector<PerformanceNote> played = {perf(a), perf(b), perf(missing)};
    const std::vector<float> audio = renderPerformance(played, voice, 6, 3.5);

    const ResynthNote falseNote = rn(2, 3, 1.2);              // D4 with B: not played
    const ResynthNote overtone = rn(4, 9, 0.3, true);         // B2 + 12 = B3 at the first onset
    ResynthNote cand = missing;
    cand.candidate = true;
    const std::vector<ResynthNote> notes = {a, b, falseNote, cand, overtone};
    const std::vector<ResynthFit> fit = fitResynthesis(notes, audio, kSr, 0.0, voice, 6);
    REQUIRE(fit.size() == notes.size());
    INFO("relGain a " << fit[0].relGain << " b " << fit[1].relGain << " false " << fit[2].relGain << " missing "
                      << fit[3].relGain << " overtone " << fit[4].relGain);
    CHECK(fit[0].relGain > 0.7);
    CHECK(fit[1].relGain > 0.7);
    CHECK(fit[2].relGain < 0.2);   // the false note explains nothing
    CHECK(fit[3].relGain > 0.7);   // the recording needs the missing note
    CHECK(fit[3].explained > 0.3);
    CHECK(fit[4].relGain < 0.2);   // the octave is the first note's overtone
    CHECK(fit[3].rise > fit[2].rise);
}

TEST_CASE("combined confidence: more model evidence = more confident, unmeasured notes keep theirs") {
    for (NoteModel m : {NoteModel::BasicPitch, NoteModel::Guitar}) {
        const double weak = combinedConfidence(m, 0.5, 0.1, 0.2, -1.0);
        const double strong = combinedConfidence(m, 0.5, 0.8, 0.6, -1.0);
        CHECK(strong > weak);
        CHECK(combinedConfidence(m, 0.5, 0.8, 0.6, 1.0) > combinedConfidence(m, 0.5, 0.8, 0.6, 0.0));
        CHECK(strong > 0.0);
        CHECK(strong < 1.0);
        CHECK(combinedConfidence(m, 0.42, -1.0, -1.0, 0.5) == Catch::Approx(0.42));
    }
}

TEST_CASE("model evidence is read from the activations at the note") {
    Activations acts;
    acts.frames = 100;
    acts.note.assign(100 * kBasicPitchPitches, 0.f);
    acts.onset.assign(100 * kBasicPitchPitches, 0.f);
    for (int f = 0; f < 100; ++f) acts.times.push_back(f * 0.0116);
    const int p = 60 - kBasicPitchMidiOffset;
    acts.onset[static_cast<size_t>(40) * kBasicPitchPitches + p] = 0.9f;
    for (int f = 40; f < 60; ++f) acts.note[static_cast<size_t>(f) * kBasicPitchPitches + p] = 0.5f;
    std::vector<DetectedNote> notes(2);
    notes[0].pitch = 60;
    notes[0].onsetS = 40 * 0.0116;
    notes[1].pitch = 62;
    notes[1].onsetS = 40 * 0.0116;
    measureModelEvidence(notes, acts);
    CHECK(notes[0].bpOnset == Catch::Approx(0.9));
    CHECK(notes[0].bpFrame == Catch::Approx(0.5));
    CHECK(notes[1].bpOnset == Catch::Approx(0.0));
}
