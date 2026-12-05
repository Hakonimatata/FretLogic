#pragma once
// How hard the tab is to play as written: a per-note difficulty with a reason.
//
// This judges the actual string/fret positions (also after manual edits), not the
// optimiser's internal costs. It follows the fretting hand through the piece: the hand
// covers four frets from the index finger and moves only when a note does not fit.
// Problems it reports, each mapped to a difficulty 0..1:
//   - two notes on one string at the same time, or a chord that needs more than four
//     fingers                                        -> 1 (impossible as written)
//   - a stretch wider than four frets inside a chord  -> 0.3 (5 frets) .. 1 (7+)
//   - a fast hand jump: frets per second of travel    -> 0 at 10 fret/s .. 1 at 30 fret/s
//   - a hammer-on, pull-off or slide that changes string -> 0.6
// The open strings let the hand relocate for free.

#include <string>
#include <vector>

#include "core/instrument.h"
#include "core/notes.h"

namespace fl {

enum class PlayIssue { None, SameString, TooManyFingers, Stretch, FastJump, LegatoString };
const char* describe(PlayIssue issue);

struct NoteDifficulty {
    double difficulty = 0.0;  // 0 = easy, >= kHardNote is flagged as hard to play
    PlayIssue issue = PlayIssue::None;
    std::string detail;       // e.g. "a 6-fret jump in 0.18 s"
};

inline constexpr double kHardNote = 0.5;

// Aligned with `notes` (any order; times come from startTick and onsetS).
std::vector<NoteDifficulty> assessPlayability(const std::vector<TabNote>& notes, const Instrument& inst);

}  // namespace fl
