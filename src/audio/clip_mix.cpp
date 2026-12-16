#include "audio/clip_mix.h"

#include <algorithm>
#include <cmath>

#include "core/warp.h"
#include "dsp/resample.h"
#include "dsp/timestretch.h"

namespace fl {

namespace {
// A warped clip's audio as it plays (core/warp.h): each straight piece of its map stretched
// or squeezed with the pitch kept (WSOLA), with a little of the audio around it so the
// pieces overlap and cross-fade over 10 ms where they meet. lengthFrames frames.
std::vector<float> renderWarped(const AudioClip& c, const AudioData& src, int rate, long lengthFrames) {
    const int sc = src.channels;
    std::vector<float> out(static_cast<size_t>(std::max(0L, lengthFrames)) * static_cast<size_t>(sc), 0.f);
    const long srcFrames = static_cast<long>(src.frames());
    const double xf = 0.005, margin = 0.05;  // cross-fade half width, context around a piece
    const std::vector<WarpSegment> segs = warpSegments(c);
    for (size_t k = 0; k < segs.size(); ++k) {
        const WarpSegment& seg = segs[k];
        const double speed = std::clamp(seg.speed(), kMinWarpSpeed, kMaxWarpSpeed);
        // The piece with its context, in the source.
        const double sFrom = c.sourceStartS + seg.srcFrom - (k > 0 ? margin : 0.0);
        const double sTo = c.sourceStartS + seg.srcTo + (k + 1 < segs.size() ? margin : 0.0);
        const long a = std::clamp(static_cast<long>(std::lround(sFrom * rate)), 0L, srcFrames);
        const long b = std::clamp(static_cast<long>(std::lround(sTo * rate)), a, srcFrames);
        if (b <= a) continue;
        std::vector<float> piece(src.interleaved.begin() + a * sc, src.interleaved.begin() + b * sc);
        if (std::abs(speed - 1.0) > 1e-4) piece = timeStretch(piece, sc, rate, speed);
        // Where the piece's first frame lands: its source start mapped through the piece's line.
        const double t0 = seg.timeFrom + (static_cast<double>(a) / rate - c.sourceStartS - seg.srcFrom) / speed;
        const long d0 = static_cast<long>(std::lround(t0 * rate));
        const long n = static_cast<long>(piece.size()) / sc;
        const double from = seg.timeFrom, to = seg.timeTo;
        const bool first = k == 0, last = k + 1 == segs.size();
        for (long i = 0; i < n; ++i) {
            const long d = d0 + i;
            if (d < 0 || d >= lengthFrames) continue;
            const double t = static_cast<double>(d) / rate;
            double w = 1.0;
            if (!first) w = std::min(w, std::clamp((t - (from - xf)) / (2 * xf), 0.0, 1.0));
            if (!last) w = std::min(w, std::clamp(((to + xf) - t) / (2 * xf), 0.0, 1.0));
            if (w <= 0.0) continue;
            for (int ch = 0; ch < sc; ++ch)
                out[static_cast<size_t>(d) * sc + ch] += static_cast<float>(w * piece[static_cast<size_t>(i) * sc + ch]);
        }
    }
    return out;
}
}  // namespace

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
        long src0 = std::lround(c.sourceStartS * sampleRate);
        long len = std::min<long>(std::lround(c.lengthS * sampleRate), static_cast<long>(src->frames()) - src0);
        std::vector<float> warped;
        if (!c.warp.empty()) {  // the clip as it plays, from frame 0
            len = std::lround(c.lengthS * sampleRate);
            warped = renderWarped(c, *src, sampleRate, len);
            src0 = 0;
        }
        if (len <= 0 || src0 < 0) continue;
        const int sc = src->channels;
        const float* base = warped.empty() ? src->interleaved.data() : warped.data();
        for (long i = 0; i < len; ++i) {
            const long d = dst0 + i;
            if (d < 0 || d >= static_cast<long>(frames)) continue;
            double g = c.gain;
            if (i < fade) g *= static_cast<double>(i) / fade;
            if (len - 1 - i < fade) g *= static_cast<double>(len - 1 - i) / fade;
            const float* s = base + static_cast<size_t>(src0 + i) * static_cast<size_t>(sc);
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
