#pragma once
// Record a take from an audio input with a live tab of what is being played.
// The live tab comes from Basic Pitch (analysis/live.h); when the take is used it is
// saved as a WAV file. With no audio in the project it becomes the recording; otherwise
// it goes onto the timeline at the playhead, as a new lane (layer) or over lane 0
// (overwrite), while the song plays along.

#include <QDialog>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "analysis/live.h"
#include "core/instrument.h"

class QComboBox;
class QLabel;
class QPushButton;
class QCheckBox;
class QTimer;
class QSlider;

namespace fl {
class AudioInput;
class BasicPitchModel;
}

namespace fl::ui {

class Controller;
class LiveTabView;
class LevelMeter;

class RecordDialog : public QDialog {
    Q_OBJECT
public:
    RecordDialog(Controller* controller, QWidget* parent = nullptr);
    ~RecordDialog() override;

    // Where the take goes when the project already has audio.
    enum class Placement { NewProject, Overwrite, Layer };

    QString takePath() const { return takePath_; }  // the saved WAV after accept()
    bool analyzeAfter() const;
    Placement placement() const;
    // Song time of the take's first sample. When the song played along, the take began
    // before the song was heard (input start -> playback start + output latency), so it
    // starts that much earlier (may be negative: the clip is then trimmed at 0).
    double startS() const { return startS_ - leadS_; }
    // Developer smoke test: record `seconds` from the default input, save a screenshot
    // and a report (device, rate, samples, live notes), then quit the application.
    void runSmokeTest(double seconds, const QString& screenshot, const QString& log);

protected:
    void reject() override;

private:
    void toggleRecording();
    void startRecording();
    void stopRecording();
    void tick();
    void useTake();
    void liveLoop();
    void stopLive();

    Controller* c_;
    Instrument instrument_;
    std::unique_ptr<AudioInput> input_;
    std::unique_ptr<BasicPitchModel> model_;
    std::unique_ptr<LiveTranscriber> live_;
    std::thread liveThread_;
    std::atomic<bool> liveRunning_{false};
    std::mutex notesMutex_;
    std::vector<LiveNote> liveNotes_;
    std::string liveError_;
    bool notesChanged_ = false;
    std::vector<float> take_;
    int takeRate_ = 0;
    QString takePath_;

    double startS_ = 0.0;
    double leadS_ = 0.0;
    std::chrono::steady_clock::time_point inputStarted_;
    bool playingAlong_ = false;
    QComboBox* placement_ = nullptr;
    QCheckBox* playAlong_ = nullptr;
    QComboBox* device_ = nullptr;
    QComboBox* channel_ = nullptr;
    LevelMeter* meter_ = nullptr;
    // Software gain on the input (a weak built-in microphone): applied to the live notes,
    // the meter and the saved take, with a soft limit instead of hard clipping.
    QSlider* gainSlider_ = nullptr;
    QLabel* gainLabel_ = nullptr;
    std::atomic<float> inputGain_{1.f};
    QPushButton* record_ = nullptr;
    QLabel* time_ = nullptr;
    QLabel* hint_ = nullptr;
    LiveTabView* view_ = nullptr;
    QCheckBox* analyze_ = nullptr;
    QPushButton* use_ = nullptr;
    QTimer* timer_ = nullptr;
};

}  // namespace fl::ui
