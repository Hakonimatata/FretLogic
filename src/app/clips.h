#pragma once
// Audio clips on the timeline (core/project.h: AudioTake, AudioClip): the editing
// operations behind the waveform lanes. Pure functions on a Project; the GUI calls them
// inside Controller::edit so every change can be undone.
//
// Until the first clip edit a project has one implicit clip, the whole main recording
// on lane 0 at 0 s. Any edit makes the list explicit (Project::clipsEdited).

#include <optional>
#include <string>
#include <vector>

#include "core/project.h"

namespace fl {

constexpr double kMinClipS = 0.02;

// Length of a clip source: the main recording ("") or a take. 0 when unknown.
double sourceDurationS(const Project& p, const std::string& take);

// The clips as heard: the explicit list, or the implicit whole-recording clip.
std::vector<AudioClip> effectiveClips(const Project& p);
// True while the project plays its main recording untouched (no takes, no clip edits).
bool clipsAreImplicit(const Project& p);
void materializeClips(Project& p);
int laneCount(const Project& p);  // at least 1
const AudioClip* findClip(const Project& p, const std::string& id);
// The topmost clip at time t in `lane` (implicit clip included).
std::optional<AudioClip> clipAt(const Project& p, double t, int lane);

// Splits a clip at timeline time `atS`; the right part gets a new id (returned).
std::optional<std::string> splitClip(Project& p, const std::string& id, double atS);
// Splits every clip under `atS` (in `lane` only, if given). Returns the number split.
int splitAt(Project& p, double atS, std::optional<int> lane = std::nullopt);
bool removeClip(Project& p, const std::string& id);
// Moves a clip (start clamped to >= 0, lane to >= 0).
bool moveClip(Project& p, const std::string& id, double startS, int lane);
// New timeline start and end; the source offset follows, clamped to the source.
bool trimClip(Project& p, const std::string& id, double startS, double endS);
bool setClipMuted(Project& p, const std::string& id, bool muted);
bool setClipGain(Project& p, const std::string& id, double gain);
// Removes [fromS, toS) from the clips (of `lane` only, if given), splitting where needed.
// Returns the number of clips changed or removed.
int cutRange(Project& p, double fromS, double toS, std::optional<int> lane = std::nullopt);
// The lane below the lowest used one (where a new layer goes).
int nextFreeLane(const Project& p);

enum class TakeMode {
    Layer,      // on a new lane under the others
    Overwrite,  // replaces what lane 0 has in the take's range
};
// Adds a recorded take (with its id set) and its clip at `startS` (a negative start drops
// the take's beginning). Returns the clip id.
std::string addTakeClip(Project& p, const AudioTake& take, double startS, TakeMode mode);

}  // namespace fl
