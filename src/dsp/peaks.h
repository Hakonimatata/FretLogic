#pragma once
// Multi-resolution min/max peaks for fast waveform drawing at any zoom level.

#include <vector>

namespace fl {

class WaveformPeaks {
public:
    WaveformPeaks() = default;
    WaveformPeaks(std::vector<float> mono, int sampleRate);

    int sampleRate() const { return sampleRate_; }
    double durationS() const { return sampleRate_ ? static_cast<double>(samples_.size()) / sampleRate_ : 0.0; }
    const std::vector<float>& samples() const { return samples_; }
    float absPeak() const { return absPeak_; }

    // Min/max for nColumns consecutive pixel columns starting at startS.
    // Columns outside the signal are 0.
    void columns(double startS, double secondsPerColumn, int nColumns, std::vector<float>& mins,
                 std::vector<float>& maxs) const;

private:
    struct Level {
        int bucket;
        std::vector<float> mins, maxs;
    };
    std::vector<float> samples_;
    int sampleRate_ = 0;
    float absPeak_ = 0.f;
    std::vector<Level> levels_;
};

}  // namespace fl
