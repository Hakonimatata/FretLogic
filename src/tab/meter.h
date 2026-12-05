#pragma once
// Meter (time signature), tempo octave and bar-1 position from the tracked pulse.
//
// The beat tracker finds the fastest steady pulse (often eighth notes in a slow
// fingerstyle piece, e.g. 132 BPM for a 66 BPM waltz). Downbeats are where the bass
// is played and held: every pulse gets an accent = sum over notes starting on it of
// activation x duration, with full weight in the instrument's lowest octave and
// little weight above. For every bar length L (2, 3, 4, 6, 8 pulses) and phase the
// contrast between accents on and off the downbeat is scored, multiplied by a prior
// on bar duration (flat from 1.7 to 5 s, so a 3-pulse half bar of 1.4 s loses to the
// full 6-pulse bar). Bass notes that change the bass pitch add to the accent (the
// harmony changes at bar lines), which tells a 4.4 s bar from its 2.2 s half.
// The phase is found by dynamic programming, not fixed: a pulse may be "held" (the
// beat before it stretched over it, as in a fermata) so bar lines stay on the music
// after the tempo stretches. L maps to a time signature and a beat of 1 or 2 pulses:
//   2 -> 2/4, 3 -> 3/4, 4 -> 4/4 (beat = pulse); 6 -> 3/4, 8 -> 4/4 (beat = 2 pulses,
//   only when the pulse is faster than 110 BPM, i.e. the tracker found eighth notes).
// Not confident (the caller keeps its time signature and the pulse as the beat) when
// the contrast is weak, another bar length scores almost as well, or bar 1 would
// start before the recording.
// Tuned on benchmark/army_dreamers and benchmark/loneliness (bar lines and tempo octave).

#include <vector>

#include "core/notes.h"
#include "core/timing.h"

namespace fl {

struct MeterEstimate {
    bool confident = false;      // false: keep the previous time signature and pulse tempo
    TimeSignature timeSignature;
    int pulsesPerBar = 4;
    int pulsesPerBeat = 1;
    double downbeatS = 0.0;      // first bar line (at or before the first note)
    std::vector<double> beats;   // beat times (every pulsesPerBeat-th pulse) from the downbeat on
    double score = 0.0;          // contrast x prior of the chosen candidate
    double runnerUp = 0.0;       // best score of a different bar length
};

// pulses: tracked beat times (seconds, increasing). notes: detected notes (recording time).
// lowestPitch: the instrument's lowest pitch (for the bass register).
MeterEstimate estimateMeter(const std::vector<double>& pulses, const std::vector<DetectedNote>& notes,
                            int lowestPitch);

}  // namespace fl
