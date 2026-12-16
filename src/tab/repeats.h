#pragma once
// Repeats in the printed tab ("Compact" in the page view, and the PDF export).
//
// Passages that are played again right away are written once between repeat signs
// (|: ... :|, "3x" over the end sign for more than two passes). A passage that comes back
// with other last bars gets first and second endings (volta brackets "1." and "2."), and an
// ending may be 1-4 bars long. The longest passages win: every possible fold of the whole
// range is weighed and the ones that save the most bars are taken first, so one 16-bar
// verse played twice is not chopped into small two-bar repeats. A fold needs at least two
// bars in common (a single bar is never folded), and empty bars are never folded.
//
// A section that comes back later, not right away, is a choice (EarlierSections): written
// out again, written out with a "= bars 9-12" mark, or replaced by one short bar saying
// "play bars 9-12".
//
// Only bars that print exactly alike fold, so the condensed page reads back to exactly the
// same notes. Bars that differ in a note or two (a transcription seldom repeats note for
// note) are found by nearlyAlikeBars(): making them alike lets them fold.

#include <string>
#include <vector>

#include "core/notes.h"
#include "tab/rhythm.h"

namespace fl {

enum class EarlierSections {
    WriteOut,  // printed again as they are
    Mark,      // printed again, marked "= bars 9-12"
    Refer,     // one short bar: "play bars 9-12"
};

struct RepeatOptions {
    bool condense = false;      // fold repeats (false: every bar as it is)
    int tolerance = 0;          // notes a folded bar may differ in (nearlyAlikeBars; 0 = exactly alike)
    int minBlockBars = 2;       // bars a fold has in common at least
    int maxBlockBars = 32;      // the longest passage folded
    int maxEndingBars = 4;      // the longest first/second ending
    EarlierSections earlier = EarlierSections::WriteOut;
    int minSectionBars = 4;     // a section that comes back later: bars at least
};

struct PrintedBar {
    int measure = 0;           // index into the measures
    bool repeatStart = false;  // |: before the bar
    bool repeatEnd = false;    // :| after the bar
    int times = 0;             // passes of the repeat that ends after this bar (written when > 2)
    int ending = 0;            // 1 or 2: the bar is a first or second ending
    bool varies = false;       // folded with a tolerance: a later pass differs a little
    std::vector<int> plays;    // the song's bars this printed bar stands for, in playing order
    int sameAs = -1;           // EarlierSections::Mark: written out, and the same as this earlier bar
    // EarlierSections::Refer: a short bar standing for the bars in `plays`, which are played
    // like the earlier bars referFirst..referLast (no notes are drawn in it).
    int referFirst = -1, referLast = -1;
    bool isReference() const { return referFirst >= 0; }
};

// What a bar prints: its rhythm (note values, rests) and every note's string, fret and
// technique, relative to the bar start. Two bars with the same key look the same on paper.
std::string barPrintKey(const Measure& m, const std::vector<TabNote>& notes);

// How many notes two bars differ in: notes as (16th position in the bar, string, fret), the
// larger of the two one-sided differences (a changed fret counts once).
int barNoteDifference(const Measure& a, const Measure& b, const std::vector<TabNote>& notes);

// The notes (indices into `notes`) of bar a and of bar b that have no match in the other bar
// by 16th position, string, fret and technique: what differs between the two.
struct BarDifference {
    std::vector<size_t> onlyA, onlyB;
    int count() const { return static_cast<int>(std::max(onlyA.size(), onlyB.size())); }
};
BarDifference barDifference(const Measure& a, const Measure& b, const std::vector<TabNote>& notes);

// The bars [first, last] in print order (see the top of the file).
std::vector<PrintedBar> printedBars(const std::vector<Measure>& measures, const std::vector<TabNote>& notes, int first,
                                    int last, const RepeatOptions& options);
// The same with only adjacent repeats; tolerance > 0 also folds bars of at least three notes
// that differ in at most that many notes (marked `varies`).
std::vector<PrintedBar> printedBars(const std::vector<Measure>& measures, const std::vector<TabNote>& notes, int first,
                                    int last, bool condense, int tolerance = 0, int maxBlockBars = 32);

// A bar that would fold with an earlier bar if they were alike: they differ in 1-2 notes (or
// only in a technique). Making them alike gives a longer fold (or section) than exact bars do.
struct NearlyAlikeBar {
    int bar = 0;   // the later bar
    int like = 0;  // the earlier bar it nearly repeats
    BarDifference difference;
};
std::vector<NearlyAlikeBar> nearlyAlikeBars(const std::vector<Measure>& measures, const std::vector<TabNote>& notes,
                                            int first, int last, const RepeatOptions& options);

}  // namespace fl
