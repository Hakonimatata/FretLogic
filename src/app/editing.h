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
void setMinConfidence(Project& p, double minConfidence);
// Permanently removes the notes the confidence filter hides; returns how many.
int deleteHiddenNotes(Project& p);
// Technique of the given notes (a hammer-on/pull-off is chosen from the pitch of the
// previous note on the same string). Throws if a legato note has no previous note.
void setTechnique(Project& p, const IdSet& ids, Technique t);
void toggleLetRing(Project& p, const IdSet& ids);

// ---- analysis results -> tablature
// Replaces analysis-derived notes (in `result`'s analysed range); user-edited and
// user-added notes are kept. Builds the tempo map when analysing the whole file.
void applyAnalysis(Project& p, const AnalysisResult& result, double recordingDurationS);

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
void deleteNotes(Project& p, const IdSet& ids);
std::string addNote(Project& p, Tick start, int string, int fret, Tick durationTicks);
std::string splitNote(Project& p, const std::string& id);  // returns id of the new second half
void mergeNotes(Project& p, const IdSet& ids);
void setVelocity(Project& p, const IdSet& ids, double velocity);
void setLocked(Project& p, const IdSet& ids, bool locked);
std::vector<std::string> pasteNotes(Project& p, const std::vector<TabNote>& clip, Tick atTick);

// ---- piano roll: notes by pitch; the fingering is found for them (they stay unlocked)
// A note of `pitch` at `start`; throws when the instrument cannot play the pitch.
std::string addPitchNote(Project& p, Tick start, int pitch, Tick durationTicks);
// Moves notes in time and pitch, unlocks them and re-fingers the tab.
void movePitchNotes(Project& p, const IdSet& ids, Tick deltaTicks, int deltaPitch);
// New start and length of one note (resizing from either edge).
void setNoteSpan(Project& p, const std::string& id, Tick start, Tick durationTicks);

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
