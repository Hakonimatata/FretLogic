#pragma once
// Hidden notes from repeated patterns (hypothesis -> verification).
//
// Fingerstyle music repeats: a bar that occurs several times usually has the same notes
// each time. When the other occurrences of a bar all have a note that this one lacks,
// the note was most likely played but missed by the note model (a soft inner voice under
// a ringing bass, a re-struck string). The pattern only proposes the note; the audio
// decides: the note's harmonics must rise at the expected onset and reach a level close
// to the same note in the repetitions.
//
// Bars are compared like tab/repetition.h: sets of (pitch, 16th position), similar when
// their Jaccard similarity reaches minSimilarity.

#include <vector>

#include "analysis/basic_pitch.h"
#include "core/notes.h"
#include "core/project.h"
#include "core/timing.h"

namespace fl {

struct PatternFillSettings {
    double minSimilarity = 0.5;  // bars that count as repetitions
    int minNotes = 3;            // bars with fewer notes are not compared
    int minRepeats = 2;          // a candidate needs at least this many repetitions with the note
    double minSupport = 0.5;     // ... and this share of all repetitions
    // Audio checks (see PatternCandidate). Chosen on the tuning songs only (army_dreamers,
    // loneliness: 16 of 39 candidates accepted, 10 right). Overtones are never accepted:
    // all five candidates there were false.
    double minRise = 1.2;        // energy after / before the expected onset
    double maxLevelDropDb = 9.5; // at most this much weaker than the note in the repetitions
    double minModelFrame = 0.15; // with activations: mean note activation after the onset
    double confidence = 0.5;     // confidence of an added note
};

struct PatternCandidate {
    int pitch = 0;
    Tick tick = 0;
    Tick durationTicks = 0;  // median of the repetitions
    double timeS = 0.0;      // expected onset (from the tempo map)
    int repeats = 0;         // repetitions of the bar
    int with = 0;            // ... that have the note
    double rise = 0.0;       // harmonic energy in [t+10, t+60] ms / [t-60, t-10] ms
    double levelDb = 0.0;    // harmonic level after the onset
    double refLevelDb = 0.0; // median level of the same note in the repetitions
    bool overtone = false;   // an octave, twelfth or double octave of a note sounding at t
    double modelOnset = -1;  // Basic Pitch onset activation near t (-1 = not available)
    double modelFrame = -1;  // mean Basic Pitch note activation in the 100 ms after t
    bool accepted = false;
};

// Candidates for the notes in [fromS, toS) (seconds of the recording). `audio` is mono at
// `sampleRate`; audioStartS is the recording time of its first sample.
std::vector<PatternCandidate> patternCandidates(const std::vector<TabNote>& notes, const TempoMap& map,
                                                const std::vector<float>& audio, int sampleRate, double audioStartS,
                                                double fromS, double toS, const PatternFillSettings& s = {},
                                                const Activations* acts = nullptr);

// Adds the accepted candidates to the project as detected notes (then re-fingers).
// Returns the number of notes added.
int fillFromPatterns(Project& p, const std::vector<float>& audio, int sampleRate, double audioStartS, double fromS,
                     double toS, const PatternFillSettings& s = {}, const Activations* acts = nullptr);

}  // namespace fl
