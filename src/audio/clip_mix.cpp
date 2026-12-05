#include "audio/clip_mix.h"

#include <algorithm>
#include <cmath>

#include "dsp/resample.h"

namespace fl {

AudioData mixClips(const std::vector<AudioClip>& clips,
                   const std::map<std::string, std::shared_ptr<const AudioData>>& sources, int sampleRate,
                   int channels, double fadeS) {
    AudioData out;
    out.sampleRate = sampleRate;
    out.channels = std::clamp(channels, 1, 2);
    double end = 0.0;
    for (const AudioClip& c : clips)
        if (sources.count(c.take)) end = std::max(end, c.endS());
    const size_t frames = static_cast<size_t>(std::ceil(end * sampleRate));
    out.interleaved.assign(frames * static_cast<size_t>(out.channels), 0.f);
    // Sources at the mix rate, resampled once per call.
    std::map<std::string, AudioData> resampled;
    auto at = [&](const std::string& take) -> const AudioData* {
        const auto it = sources.find(take);
        if (it == sources.end() || !it->second || it->second->frames() == 0) return nullptr;
        if (it->second->sampleRate == sampleRate) return it->second.get();
        auto r = resampled.find(take);
        if (r == resampled.end()) {
            AudioData a;
            a.channels = it->second->channels;
            a.sampleRate = sampleRate;
            a.interleaved = resampleInterleaved(it->second->interleaved, a.channels, it->second->sampleRate, sampleRate);
            r = resampled.emplace(take, std::move(a)).first;
        }
        return &r->second;
    };
    const long fade = std::max(1L, std::lround(fadeS * sampleRate));
    for (const AudioClip& c : clips) {
        if (c.muted || c.lengthS <= 0) continue;
        const AudioData* src = at(c.take);
        if (!src) continue;
        const long dst0 = std::lround(c.startS * sampleRate);
        const long src0 = std::lround(c.sourceStartS * sampleRate);
        const long len = std::min<long>(std::lround(c.lengthS * sampleRate), static_cast<long>(src->frames()) - src0);
        if (len <= 0 || src0 < 0) continue;
        const int sc = src->channels;
        for (long i = 0; i < len; ++i) {
            const long d = dst0 + i;
            if (d < 0 || d >= static_cast<long>(frames)) continue;
            double g = c.gain;
            if (i < fade) g *= static_cast<double>(i) / fade;
            if (len - 1 - i < fade) g *= static_cast<double>(len - 1 - i) / fade;
            const float* s = &src->interleaved[static_cast<size_t>(src0 + i) * static_cast<size_t>(sc)];
            float* o = &out.interleaved[static_cast<size_t>(d) * static_cast<size_t>(out.channels)];
            if (out.channels == 1) {
                float m = 0.f;
                for (int k = 0; k < sc; ++k) m += s[k];
                o[0] += static_cast<float>(g * m / sc);
            } else {
                o[0] += static_cast<float>(g * s[0]);
                o[1] += static_cast<float>(g * s[sc > 1 ? 1 : 0]);
            }
        }
    }
    return out;
}

}  // namespace fl
