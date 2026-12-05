#pragma once
// Musical time: time signatures and the tempo map.
//
// The tempo map is a list of quarter-note beat times in seconds, so variable
// tempo is supported from the start. Musical positions are ticks (kPPQ per
// quarter note). Measured times (seconds) and musical positions (ticks) are kept
// separate throughout the application; this module converts between them.

#include <cstdint>
#include <string>
#include <vector>

namespace fl {

using Tick = int64_t;
constexpr Tick kPPQ = 960;

struct TimeSignature {
    int numerator = 4;
    int denominator = 4;
    void validate() const;
    Tick ticksPerBar() const { return numerator * kPPQ * 4 / denominator; }
    Tick ticksPerBeat() const { return kPPQ * 4 / denominator; }
    std::string toString() const { return std::to_string(numerator) + "/" + std::to_string(denominator); }
    bool operator==(const TimeSignature&) const = default;
};

class TempoMap {
public:
    TempoMap();  // 120 BPM from t = 0
    // beatTimes: quarter-note beat times, strictly increasing, at least two.
    explicit TempoMap(std::vector<double> beatTimes, TimeSignature ts = {});
    static TempoMap constant(double bpm, double durationS, double offsetS = 0.0, TimeSignature ts = {});

    const std::vector<double>& beatTimes() const { return beats_; }
    const TimeSignature& timeSignature() const { return ts_; }
    void setTimeSignature(TimeSignature ts);

    bool isConstant() const;
    double averageBpm() const;
    double bpmAt(double seconds) const;
    double firstBeat() const { return beats_.front(); }

    // Fractional tick position of a time (not rounded; quantization is separate).
    double secondsToTicks(double seconds) const;
    double ticksToSeconds(double ticks) const;
    Tick barStartTick(int barIndex) const { return barIndex * ts_.ticksPerBar(); }

    bool operator==(const TempoMap&) const = default;

private:
    size_t segment(double seconds) const;
    std::vector<double> beats_;
    TimeSignature ts_;
};

}  // namespace fl
