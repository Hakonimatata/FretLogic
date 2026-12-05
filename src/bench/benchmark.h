#pragma once
// Transcription benchmark: compares a generated tab with a hand-made reference.
//
// The reference (benchmark/<song>/reference.json) lists the tab as a sequence of
// events (simultaneous notes) per bar plus the play order, without rhythm. The
// generated tab is grouped into events by start tick and aligned with the
// reference by dynamic programming (a weighted edit distance where an aligned
// pair scores the number of shared pitches). From the alignment:
//
//   note precision / recall / F1   shared pitches vs notes in each tab
//   position accuracy              matched notes on the same string/fret
//   legato precision / recall      hammer-on/pull-off/slide marks on matched notes
//
// No timing is needed, so the score is independent of tempo and grid choices,
// except where quantisation merges or splits chords.

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/instrument.h"
#include "core/notes.h"
#include "core/timing.h"

namespace fl {

class BenchmarkError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct RefNote {
    FretPosition position;
    int pitch = 0;
    Technique technique = Technique::None;
    bool tied = false;  // not re-struck (ignored when scoring)
};

struct RefEvent {
    int bar = 0;
    std::vector<RefNote> notes;
    double beats = -1.0;      // written duration in quarter notes (0 = grace note, -1 = unknown)
    double startBeat = -1.0;  // written position from the start of the piece (quarter notes)
};

struct BenchmarkReference {
    std::string title;
    Instrument instrument;
    TimeSignature timeSignature;
    std::filesystem::path media;  // absolute
    double durationS = 0.0;
    std::vector<RefEvent> events;  // play order expanded (repeats written out)
    bool hasRhythm = false;        // optional "rhythm": durations per event
    // Optional "clip_s": [start, end]: the reference covers only this part of the
    // recording (an excerpt); the benchmark analyses just that part. end 0 = to the end.
    double clipStartS = 0.0, clipEndS = 0.0;
    int notes() const;
};

BenchmarkReference loadReference(const std::filesystem::path& file);  // throws BenchmarkError

struct BenchmarkScore {
    int refNotes = 0, predNotes = 0, matchedNotes = 0;
    double precision = 0, recall = 0, f1 = 0;
    int refEvents = 0, predEvents = 0;
    int positionMatches = 0;
    double positionAccuracy = 0;  // of matched notes
    int refLegato = 0, predLegato = 0, legatoHits = 0;
    double legatoPrecision = 0, legatoRecall = 0;
    // Rhythm (references with "rhythm" only): consecutive aligned events whose distance in
    // the generated tab (quarter notes, best of x0.5/x1/x2 for the tempo octave) equals the
    // written distance within a 32nd note. Grace notes are skipped.
    int rhythmPairs = 0, rhythmHits = 0;
    double rhythmAccuracy = 0, rhythmScale = 1;
    // Per predicted note (same order as the input): matched to the reference?
    std::vector<bool> noteMatched;
    std::vector<int> matchedEvent;  // per predicted note: reference event index or -1
    std::vector<int> matchedRef;    // per predicted note: note index inside that event or -1
    std::vector<std::pair<int, int>> eventPairs;  // aligned (reference event, predicted event) pairs
};

// notes: the generated tab (any order). Notes with confidence below minConfidence are ignored.
BenchmarkScore scoreTab(const BenchmarkReference& ref, const std::vector<TabNote>& notes, double minConfidence = 0.0);

std::string formatScore(const BenchmarkScore& s);

}  // namespace fl
