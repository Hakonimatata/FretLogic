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
// Clips never overlap on a lane: one dragged against another stops flush against it.
// The start nearest `desiredS` where a clip of `lengthS` fits in `lane` without overlapping
// the other clips there (clip `id` itself is ignored). Never below 0; past the last clip
// there is always room, so a clip dragged far enough jumps over the one in its way.
double freeClipStart(const Project& p, const std::string& id, int lane, double desiredS, double lengthS);
// How far clip `id` may be trimmed on its lane: from the end of the clip before it (or 0)
// to the start of the clip after it (or infinity). An existing overlap is not forced apart.
std::pair<double, double> clipRoom(const Project& p, const std::string& id);
// Moves a clip (lane clamped to >= 0) to the free start nearest startS (freeClipStart).
bool moveClip(Project& p, const std::string& id, double startS, int lane);
// New timeline start and end; the source offset follows, clamped to the source and to the
// neighbouring clips on the lane (clipRoom).
bool trimClip(Project& p, const std::string& id, double startS, double endS);
bool setClipMuted(Project& p, const std::string& id, bool muted);
// Copy, paste and duplicate (Ctrl+C, Ctrl+V, Ctrl+D in the timeline).
// The first start at or after fromS where a clip of lengthS fits in `lane`: after whatever
// is there, so a pasted clip never covers another one.
double freeStartFrom(const Project& p, int lane, double fromS, double lengthS);
// A copy of `source` (a new id; the same audio, gain, mute and warp markers) on `lane` at the
// first free place from startS. Returns its id.
std::string pasteClip(Project& p, const AudioClip& source, double startS, int lane);
// A copy of clip `id` right after itself on its lane (after what follows it if that is in
// the way). Returns the new id.
std::optional<std::string> duplicateClip(Project& p, const std::string& id);
bool setClipGain(Project& p, const std::string& id, double gain);
// Removes [fromS, toS) from the clips (of `lane` only, if given), splitting where needed.
// Returns the number of clips changed or removed.
int cutRange(Project& p, double fromS, double toS, std::optional<int> lane = std::nullopt);
// The lane below the lowest used one (where a new layer goes).
int nextFreeLane(const Project& p);

// ---- lanes (channels)
// The settings of a lane (defaults for a lane without an entry).
LaneSettings laneSettings(const Project& p, int lane);
void setLaneSettings(Project& p, int lane, const LaneSettings& s);
// The lane switches, as in FL Studio's playlist. Mutes or unmutes these lanes (others keep
// theirs); returns how many changed.
int setLanesMuted(Project& p, const std::vector<int>& lanes, bool muted);
// True when `lane` is the only lane heard of two or more.
bool laneSoloed(const Project& p, int lane);
// Solo: only `lane` is heard, every other lane is muted. When it already is soloed, every lane
// is heard again. Returns whether the lane is soloed afterwards.
bool soloLane(Project& p, int lane);
// Display name: the lane's own name, else "Recording" (lane 0) or "Lane N".
std::string laneName(const Project& p, int lane);
// The clips as heard: lane volume multiplied into each clip's gain, clips on a muted lane muted.
std::vector<AudioClip> audibleClips(const Project& p);

// What an analysis listens to.
struct AnalysisScope {
    enum class Kind {
        Mix,   // every lane that is not muted or reference only (Analysis › Analyze Recording)
        Lane,  // one lane (its clips, also when the lane is muted or a reference)
        Clip,  // one clip
    };
    Kind kind = Kind::Mix;
    int lane = 0;
    std::string clip;
};
// The clips of a scope with lane volumes applied; for Lane and Clip at full lane volume and
// unmuted (you asked for exactly that audio). Muted clips are left out.
std::vector<AudioClip> scopeClips(const Project& p, const AnalysisScope& scope);
// The time span the scope's clips cover; nullopt when it has none.
std::optional<std::pair<double, double>> scopeSpan(const Project& p, const AnalysisScope& scope);
// The lane an analysis of the scope tags its notes with (-1 for the mix, unless all of it
// is on one lane).
int scopeLane(const Project& p, const AnalysisScope& scope);

enum class TakeMode {
    Layer,      // on a new lane under the others
    Overwrite,  // replaces what `lane` has in the take's range (punch-in on an armed lane)
};
// Adds a recorded take (with its id set) and its clip at `startS` (a negative start drops
// the take's beginning). Overwrite records onto `lane` (also a lane that is empty or new).
// Returns the clip id.
std::string addTakeClip(Project& p, const AudioTake& take, double startS, TakeMode mode, int lane = 0);
// A take recorded while a loop of passS seconds played over and over (Description.md
// "Runde 21"): pass k is the take from k * passS, a clip at startS. Pass 1 goes on `lane`
// as addTakeClip's Overwrite would put it, each later pass on a new lane below ("Pass N").
// Only the last full pass is heard; the others are muted, to compare. A last part shorter
// than minPartS is dropped. Returns the clip ids, pass by pass (empty when nothing fits).
std::vector<std::string> addLoopTakeClips(Project& p, const AudioTake& take, double startS, double passS, int lane,
                                          double minPartS = 1.0);

}  // namespace fl
