#pragma once
// Rhythmic layout of tab notes into measures: note values, rests and beaming.
// Shared by the tab editor and the PDF engraver.

#include <vector>

#include "core/notes.h"
#include "core/timing.h"

namespace fl {

struct NoteValue {
    int base = 4;         // 1 whole, 2 half, 4 quarter, 8 eighth, 16, 32
    bool dotted = false;
    bool triplet = false;
    Tick ticks() const;
};

// Largest standard value (incl. dotted / triplet) that fits in `ticks`.
NoteValue noteValueFor(Tick ticks);

struct RhythmEvent {
    Tick start = 0;
    Tick duration = 0;
    NoteValue value;
    bool rest = false;
    std::vector<size_t> notes;  // indices into the note list (chord members)
    int beamGroup = -1;         // events sharing a group id are beamed together
};

struct Measure {
    int index = 0;  // 0-based
    Tick start = 0, end = 0;
    std::vector<RhythmEvent> events;
};

// Notes must be sorted by startTick. Measures cover [0, max(endTick, minEnd)).
std::vector<Measure> buildMeasures(const std::vector<TabNote>& notes, const TimeSignature& ts, Tick minEnd = 0);

}  // namespace fl
