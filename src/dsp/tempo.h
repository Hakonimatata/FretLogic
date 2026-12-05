#pragma once
// Tempo estimation and beat tracking.
//
// Tempo: autocorrelation of the onset envelope weighted by a log-Gaussian
// tempo prior (centre 120 BPM). Beats: dynamic-programming beat tracker.
// Reference: D. P. W. Ellis, "Beat Tracking by Dynamic Programming",
// J. New Music Research 36(1), 2007.

#include <vector>

#include "dsp/onset.h"

namespace fl {

struct TempoEstimate {
    double bpm = 0.0;
    double confidence = 0.0;  // 0..1, peak prominence of the weighted autocorrelation
    std::vector<double> beatTimes;  // seconds
};

TempoEstimate estimateTempo(const OnsetEnvelope& env, double minBpm = 50.0, double maxBpm = 220.0,
                            double priorBpm = 120.0);

// Same estimate from note onset times (useful when the audio envelope is weak).
double tempoFromOnsets(const std::vector<double>& onsetTimes, double minBpm = 50.0, double maxBpm = 220.0);

// Least-squares constant tempo through beat times: returns {period, offset}.
std::pair<double, double> fitConstantBeats(const std::vector<double>& beats);

}  // namespace fl
