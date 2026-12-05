#include "core/timing.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fl {

void TimeSignature::validate() const {
    if (numerator < 1 || numerator > 32) throw std::invalid_argument("Invalid time signature numerator");
    static constexpr int kAllowed[] = {1, 2, 4, 8, 16, 32};
    if (std::find(std::begin(kAllowed), std::end(kAllowed), denominator) == std::end(kAllowed))
        throw std::invalid_argument("Unsupported time signature denominator");
}

TempoMap::TempoMap() : TempoMap(std::vector<double>{0.0, 0.5}) {}

TempoMap::TempoMap(std::vector<double> beatTimes, TimeSignature ts) : beats_(std::move(beatTimes)), ts_(ts) {
    if (beats_.size() < 2) throw std::invalid_argument("A tempo map needs at least two beats");
    for (size_t i = 1; i < beats_.size(); ++i)
        if (beats_[i] <= beats_[i - 1]) throw std::invalid_argument("Beat times must be strictly increasing");
    ts_.validate();
}

TempoMap TempoMap::constant(double bpm, double durationS, double offsetS, TimeSignature ts) {
    if (bpm <= 0) throw std::invalid_argument("BPM must be positive");
    const double period = 60.0 / bpm;
    const int count = std::max(2, static_cast<int>((durationS - offsetS) / period) + 2);
    std::vector<double> beats(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) beats[static_cast<size_t>(i)] = offsetS + i * period;
    return TempoMap(std::move(beats), ts);
}

void TempoMap::setTimeSignature(TimeSignature ts) {
    ts.validate();
    ts_ = ts;
}

bool TempoMap::isConstant() const {
    double lo = 1e9, hi = 0;
    for (size_t i = 1; i < beats_.size(); ++i) {
        const double d = beats_[i] - beats_[i - 1];
        lo = std::min(lo, d);
        hi = std::max(hi, d);
    }
    return hi - lo < 1e-6;
}

double TempoMap::averageBpm() const {
    return 60.0 * static_cast<double>(beats_.size() - 1) / (beats_.back() - beats_.front());
}

size_t TempoMap::segment(double seconds) const {
    auto it = std::upper_bound(beats_.begin(), beats_.end(), seconds);
    long i = static_cast<long>(it - beats_.begin()) - 1;
    i = std::clamp(i, 0L, static_cast<long>(beats_.size()) - 2);
    return static_cast<size_t>(i);
}

double TempoMap::bpmAt(double seconds) const {
    const size_t i = segment(seconds);
    return 60.0 / (beats_[i + 1] - beats_[i]);
}

double TempoMap::secondsToTicks(double seconds) const {
    const size_t i = segment(seconds);
    const double t0 = beats_[i], t1 = beats_[i + 1];
    return (static_cast<double>(i) + (seconds - t0) / (t1 - t0)) * static_cast<double>(kPPQ);
}

double TempoMap::ticksToSeconds(double ticks) const {
    const double beat = ticks / static_cast<double>(kPPQ);
    long i = static_cast<long>(std::floor(beat));
    i = std::clamp(i, 0L, static_cast<long>(beats_.size()) - 2);
    const double t0 = beats_[static_cast<size_t>(i)], t1 = beats_[static_cast<size_t>(i) + 1];
    return t0 + (beat - static_cast<double>(i)) * (t1 - t0);
}

}  // namespace fl
