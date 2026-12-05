#pragma once
// Guitar note transcription with xavriley's guitar model (guitar-gaps, trained on the
// GAPS classical-guitar dataset; github.com/xavriley/midi-transcription-models, MIT).
//
// The network is Kong et al.'s high-resolution transcription CRNN ("High-resolution
// Piano Transcription with Pedals by Regressing Onset and Offset Times", 2020;
// piano_transcription_inference, MIT), exported to ONNX with its log-mel front end by
// research/model_eval/xavriley/export_onnx.py. guitarNotes() is a C++ port of that
// package's RegressionPostProcessor and note_detection_with_onset_offset_regress.
//
// Measured in ideas/takmaling-resultat.md: note F1 0.915 on the held-out benchmark songs
// against 0.817 for Basic Pitch with our clean-up; about 30x slower than Basic Pitch.

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "analysis/basic_pitch.h"  // RawNote, ProgressFn, AnalysisCancelled, ModelError

namespace fl {

constexpr int kGuitarModelSampleRate = 16000;
constexpr int kGuitarModelFps = 100;
constexpr int kGuitarModelPitches = 88;  // bin 0 = MIDI 21
constexpr int kGuitarModelMidiOffset = 21;

// Frame-wise model outputs, frames x 88 each; frame i is centred on i / 100 s.
struct GuitarRolls {
    int frames = 0;
    std::vector<float> onset, offset, frame, velocity;  // regressed onset/offset, frame, velocity
    float at(const std::vector<float>& roll, int f, int p) const {
        return roll[static_cast<size_t>(f) * kGuitarModelPitches + static_cast<size_t>(p)];
    }
};

// The thresholds of the model's own post-processing (piano_transcription_inference).
struct GuitarDecodingSettings {
    double onsetThreshold = 0.3;
    double offsetThreshold = 0.3;
    double frameThreshold = 0.1;
};

class GuitarModel {
public:
    explicit GuitarModel(const std::filesystem::path& modelPath);  // throws ModelError
    ~GuitarModel();
    GuitarModel(const GuitarModel&) = delete;
    GuitarModel& operator=(const GuitarModel&) = delete;

    // mono16k: audio at 16 kHz. Runs 10 s segments with 50 % overlap, like the original.
    GuitarRolls rolls(const std::vector<float>& mono16k, const ProgressFn& progress = {},
                      const std::atomic<bool>* cancel = nullptr);

    static std::string description() { return "xavriley guitar-gaps (ONNX)"; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Notes from the rolls. Times are seconds from the start of the audio given to rolls().
// amplitude = the model's velocity (0..1); onsetStrength = 0.9 for every note (each note
// is a regressed onset); confidence = mean of the onset peak and the frame activation.
std::vector<RawNote> guitarNotes(const GuitarRolls& rolls, const GuitarDecodingSettings& settings = {});

}  // namespace fl
