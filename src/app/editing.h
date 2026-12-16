#pragma once
// Editing operations on the project. Qt-free and independently testable; the GUI
// wraps each call in an undoable command. Operations that would produce an
// impossible tab (fret outside the neck, two notes on one string at once)
// throw EditError with a message suitable for the status bar.

#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "analysis/pipeline.h"
#include "core/project.h"

namespace fl {

class EditError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

using IdSet = std::set<std::string>;

TabNote* findNote(Project& p, const std::string& id);
const TabNote* findNote(const Project& p, const std::string& id);
size_t noteIndex(const Project& p, const std::string& id);  // npos if missing

// Notes at or above the project's confidence filter (what is shown, played and exported).
bool isVisible(const Project& p, const TabNote& n);
std::vector<TabNote> visibleNotes(const Project& p);
// Visible notes that are not muted: what is played and exported. Muted notes stay in the
// project and are drawn grey.
std::vector<TabNote> soundingNotes(const Project& p);
void setMinConfidence(Project& p, double minConfidence);
// Permanently removes the notes the confidence filter hides; returns how many.
int deleteHiddenNotes(Project& p);
// Technique of the given notes (a hammer-on/pull-off is chosen from the pitch of the
// previous note on the same string). Throws if a legato note has no previous note.
void setTechnique(Project& p, const IdSet& ids, Technique t);
// The same after Select Alike: a selected run on a string (the 2 and the 3 of a hammer-on) counts
// only within one group (one place), never from the end of one place to the start of the next.
void setTechnique(Project& p, const std::vector<std::vector<std::string>>& groups, Technique t);
void toggleLetRing(Project& p, const IdSet& ids);

// ---- analysis results -> tablature
// Replaces analysis-derived notes (in `result`'s analysed range); user-edited and
// user-added notes are kept. Builds the tempo map when analysing the whole file.
// sourceLane tags the new notes with the lane they came from (-1: the whole mix). With
// onlyThatLane, only detected notes of that lane are replaced (an analysis of one clip or
// lane leaves the notes found in the other lanes alone).
void applyAnalysis(Project& p, const AnalysisResult& result, double recordingDurationS, int sourceLane = -1,
                   bool onlyThatLane = false);

// ---- tempo / grid
void setTempo(Project& p, double bpm, double recordingDurationS);
void setDownbeat(Project& p, double seconds, double recordingDurationS);
// Variable tempo (default after analysis) follows the performer; these switch.
void makeTempoConstant(Project& p, double recordingDurationS);
void followPerformanceTempo(Project& p, double recordingDurationS);
// x2 / ÷2 that keep a variable tempo map variable.
void scaleTempo(Project& p, int factorNum, int factorDen, double recordingDurationS);
void setTimeSignature(Project& p, TimeSignature ts);
void setGrid(Project& p, Subdivision grid);
void requantizeProject(Project& p);

// ---- fingering and instrument
void reoptimizeFingering(Project& p);
void setFingeringPreset(Project& p, FingeringPreset preset, int targetPosition);
void setCapo(Project& p, int capo);  // keeps sounding pitches, re-fingers
void setTuning(Project& p, const Tuning& tuning);
void setFretCount(Project& p, int frets);

// ---- note edits (all mark notes as edited and lock their position)
void setFret(Project& p, const std::string& id, int fret);
void setPosition(Project& p, const std::string& id, FretPosition pos);
void moveToAdjacentString(Project& p, const std::string& id, int direction);  // keeps pitch
void transpose(Project& p, const IdSet& ids, int semitones);
void setDurationTicks(Project& p, const IdSet& ids, Tick ticks);
void scaleDuration(Project& p, const IdSet& ids, double factor);
void moveNotes(Project& p, const IdSet& ids, Tick deltaTicks);
// Ctrl+Left/Right in the tab: the notes move one step along the grid. The earliest lands on the
// next grid line in `direction` (a note off the grid snaps to the nearest line that way) and the
// others keep their distance to it. Returns the move in ticks: 0 when the earliest note is at
// the start already. Throws EditError (and changes nothing) when a note would start where
// another note on its string starts.
Tick stepNotes(Project& p, const IdSet& ids, int direction, Tick grid);
void deleteNotes(Project& p, const IdSet& ids);
std::string addNote(Project& p, Tick start, int string, int fret, Tick durationTicks);
std::string splitNote(Project& p, const std::string& id);  // returns id of the new second half
void mergeNotes(Project& p, const IdSet& ids);
void setVelocity(Project& p, const IdSet& ids, double velocity);
void setLocked(Project& p, const IdSet& ids, bool locked);
// Mutes the notes, or unmutes them when every one of them is muted already. Returns the new state.
bool toggleMuted(Project& p, const IdSet& ids);
std::vector<std::string> pasteNotes(Project& p, const std::vector<TabNote>& clip, Tick atTick);

// ---- piano roll: notes by pitch; the fingering is found for them (they stay unlocked)
// A note of `pitch` at `start`; throws when the instrument cannot play the pitch.
std::string addPitchNote(Project& p, Tick start, int pitch, Tick durationTicks);
// The first preset tuning (same string count; standard, Drop D, half step down, ...) on
// which the instrument, with its capo and frets, can play `pitch`; nullopt when none can.
// Drawing below the current tuning picks it (an empty project: draw, then suggest).
std::optional<Tuning> tuningReaching(const Instrument& inst, int pitch);
// The lowest pitch any preset tuning with the instrument's string count can play.
int lowestPresetPitch(const Instrument& inst);
// Moves notes in time and pitch, unlocks them and re-fingers the tab.
void movePitchNotes(Project& p, const IdSet& ids, Tick deltaTicks, int deltaPitch);
// New start and length of one note (resizing from either edge).
void setNoteSpan(Project& p, const std::string& id, Tick start, Tick durationTicks);
// The same for many notes at once (a resize of the whole selection): the fingering is
// optimised once at the end, not once per note.
struct NoteSpan {
    std::string id;
    Tick start = 0;
    Tick durationTicks = 0;
};
void setNoteSpans(Project& p, const std::vector<NoteSpan>& spans);
// Where notes meet (FL Studio: Shift+drag the edge between two notes in the piano roll): the
// notes of `among` that end exactly at `at`, and those that start there.
struct NoteJunction {
    Tick at = 0;
    std::vector<std::string> ending, starting;
    bool valid() const { return !ending.empty() && !starting.empty(); }
};
NoteJunction findJunction(const Project& p, Tick at, const IdSet& among);
// The spans with the meeting point moved to `to`: the ending notes end there, the starting
// notes start there and keep their end. `to` is clamped so every note keeps at least
// minLength. Only notes that change are returned.
std::vector<NoteSpan> junctionSpans(const Project& p, const NoteJunction& j, Tick to, Tick minLength);
// FL Studio's quick legato (Ctrl+L): each note lasts until the next of the given notes starts
// (notes that start together end together); the last ones keep their length. Returns how
// many notes changed; throws when none would.
int legatoNotes(Project& p, const IdSet& ids);

// ---- duplicating
// Copies of the notes, moved by deltaTicks (and deltaPitch). Copies at the same pitch keep
// their string/fret like a paste; copies at a new pitch are unlocked and the tab is
// re-fingered (the piano roll's Shift+drag). Returns the new ids. Throws (and changes
// nothing) when a new pitch is outside the instrument.
std::vector<std::string> duplicateNotes(Project& p, const IdSet& ids, Tick deltaTicks, int deltaPitch = 0);
// How far Duplicate (Ctrl+D) moves the copies: the selection's length from the beat its
// first note is on, rounded up to whole bars when it spans at least a bar, otherwise to
// whole beats. 0 for an empty selection.
Tick duplicateOffset(const Project& p, const IdSet& ids);

// Tap tempo: BPM from the times (seconds, ascending) of the last taps. Uses the median of
// the intervals, so one late or early tap does not pull the result; 0 with fewer than
// three taps.
double tapTempoBpm(const std::vector<double>& tapTimesS);

// Notes whose time interval intersects [t0, t1) seconds (by quantised position).
IdSet notesInRange(const Project& p, double t0, double t1);

}  // namespace fl
