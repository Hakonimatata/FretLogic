#pragma once
// Confidence from repetition. Music repeats: a riff, a verse, an arpeggio pattern.
// A note that is also found at the same place in the other occurrences of its bar is
// probably right; a note that the repetitions lack is suspect (an overtone, a ringing
// string re-detected, a wrong pitch).
//
// Bars are compared as sets of (pitch, 16th position) with one 16th of tolerance.
// Two bars are repetitions when their Jaccard similarity reaches minSimilarity. A
// note's support is the fraction of its bar's repetitions that have the same pitch
// at the same position.
//
// Measured on the benchmark (ideas/runde4-resultat.md): notes whose bar has
// two or more repetitions, none of which has the note, are right 43-64 % of the time,
// against 88-98 % with full support. Raising well-supported notes did not help, so the
// support only lowers confidence.

#include <string>
#include <unordered_set>
#include <vector>

#include "core/notes.h"
#include "core/timing.h"

namespace fl {

struct RepetitionSettings {
    double minSimilarity = 0.5;  // Jaccard similarity for two bars to count as repetitions
    int minNotes = 3;            // bars with fewer notes are not compared
    double weight = 0.2;         // confidence lowered by this when no repetition has the note
                                 // (chosen on army_dreamers + loneliness: best AUC)
};

struct RepetitionSupport {
    int repeats = 0;       // similar bars found (0 = no evidence)
    double support = 0.0;  // fraction of them with this note (valid when repeats > 0)
};

// Aligned with notes.
std::vector<RepetitionSupport> repetitionSupport(const std::vector<TabNote>& notes, const TempoMap& map,
                                                 const RepetitionSettings& s = {});

// confidence -= weight * (1 - 2 * support) * min(1, repeats / 2) when support < 0.5,
// clamped to >= 0.02. Notes without repetitions keep their confidence. Only detected
// notes change; with `only`, only the notes with those ids (support still comes from all).
void applyRepetitionConfidence(std::vector<TabNote>& notes, const TempoMap& map, const RepetitionSettings& s = {},
                               const std::unordered_set<std::string>* only = nullptr);

}  // namespace fl
