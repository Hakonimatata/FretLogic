#include "core/warp.h"

#include <algorithm>

namespace fl {

namespace {
// The map's corners: (0, 0) and the markers, in time order.
std::vector<WarpMarker> corners(const AudioClip& c) {
    std::vector<WarpMarker> pts;
    pts.reserve(c.warp.size() + 1);
    pts.push_back({0.0, 0.0});
    for (const WarpMarker& m : c.warp)
        if (m.timeS > pts.back().timeS && m.sourceS > pts.back().sourceS) pts.push_back(m);
    return pts;
}
}  // namespace

double warpSource(const AudioClip& c, double t) {
    if (c.warp.empty()) return t;
    const std::vector<WarpMarker> pts = corners(c);
    if (t <= 0.0) return t * (pts.size() > 1 ? (pts[1].sourceS / pts[1].timeS) : 1.0);
    for (size_t i = 1; i < pts.size(); ++i)
        if (t < pts[i].timeS) {
            const WarpMarker &a = pts[i - 1], &b = pts[i];
            return a.sourceS + (t - a.timeS) * (b.sourceS - a.sourceS) / (b.timeS - a.timeS);
        }
    return pts.back().sourceS + (t - pts.back().timeS);
}

double warpTime(const AudioClip& c, double s) {
    if (c.warp.empty()) return s;
    const std::vector<WarpMarker> pts = corners(c);
    if (s <= 0.0) return s * (pts.size() > 1 ? (pts[1].timeS / pts[1].sourceS) : 1.0);
    for (size_t i = 1; i < pts.size(); ++i)
        if (s < pts[i].sourceS) {
            const WarpMarker &a = pts[i - 1], &b = pts[i];
            return a.timeS + (s - a.sourceS) * (b.timeS - a.timeS) / (b.sourceS - a.sourceS);
        }
    return pts.back().timeS + (s - pts.back().sourceS);
}

std::vector<WarpSegment> warpSegments(const AudioClip& c) {
    std::vector<WarpSegment> out;
    if (c.lengthS <= 0.0) return out;
    std::vector<WarpMarker> pts = corners(c);
    for (size_t i = 1; i <= pts.size(); ++i) {
        const WarpMarker& a = pts[i - 1];
        if (a.timeS >= c.lengthS) break;
        WarpSegment seg;
        seg.timeFrom = a.timeS;
        seg.srcFrom = a.sourceS;
        if (i < pts.size() && pts[i].timeS < c.lengthS) {
            seg.timeTo = pts[i].timeS;
            seg.srcTo = pts[i].sourceS;
        } else {
            seg.timeTo = c.lengthS;
            seg.srcTo = warpSource(c, c.lengthS);
        }
        out.push_back(seg);
        if (seg.timeTo >= c.lengthS) break;
    }
    return out;
}

AudioClip clipPartFrom(const AudioClip& c, double atS) {
    AudioClip r = c;
    const double d = std::clamp(atS - c.startS, 0.0, c.lengthS);
    const double sd = warpSource(c, d);
    r.startS = c.startS + d;
    r.sourceStartS = c.sourceStartS + sd;
    r.lengthS = c.lengthS - d;
    r.warp.clear();
    for (const WarpMarker& m : c.warp)
        if (m.timeS > d + 1e-9 && m.sourceS > sd + 1e-9) r.warp.push_back({m.sourceS - sd, m.timeS - d});
    return r;
}

void clipEndAt(AudioClip& c, double endS) {
    // Markers past the new end stay: they keep the slope of the piece the end is in (and
    // come back if the clip is made longer again). They are not drawn.
    c.lengthS = std::max(0.0, endS - c.startS);
}

}  // namespace fl
