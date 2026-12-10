#pragma once
// Repeats in the printed tab. Consecutive bars that print exactly alike are written once
// between repeat signs (|: ... :|, with "3x" over the end sign for more than two passes),
// and a repeated passage whose last bar differs gets first and second endings (volta
// brackets "1." and "2."). By default only bars that print identically are folded, so the
// condensed page reads back to exactly the same notes. A transcription of a real
// performance rarely repeats note for note (an extra ghost note, another string), so a
// tolerance can also fold bars that differ in at most that many notes; the first pass is
// printed (measured in ideas/runde14-resultat.md).

#include <string>
#include <vector>

#include "core/notes.h"
#include "tab/rhythm.h"

namespace fl {

struct PrintedBar {
    int measure = 0;           // index into the measures
    bool repeatStart = false;  // |: before the bar
    bool repeatEnd = false;    // :| after the bar
    int times = 0;             // passes of the repeat that ends after this bar (written when > 2)
    int ending = 0;            // 1 or 2: the bar is a first or second ending
    bool varies = false;       // folded with a tolerance: a later pass differs a little
    std::vector<int> plays;    // the song's bars this printed bar stands for, in playing order
};

// What a bar prints: its rhythm (note values, rests) and every note's string, fret and
// technique, relative to the bar start. Two bars with the same key look the same on paper.
std::string barPrintKey(const Measure& m, const std::vector<TabNote>& notes);

// How many notes two bars differ in: notes as (16th position in the bar, string, fret), the
// larger of the two one-sided differences (a changed fret counts once).
int barNoteDifference(const Measure& a, const Measure& b, const std::vector<TabNote>& notes);

// The bars [first, last] in print order. With condense, repeated passages of up to
// maxBlockBars bars are folded (greedy from the start, the fold that saves the most bars
// first; empty bars are never folded). tolerance > 0 also folds bars of at least three
// notes that differ in at most that many (barNoteDifference). Without condense, every bar.
std::vector<PrintedBar> printedBars(const std::vector<Measure>& measures, const std::vector<TabNote>& notes, int first,
                                    int last, bool condense, int tolerance = 0, int maxBlockBars = 8);

}  // namespace fl
