#include "app/warp.h"

#include <algorithm>
#include <cmath>

#include "app/clips.h"
#include "core/warp.h"
#include "tab/quantize.h"

namespace fl {

namespace {

AudioClip* findMutable(Project& p, const std::string& id) {
    for (AudioClip& c : p.clips)
        if (c.id == id) return &c;
    return nullptr;
}

// The notes from the clip's lane inside it follow the audio from map `before` to `after`.
void notesFollow(Project& p, const AudioClip& before, const AudioClip& after) {
    const Tick grid = gridTicks(p.settings.grid);
    bool moved = false;
    for (TabNote& n : p.notes) {
        if (n.sourceLane != before.lane || n.onsetS < before.startS || n.onsetS >= before.endS()) continue;
        const double on = timelineAt(after, sourceAt(before, n.onsetS));
        const double off = timelineAt(after, sourceAt(before, std::min(n.onsetS + n.durationS, before.endS())));
        if (std::abs(on - n.onsetS) < 1e-9 && std::abs(off - (n.onsetS + n.durationS)) < 1e-9) continue;
        n.onsetS = on;
        n.durationS = std::max(0.01, off - on);
        const Tick start = std::max<Tick>(0, quantizeTick(p.tempoMap.secondsToTicks(on), grid));
        const Tick end = quantizeTick(p.tempoMap.secondsToTicks(on + n.durationS), grid);
        n.startTick = start;
        n.durationTicks = std::max(grid, end - start);
        moved = true;
    }
    if (moved) sortNotes(p.notes);
}

}  // namespace

std::optional<int> addWarpMarker(Project& p, const std::string& clipId, double atS) {
    materializeClips(p);
    AudioClip* c = findMutable(p, clipId);
    if (!c) return std::nullopt;
    const double t = atS - c->startS;
    if (t < kMinWarpGapS || t > c->lengthS - kMinWarpGapS) return std::nullopt;
    const WarpMarker m{warpSource(*c, t), t};
    for (const WarpMarker& o : c->warp)
        if (std::abs(o.timeS - t) < kMinWarpGapS) return std::nullopt;
    const auto at = std::lower_bound(c->warp.begin(), c->warp.end(), t,
                                     [](const WarpMarker& a, double v) { return a.timeS < v; });
    const int index = static_cast<int>(at - c->warp.begin());
    c->warp.insert(at, m);
    return index;
}

std::pair<double, double> warpMarkerRoom(const AudioClip& c, int index) {
    if (index < 0 || index >= static_cast<int>(c.warp.size())) return {c.startS, c.startS};
    const WarpMarker& m = c.warp[static_cast<size_t>(index)];
    const WarpMarker prev = index > 0 ? c.warp[static_cast<size_t>(index) - 1] : WarpMarker{0.0, 0.0};
    const bool hasNext = index + 1 < static_cast<int>(c.warp.size());
    double lo = prev.timeS + kMinWarpGapS;
    double hi = hasNext ? c.warp[static_cast<size_t>(index) + 1].timeS - kMinWarpGapS : c.lengthS - kMinWarpGapS;
    // The piece before: (m.sourceS - prev.sourceS) of audio in (t - prev.timeS) of time.
    const double before = m.sourceS - prev.sourceS;
    lo = std::max(lo, prev.timeS + before / kMaxWarpSpeed);
    hi = std::min(hi, prev.timeS + before / kMinWarpSpeed);
    if (hasNext) {
        const WarpMarker& next = c.warp[static_cast<size_t>(index) + 1];
        const double after = next.sourceS - m.sourceS;
        lo = std::max(lo, next.timeS - after / kMinWarpSpeed);
        hi = std::min(hi, next.timeS - after / kMaxWarpSpeed);
    }
    hi = std::min(hi, c.lengthS - kMinWarpGapS);  // inside the clip (markers past its end are not shown)
    if (hi < lo) hi = lo = m.timeS;
    return {c.startS + lo, c.startS + hi};
}

AudioClip warpedPreview(const AudioClip& c, int index, double toS) {
    AudioClip out = c;
    if (index < 0 || index >= static_cast<int>(c.warp.size())) return out;
    const auto [lo, hi] = warpMarkerRoom(c, index);
    out.warp[static_cast<size_t>(index)].timeS = std::clamp(toS, lo, hi) - c.startS;
    return out;
}

bool moveWarpMarker(Project& p, const std::string& clipId, int index, double toS) {
    materializeClips(p);
    AudioClip* c = findMutable(p, clipId);
    if (!c || index < 0 || index >= static_cast<int>(c->warp.size())) return false;
    const AudioClip before = *c;
    *c = warpedPreview(before, index, toS);
    if (*c == before) return false;
    notesFollow(p, before, *c);
    return true;
}

bool removeWarpMarker(Project& p, const std::string& clipId, int index) {
    materializeClips(p);
    AudioClip* c = findMutable(p, clipId);
    if (!c || index < 0 || index >= static_cast<int>(c->warp.size())) return false;
    const AudioClip before = *c;
    c->warp.erase(c->warp.begin() + index);
    notesFollow(p, before, *c);
    return true;
}

bool clearWarp(Project& p, const std::string& clipId) {
    materializeClips(p);
    AudioClip* c = findMutable(p, clipId);
    if (!c || c->warp.empty()) return false;
    const AudioClip before = *c;
    c->warp.clear();
    notesFollow(p, before, *c);
    return true;
}

}  // namespace fl
