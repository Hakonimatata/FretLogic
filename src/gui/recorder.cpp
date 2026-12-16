#include "gui/recorder.h"

#include <QDateTime>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>
#include <chrono>
#include <cmath>

#include "analysis/basic_pitch.h"
#include "app/clips.h"
#include "audio/audio_file.h"
#include "gui/controller.h"

namespace fl::ui {

namespace {
// Input boost with a soft limit above 0.9 (tanh knee), so a boosted peak bends instead of
// clipping.
void applyBoost(std::vector<float>& x, float gain) {
    if (gain == 1.f) return;
    for (float& v : x) {
        const float y = v * gain, a = std::abs(y);
        v = a <= 0.9f ? y : std::copysign(0.9f + 0.1f * std::tanh((a - 0.9f) / 0.1f), y);
    }
}

// Count-in clicks: `beats` beats of beatS seconds, the first of every bar accented.
std::shared_ptr<TrackBuffer> countInClicks(int beats, int beatsPerBar, double beatS, int rate) {
    auto buf = std::make_shared<TrackBuffer>();
    buf->channels = 1;
    buf->samples.assign(static_cast<size_t>(std::lround(beats * beatS * rate)), 0.f);
    const size_t n = static_cast<size_t>(0.03 * rate);
    for (int b = 0; b < beats; ++b) {
        const bool down = b % std::max(1, beatsPerBar) == 0;
        const double f = down ? 1760.0 : 1320.0;
        const float amp = down ? 0.55f : 0.35f;
        const size_t start = static_cast<size_t>(std::lround(b * beatS * rate));
        for (size_t i = 0; i < n && start + i < buf->samples.size(); ++i) {
            const double t = static_cast<double>(i) / rate;
            buf->samples[start + i] += amp * static_cast<float>(std::sin(2 * 3.14159265358979 * f * t) * std::exp(-t / 0.006));
        }
    }
    return buf;
}
}  // namespace

Recorder::Recorder(Controller* c) : c_(c), input_(std::make_unique<AudioInput>()) {
    QSettings s;
    channel_ = static_cast<InputChannel>(std::clamp(s.value("record/channel", 0).toInt(), 0, 2));
    boostDb_ = std::clamp(s.value("record/gainDb", 0).toInt(), 0, 30);
    countInBars_ = std::clamp(s.value("record/countInBars", 1).toInt(), 0, 2);
    playAlong_ = s.value("record/playAlong", true).toBool();
    analyzeAfter_ = s.value("record/analyze", true).toBool();
    gain_ = static_cast<float>(std::pow(10.0, boostDb_ / 20.0));
    timer_.setInterval(33);
    connect(&timer_, &QTimer::timeout, this, &Recorder::tick);
    // The faded notes of a take wait for its transcription: they go when it is done, or
    // when none began (analysis off, the take too short, an error).
    pendingTimer_.setSingleShot(true);
    pendingTimer_.setInterval(10000);
    connect(&pendingTimer_, &QTimer::timeout, this, [this] {
        if (!c_->analysisRunning()) clearPending();
    });
    connect(c_, &Controller::analysisStarted, this, [this] { pendingTimer_.stop(); });
    connect(c_, &Controller::analysisFinished, this, [this] { clearPending(); });
}

Recorder::~Recorder() {
    stopLive();
    input_->stop();
}

// ------------------------------------------------------------------ arming

void Recorder::armLane(int lane) {
    lane = std::clamp(lane, -1, c_->laneCount());
    armed_ = lane == armed_ ? -1 : lane;
    emit armChanged();
}

int Recorder::targetLane() const {
    const int lanes = c_->laneCount();
    if (armed_ >= 0) return std::min(armed_, lanes);
    return c_->clips().empty() ? 0 : lanes;  // the first lane of an empty project, else a new one
}

bool Recorder::targetIsNewLane() const {
    const int lane = targetLane();
    if (lane >= c_->laneCount()) return true;
    const std::vector<AudioClip> clips = c_->clips();
    return std::none_of(clips.begin(), clips.end(), [lane](const AudioClip& clip) { return clip.lane == lane; });
}

QString Recorder::targetText() const {
    if (targetIsNewLane()) return targetLane() == 0 ? tr("the first lane") : tr("a new lane");
    return tr("%1 (replaces what it has from the playhead)").arg(c_->laneName(targetLane()));
}

// ------------------------------------------------------------------ settings

QStringList Recorder::inputDevices() {
    deviceNames_.clear();
    const QString saved = QSettings().value("record/deviceName").toString();
    int index = 0, i = 0;
    for (const InputDeviceInfo& d : input_->devices()) {
        const QString name = QString::fromStdString(d.name);
        if (name == saved) index = i;
        deviceNames_ << name + (d.isDefault ? tr(" (default)") : QString());
        ++i;
    }
    if (!active() && !monitoring_) device_ = index;
    return deviceNames_;
}

void Recorder::setInputDevice(int index) {
    if (index == device_ || active()) return;
    device_ = index;
    const auto list = input_->devices();
    if (index >= 0 && static_cast<size_t>(index) < list.size())
        QSettings().setValue("record/deviceName", QString::fromStdString(list[static_cast<size_t>(index)].name));
    if (monitoring_) {  // meter the new device
        setMonitoring(false);
        setMonitoring(true);
    }
}

void Recorder::setChannel(InputChannel ch) {
    if (ch == channel_ || active()) return;
    channel_ = ch;
    QSettings().setValue("record/channel", static_cast<int>(ch));
    if (monitoring_) {
        setMonitoring(false);
        setMonitoring(true);
    }
}

void Recorder::setBoostDb(int db) {
    boostDb_ = std::clamp(db, 0, 30);
    gain_ = static_cast<float>(std::pow(10.0, boostDb_ / 20.0));
    QSettings().setValue("record/gainDb", boostDb_);
}

void Recorder::setCountInBars(int bars) {
    countInBars_ = std::clamp(bars, 0, 2);
    QSettings().setValue("record/countInBars", countInBars_);
}

void Recorder::setPlayAlong(bool on) {
    playAlong_ = on;
    QSettings().setValue("record/playAlong", on);
}

void Recorder::setAnalyzeAfter(bool on) {
    analyzeAfter_ = on;
    QSettings().setValue("record/analyze", on);
}

void Recorder::simulateInput(std::vector<float> mono, int rate) {
    simulated_ = std::move(mono);
    simulatedRate_ = rate;
}

// ------------------------------------------------------------------ recording

bool Recorder::openInput() {
    if (!simulated_.empty()) {
        input_->startSimulated(simulated_, simulatedRate_);
        return true;
    }
    input_->devices();  // start() picks from the latest list
    return input_->start(device_, channel_);
}

void Recorder::setMonitoring(bool on) {
    if (on == monitoring_) return;
    monitoring_ = on;
    if (active()) return;  // the recording's input meters already
    if (on) {
        if (!openInput()) return;
        readPos_ = 0;
        timer_.start();
    } else {
        input_->stop();
        timer_.stop();
        level_ = 0.f;
        clipTicks_ = 0;
        emit levelChanged();
    }
}

void Recorder::toggle() {
    if (active()) stop(true);
    else start();
}

void Recorder::start() {
    if (active()) return;
    if (std::abs(c_->speed() - 1.0) > 1e-6) {
        emit c_->status(tr("Set the speed to 100 % to record (the take is recorded in real time)."), 6000);
        return;
    }
    const bool wasMonitoring = monitoring_;
    if (wasMonitoring) input_->stop();
    if (!openInput()) {
        emit c_->errorOccurred(tr("Record"), QString::fromStdString(input_->error()));
        return;
    }
    clearPending();
    simulated_.clear();
    rate_ = input_->sampleRate();
    lane_ = targetLane();
    // A marked range (the loop range) is where the take goes: it starts at the range. With
    // the loop on, the range plays over and over and every pass becomes a clip on a lane of
    // its own; with the loop off, the take ends at the end of the range.
    passS_ = 0.0;
    endS_ = -1.0;
    stoppedAtEnd_ = false;
    const auto range = c_->loopRange();
    if (range && range->second - std::max(0.0, range->first) >= 1.0) {
        startS_ = std::max(0.0, range->first);
        if (c_->loopEnabled()) passS_ = range->second - startS_;
        else endS_ = range->second;
    } else {
        startS_ = std::max(0.0, c_->positionS());
    }
    readPos_ = 0;
    take_.clear();
    mins_.clear();
    maxs_.clear();
    offsetEstimates_.clear();
    offsetS_ = -1.0;
    {
        std::lock_guard lock(notesMutex_);
        liveNotes_.clear();
        liveError_.clear();
    }
    // Live notes on a worker, from the same input (Basic Pitch, as the old Record window).
    AnalysisSettings settings = c_->project().settings.analysis;
    settings.noteModel = NoteModel::BasicPitch;
    const Instrument instrument = c_->project().instrument;
    const std::filesystem::path modelPath(Controller::modelPath().toStdWString());
    liveRunning_ = true;
    liveThread_ = std::thread([this, settings, instrument, modelPath] {
        try {
            if (!model_) model_ = std::make_unique<BasicPitchModel>(modelPath);
            live_ = std::make_unique<LiveTranscriber>(*model_, rate_, instrument, settings);
        } catch (const std::exception& e) {
            std::lock_guard lock(notesMutex_);
            liveError_ = e.what();
            return;
        }
        liveLoop();
    });
    // The count-in: whole bars at the tempo under the playhead.
    std::shared_ptr<TrackBuffer> clicks;
    if (countInBars_ > 0) {
        const TempoMap& tm = c_->project().tempoMap;
        const TimeSignature ts = tm.timeSignature();
        const double t = tm.secondsToTicks(startS_);
        double beatS = tm.ticksToSeconds(t + static_cast<double>(ts.ticksPerBeat())) - tm.ticksToSeconds(t);
        if (!(beatS > 0.15 && beatS < 3.0)) beatS = 0.5;
        const int perBar = std::max(1, static_cast<int>(ts.ticksPerBar() / std::max<Tick>(1, ts.ticksPerBeat())));
        clicks = countInClicks(countInBars_ * perBar, perBar, beatS, c_->outputRate());
    }
    c_->beginRecordingPlayback(startS_, clicks, playAlong_, passS_ > 0.0);
    state_ = clicks ? State::CountIn : State::Recording;
    timer_.start();
    emit stateChanged();
    const QString where = passS_ > 0.0 ? tr("the loop, one lane per pass") : targetText();
    emit c_->status(clicks ? tr("Count-in… then recording onto %1 (the record button or Space stops, Esc discards)").arg(where)
                           : tr("Recording onto %1 (the record button or Space stops, Esc discards)").arg(where),
                    6000);
}

void Recorder::liveLoop() {
    size_t read = 0;
    std::vector<float> buf;
    try {
        while (liveRunning_) {
            const auto t0 = std::chrono::steady_clock::now();
            buf.clear();
            read = input_->read(read, buf);
            applyBoost(buf, gain_);
            live_->push(buf.data(), buf.size());
            live_->update();
            {
                std::lock_guard lock(notesMutex_);
                liveNotes_ = live_->notes();
            }
            std::this_thread::sleep_until(t0 + std::chrono::milliseconds(250));  // about four a second
        }
    } catch (const std::exception& e) {
        std::lock_guard lock(notesMutex_);
        liveError_ = e.what();
    }
}

void Recorder::stopLive() {
    liveRunning_ = false;
    if (liveThread_.joinable()) liveThread_.join();
    live_.reset();
}

void Recorder::appendTake(const std::vector<float>& raw) {
    if (raw.empty()) return;
    std::vector<float> boosted = raw;
    applyBoost(boosted, gain_);
    take_.insert(take_.end(), boosted.begin(), boosted.end());
    const size_t bs = blockSize();
    for (size_t b = mins_.size(); (b + 1) * bs <= take_.size(); ++b) {
        const auto first = take_.begin() + static_cast<long>(b * bs);
        const auto [lo, hi] = std::minmax_element(first, first + static_cast<long>(bs));
        mins_.push_back(*lo);
        maxs_.push_back(*hi);
    }
}

void Recorder::tick() {
    if (input_->isRecording()) {
        const float pk = input_->takePeak() * gain_;
        level_ = std::max(pk, level_ * 0.85f);
        if (pk >= 0.99f) clipTicks_ = 30;
        else if (clipTicks_ > 0) --clipTicks_;
        emit levelChanged();
    }
    if (!active()) {
        readPos_ = input_->frames();  // only metering: nothing is kept
        return;
    }
    std::vector<float> raw;
    readPos_ = input_->read(readPos_, raw);
    appendTake(raw);
    if (state_ == State::CountIn && !c_->countingIn()) {
        state_ = State::Recording;
        emit stateChanged();
    }
    if (state_ == State::Recording && c_->isPlaying() && offsetEstimates_.size() < 15 && rate_ > 0 &&
        (passS_ <= 0.0 || c_->transportPositionS() >= startS_)) {
        // The input second at which the player heard the take start: the input we have now,
        // plus what the input device still holds, plus what the output had not played yet,
        // minus how far the song has run since the start.
        const double ran = c_->transportPositionS() - startS_;
        if (ran > 0.0) {
            offsetEstimates_.push_back(static_cast<double>(readPos_) / rate_ + input_->latencyS() + c_->outputLatencyS() - ran);
            std::vector<double> sorted = offsetEstimates_;
            std::nth_element(sorted.begin(), sorted.begin() + static_cast<long>(sorted.size() / 2), sorted.end());
            offsetS_ = std::max(0.0, sorted[sorted.size() / 2]);
        }
    }
    emit liveUpdated();
    // Without the loop, a take in a marked range ends with the range.
    if (state_ == State::Recording && endS_ > startS_ && offsetS_ >= 0 && totalLengthS() >= endS_ - startS_) {
        stoppedAtEnd_ = true;
        stop(true);
    }
}

double Recorder::totalLengthS() const {
    if (rate_ <= 0 || offsetS_ < 0) return 0.0;
    return std::max(0.0, static_cast<double>(take_.size()) / rate_ - offsetS_);
}

int Recorder::pass() const {
    if (passS_ <= 0.0) return 0;
    return static_cast<int>(std::floor(totalLengthS() / passS_));
}

double Recorder::takeLengthS() const {
    const double total = totalLengthS();
    return passS_ > 0.0 ? total - pass() * passS_ : total;
}

size_t Recorder::liveFirstBlock() const {
    if (offsetS_ < 0 || rate_ <= 0) return mins_.size();
    return static_cast<size_t>(std::lround((offsetS_ + pass() * passS_) * rate_ / static_cast<double>(blockSize())));
}

std::vector<LiveNote> Recorder::notesOfPass(double offset, double passFrom) const {
    std::vector<LiveNote> out;
    {
        std::lock_guard lock(notesMutex_);
        out = liveNotes_;
    }
    std::vector<LiveNote> song;
    for (LiveNote n : out) {
        if (n.offsetS < offset + passFrom) continue;  // played during the count-in or an earlier pass
        if (passS_ > 0.0 && n.onsetS >= offset + passFrom + passS_) continue;  // a later pass
        n.onsetS = startS_ + std::max(0.0, n.onsetS - offset - passFrom);
        n.offsetS = startS_ + (n.offsetS - offset - passFrom);
        song.push_back(n);
    }
    return song;
}

std::vector<LiveNote> Recorder::liveNotes() const {
    if (offsetS_ < 0) return {};
    // Round a loop, the notes of the pass being played (the earlier passes are under it).
    return notesOfPass(offsetS_, passS_ > 0.0 ? pass() * passS_ : 0.0);
}

void Recorder::clearPending() {
    pendingTimer_.stop();
    if (pending_.empty()) return;
    pending_.clear();
    emit liveUpdated();
}

QString Recorder::liveError() const {
    std::lock_guard lock(notesMutex_);
    return QString::fromStdString(liveError_);
}

void Recorder::stop(bool keep) {
    if (!active()) return;
    timer_.stop();
    std::vector<float> raw;
    readPos_ = input_->read(readPos_, raw);
    appendTake(raw);
    input_->stop();
    stopLive();
    const bool countedInOnly = state_ == State::CountIn;
    double offset = offsetS_;
    if (offset < 0 && rate_ > 0)  // stopped before the first estimate: from where the song is now
        offset = std::max(0.0, static_cast<double>(take_.size()) / rate_ - (c_->transportPositionS() - startS_));
    c_->endRecordingPlayback(startS_);
    // The live notes stay, faded, until the take's transcription replaces them: the pass
    // that is heard (the last full one, round a loop).
    pending_.clear();
    if (keep && !countedInOnly && analyzeAfter_ && rate_ > 0) {
        double passFrom = 0.0;
        if (passS_ > 0.0) {
            const double total = std::max(0.0, static_cast<double>(take_.size()) / rate_ - offset);
            const int full = static_cast<int>(std::floor(total / passS_ + 1e-9));
            passFrom = std::max(0, full - 1) * passS_;
        }
        pending_ = notesOfPass(offset, passFrom);
        if (endS_ > startS_)
            pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [this](const LiveNote& n) { return n.onsetS >= endS_; }),
                           pending_.end());
    }
    state_ = State::Idle;
    {
        std::lock_guard lock(notesMutex_);
        liveNotes_.clear();
    }
    emit stateChanged();
    std::vector<float> samples;
    if (keep && !countedInOnly && rate_ > 0) {
        const size_t first = std::min(take_.size(), static_cast<size_t>(std::lround(offset * rate_)));
        size_t last = take_.size();
        if (endS_ > startS_)  // a marked range: not past its end
            last = std::min(last, first + static_cast<size_t>(std::lround((endS_ - startS_) * rate_)));
        samples.assign(take_.begin() + static_cast<long>(first), take_.begin() + static_cast<long>(last));
    }
    take_.clear();
    take_.shrink_to_fit();
    mins_.clear();
    maxs_.clear();
    offsetS_ = -1.0;
    emit liveUpdated();
    if (monitoring_ && openInput()) timer_.start();  // the menu is still open
    if (!keep || countedInOnly) {
        emit c_->status(tr("Recording cancelled - nothing was added"), 4000);
        return;
    }
    if (samples.size() < static_cast<size_t>(rate_ * 0.3)) {
        clearPending();
        emit c_->status(tr("The take was too short to keep"), 4000);
        return;
    }
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/FretLogic/Recordings";
    QDir().mkpath(dir);
    const QString path = dir + "/Take " + QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss") + ".wav";
    try {
        writeWav16(std::filesystem::path(path.toStdWString()), samples, 1, rate_);
    } catch (const std::exception& e) {
        clearPending();
        emit c_->errorOccurred(tr("Record"), tr("Could not save the take: %1").arg(e.what()));
        return;
    }
    auto data = std::make_shared<AudioData>();
    data->sampleRate = rate_;
    data->channels = 1;
    data->interleaved = std::move(samples);
    if (!pending_.empty()) pendingTimer_.start();  // a safety: cleared when the transcription is done
    c_->addRecordedTake(data, path, startS_, lane_, analyzeAfter_, passS_);
    if (stoppedAtEnd_) emit c_->status(tr("Recording stopped at the end of the marked range (turn the loop on to record pass after pass)"), 6000);
}

}  // namespace fl::ui
