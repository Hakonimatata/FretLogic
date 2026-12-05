#pragma once
// Musical interpretation: tempo map from analysis, quantisation to the grid and
// building tab notes from detected notes. Measured times are never discarded:
// TabNote keeps onsetS/durationS next to the quantised ticks.

#include <vector>

#include "core/instrument.h"
#include "core/notes.h"
#include "core/project.h"
#include "core/timing.h"
#include "dsp/tempo.h"

namespace fl {

struct TempoChoice {
    double bpm = 120.0;
    bool variable = false;     // follow tracked beats instead of a constant grid
    double downbeatS = 0.0;    // time of bar 1, beat 1
    TimeSignature timeSignature;
};

// Pick tempo and the downbeat from the analysis. The downbeat is the tracked beat
// nearest to the first note (pickups can be fixed by the user afterwards).
TempoChoice chooseTempo(const TempoEstimate& est, double tempoFromNotes, double firstNoteS);

TempoMap buildTempoMap(const TempoChoice& choice, const std::vector<double>& trackedBeats, double durationS);

Tick quantizeTick(double ticks, Tick grid);

// Beat-list helpers for switching tempo octave on a variable tempo map.
std::vector<double> subdivideBeats(const std::vector<double>& beats, int parts);
std::vector<double> thinBeats(const std::vector<double>& beats, int keepEvery, double anchorS);

// New tab notes from detected notes (positions are placeholders until the
// fingering optimiser runs).
std::vector<TabNote> tabNotesFromDetected(const std::vector<DetectedNote>& detected, const TempoMap& tempo,
                                          Tick grid, const Instrument& inst, AnalysisMode mode);

// Recompute ticks of existing notes from their measured times (after a tempo or
// grid change). String/fret and user edits are kept.
void requantize(std::vector<TabNote>& notes, const TempoMap& tempo, Tick grid, AnalysisMode mode);

void sortNotes(std::vector<TabNote>& notes);

}  // namespace fl
