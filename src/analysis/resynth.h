#pragma once
// Analysis by synthesis: does the tab sound like the recording?
//
// Every note of the tab is played on its own through a guitar voice (the sampled guitar
// when installed) and turned into a semitone spectrogram patch: its fundamental, its
// overtones and its decay, as a guitar plays them. The recording is explained as a sum
// of those patches, one gain per note, fitted with multiplicative updates that minimise
// the KL divergence (NMF with fixed, time-varying templates).
//
// - A note the recording does not support ends with a small gain and explains little of
//   its patch: a candidate for removal.
// - A candidate note (from the note model at looser thresholds, or from repeated bars)
//   that the recording needs gets a large gain and explains much: a candidate to add.
// Because each patch carries its note's overtones, an octave or a twelfth above a played
// note is already explained by that note and gains nothing; that is what a plain
// "energy at this pitch" test cannot tell.

#include <string>
#include <vector>

#include "core/notes.h"
#include "playback/performance.h"

namespace fl {

// Magnitude per semitone (MIDI kLo ... kLo + kBins - 1) in frames of hopS seconds.
struct SemitoneGram {
    static constexpr int kLo = 28, kBins = 81;
    int frames = 0;
    double hopS = 0.02;
    std::vector<float> mag;  // frames x kBins
    float at(int f, int b) const { return mag[static_cast<size_t>(f) * kBins + static_cast<size_t>(b)]; }
};

// audio: mono at sampleRate (22.05 kHz expected; others are fine). Frame f covers
// [f * hop, f * hop + 4096 samples at 22.05 kHz).
SemitoneGram semitoneGram(const std::vector<float>& audio, int sampleRate);

struct ResynthNote {
    int pitch = 0;
    double onsetS = 0.0, durationS = 0.25;  // recording time
    FretPosition position;
    bool candidate = false;  // not in the tab: proposed
};

struct ResynthFit {
    double gain = 0.0;       // fitted gain (templates are rendered at velocity 0.8)
    double relGain = 0.0;    // gain / median gain of the tab notes within 5 s
    double explained = 0.0;  // share of the patch's error the note removes (KL, 0 ... 1)
    // Rise at the onset the other notes do not predict, relative to the level after it
    // (0 ... 1): a new pluck rises, a note that is just still ringing does not.
    double rise = 0.0;
};

struct ResynthSettings {
    int iterations = 40;
    double maxNoteS = 2.0;  // longest rendered patch
    // Decisions for fl_bench --resynth (the app does not use them: on the benchmark the fit
    // did not separate right from wrong notes well enough; see ideas/runde6-resultat.md).
    double removeRelGain = 0.0;    // remove a tab note below this relative gain (0 = never)
    double removeExplained = 0.0;  // ... and below this explained share
    double addRelGain = 1e9;       // add a candidate above this relative gain
    double addExplained = 1e9;     // ... and above this explained share
};

// audio: mono recording at sampleRate, starting at audioStartS of recording time.
std::vector<ResynthFit> fitResynthesis(const std::vector<ResynthNote>& notes, const std::vector<float>& audio,
                                       int sampleRate, double audioStartS, const GuitarVoice& voice,
                                       int stringCount, const ResynthSettings& s = {});

}  // namespace fl
