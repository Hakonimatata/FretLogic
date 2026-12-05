#pragma once
// Mixes the audio clips of a project (core/project.h) into one recording: what the
// waveform shows, the transport plays and the analysis hears.

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "audio/audio_file.h"
#include "core/project.h"

namespace fl {

// Sum of the unmuted clips at `sampleRate` with `channels` (1 or 2). Sources are keyed by
// AudioClip::take ("" = main recording) and resampled when their rate differs. Clip
// edges get short fades so cuts do not click. Missing sources are skipped.
AudioData mixClips(const std::vector<AudioClip>& clips,
                   const std::map<std::string, std::shared_ptr<const AudioData>>& sources, int sampleRate,
                   int channels, double fadeS = 0.004);

}  // namespace fl
