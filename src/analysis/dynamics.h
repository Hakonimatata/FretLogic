#pragma once
// Played dynamics: how hard each note was plucked, measured in the recording.
//
// For every note the energy of its own first harmonics just after the onset
// (Goertzel, see harmonicEnergy) is taken in dB and compared with the loud notes of
// the same recording (90th percentile). The difference maps to a velocity 0..1, so a
// fingerstyle piece with soft inner voices and an accented melody keeps that shape
// both in the tab (TabNote::velocity) and in playback. Loudness is relative to the
// piece: a quiet recording of loud playing still has loud notes.

#include <vector>

#include "core/notes.h"

namespace fl {

struct DynamicsSettings {
    double windowS = 0.06;      // measured from onset + startS
    double startS = 0.005;
    double referencePercentile = 0.9;
    double referenceVelocity = 0.9;  // velocity of a note at the reference level
    double rangeDb = 24.0;      // a note this much quieter than the reference -> referenceVelocity - 0.75
    double minVelocity = 0.12;
};

// Level of one note in dB (relative units), from audio at sampleRate.
double noteLevelDb(const std::vector<float>& audio, int sampleRate, const DetectedNote& n,
                   const DynamicsSettings& st = {});

// Sets DetectedNote::velocity for every note. Note times must be relative to `audio`.
void estimateDynamics(std::vector<DetectedNote>& notes, const std::vector<float>& audio, int sampleRate,
                      const DynamicsSettings& st = {});

}  // namespace fl
