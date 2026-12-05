#pragma once
// Global fingering optimisation.
//
// The tab is a sequence of events (single notes or chords that start on the same
// tick). For every event we enumerate playable states = (string/fret assignment,
// fretting-hand position). A Viterbi pass finds the sequence of states with the
// lowest total cost
//
//   J = sum over events   [ w_stretch  * stretch(s)       + w_fingers * fingers(s)
//                          + w_height   * height(s)        - w_open    * open_strings(s)
//                          + w_target   * |hand - target| ]
//     + sum over pairs    [ w_move     * shift_mm * urgency + w_shift  * [hand changed]
//                          + w_string   * string_jump      + w_ring    * ringing_conflict ]
//
// where urgency grows when there is little time between the events, and
// ringing_conflict penalises re-using a string that should still be ringing.
// Locked notes (user decisions) restrict their event to the chosen position.

#include <optional>
#include <vector>

#include "core/instrument.h"
#include "core/notes.h"
#include "core/project.h"

namespace fl {

struct FingeringWeights {
    double handMovement = 1.0;    // per ~one fret of physical hand travel (mm-based)
    double positionShift = 0.5;   // fixed cost whenever the hand changes position
    double stretch = 1.2;         // per fret beyond a 4-fret span (squared)
    double fingers = 0.15;        // per finger required (more fingers = harder)
    double height = 0.6;          // per fret of hand position above the capo. 0.08 left whole
                                  // passages one string thicker and 5 frets up (benchmark
                                  // string/fret: sadness 0.84 -> 0.92; ideas/runde4-resultat.md)
    double openString = 0.25;     // bonus per open string (fraction of notes)
    double stringJump = 0.05;     // per string of average string movement
    double ringingConflict = 0.4; // re-using a string that is still ringing
    double legatoString = 4.0;    // hammer-on/pull-off/slide not on the previous note's string
    double climb = 0.0;           // per fret the hand moves up the neck (paid once per position,
                                  // unlike `height`, which every note pays)
    double melodyOpenFactor = 1.0; // share of the open-string bonus for a melody note (the top note
                                   // of an event with one or two notes); 1 = same as bass/chords
    double melodyString = 0.0;    // per string a stepwise melody (within a fourth, < 0.6 s) changes
    double openInMelody = 0.0;    // an open treble string as a lone melody note while the hand
                                  // stays at fret 4 or higher (full cost from fret 6)
    double target = 0.0;          // pull towards targetPosition
    int targetPosition = 5;
    int maxSpan = 5;              // hard limit on fretted span inside a chord
    bool operator==(const FingeringWeights&) const = default;
};

FingeringWeights weightsFor(FingeringPreset preset, int targetPosition = 5);

struct FingeringResult {
    bool feasible = false;
    double totalCost = 0.0;
    std::vector<FretPosition> positions;  // aligned with the input notes
    std::vector<int> handPositions;       // per note: index-finger fret (capo-relative)
    // Per note: 1 = dropped from a chord that could not be played with it (the least
    // confident notes go first). Its position is only parked on a free string.
    std::vector<char> dropped;
};

// Notes are assumed sorted by startTick. Locked notes keep their position.
FingeringResult optimizeFingering(const std::vector<TabNote>& notes, const Instrument& inst,
                                  const FingeringWeights& w);

struct AlternativePosition {
    FretPosition position;
    double costDelta = 0.0;  // extra total cost compared to the optimum
    bool optimal = false;
};

// Every playable position for one note, ranked by the total cost of the best
// fingering that uses it.
std::vector<AlternativePosition> alternativesForNote(const std::vector<TabNote>& notes, size_t index,
                                                     const Instrument& inst, const FingeringWeights& w);

struct CapoSuggestion {
    int capo = 0;
    double costPerNote = 0.0;
    double openStringShare = 0.0;
    bool allPlayable = false;
};

// Ranked capo positions (best first). Audio cannot always reveal the real capo;
// this ranks how playable the transcription is with each one.
std::vector<CapoSuggestion> suggestCapo(const std::vector<TabNote>& notes, const Instrument& inst,
                                        const FingeringWeights& w, int maxCapo = 7);

// Tuning + capo detection. Pitches alone cannot prove how a guitar was tuned, but a
// real piece is idiomatic in its own tuning: it fits under the hand with little
// movement and uses the open strings. Every preset tuning with the instrument's
// string count and every capo up to maxCapo is ranked by the cost of the best
// fingering of the sounding pitches, plus a prior that prefers standard tuning and
// low capos (score; lower = more likely).
struct InstrumentGuess {
    Tuning tuning;
    int capo = 0;
    double costPerNote = 0.0;
    double openStringShare = 0.0;
    double score = 0.0;
};
struct InstrumentGuessSettings {
    int maxCapo = 7;
    double nonStandardPenalty = 0.1;   // per note cost added for a tuning other than standard
                                       // (middle of 0.02-0.15, where both tuning songs are right)
    double capoPenalty = 0.0;          // per capo fret
};
std::vector<InstrumentGuess> guessInstrument(const std::vector<TabNote>& notes, const Instrument& inst,
                                             const FingeringWeights& w, const InstrumentGuessSettings& s = {});

}  // namespace fl

namespace fl {

// After an analysis: the tuning and capo to suggest, or nothing when the current
// instrument is (nearly) as good. `margin` is in score per note: on the benchmark the
// right instrument beats a wrong current one by 0.16-0.87 and the runner-up trails the
// best by 0.09-0.14, so the default asks for half the smallest real margin.
std::optional<InstrumentGuess> suggestInstrument(const std::vector<TabNote>& notes, const Instrument& inst,
                                                 const FingeringWeights& w, double margin = 0.08,
                                                 const InstrumentGuessSettings& s = {});

}  // namespace fl
