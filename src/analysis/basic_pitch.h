#pragma once
// Polyphonic note transcription with Spotify's Basic Pitch model (ONNX Runtime).
//
// The model file and the note-decoding algorithm come from Basic Pitch
// (https://github.com/spotify/basic-pitch), Copyright 2022 Spotify AB, Apache
// License 2.0. decodeNotes() is adapted from
// basic_pitch.note_creation.output_to_notes_polyphonic. Changes: C++ port,
// exact frame timing from window positions, cancellation and progress.

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <vector>

namespace fl {

constexpr int kBasicPitchSampleRate = 22050;
constexpr int kBasicPitchMidiOffset = 21;  // bin 0 = A0
constexpr int kBasicPitchPitches = 88;
// Contour output: 3 bins per semitone, bin 0 = A0 (MIDI 21), so pitch = 21 + bin / 3.
constexpr int kBasicPitchContourBins = 264;

class AnalysisCancelled : public std::runtime_error {
public:
    AnalysisCancelled() : std::runtime_error("Analysis cancelled") {}
};

class ModelError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

using ProgressFn = std::function<void(double)>;  // 0..1

struct Activations {
    int frames = 0;
    std::vector<float> note;    // frames x 88
    std::vector<float> onset;   // frames x 88
    std::vector<float> contour; // frames x 264 (fine pitch salience)
    std::vector<double> times;  // frame centre times (s)
    float noteAt(int f, int p) const { return note[static_cast<size_t>(f) * kBasicPitchPitches + static_cast<size_t>(p)]; }
    float onsetAt(int f, int p) const { return onset[static_cast<size_t>(f) * kBasicPitchPitches + static_cast<size_t>(p)]; }
    float contourAt(int f, int bin) const {
        return contour.empty() ? 0.f : contour[static_cast<size_t>(f) * kBasicPitchContourBins + static_cast<size_t>(bin)];
    }
    // First frame with time >= t (frames if none).
    int frameAt(double t) const;
};

struct RawNote {
    double startS = 0, endS = 0;
    int pitch = 0;
    double amplitude = 0;      // mean note activation
    double onsetStrength = 0;  // peak onset activation (0 when recovered by the melodia step)
    bool soft = false;         // decoded with the lower soft-note frame threshold
    double confidence = -1.0;  // from the model that found the note; < 0 = derive from amplitude and onset
};

struct DecodingSettings {
    double onsetThreshold = 0.5;
    double frameThreshold = 0.3;
    double minNoteMs = 127.7;
    int minPitch = 0;    // 0 = no limit
    int maxPitch = 127;
    bool inferOnsets = true;
    bool melodiaTrick = true;
    int energyTolerance = 11;
    // Soft notes: an onset peak whose frame activation stays below frameThreshold
    // (a softly plucked, but clearly attacked, note) is decoded again with this lower
    // frame threshold. 0 = off.
    double softFrameThreshold = 0.0;
    double softOnsetThreshold = 0.0;  // onset needed for that second chance (0 = onsetThreshold)
};

class BasicPitchModel {
public:
    explicit BasicPitchModel(const std::filesystem::path& modelPath);  // throws ModelError
    ~BasicPitchModel();
    BasicPitchModel(const BasicPitchModel&) = delete;
    BasicPitchModel& operator=(const BasicPitchModel&) = delete;

    // mono22k: audio at 22050 Hz.
    Activations activations(const std::vector<float>& mono22k, const ProgressFn& progress = {},
                            const std::atomic<bool>* cancel = nullptr);

    // Live transcription: runs the windows of activations() from window `firstWindow`
    // on that mono22k fills completely and appends their frames to `acts` (the same
    // values as activations() of the whole audio). Returns the next window to run.
    // With `partial`, the next, not yet complete window is run on the audio so far
    // (zero-padded) into *partial: a provisional look at the newest audio.
    size_t appendWindows(const std::vector<float>& mono22k, size_t firstWindow, Activations& acts,
                         Activations* partial = nullptr);

    static std::string description() { return "Basic Pitch icassp_2022 (ONNX)"; }

private:
    void runWindows(const std::vector<float>& mono22k, const std::vector<size_t>& windows, double endTime,
                    Activations& out, const ProgressFn& progress = {}, const std::atomic<bool>* cancel = nullptr);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::vector<RawNote> decodeNotes(const Activations& acts, const DecodingSettings& settings = {});

}  // namespace fl
