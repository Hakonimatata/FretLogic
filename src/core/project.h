#pragma once
// The project aggregate: everything a .fretlogic file contains.

#include <optional>
#include <string>
#include <vector>

#include "core/instrument.h"
#include "core/notes.h"
#include "core/timing.h"

namespace fl {

struct AudioReference {
    std::string path;          // as stored: relative to the project file when possible
    std::string absolutePath;  // resolved location last time the project was saved
    int sampleRate = 0;
    int channels = 0;
    double durationS = 0.0;
    bool embedded = false;  // audio lives inside the project package
    std::string sha256;     // detects a replaced or modified external file
    bool operator==(const AudioReference&) const = default;
};

// A recorded take: an external WAV file (never embedded) that clips play from.
struct AudioTake {
    std::string id;
    AudioReference ref;
    bool operator==(const AudioTake&) const = default;
};

// A warp marker (core/warp.h): second `sourceS` of a clip's audio (from its sourceStartS)
// plays at `timeS` after the clip's start.
struct WarpMarker {
    double sourceS = 0.0;
    double timeS = 0.0;
    bool operator==(const WarpMarker&) const = default;
};

// A piece of audio on the timeline, like a clip in a DAW playlist. The timeline is the
// song time of the tab (seconds of the main recording). Lanes are stacked rows; all
// unmuted clips are mixed into what is heard, drawn and analysed.
struct AudioClip {
    std::string id;
    std::string take;          // AudioTake::id, or "" for the main recording (Project::audio)
    double startS = 0.0;       // position on the timeline
    double sourceStartS = 0.0; // where in the take the clip begins
    double lengthS = 0.0;
    int lane = 0;              // 0 = top
    bool muted = false;
    double gain = 1.0;
    std::vector<WarpMarker> warp;  // in time order; empty: the audio plays as recorded
    double endS() const { return startS + lengthS; }
    bool operator==(const AudioClip&) const = default;
};

// Settings of one audio lane (a channel on the timeline), by lane number. Lanes without an
// entry use the defaults.
struct LaneSettings {
    std::string name;        // empty: "Recording" for lane 0, "Lane N" for the others
    double gain = 1.0;       // volume of everything on the lane
    bool muted = false;
    bool reference = false;  // heard, but left out when the whole recording is analysed
    bool operator==(const LaneSettings&) const = default;
};

// A numbered flag in the ruler: a place in the song to play from (Shift+number). Flag 1 is
// always bar 1 (the downbeat) and is not stored; the others are numbered from 2.
struct Flag {
    int number = 2;
    double timeS = 0.0;  // timeline (song) time, like the notes' onsets
    std::string name;    // optional, shown after the number
    bool operator==(const Flag&) const = default;
};

enum class Subdivision { Quarter = 1, Eighth = 2, Sixteenth = 4, ThirtySecond = 8, EighthTriplet = 3, SixteenthTriplet = 6 };
const char* toString(Subdivision s);
Subdivision subdivisionFromString(const std::string& s);
inline Tick gridTicks(Subdivision s) { return kPPQ / static_cast<int>(s); }

enum class AnalysisMode { Monophonic, Polyphonic };
// Which network finds the notes. BasicPitch: fast, followed by our guitar clean-up rules.
// Guitar: xavriley's guitar model (src/analysis/guitar_model.h), more accurate on
// fingerstyle but about 30x slower; its notes skip the Basic Pitch clean-up.
enum class NoteModel { BasicPitch, Guitar };

struct AnalysisSettings {
    AnalysisMode mode = AnalysisMode::Polyphonic;
    // Defaults tuned on benchmark/army_dreamers (tools/bench.sh --sweep).
    double onsetThreshold = 0.6;
    double frameThreshold = 0.4;
    double minNoteMs = 70.0;
    bool estimateTempo = true;
    bool detectTechniques = true;  // hammer-ons, pull-offs and slides
    NoteModel noteModel = NoteModel::BasicPitch;
    bool operator==(const AnalysisSettings&) const = default;
};

enum class FingeringPreset { Easiest, MinimumMovement, Beginner, Advanced, NearPosition };
const char* toString(FingeringPreset p);
FingeringPreset fingeringPresetFromString(const std::string& s);

// New projects use the most accurate note model. The app falls back to Basic Pitch when
// the guitar model file is not installed (Controller::analyze). Engine requests
// (AnalysisSettings{}) keep Basic Pitch unless they ask for the guitar model.
inline AnalysisSettings defaultProjectAnalysis() {
    AnalysisSettings s;
    s.noteModel = NoteModel::Guitar;
    return s;
}

struct ProjectSettings {
    Subdivision grid = Subdivision::Sixteenth;
    FingeringPreset fingering = FingeringPreset::Easiest;
    int targetPosition = 5;  // for NearPosition
    AnalysisSettings analysis = defaultProjectAnalysis();
    double minConfidence = 0.0;  // notes below this are hidden (not deleted)
    bool operator==(const ProjectSettings&) const = default;
};

struct AnalysisInfo {
    bool analyzed = false;
    std::string model;        // e.g. "basic-pitch icassp_2022 (onnx)"
    std::string analyzedAt;   // ISO 8601
    double estimatedBpm = 0;  // before any user override
    double tempoConfidence = 0;
    std::optional<std::pair<double, double>> range;  // analysed section, seconds
    std::vector<double> trackedBeats;  // beat times found by the beat tracker (seconds)
    // The analysed tempo was found from sections (clips, lanes, loop ranges), not the whole
    // recording in one go: the next section analysis tracks it again from every detected note,
    // so the bar lines fit all the sections. A tempo edit by the user clears it (keeps theirs).
    bool tempoFromSections = false;
    bool operator==(const AnalysisInfo&) const = default;
};

struct Project {
    std::string title = "Untitled";
    Instrument instrument;
    TempoMap tempoMap;
    bool tempoFromAnalysis = false;
    std::optional<AudioReference> audio;
    std::vector<AudioTake> takes;
    // Empty = one implicit clip: the whole main recording at 0 s on lane 0
    // (app/clips.h: effectiveClips). Clip edits make the list explicit.
    std::vector<AudioClip> clips;
    bool clipsEdited = false;  // the clip list is explicit (even when empty: all clips deleted)
    std::vector<LaneSettings> lanes;  // by lane number (app/clips.h: laneSettings)
    std::vector<Flag> flags;  // numbered flags in the ruler (app/flags.h); flag 1 is bar 1, not stored
    std::vector<DetectedNote> detectedNotes;
    std::vector<TabNote> notes;
    ProjectSettings settings;
    AnalysisInfo analysis;
    std::string createdAt;   // ISO 8601 UTC
    std::string modifiedAt;  // ISO 8601 UTC
    bool operator==(const Project&) const = default;
};

}  // namespace fl
