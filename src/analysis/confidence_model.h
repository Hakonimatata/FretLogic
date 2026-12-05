#pragma once
// Combined confidence: one calibrated number per note for "is this note right?".
//
// Logistic regression on what the analysis knows about a note:
//   - the note model's own confidence (after the repetition adjustment),
//   - Basic Pitch's onset and note activations at the note (they also run beside the
//     guitar model),
//   - repetition support: the share of similar bars that have the note (0.5 = no evidence).
// Trained on the tuning songs (army_dreamers, loneliness), one model per note model;
// evaluated on the four held-out songs (ideas/runde6-resultat.md):
//   ranking of right vs wrong notes, AUC: Basic Pitch 0.84 -> 0.87, guitar model 0.82 -> 0.90.
// The output is a probability, so the confidence colours and the filter read as
// "how likely is this note right".
//
// Analysis-by-synthesis features (analysis/resynth.h) were tried as inputs too; they
// added about 0.005 AUC (+0.4 F1 points at the best filter) and are left out.

#include <vector>

#include "core/notes.h"
#include "core/project.h"
#include "analysis/basic_pitch.h"

namespace fl {

// Fills DetectedNote::bpOnset / bpFrame. Note times relative to the activations.
void measureModelEvidence(std::vector<DetectedNote>& notes, const Activations& acts);

// Probability that the note is right. support < 0 = no repetition evidence.
double combinedConfidence(NoteModel model, double confidence, double bpOnset, double bpFrame, double support);

}  // namespace fl
