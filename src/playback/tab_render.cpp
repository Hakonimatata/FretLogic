#include "playback/tab_render.h"

#include <algorithm>
#include <cmath>

#include "playback/effects.h"

namespace fl {

std::vector<float> renderTabWindow(const std::vector<PerformanceNote>& perf, const GuitarVoice& voice, int stringCount,
                                   const std::vector<float>* dryMono, const SoundSettings& sound, double bpm,
                                   const TabWindow& window) {
    const int rate = voice.sampleRate();
    const double origin = std::max(0.0, window.fromS - std::max(0.0, window.preRollS));
    const size_t skip = static_cast<size_t>(std::lround((window.fromS - origin) * rate));
    const size_t frames = static_cast<size_t>(std::max(0L, std::lround((window.toS - window.fromS) * rate)));
    const size_t first = static_cast<size_t>(std::lround(origin * rate));
    const size_t length = skip + frames;
    std::vector<float> mono(length, 0.f);
    if (dryMono) {
        for (size_t i = 0; i < length && first + i < dryMono->size(); ++i) mono[i] = (*dryMono)[first + i];
    } else {
        // The notes that start in the pre-roll or the window, at their own times (each pluck's
        // variation is seeded by its time). A note that starts before the pre-roll is left out.
        std::vector<PerformanceNote> part;
        for (const PerformanceNote& n : perf)
            if (n.startS >= origin && n.startS < window.toS) part.push_back(n);
        if (!part.empty()) {
            std::vector<float> r = renderPerformance(part, voice, stringCount, 0.0, origin);
            r.resize(length, 0.f);
            mono = std::move(r);
        }
    }
    const std::vector<float> wet = processTabSound(mono, rate, sound, bpm, origin);
    std::vector<float> out(2 * frames, 0.f);
    for (size_t i = 0; i < 2 * frames && 2 * skip + i < wet.size(); ++i) out[i] = wet[2 * skip + i];
    return out;
}

std::vector<float> spliceStereo(const std::vector<float>& base, const std::vector<float>& part, size_t fromFrame,
                                size_t fadeFrames) {
    const size_t partFrames = part.size() / 2;
    std::vector<float> out = base;
    if (out.size() < 2 * (fromFrame + partFrames)) out.resize(2 * (fromFrame + partFrames), 0.f);
    const size_t fade = std::min(fadeFrames, partFrames / 2);
    for (size_t i = 0; i < partFrames; ++i) {
        float g = 1.f;  // how much of the new part is heard
        if (fade > 0 && i < fade) g = static_cast<float>(i + 1) / static_cast<float>(fade + 1);
        if (fade > 0 && i >= partFrames - fade) g = std::min(g, static_cast<float>(partFrames - i) / static_cast<float>(fade + 1));
        for (size_t ch = 0; ch < 2; ++ch) {
            float& o = out[2 * (fromFrame + i) + ch];
            o = o + g * (part[2 * i + ch] - o);
        }
    }
    return out;
}

}  // namespace fl
