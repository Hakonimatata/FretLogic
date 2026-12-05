#pragma once
// Guitar-aware clean-up of raw model notes.
//
// The spike on synthetic guitar recordings showed two dominant error types in
// raw Basic Pitch output: (1) extra onsets on a string that is still ringing,
// fired when *another* note is plucked, and (2) overtones (octave, twelfth)
// reported as separate notes. This stage removes them, resolves overlaps in
// monophonic mode and assigns a heuristic confidence to every note. Notes that
// are ambiguous (e.g. a strong octave) keep their alternatives so the GUI can
// flag them instead of pretending certainty.

#include <vector>

#include "analysis/basic_pitch.h"
#include "core/notes.h"
#include "core/project.h"

namespace fl {

struct CleanupSettings {
    AnalysisMode mode = AnalysisMode::Monophonic;
    int minPitch = 0;
    int maxPitch = 127;
    double minNoteS = 0.06;
    // Polyphonic overtone removal: a note at an overtone interval above a sounding
    // note is dropped when its activation is below this fraction of the lower note's.
    // Tuned on both benchmarks (tools/bench.sh [song] --cleanup-sweep): 1.0 removes the
    // octave of a ringing bass that fingerstyle "let ring" pieces keep re-triggering
    // (loneliness 0.783 -> 0.811, army_dreamers 0.868 -> 0.862).
    double overtoneOctaveRatio = 1.0;
    double overtoneOtherRatio = 0.5;
    // With audio: split long notes where the same pitch is plucked again (repeated
    // notes the model merged). Energy jump at the re-pluck must exceed this (0 = off).
    double repluckJump = 6.0;  // both benchmarks: 4 -> 6 gains 0.001-0.003
    // A re-onset of a ringing note plucked together with other notes is kept as a
    // real re-pluck when its model onset reaches this (fingerstyle repeats inner
    // voices with the melody). On the benchmark every true re-pluck had >= 0.83 among
    // the high ones and every spurious re-onset <= 0.78.
    double repluckOnset = 0.8;
    // A second onset of the same pitch sooner than this after the first, with no other
    // note plucked at that moment, is one note split by the model.
    double splitS = 0.2;
    // Polyphonic: notes without a model onset (recovered from frame activation only)
    // are kept only with at least this mean activation. A plucked string always has
    // an onset; onset-less notes are mostly sympathetic resonance and overtones.
    double minAmplitudeWithoutOnset = 0.5;  // benchmark: F1 0.829 -> 0.860 (plateau 0.5-1.0)
    // Soft notes (decoded with the lower frame threshold) are kept only when the audio
    // shows the string being plucked: the energy of the note's harmonics just after the
    // onset must be this many times the energy just before it (0 = keep all).
    double softJump = 0.0;
    // Keep every note in the pitch range and apply none of the rules above (for notes
    // from a model that needs no Basic Pitch clean-up; tools/bench.cpp --notes-level quant).
    bool passthrough = false;
};

// Why a raw note was removed (for diagnostics, see tools/bench.cpp --diag).
struct RemovedNote {
    RawNote note;
    enum class Reason { ReOnset, Overtone, TooShort, NoOnset, SoftNoJump } reason = Reason::ReOnset;
    int otherPitch = 0;  // the note it was merged into / is an overtone of
};

// audio22k (optional): the analysed audio at 22.05 kHz for the energy cues.
// removed (optional): receives the notes that were dropped and why.
std::vector<DetectedNote> cleanupNotes(std::vector<RawNote> raw, const Activations& acts,
                                       const CleanupSettings& settings, const std::vector<float>* audio22k = nullptr,
                                       std::vector<RemovedNote>* removed = nullptr);

// Heuristic confidence from model evidence (documented in ARCHITECTURE.md).
double noteConfidence(double amplitude, double onsetStrength, bool ambiguous);

}  // namespace fl
