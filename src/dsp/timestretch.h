#pragma once
// Pitch-preserving time stretching (WSOLA: waveform-similarity overlap-add),
// used to slow down the original recording for practice/transcription.

#include <atomic>
#include <vector>

namespace fl {

// speed < 1 slows down (output is longer by 1/speed). speed == 1 returns the input.
// Returns an empty vector if `cancel` becomes true.
std::vector<float> timeStretch(const std::vector<float>& interleaved, int channels, int sampleRate, double speed,
                               const std::atomic<bool>* cancel = nullptr);

}  // namespace fl
