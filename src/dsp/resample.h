#pragma once
// Band-limited sample-rate conversion (windowed-sinc, rational polyphase table).

#include <vector>

namespace fl {

// Resample one channel. Quality: Kaiser-windowed sinc, ~16 zero crossings,
// cutoff at 95 % of the lower Nyquist frequency.
std::vector<float> resampleMono(const std::vector<float>& x, int srIn, int srOut);

// Interleaved multichannel resampling.
std::vector<float> resampleInterleaved(const std::vector<float>& x, int channels, int srIn, int srOut);

}  // namespace fl
