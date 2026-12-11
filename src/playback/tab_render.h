#pragma once

#include <cstddef>
#include <vector>

#include "playback/performance.h"
#include "playback/sound.h"

namespace fl {

// A part of the tab's sound, rendered on its own so a sound change is heard at once (the whole
// song follows in the background). The window starts `preRollS` early, so notes that ring into
// it and the effects' state (chorus, delay, reverb) are there; the LFOs keep the song's time.
struct TabWindow {
    double fromS = 0.0, toS = 0.0;  // the part, in the tab track's time
    double preRollS = 3.0;
};

// Interleaved stereo for [fromS, toS): (toS - fromS) * rate frames. `dryMono` is the whole
// guitar (before the effects) when it is known; else the notes around the window are rendered
// with `voice`. `perf` are the humanized performance notes of the whole song.
std::vector<float> renderTabWindow(const std::vector<PerformanceNote>& perf, const GuitarVoice& voice, int stringCount,
                                   const std::vector<float>* dryMono, const SoundSettings& sound, double bpm,
                                   const TabWindow& window);

// `base` (interleaved stereo) with `part` laid over it from `fromFrame`, crossfaded over
// `fadeFrames` at both ends. The result is at least as long as the part needs.
std::vector<float> spliceStereo(const std::vector<float>& base, const std::vector<float>& part, size_t fromFrame,
                                size_t fadeFrames);

}  // namespace fl
