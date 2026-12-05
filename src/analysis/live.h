#pragma once
// Live transcription while recording.
//
// Basic Pitch runs on the same 2 s windows as the offline analysis, each as soon as
// the recording fills it, so the notes of the finished part equal the offline
// analysis. The newest, unfinished window runs provisionally on every update
// (zero-padded), so a note appears about a quarter of a second after it is played.
// Notes older than kFreezeS are frozen; only the recent part is decoded, cleaned up
// and fingered again, which keeps every update fast however long the take is.
//
// The guitar model is too slow and too wide (10 s windows) for this; the take is
// analysed with the chosen note model when recording stops.

#include <vector>

#include "analysis/basic_pitch.h"
#include "core/instrument.h"
#include "core/project.h"

namespace fl {

struct LiveNote {
    double onsetS = 0.0, offsetS = 0.0;  // seconds from the start of the take
    int pitch = 0;
    FretPosition position;
    double confidence = 0.0;
    bool operator==(const LiveNote&) const = default;
};

class LiveTranscriber {
public:
    static constexpr double kFreezeS = 8.0;  // notes that started this long ago no longer change

    LiveTranscriber(BasicPitchModel& model, int inputRate, Instrument instrument, AnalysisSettings settings = {});

    // Audio at inputRate (mono). Cheap; call from any one thread with update().
    void push(const float* samples, size_t n);
    // Runs the model on the audio pushed so far and updates notes(). ~40-80 ms.
    void update();
    const std::vector<LiveNote>& notes() const { return notes_; }
    double durationS() const;
    const Activations& committedActivations() const { return acts_; }  // for tests

private:
    void resampleNew();

    BasicPitchModel& model_;
    int inRate_;
    Instrument instrument_;
    AnalysisSettings settings_;
    std::vector<float> in_;    // all input audio
    size_t inDone_ = 0;        // input samples already resampled
    std::vector<float> x22_;   // the take at 22.05 kHz
    Activations acts_;         // committed (complete windows)
    size_t nextWindow_ = 0;
    std::vector<LiveNote> frozen_;
    double freezeLine_ = 0.0;  // notes starting before this are in frozen_
    std::vector<LiveNote> notes_;
};

}  // namespace fl
