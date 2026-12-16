#pragma once
// Editing warp markers (core/warp.h; Description.md "Runde 21"). Pure functions on a
// Project; the GUI calls them inside Controller::edit so each change can be undone.
//
// The notes transcribed from the clip's lane (TabNote::sourceLane) inside the clip follow
// the audio: their measured times move with the map and their ticks are snapped again to
// the grid, so a take whose timing you fix keeps its tab in step.

#include <optional>
#include <string>
#include <utility>

#include "core/project.h"

namespace fl {

// Adds a marker at timeline time atS in the clip, where the audio is now (nothing moves).
// Returns its index, nullopt when atS is outside the clip or too near another marker.
std::optional<int> addWarpMarker(Project& p, const std::string& clipId, double atS);
// How far marker `index` may move (timeline seconds): between its neighbours (the clip's
// start, the clip's end after the last one), with every piece between kMinWarpSpeed and
// kMaxWarpSpeed of its own speed.
std::pair<double, double> warpMarkerRoom(const AudioClip& c, int index);
// Moves marker `index` to timeline time toS (clamped to warpMarkerRoom). False when nothing
// changed.
bool moveWarpMarker(Project& p, const std::string& clipId, int index, double toS);
bool removeWarpMarker(Project& p, const std::string& clipId, int index);
// Removes every marker of the clip: its audio plays as recorded again. False when it had none.
bool clearWarp(Project& p, const std::string& clipId);

// The clip with marker `index` at timeline time toS (clamped), without touching a project:
// what a drag shows before it is let go.
AudioClip warpedPreview(const AudioClip& c, int index, double toS);

}  // namespace fl
