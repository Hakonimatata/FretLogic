#pragma once
// The Attack and Sustain controls as changes to a note's level over time. Both voices use
// them, so the knobs do the same thing on the synth and on the sampled guitars, and the
// envelope picture in the right panel shows it.
//
// Attack (ToneSettings::attack: 0 soft finger ... 1 pick or nail; 0.35 leaves the voice as
// it is):
// - Below 0.35 the onset rises over up to 25 ms, and the first ~100 ms are held back by up
//   to 7 dB: the round onset of the flesh of a finger.
// - Above 0.35 the first ~60 ms get up to +6 dB: the snap of a pick.
// - After about 150 ms the level is the same.
//
// Sustain (ToneSettings::sustain, x0.5 ... x1.6) multiplies the time a held note takes to
// die away. A recorded note (the sampled guitars) decays by itself, so its natural decay
// rate is measured from the rendered note and the level is tilted until the decay takes
// `sustain` times as long. The boost is capped at +15 dB. The synth changes its string loss
// instead (karplus.cpp).

#include <cstddef>
#include <vector>

namespace fl {

// Level factor at t seconds after the onset.
double attackGain(double t, double attack);
// Multiplies x (from sample `onset`) by attackGain.
void applyAttack(std::vector<double>& x, double sampleRate, double attack, size_t onset = 0);

// How fast x falls between samples `from` and `to`, in dB per second (a line fitted to
// 10 ms RMS levels). 0 when it does not fall or the span is shorter than 150 ms.
double decayRateDbPerS(const std::vector<double>& x, double sampleRate, size_t from, size_t to);

// Tilts the held part of a recorded note so that it decays `sustain` times as slowly. The
// level reached at `releaseAt` (note off) is kept for the rest of the note, so the release
// starts from where the held part ended.
void applySustain(std::vector<double>& x, double sampleRate, double sustain, size_t releaseAt);

}  // namespace fl

namespace fl {

struct ToneSettings;

// The amplitude envelope (ToneSettings::env*), as Serum draws it: a rise over A, a hold of H,
// a fall over D to the level S, kept until the note ends (noteDurS) and from then on (the
// string's damping does the release). curve bends a segment: 0 straight, > 0 most of the
// change early, < 0 most of it late.
double envelopeBend(double u, double curve);  // 0 ... 1 -> 0 ... 1
double ampEnvelopeGain(double t, double noteDurS, const ToneSettings& tone);
// Multiplies a note (samples from its onset) by ampEnvelopeGain; nothing to do when the
// envelope is at its defaults (ToneSettings::envelopeActive).
void applyAmpEnvelope(std::vector<float>& x, double sampleRate, double noteDurS, const ToneSettings& tone);

}  // namespace fl
