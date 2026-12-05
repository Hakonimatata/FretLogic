#pragma once
// Fretboard geometry and candidate generation.

#include <vector>

#include "core/instrument.h"

namespace fl {

// All positions that sound `pitch`, ordered from string 1 (highest) down.
std::vector<FretPosition> candidatePositions(int pitch, const Instrument& inst);

// All assignments of simultaneous pitches to distinct strings (aligned with
// `pitches`). maxSpan limits the distance in frets between the lowest and highest
// fretted (non-open) note; negative disables the limit.
std::vector<std::vector<FretPosition>> chordCandidates(const std::vector<int>& pitches, const Instrument& inst,
                                                       int maxSpan = 4);

int fretSpan(const std::vector<FretPosition>& positions);

// Distance from the nut to a fret (equal temperament).
double fretDistanceMm(double fret, double scaleLengthMm);

}  // namespace fl
