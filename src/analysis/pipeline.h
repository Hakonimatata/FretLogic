#pragma once
// Analysis pipeline: audio -> detected notes + tempo estimate (raw measurements only).
// Musical interpretation (grid, tab, fingering) happens in tab/ and guitar/.

#include <atomic>
#include <filesystem>
#include <optional>
#include <vector>

#include "analysis/basic_pitch.h"
#include "analysis/guitar_model.h"
#include "analysis/note_cleanup.h"
#include "analysis/techniques.h"
#include "core/instrument.h"
#include "core/notes.h"
#include "core/project.h"
#include "dsp/onset.h"
#include "dsp/tempo.h"

namespace fl {

struct AnalysisRequest {
    std::vector<float> mono;  // full recording
    int sampleRate = 0;
    std::optional<std::pair<double, double>> range;  // analyse only this section (seconds)
    AnalysisSettings settings;
    Instrument instrument;
    std::filesystem::path modelPath;
    TechniqueSettings techniques;
    CleanupSettings cleanup;  // mode/pitch range/min length are filled from settings + instrument
    // Second chance for softly plucked notes (see DecodingSettings::softFrameThreshold).
    double softFrameThreshold = 0.0;
    double softOnsetThreshold = 0.0;
    // Guitar model: replace its constant onset strength by the measured attack (pulse tracking).
    bool measuredGuitarSalience = true;
};

struct AnalysisResult {
    std::vector<DetectedNote> notes;  // times in seconds of the full recording
    TempoEstimate tempo;              // from the audio onset envelope
    double tempoFromNotes = 0.0;      // independent estimate from note onsets
    double analysedStartS = 0.0, analysedEndS = 0.0;
    std::string model;                // the note model that found the notes
};

// The expensive part (model inference) separated from decoding, so tools such as
// the benchmark can re-decode with other settings without running the model again.
struct AnalysisIntermediate {
    Activations acts;        // times relative to analysedStartS
    OnsetEnvelope envelope;  // spectral-flux onset strength of the section
    std::vector<float> audio22k;  // the section at 22.05 kHz
    double analysedStartS = 0.0, analysedEndS = 0.0;
    // NoteModel::Guitar: the guitar model's notes (times relative to analysedStartS).
    // Basic Pitch still runs: its activations are evidence for techniques and confidence.
    bool guitarModel = false;
    std::vector<RawNote> guitarNotes;
    GuitarRolls guitarRolls;  // the model outputs behind guitarNotes (evidence for techniques)
};

// `guitar` is required when request.settings.noteModel is NoteModel::Guitar.
AnalysisIntermediate computeActivations(const AnalysisRequest& request, BasicPitchModel& model,
                                        const ProgressFn& progress = {}, const std::atomic<bool>* cancel = nullptr,
                                        GuitarModel* guitar = nullptr);
AnalysisResult decodeAnalysis(const AnalysisIntermediate& im, const AnalysisRequest& request);
// Basic Pitch note decoding settings for a request (thresholds, pitch range).
DecodingSettings decodingSettings(const AnalysisRequest& request);
// The rest of the chain (clean-up, techniques, dynamics, tempo) on notes decoded
// elsewhere: Basic Pitch's own decodeNotes, or another model (tools/bench.cpp --notes).
// The activations and audio in `im` are still used as evidence by the clean-up rules.
AnalysisResult decodeAnalysisFromRaw(const AnalysisIntermediate& im, const AnalysisRequest& request,
                                     std::vector<RawNote> raw);

AnalysisResult analyzeRecording(const AnalysisRequest& request, BasicPitchModel& model, const ProgressFn& progress = {},
                                const std::atomic<bool>* cancel = nullptr, GuitarModel* guitar = nullptr);

}  // namespace fl
