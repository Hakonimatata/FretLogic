#pragma once
// Detection of legato techniques: hammer-on, pull-off and slide.
//
// A legato note continues from the previous note on the same string without a
// new pluck. These measurements decide:
//
//  * attack strength: the spectral-flux onset envelope (STFT, log magnitude) at
//    the note's onset, relative to the typical plucked attack in the recording.
//    A pluck produces a broadband transient; a hammer-on or pull-off produces a
//    weaker one (used for slides; on the benchmark it hardly separates legato).
//  * energy continuity: the energy of the new pitch's harmonics just after the
//    onset compared with the old pitch's just before (Goertzel on the audio). A
//    re-plucked string jumps (median ~14x on the benchmark), a legato note continues
//    (median ~0.5x). This is the strongest single cue.
//  * source decay: the old pitch's energy just after the onset compared with just
//    before. One string sounds one pitch, so a legato note silences the old one
//    (median 0.1x); a note plucked on another string leaves it ringing (~1x). This
//    removes most false legato marks on the guitar model's notes, which end a
//    note where the next one starts even when its string rings on.
//  * pitch path: Basic Pitch's contour output (3 bins per semitone). During a
//    slide the strongest contour bin passes through the frets in between; for a
//    hammer-on/pull-off it jumps directly.
//
// The source note must end (or hand over) close to the legato note's onset and lie
// within a few semitones of it. Hammer-ons and pull-offs are decided by legatoScore()
// (energy jump and source decay); slides by the pitch path, attack and continuity.

#include <vector>

#include "analysis/basic_pitch.h"
#include "analysis/guitar_model.h"
#include "core/notes.h"
#include "dsp/onset.h"

namespace fl {

struct TechniqueSettings {
    double legatoAttackRatio = 0.9;   // attack below this fraction of the median pluck = not plucked
                                      // (slides; hammer-ons/pull-offs only without audio)
    double legatoOnsetMax = 1.01;     // Basic Pitch onset activation must also be below this (no audio)
    double legatoScoreMin = 0.4;      // hammer-on/pull-off when legatoScore() is above this
    double legatoAttackMax = 2.0;     // ... and the attack is below this (twice a typical pluck)
    int maxLegatoInterval = 3;        // semitones (hammer-on / pull-off)
    int maxSlideInterval = 7;
    double handoverS = 0.05;          // source note must end within this of the new onset
    double chordS = 0.04;             // other onsets this close = the note was plucked with them
    double chordOnsetMin = 0.3;       // ... unless their model onset is weaker than this
    double continuityMax = 2.5;       // energy jump new/old harmonics must be below this (0 = off)
    int slideMinFrames = 3;           // contour frames between the two pitches
    double slideSalience = 0.25;
    // Second chance for hammer-ons and pull-offs whose source the note model ended early
    // or let ring past the new onset (no clear transient, the pitch just changes): a source
    // within maxLegatoInterval ending within this of the onset (0 = off). The audio then
    // decides with legatoScore() above looseScoreMin. Chosen on the tuning songs (both note
    // models pooled, legato F1 0.69 -> 0.75); held-out legato F1 0.38 -> 0.44
    // (ideas/runde7-resultat.md).
    double looseHandoverS = 0.25;
    double looseScoreMin = 0.8;
};

// Attack strength (max of the onset envelope around time t, seconds relative to the envelope).
double attackStrength(const OnsetEnvelope& env, double t);

// A possible legato note: a single note (not plucked with a chord) that follows a
// note close in pitch which ends around its onset, with the evidence for each cue.
struct LegatoCandidate {
    size_t note = 0, source = 0;  // indices into the onset-sorted notes
    int interval = 0;             // semitones (absolute)
    double attack = 0.0;          // spectral-flux attack / median attack of the recording
    int glide = 0;                // glideFrames between the two pitches
    double jump = 0.0;            // energyJump (needs audio)
    double sourceDecay = 0.0;     // source pitch energy just after the onset / just before (needs audio)
    double bpOnset = 0.0;         // Basic Pitch onset activation at the note's pitch
    double bpSourceBefore = 0.0, bpSourceAfter = 0.0;  // Basic Pitch note activation of the source pitch
    // Guitar model (0 without its rolls).
    double gOnset = 0.0, gVelocity = 0.0, gSourceVelocity = 0.0;
    double gSourceAfter = 0.0, gNewBefore = 0.0;  // frame activation: source after, new pitch before the onset
    bool looseHandover = false;  // found by the second chance (TechniqueSettings::looseHandoverS)
};

// Evidence for a hammer-on or pull-off (log-odds; > 0 = more likely legato than plucked):
//   z = -1.3 - 1.7 log10(energy jump) - 1.5 log10(max(0.05, source decay))   (interval >= 2)
//   z = -1.3 - 1.7 log10(energy jump) + 3.1                       (a semitone)
// A legato note continues the string's energy (small jump) and silences the old
// pitch on that string (small decay); a note plucked on another string jumps, and
// the old note rings on. Fitted (logistic regression) on the candidates of
// army_dreamers and loneliness with both note models; measured on the other four
// benchmark songs: ideas/runde4-resultat.md.
double legatoScore(const LegatoCandidate& c);

// Sorts notes by onset, fills pluck and returns the legato candidates.
std::vector<LegatoCandidate> legatoCandidates(std::vector<DetectedNote>& notes, const Activations& acts,
                                              const OnsetEnvelope& env, const TechniqueSettings& st = {},
                                              const std::vector<float>* audio22k = nullptr,
                                              const GuitarRolls* rolls = nullptr);

// Fills pluck, technique and fromPitch. Note times must be relative to the
// activations/envelope (i.e. before shifting to recording time).
// audio22k (optional): the analysed audio at 22.05 kHz, used for the energy-continuity cue.
// rolls (optional): the guitar model's outputs, when it found the notes.
void detectTechniques(std::vector<DetectedNote>& notes, const Activations& acts, const OnsetEnvelope& env,
                      const TechniqueSettings& st = {}, const std::vector<float>* audio22k = nullptr,
                      const GuitarRolls* rolls = nullptr);

// Energy of the first harmonics of a pitch in [t0, t1] (Goertzel), audio at sampleRate.
double harmonicEnergy(const std::vector<float>& audio, int sampleRate, int pitch, double t0, double t1);
// Ratio of the new note's harmonic energy just after its onset to the previous
// note's harmonic energy just before it. Re-plucks jump; legato stays continuous.
double energyJump(const std::vector<float>& audio, int sampleRate, int fromPitch, int toPitch, double onsetS);

// Number of contour frames whose strongest bin lies strictly between the two pitches
// in [t0, t1] (exposed for tests).
int glideFrames(const Activations& acts, int fromPitch, int toPitch, double t0, double t1, double salience);

}  // namespace fl
