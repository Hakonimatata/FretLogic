#pragma once
// Beat tracking that follows a free (rubato) performance.
//
// The audio beat tracker (dsp/tempo.h, Ellis 2007) assumes one global period and
// pulls every beat towards it, so a piece that slows down, speeds up or holds a
// fermata drifts off its grid. This tracker works on the detected notes instead:
//
//   * note onsets are grouped into events (chords and rolls) with a salience
//     (louder, more notes, bass notes, clear onsets = stronger);
//   * a beat path is a chain of events; a step from event a to event b covers
//     m = 1..4 beats of length (t_b - t_a) / m, so beats can fall where nothing is
//     played (held notes, rests);
//   * dynamic programming maximises the salience of events on beats, minus a cost
//     for changing the beat length from one step to the next (second order: a
//     gradual ritardando is cheap, a jump is expensive) and a weak pull towards
//     the global pulse so the tempo octave stays put.
//
// The result is the pulse (often eighth notes in slow fingerstyle); meter.h then
// groups it into beats and bars. Tuned on benchmark/loneliness (rubato, fermatas)
// and benchmark/army_dreamers (steady).

#include <vector>

#include "core/notes.h"

namespace fl {

struct PulseTrack {
    std::vector<double> pulses;  // seconds, increasing; covers the notes (empty if not enough notes)
    double period = 0.0;         // median pulse length (s)
    double steadiness = 0.0;     // 0..1: 1 = constant tempo, lower = rubato
};

// notes: detected notes (recording time). globalPeriodS: pulse length from the audio
// tempo estimate (> 0). durationS: recording length (pulses are extended to it).
PulseTrack trackPulses(const std::vector<DetectedNote>& notes, double globalPeriodS, double durationS);

}  // namespace fl
