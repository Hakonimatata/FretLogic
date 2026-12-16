#pragma once
// Warp markers in an audio clip (Description.md "Runde 21": fix the timing of a take by
// stretching parts of it). A marker pins a place in the clip's audio to a time: put markers
// on three notes and drag the middle one, and the audio between the outer two is squeezed
// on one side and stretched on the other, in straight lines, the pitch kept.
//
// The map from the clip's timeline time to its source runs through (0, 0) at the clip's
// start and every marker; after the last marker the audio plays at its own speed. Splitting
// or trimming a warped clip keeps that map for the parts (clipPartFrom, clipEndAt).

#include <vector>

#include "core/project.h"

namespace fl {

constexpr double kMinWarpGapS = 0.03;          // markers keep at least this far apart
constexpr double kMinWarpSpeed = 0.25, kMaxWarpSpeed = 4.0;  // how far a segment may stretch

// Time after the clip's start -> second of the clip's audio (from sourceStartS).
double warpSource(const AudioClip& c, double timeOffsetS);
// The other way round: second of the clip's audio -> time after the clip's start.
double warpTime(const AudioClip& c, double sourceOffsetS);
// Timeline time -> source time (the take's own seconds) and back, for the whole clip.
inline double sourceAt(const AudioClip& c, double timelineS) { return c.sourceStartS + warpSource(c, timelineS - c.startS); }
inline double timelineAt(const AudioClip& c, double sourceS) { return c.startS + warpTime(c, sourceS - c.sourceStartS); }

// The straight pieces of a clip's map: [timeFrom, timeTo) plays [srcFrom, srcTo) (offsets
// from the clip's start), covering the clip's length.
struct WarpSegment {
    double timeFrom = 0, timeTo = 0, srcFrom = 0, srcTo = 0;
    double speed() const { return timeTo > timeFrom ? (srcTo - srcFrom) / (timeTo - timeFrom) : 1.0; }
};
std::vector<WarpSegment> warpSegments(const AudioClip& c);

// The part of a clip from timeline time atS on (its source start and markers follow).
AudioClip clipPartFrom(const AudioClip& c, double atS);
// Ends a clip at timeline time endS (markers past it stay, unseen: they keep the map).
void clipEndAt(AudioClip& c, double endS);

}  // namespace fl
