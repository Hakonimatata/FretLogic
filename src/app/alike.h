#pragma once
// Alike notes and bars: the same pattern in other bars (Select Alike, Ctrl+Shift+A) and
// making one bar like another (the page view's "almost repeats" tags, so a compact page can
// fold them). Qt-free; the GUI wraps the edits in undoable commands.

#include <string>
#include <vector>

#include "app/editing.h"

namespace fl {

// Where the selected notes come again: every bar that has the same notes (string, fret,
// technique, same distance apart) at the same place in the bar. Each occurrence lists its
// notes' ids in the order of the pattern (time, then string); the selection itself comes
// first. Only visible notes count. Empty when nothing is selected.
using Occurrence = std::vector<std::string>;
std::vector<Occurrence> findAlike(const Project& p, const IdSet& selection);

// Every id in the occurrences.
IdSet alikeIds(const std::vector<Occurrence>& occurrences);

// The note playing the same part as `id` in each occurrence (the same place in the pattern):
// what a fret typed on one note of an alike selection changes. Just `id` when it is in none.
std::vector<std::string> sameRole(const std::vector<Occurrence>& occurrences, const std::string& id);

// Makes bar `target` (0-based) like bar `source`: the visible notes that start in the target
// bar are replaced by copies of those that start in the source bar, at the same place in the
// bar. A note sounding into the bar from before is shortened where a copy starts on its
// string, and a copy stops where the next note on its string starts. Returns the copies'
// ids. Throws EditError (and changes nothing) when the bars are alike already.
std::vector<std::string> makeBarLike(Project& p, int source, int target);

}  // namespace fl
