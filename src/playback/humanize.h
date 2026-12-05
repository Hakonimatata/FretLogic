#pragma once
// The organic part of tab playback: what makes a played guitar differ from a sequencer.
//
// - Strings are never exactly in tune: every string has a small fixed offset for the whole
//   song, and fretted notes are a little sharp (the string is stretched onto the fret).
// - A plucked string starts sharp and settles (tension modulation): a few cents at the
//   attack, more for harder plucks, gone after about 80 ms; then a slow, tiny drift.
// - Chords are strummed: the strings of a chord sound a few milliseconds apart, low to
//   high on a downstroke, high to low on an upstroke, alternating like a strumming hand.
//   Two-note pinches (bass + melody, fingerstyle) stay together.
// - Hands are not metronomes: onsets wander a few milliseconds.
//
// Everything is seeded, so a render is reproducible. ToneSettings::detune, ::strum and
// ::timing scale the three parts; 0 turns each off.

#include <vector>

#include "playback/performance.h"
#include "playback/sound.h"

namespace fl {

// Fixed tuning offset of a string (cents) for detune amount 0..1, plus fret stretch.
double stringDetuneCents(int string, int fret, double amount, unsigned seed = 7);

// Strum spread and timing looseness. Sets PerformanceNote::detuneCents from the string
// offsets plus a small per-note random part. Keeps the notes sorted by start time.
std::vector<PerformanceNote> humanize(std::vector<PerformanceNote> notes, const ToneSettings& tone,
                                      unsigned seed = 7);

// Pitch deviation (cents) at time t after the pluck: attack glide + slow drift.
struct PitchCurve {
    double glideCents = 0.0;  // at t = 0
    double glideTauS = 0.035;
    double driftCents = 0.0;  // amplitude of the slow wander
    double driftHz = 0.0;
    double driftPhase = 0.0;
    double at(double t) const;
};
// The curve for a note (velocity 0..1, detune amount 0..1, rng seed per note).
PitchCurve pitchCurveFor(double velocity, double amount, unsigned noteSeed);

// Re-reads x with a time-varying rate so its pitch follows `curve` (cubic interpolation).
void applyPitchCurve(std::vector<double>& x, double sampleRate, const PitchCurve& curve);

}  // namespace fl
