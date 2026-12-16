#pragma once
// Recording straight into the timeline (Description.md "Runde 13"). Arm a lane (or a new
// one) and press record in the transport bar: a count-in plays from the playhead, the song
// plays along, the take's waveform grows in its lane and the live notes appear in the tab.
// Stop turns the take into a clip on the armed lane (over what the lane had there, or on a
// new lane): one undo step. Input, channel, boost and count-in sit in the record button's
// menu and are kept in the settings.
//
// Timing: the input and the output are two devices. When the count-in is over and the song
// starts moving, the recorder notes how many input samples it has and where the transport
// is, a few times, and takes the median. With both devices' latency added, that gives the
// input sample at which the player heard the take's start time, so the clip lines up.

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "analysis/live.h"
#include "audio_io/audio_input.h"

namespace fl {
class BasicPitchModel;
}

namespace fl::ui {

class Controller;

class Recorder : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, CountIn, Recording };

    explicit Recorder(Controller* c);
    ~Recorder() override;

    // ---- arming: the lane the next take goes to
    // -1: nothing armed (the take goes on the first lane of an empty project, else on a new
    // lane); laneCount(): a new lane; else that lane (the take replaces what it has there).
    int armedLane() const { return armed_; }
    void armLane(int lane);   // the armed lane again disarms
    int targetLane() const;   // where a take would go now
    bool targetIsNewLane() const;
    QString targetText() const;  // "a new lane", "Recording (over what is there)", ...

    // ---- settings (kept in QSettings)
    QStringList inputDevices();  // names, the default device first (refreshes the list)
    int inputDevice() const { return device_; }
    void setInputDevice(int index);
    InputChannel channel() const { return channel_; }
    void setChannel(InputChannel ch);
    int boostDb() const { return boostDb_; }  // 0 ... 30
    void setBoostDb(int db);
    int countInBars() const { return countInBars_; }  // 0, 1 or 2
    void setCountInBars(int bars);
    bool playAlong() const { return playAlong_; }  // hear the song while recording
    void setPlayAlong(bool on);
    bool analyzeAfter() const { return analyzeAfter_; }  // analyse the take's clip afterwards
    void setAnalyzeAfter(bool on);

    // ---- recording
    State state() const { return state_; }
    bool active() const { return state_ != State::Idle; }
    void toggle();               // record, or stop and keep the take
    void start();
    void stop(bool keep = true);  // keep = false: discard (Esc)
    // The input level for a meter: 0 ... 1 (falls back slowly), also while only monitoring.
    float level() const { return level_; }
    bool clipping() const { return clipTicks_ > 0; }
    // The record menu shows the input level while it is open.
    void setMonitoring(bool on);

    // While recording: the take so far, in song time. Round a loop (loopPassS() > 0), the
    // length and the blocks are those of the pass being played (pass(), from 0).
    double takeStartS() const { return startS_; }
    double takeLengthS() const;
    double loopPassS() const { return passS_; }
    int pass() const;
    // Where the take ends by itself (a marked range with the loop off); -1: when stopped.
    double takeEndS() const { return endS_; }
    int liveLane() const { return lane_; }
    // Min and max of the take (boost applied) per block of blockS() seconds.
    const std::vector<float>& liveMins() const { return mins_; }
    const std::vector<float>& liveMaxs() const { return maxs_; }
    double blockS() const { return rate_ > 0 ? static_cast<double>(blockSize()) / rate_ : 0.01; }
    // Blocks before the take's start (the count-in and the input's head start).
    size_t liveFirstBlock() const;
    std::vector<LiveNote> liveNotes() const;  // onsets and offsets in song seconds
    // After a take: its live notes, shown faded while the take is transcribed (empty again
    // when the transcription is done). Song seconds.
    const std::vector<LiveNote>& pendingNotes() const { return pending_; }
    QString liveError() const;

    // Developer: the next take records these samples instead of a device (smoke tests).
    void simulateInput(std::vector<float> mono, int rate);

signals:
    void stateChanged();
    void armChanged();
    void liveUpdated();  // about 30 times a second while recording
    void levelChanged();

private:
    void tick();
    void liveLoop();
    void stopLive();
    size_t blockSize() const { return static_cast<size_t>(std::max(1, rate_ / 200)); }  // 5 ms
    void appendTake(const std::vector<float>& raw);
    double totalLengthS() const;  // the whole take after the count-in
    // The live notes of the pass from passFrom (take seconds after the count-in), in song time.
    std::vector<LiveNote> notesOfPass(double offset, double passFrom) const;
    void clearPending();
    bool openInput();

    Controller* c_;
    std::unique_ptr<AudioInput> input_;
    QTimer timer_;
    State state_ = State::Idle;
    int armed_ = -1;
    bool monitoring_ = false;

    // settings
    int device_ = 0;
    InputChannel channel_ = InputChannel::Mix;
    int boostDb_ = 0;
    int countInBars_ = 1;
    bool playAlong_ = true;
    bool analyzeAfter_ = true;
    QStringList deviceNames_;

    // the take
    double startS_ = 0.0;     // song time of the take's first sample
    double passS_ = 0.0;      // > 0: recorded round a loop of this length
    double endS_ = -1.0;      // >= 0: the take stops here (a marked range, loop off)
    bool stoppedAtEnd_ = false;
    int lane_ = 0;            // where it goes
    int rate_ = 0;
    size_t readPos_ = 0;      // input samples read into take_
    std::vector<float> take_;  // from the input's start, boost applied
    std::vector<float> mins_, maxs_;
    std::vector<double> offsetEstimates_;  // input seconds at the take start (median used)
    double offsetS_ = -1.0;
    float level_ = 0.f;
    int clipTicks_ = 0;
    std::vector<float> simulated_;
    int simulatedRate_ = 0;

    // live transcription (worker thread)
    std::unique_ptr<BasicPitchModel> model_;
    std::unique_ptr<LiveTranscriber> live_;
    std::thread liveThread_;
    std::atomic<bool> liveRunning_{false};
    std::atomic<float> gain_{1.f};
    mutable std::mutex notesMutex_;
    std::vector<LiveNote> liveNotes_;  // take time (from the input's start)
    std::string liveError_;
    std::vector<LiveNote> pending_;  // song time
    QTimer pendingTimer_;
};

}  // namespace fl::ui
