#include "gui/controller.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QSettings>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>

#include "analysis/pipeline.h"
#include "app/editing.h"
#include "app/flags.h"
#include "audio/audio_file.h"
#include "audio/clip_mix.h"
#include "core/paths.h"
#include "app/warp.h"
#include "core/warp.h"
#include "dsp/resample.h"
#include "dsp/timestretch.h"
#include "export/midi_export.h"
#include "export/video_export.h"
#include "playback/effects.h"
#include "playback/humanize.h"
#include "playback/karplus.h"
#include "playback/metronome.h"
#include "playback/performance.h"
#include "playback/tab_render.h"
#include "project/project_file.h"
#include "tab/pattern_fill.h"
#include "tab/quantize.h"
#include "gui/motion.h"
#include "gui/recorder.h"

#ifndef FL_VERSION
#define FL_VERSION "dev"
#endif

namespace fl::ui {

// ------------------------------------------------------------------ Workers

Workers::~Workers() {
    std::lock_guard lock(mutex_);
    for (auto& j : jobs_)
        if (j.thread.joinable()) j.thread.join();
}

void Workers::run(std::function<void()> fn) {
    std::lock_guard lock(mutex_);
    for (auto it = jobs_.begin(); it != jobs_.end();) {
        if (it->done->load()) {
            it->thread.join();
            it = jobs_.erase(it);
        } else {
            ++it;
        }
    }
    auto done = std::make_shared<std::atomic<bool>>(false);
    jobs_.push_back({std::thread([fn = std::move(fn), done] {
                         fn();
                         done->store(true);
                     }),
                     done});
}

// ------------------------------------------------------------------ helpers

namespace {

QString qpath(const std::filesystem::path& p) { return QString::fromStdWString(p.wstring()); }
std::filesystem::path fspath(const QString& s) { return std::filesystem::path(s.toStdWString()); }

// The audio at the output rate with at most two channels (the first two of a wider file).
AudioData atOutputRate(const AudioData& a, int outRate) {
    AudioData r;
    r.sampleRate = outRate;
    r.channels = std::min(2, std::max(1, a.channels));
    if (a.channels <= 2) {
        r.interleaved = resampleInterleaved(a.interleaved, r.channels, a.sampleRate, outRate);
        return r;
    }
    std::vector<float> src(a.frames() * 2);
    for (size_t i = 0; i < a.frames(); ++i) {
        src[2 * i] = a.interleaved[i * static_cast<size_t>(a.channels)];
        src[2 * i + 1] = a.interleaved[i * static_cast<size_t>(a.channels) + 1];
    }
    r.interleaved = resampleInterleaved(src, 2, a.sampleRate, outRate);
    return r;
}

std::shared_ptr<const TrackBuffer> toOutput(const AudioData& a, int outRate) {
    AudioData r = atOutputRate(a, outRate);
    auto buf = std::make_shared<TrackBuffer>();
    buf->channels = r.channels;
    buf->samples = std::move(r.interleaved);
    return buf;
}

}  // namespace

// ------------------------------------------------------------------ construction

Controller::Controller(QObject* parent) : QObject(parent), autosave_(AutosaveStore::defaultDirectory()) {
    if (output_.open()) outRate_ = output_.sampleRate();
    transport_ = std::make_unique<Transport>(outRate_, 2);
    output_.setTransport(transport_.get());
    returnToStart_ = QSettings().value("playback/returnToStart", true).toBool();
    prefs_[track::kOriginal] = {};
    prefs_[track::kTab] = {0.9f, false, false};
    prefs_[track::kMetronome] = {0.6f, false, false};
    applyTrackStates();

    positionTimer_.setInterval(15);
    connect(&positionTimer_, &QTimer::timeout, this, &Controller::pollPosition);
    positionTimer_.start();

    renderDebounce_.setSingleShot(true);
    renderDebounce_.setInterval(140);
    connect(&renderDebounce_, &QTimer::timeout, this, &Controller::startTabRender);

    analysisAnim_.setInterval(40);
    connect(&analysisAnim_, &QTimer::timeout, this, [this] {
        if (analysisRunning_) emit analysisAnimated();
        else analysisAnim_.stop();
    });
    autosaveTimer_.setInterval(45000);
    connect(&autosaveTimer_, &QTimer::timeout, this, &Controller::autosaveNow);
    autosaveTimer_.start();

    auditionTimer_.setSingleShot(true);
    connect(&auditionTimer_, &QTimer::timeout, this, [this] {
        if (auditionStage_ == 1) {  // the original has played: now the tab
            auditionStage_ = 2;
            setMode(PlaybackMode::Tab);
            seek(auditionFromS_);
            play();
            auditionTimer_.start(static_cast<int>(1000.0 * auditionLenS_ / std::max(0.1, speed_)));
        } else {
            const bool wasLoop = auditionLoop_;
            const PlaybackMode m = auditionMode_;
            const double at = auditionNoteS_;
            cancelAudition();
            setMode(m);
            setLoopEnabled(wasLoop);
            seek(at);
        }
    });

    soundDebounce_.setSingleShot(true);
    // A sound change: the part from the playhead at once (throttled while a knob moves), the
    // whole track once the changes stop.
    soundDebounce_.setInterval(300);
    connect(&soundDebounce_, &QTimer::timeout, this, [this] { renderTab(false); });
    tabPreviewThrottle_.setSingleShot(true);
    tabPreviewThrottle_.setInterval(50);
    connect(&tabPreviewThrottle_, &QTimer::timeout, this, &Controller::startTabPreview);
    QSettings s;
    highlightHard_ = s.value("view/highlightHard", true).toBool();
    voices_ = voiceCatalog(QFileInfo::exists(soundFontPath(kGeneralUserFont)), QFileInfo::exists(soundFontPath(kIchiyanagiFont)));
    {
        // Saved by name (the list depends on whether the SoundFont is installed).
        const QString name = s.value("playback/voiceName").toString();
        sound_.profile = 0;
        for (size_t i = 0; i < voices_.size(); ++i)
            if (QString::fromStdString(voices_[i].name) == name) sound_.profile = static_cast<int>(i);
    }
    for (const SoundField& f : soundFields()) {
        // Older versions saved the switches as booleans (the registry keeps them as "true").
        const QVariant v = s.value(QStringLiteral("playback/") + f.key, f.get(sound_));
        const QString text = v.toString();
        f.set(sound_, text == "true" ? 1.0 : text == "false" ? 0.0 : v.toDouble());
    }
    resetSession(Project{}, std::nullopt);
    recorder_ = std::make_unique<Recorder>(this);
}

Controller::~Controller() {
    recorder_.reset();  // stops a recording and its live-note thread
    analysisCancel_ = true;
    videoCancel_ = true;  // a video being made stops (its file is removed)
    if (stretchCancel_) stretchCancel_->store(true);
    output_.setTransport(nullptr);
    output_.close();
}

// ------------------------------------------------------------------ session

double Controller::durationS() const {
    double end = hasAudio() ? audioDurationS() : 0.0;
    for (const TabNote& n : project_.notes)
        end = std::max(end, project_.tempoMap.ticksToSeconds(static_cast<double>(n.endTick())) + 1.0);
    return std::max(end, 8.0);
}

QString Controller::displayName() const {
    if (filePath_) return qpath(filePath_->filename());
    return QString::fromStdString(project_.title);
}

void Controller::resetSession(Project p, std::optional<std::filesystem::path> file) {
    // The loop goes first: stop() returns to the loop start, which would leave the transport
    // in the middle of the new project while the playhead shows 0:00.
    loop_.reset();
    transport_->clearLoop();
    playWhenReady_ = false;
    stop();
    transport_->seek(0);
    project_ = std::move(p);
    history_.clear();
    history_.markClean();
    filePath_ = std::move(file);
    selection_.clear();
    primary_.clear();
    resetListening();
    suggestion_.reset();
    ++suggestionGeneration_;
    emit instrumentSuggestionChanged();
    audioMissing_ = false;
    embeddedAudio_.clear();
    ++audioGeneration_;
    peaks_.reset();
    sources_.clear();
    sourcePeaks_.clear();
    outSources_.clear();
    loadingTakes_.clear();
    mixedSignature_.clear();
    if (stretchCancel_) stretchCancel_->store(true);  // a stretch of the old audio never lands here
    ++stretchGeneration_;
    busy_.erase("audio");  // loads of the old session are dropped when they finish
    busy_.erase("lane");
    busy_.erase("mix");
    busy_.erase("stretch");
    emit busyChanged(busyText());
    ++sessionGeneration_;
    ++mixGeneration_;
    fitPending_ = true;  // a new session: its audio is fitted when it arrives
    analyzeScopeAfterMix_.reset();
    analyzeAfterMix_.reset();
    selectedClip_.clear();
    originalOut_.reset();
    loadedAudioKey_.clear();
    transport_->removeTrack(track::kOriginal);
    positionS_ = 0;
    autosaveDirty_ = false;
    emit audioChanged();
    emit selectionChanged();
    emit fileChanged();
    emit dirtyChanged(false);
    afterChange();
}

void Controller::newProject() {
    resetSession(Project{}, std::nullopt);
    autosave_.discard();
}

bool Controller::openProject(const QString& path, QString* error) {
    try {
        const auto file = fspath(path);
        ProjectPackage pkg = readProjectFile(file);
        std::vector<uint8_t> audioBytes = std::move(pkg.embeddedAudio);
        resetSession(std::move(pkg.project), file);
        addRecentFile(path);
        autosave_.discard();
        if (project_.audio) {
            if (project_.audio->embedded) {
                embeddedAudio_ = audioBytes;
                loadAudioAsync({}, std::move(audioBytes), false, QString::fromStdString(project_.audio->path));
            } else if (auto resolved = resolveAudioPath(project_, file)) {
                loadAudioAsync(*resolved, {}, false, qpath(resolved->filename()));
            } else {
                audioMissing_ = true;
                emit audioChanged();
                emit status(tr("Audio file not found: %1 — use File › Relink Audio to locate it.")
                                .arg(QString::fromStdString(project_.audio->path)),
                            10000);
            }
        }
        emit status(tr("Opened %1").arg(displayName()));
        return true;
    } catch (const std::exception& e) {
        if (error) *error = QString::fromStdString(e.what());
        return false;
    }
}

bool Controller::saveProject(const QString& path, QString* error) {
    try {
        const auto file = fspath(path);
        ProjectPackage pkg{project_, {}};
        if (project_.audio && project_.audio->embedded) {
            if (embeddedAudio_.empty() && !project_.audio->absolutePath.empty())
                embeddedAudio_ = readFileBytes(utf8ToPath(project_.audio->absolutePath));
            pkg.embeddedAudio = embeddedAudio_;
        }
        if (project_.title == "Untitled" || project_.title.empty())
            pkg.project.title = pathToUtf8(file.stem());
        writeProjectFile(file, std::move(pkg), FL_VERSION);
        // Reload the stored metadata (relative paths, timestamps) without touching notes/undo.
        ProjectPackage saved = readProjectFile(file);
        project_.audio = saved.project.audio;
        project_.title = saved.project.title;
        project_.createdAt = saved.project.createdAt;
        project_.modifiedAt = saved.project.modifiedAt;
        filePath_ = file;
        history_.markClean();
        autosave_.discard();
        autosaveDirty_ = false;
        addRecentFile(path);
        emit fileChanged();
        emit dirtyChanged(false);
        emit status(tr("Saved %1").arg(displayName()));
        return true;
    } catch (const std::exception& e) {
        if (error) *error = QString::fromStdString(e.what());
        return false;
    }
}

void Controller::importAudio(const QString& path, bool analyzeWhenLoaded) {
    const auto file = fspath(path);
    if (!isSupportedAudioFile(file)) {
        emit errorOccurred(tr("Unsupported file"), tr("FretLogic can import WAV, FLAC and MP3 files."));
        return;
    }
    loadAudioAsync(file, {}, true, QFileInfo(path).fileName());
    analyzeAfterLoad_ = analyzeWhenLoaded ? audioGeneration_ : 0;
}

bool Controller::relinkAudio(const QString& path, QString* error) {
    if (!project_.audio) {
        importAudio(path);
        return true;
    }
    const auto file = fspath(path);
    if (!isSupportedAudioFile(file)) {
        if (error) *error = tr("Unsupported audio file.");
        return false;
    }
    edit(tr("Relink audio"), [&](Project& p) {
        p.audio->path = pathToUtf8(file);
        p.audio->absolutePath = pathToUtf8(std::filesystem::absolute(file));
        p.audio->embedded = false;
    });
    audioMissing_ = false;
    loadAudioAsync(file, {}, false, QFileInfo(path).fileName());
    return true;
}

void Controller::setEmbedAudio(bool embed) {
    if (!project_.audio || project_.audio->embedded == embed) return;
    if (embed && embeddedAudio_.empty()) {
        try {
            embeddedAudio_ = readFileBytes(utf8ToPath(project_.audio->absolutePath));
        } catch (const std::exception& e) {
            emit errorOccurred(tr("Cannot embed audio"), QString::fromStdString(e.what()));
            return;
        }
    }
    edit(embed ? tr("Embed audio in project") : tr("Reference external audio"), [&](Project& p) {
        p.audio->embedded = embed;
        if (!embed && p.audio->absolutePath.empty()) p.audio->embedded = true;  // nowhere to point to
    });
    if (project_.audio && !project_.audio->embedded) embeddedAudio_.clear();
    emit status(project_.audio->embedded ? tr("Audio will be stored inside the project file")
                                         : tr("Audio stays an external file reference"));
}

void Controller::setTitle(const QString& title) {
    const std::string t = title.trimmed().toStdString();
    if (t.empty() || t == project_.title) return;
    edit(tr("Rename"), [&](Project& p) { p.title = t; });
    emit fileChanged();
}

void Controller::loadAudioAsync(const std::filesystem::path& path, std::vector<uint8_t> bytes, bool newImport,
                                QString label) {
    const uint64_t gen = ++audioGeneration_;
    const int outRate = outRate_;
    fitPending_ = true;
    setBusy("audio", true, tr("Loading %1…").arg(label));
    workers_.run([this, path, bytes = std::move(bytes), newImport, label, gen, outRate] {
        try {
            // The file's hash (to notice a changed file later) runs beside the decoding.
            std::string sha;
            std::thread hasher;
            if (newImport && !path.empty()) hasher = std::thread([&sha, path] { sha = sha256File(path); });
            struct JoinGuard {
                std::thread& t;
                ~JoinGuard() {
                    if (t.joinable()) t.join();
                }
            } joinHasher{hasher};
            AudioData a = bytes.empty() ? loadAudioFile(path) : decodeAudioMemory(bytes.data(), bytes.size());
            if (a.frames() == 0) throw AudioError("The file contains no audio");
            auto peaks = std::make_shared<const WaveformPeaks>(a.mono(), a.sampleRate);
            auto out = toOutput(a, outRate);
            auto source = std::make_shared<const AudioData>(std::move(a));
            if (hasher.joinable()) hasher.join();
            const int sr = source->sampleRate, ch = source->channels;
            const double dur = source->durationS();
            QMetaObject::invokeMethod(
                this,
                [this, peaks, out, source, gen, newImport, path, sha, sr, ch, dur, label]() mutable {
                    if (gen != audioGeneration_) return;
                    setBusy("audio", false);
                    outSources_.erase("");  // a new main recording: converted again when mixed
                    if (newImport) {
                        edit(tr("Import audio"), [&](Project& p) {
                            AudioReference ref;
                            ref.path = pathToUtf8(path);
                            ref.absolutePath = pathToUtf8(std::filesystem::absolute(path));
                            ref.sampleRate = sr;
                            ref.channels = ch;
                            ref.durationS = dur;
                            ref.sha256 = sha;
                            p.audio = ref;
                            if (p.title == "Untitled") p.title = pathToUtf8(path.stem());
                            p.analysis = AnalysisInfo{};
                        });
                        embeddedAudio_.clear();
                        emit fileChanged();
                    } else if (project_.audio && !project_.audio->sha256.empty() && !path.empty()) {
                        const std::string now = sha256File(path);
                        if (!now.empty() && now != project_.audio->sha256)
                            emit status(tr("Note: the audio file has changed since the project was saved."), 10000);
                    }
                    audioMissing_ = false;
                    sources_[""] = source;
                    sourcePeaks_[""] = peaks;
                    if (clipsAreImplicit(project_)) {
                        mixedSignature_ = mixSignature();
                        setAudioBuffers(peaks, out);
                    } else {
                        loadedAudioKey_ = audioKey();
                        scheduleMix();
                    }
                    emit status(tr("Loaded %1 (%2 Hz, %3 ch, %4 s)").arg(label).arg(sr).arg(ch).arg(dur, 0, 'f', 1));
                    if (analyzeAfterLoad_ == gen) {
                        analyzeAfterLoad_ = 0;
                        analyze();
                    }
                },
                Qt::QueuedConnection);
        } catch (const std::exception& e) {
            const QString msg = QString::fromStdString(e.what());
            QMetaObject::invokeMethod(
                this,
                [this, msg, gen] {
                    if (gen != audioGeneration_) return;
                    setBusy("audio", false);
                    emit errorOccurred(tr("Could not load audio"), msg);
                },
                Qt::QueuedConnection);
        }
    });
}

std::string Controller::audioKey() const {
    if (!project_.audio) return {};
    return project_.audio->absolutePath.empty() ? project_.audio->path : project_.audio->absolutePath;
}

void Controller::syncAudioWithProject() {
    const std::string key = audioKey();
    if (key == loadedAudioKey_) return;
    if (key.empty()) {
        ++audioGeneration_;
        peaks_.reset();
        sources_.erase("");
        sourcePeaks_.erase("");
        outSources_.erase("");
        mixedSignature_.clear();
        originalOut_.reset();
        transport_->removeTrack(track::kOriginal);
        loadedAudioKey_.clear();
        audioMissing_ = false;
        emit audioChanged();
        return;
    }
    if (project_.audio->embedded && !embeddedAudio_.empty()) {
        loadAudioAsync({}, embeddedAudio_, false, QString::fromStdString(project_.audio->path));
    } else if (std::filesystem::exists(utf8ToPath(project_.audio->absolutePath))) {
        const auto p = utf8ToPath(project_.audio->absolutePath);
        loadAudioAsync(p, {}, false, qpath(p.filename()));
    } else {
        audioMissing_ = true;
        emit audioChanged();
    }
}

void Controller::setAudioBuffers(std::shared_ptr<const WaveformPeaks> peaks, std::shared_ptr<const TrackBuffer> out) {
    loadedAudioKey_ = audioKey();
    peaks_ = std::move(peaks);
    originalOut_ = std::move(out);
    if (!originalOut_) transport_->removeTrack(track::kOriginal);
    else if (std::abs(speed_ - 1.0) < 1e-6) transport_->setTrack(track::kOriginal, originalOut_);
    else startStretch();
    emit audioChanged();
    // Only new audio fits the view; a re-mix after an edit (warp, mute, gain, a moved clip)
    // leaves the zoom and scroll where they are.
    if (fitPending_ && hasAudio()) {
        fitPending_ = false;
        emit audioLoaded();
    }
    afterChange();
}

const WaveformPeaks& Controller::peaks() const {
    static const WaveformPeaks empty;
    return peaks_ ? *peaks_ : empty;
}

// ------------------------------------------------------------------ audio clips

std::vector<AudioClip> Controller::clips() const { return effectiveClips(project_); }

int Controller::laneCount() const { return fl::laneCount(project_); }

const WaveformPeaks* Controller::sourcePeaks(const std::string& take) const {
    const auto it = sourcePeaks_.find(take);
    return it != sourcePeaks_.end() && it->second ? it->second.get() : nullptr;
}

QString Controller::clipName(const AudioClip& c) const {
    if (c.take.empty()) return tr("Recording");
    for (size_t i = 0; i < project_.takes.size(); ++i) {
        if (project_.takes[i].id != c.take) continue;
        // An imported file goes by its name; a recording (saved as "Take <date>.wav") by its number.
        const QString stem = QString::fromStdWString(utf8ToPath(project_.takes[i].ref.path).stem().wstring());
        if (!stem.isEmpty() && !stem.startsWith(QStringLiteral("Take "))) return stem;
        return tr("Take %1").arg(i + 1);
    }
    return tr("Take");
}

void Controller::selectClip(const std::string& id) {
    if (id == selectedClip_ && (id.empty() || selectedLane_ < 0)) return;
    selectedClip_ = id;
    selectedLane_ = -1;
    emit clipSelectionChanged();
}

int Controller::selectedLane() const {
    if (!selectedClip_.empty())
        if (const AudioClip* c = findClip(project_, selectedClip_)) return c->lane;
    if (!selectedClip_.empty() && clipsAreImplicit(project_)) return 0;  // the implicit "main" clip
    return selectedLane_;
}

void Controller::selectLane(int lane) {
    selectedClip_.clear();
    selectedLane_ = lane;
    emit clipSelectionChanged();
}

LaneSettings Controller::laneSettings(int lane) const { return fl::laneSettings(project_, lane); }

QString Controller::laneName(int lane) const {
    const LaneSettings s = fl::laneSettings(project_, lane);
    if (!s.name.empty()) return QString::fromStdString(s.name);
    return lane == 0 ? tr("Recording") : tr("Lane %1").arg(lane + 1);
}

void Controller::setLaneGain(int lane, double gain) {
    LaneSettings s = fl::laneSettings(project_, lane);
    s.gain = std::clamp(gain, 0.0, 4.0);
    edit(tr("Lane volume"), [&](Project& p) { setLaneSettings(p, lane, s); }, "lanegain:" + std::to_string(lane));
}

void Controller::setLaneMuted(int lane, bool muted) {
    LaneSettings s = fl::laneSettings(project_, lane);
    s.muted = muted;
    edit(muted ? tr("Mute lane") : tr("Unmute lane"), [&](Project& p) { setLaneSettings(p, lane, s); });
}

void Controller::setLanesMuted(const std::vector<int>& lanes, bool muted) {
    if (lanes.size() == 1) return setLaneMuted(lanes.front(), muted);
    Project next = project_;
    if (fl::setLanesMuted(next, lanes, muted) == 0) return;
    edit(muted ? tr("Mute %1 lanes").arg(lanes.size()) : tr("Unmute %1 lanes").arg(lanes.size()),
         [&](Project& p) { fl::setLanesMuted(p, lanes, muted); });
}

void Controller::soloLane(int lane) {
    const bool soloed = !fl::laneSoloed(project_, lane);
    edit(soloed ? tr("Solo %1").arg(laneName(lane)) : tr("Hear every lane"), [&](Project& p) { fl::soloLane(p, lane); });
    emit status(soloed ? tr("Only %1 is heard - right-click its switch again to hear every lane").arg(laneName(lane))
                       : tr("Every lane is heard again"),
                4000);
}

void Controller::setLaneReference(int lane, bool reference) {
    LaneSettings s = fl::laneSettings(project_, lane);
    s.reference = reference;
    edit(reference ? tr("Lane as reference") : tr("Lane in the analysis"), [&](Project& p) { setLaneSettings(p, lane, s); });
    emit status(reference ? tr("%1 is a reference: heard, but left out when the recording is analysed").arg(laneName(lane))
                          : tr("%1 is analysed with the recording again").arg(laneName(lane)),
                5000);
}

void Controller::renameLane(int lane, const QString& name) {
    LaneSettings s = fl::laneSettings(project_, lane);
    s.name = name.trimmed().toStdString();
    edit(tr("Rename lane"), [&](Project& p) { setLaneSettings(p, lane, s); });
}

void Controller::importAudioLane(const QString& path, bool reference) {
    const auto file = fspath(path);
    if (!isSupportedAudioFile(file)) {
        emit errorOccurred(tr("Unsupported file"), tr("FretLogic can import WAV, FLAC and MP3 files."));
        return;
    }
    if (!hasAudio() && effectiveClips(project_).empty() && !project_.audio) {
        // The first audio of a project is its recording (lane 0).
        importAudio(path);
        if (reference) {
            LaneSettings s = fl::laneSettings(project_, 0);
            s.reference = true;
            setLaneSettings(project_, 0, s);
        }
        return;
    }
    const QString label = QFileInfo(path).fileName();
    setBusy("lane", true, tr("Loading %1…").arg(label));
    const uint64_t session = sessionGeneration_;
    workers_.run([this, file, label, reference, session] {
        std::shared_ptr<const AudioData> data;
        QString err;
        try {
            data = std::make_shared<const AudioData>(loadAudioFile(file));
            if (data->frames() == 0) throw AudioError("The file contains no audio");
        } catch (const std::exception& e) {
            err = QString::fromStdString(e.what());
        }
        auto peaks = data ? std::make_shared<const WaveformPeaks>(data->mono(), data->sampleRate) : nullptr;
        QMetaObject::invokeMethod(
            this,
            [this, file, label, reference, session, data, peaks, err] {
                setBusy("lane", false);
                if (session != sessionGeneration_) return;  // another project was opened meanwhile
                if (!data) {
                    emit errorOccurred(tr("Could not import audio"), err);
                    return;
                }
                AudioTake take;
                take.id = newId();
                take.ref.path = pathToUtf8(file);
                take.ref.absolutePath = pathToUtf8(std::filesystem::absolute(file));
                take.ref.sampleRate = data->sampleRate;
                take.ref.channels = data->channels;
                take.ref.durationS = data->durationS();
                sources_[take.id] = data;
                sourcePeaks_[take.id] = peaks;
                fitPending_ = true;  // an imported lane: fit once it is mixed in
                std::string clip;
                int lane = 0;
                edit(reference ? tr("Import reference audio") : tr("Import audio on a new lane"), [&](Project& p) {
                    clip = addTakeClip(p, take, 0.0, TakeMode::Layer);
                    if (const AudioClip* c = findClip(p, clip)) lane = c->lane;
                    LaneSettings s = fl::laneSettings(p, lane);
                    s.name = pathToUtf8(file.stem());
                    s.reference = reference;
                    setLaneSettings(p, lane, s);
                });
                selectClip(clip);
                emit audioChanged();
                emit status(reference ? tr("%1 is on lane %2 as a reference: heard, not analysed with the recording")
                                            .arg(label)
                                            .arg(lane + 1)
                                      : tr("%1 is on lane %2. Select it and press Analyze for its notes, or cut out a "
                                           "section first")
                                            .arg(label)
                                            .arg(lane + 1),
                            8000);
            },
            Qt::QueuedConnection);
    });
}

void Controller::splitClips() {
    const double t = positionS_;
    int n = 0;
    edit(tr("Split clip"), [&](Project& p) {
        if (!selectedClip_.empty()) {
            materializeClips(p);
            n = splitClip(p, selectedClip_, t) ? 1 : 0;
        }
        if (n == 0) n = selectedClip_.empty() && selectedLane_ >= 0 ? splitAt(p, t, selectedLane_) : splitAt(p, t);
    });
    if (n == 0) emit status(tr("No clip under the playhead to split."), 4000);
    else emit status(tr("Split %n clip(s) at the playhead", "", n), 3000);
}

void Controller::deleteClip(const std::string& id) {
    if (id.empty()) return;
    edit(tr("Delete clip"), [&](Project& p) { removeClip(p, id); });
}

void Controller::copyClip(const std::string& id) {
    for (const AudioClip& c : clips())
        if (c.id == id) {
            clipClipboard_ = c;
            lastCopyWasClip_ = true;
            emit clipboardChanged();
            emit status(tr("Clip copied - Ctrl+V pastes it at the playhead (on the selected lane)"), 3000);
            return;
        }
}

void Controller::cutClip(const std::string& id) {
    copyClip(id);
    if (!clipClipboard_ || clipClipboard_->id != id) return;
    edit(tr("Cut clip"), [&](Project& p) { removeClip(p, id); });
    selectClip({});
}

void Controller::pasteClip(double atS, int lane) {
    if (!clipClipboard_) return;
    std::string id;
    edit(tr("Paste clip"), [&](Project& p) { id = fl::pasteClip(p, *clipClipboard_, atS, lane); });
    selectClip(id);
}

void Controller::duplicateClip(const std::string& id) {
    std::optional<std::string> copy;
    edit(tr("Duplicate clip"), [&](Project& p) { copy = fl::duplicateClip(p, id); });
    if (copy) selectClip(*copy);
}

void Controller::setClipMuted(const std::string& id, bool muted) {
    edit(muted ? tr("Mute clip") : tr("Unmute clip"), [&](Project& p) { fl::setClipMuted(p, id, muted); });
}

void Controller::setClipGain(const std::string& id, double gain) {
    for (const AudioClip& c : clips())
        if (c.id == id && std::abs(c.gain - gain) < 1e-9) return;
    edit(tr("Clip gain"), [&](Project& p) { fl::setClipGain(p, id, gain); });
}

void Controller::normalizeClip(const std::string& id) {
    const std::vector<AudioClip> all = clips();
    const auto clip = std::find_if(all.begin(), all.end(), [&](const AudioClip& c) { return c.id == id; });
    if (clip == all.end()) return;
    const auto src = sources_.find(clip->take);
    if (src == sources_.end() || !src->second || src->second->sampleRate <= 0) {
        emit status(tr("The clip's audio is not loaded yet."), 3000);
        return;
    }
    const AudioData& a = *src->second;
    const size_t ch = static_cast<size_t>(std::max(1, a.channels));
    const size_t f0 = static_cast<size_t>(std::max(0.0, clip->sourceStartS) * a.sampleRate);
    const size_t f1 = std::min(a.frames(), static_cast<size_t>((clip->sourceStartS + warpSource(*clip, clip->lengthS)) * a.sampleRate));
    float peak = 0.f;
    for (size_t i = f0 * ch; i < f1 * ch; ++i) peak = std::max(peak, std::abs(a.interleaved[i]));
    if (peak < 1e-5f) {
        emit status(tr("The clip is silent."), 3000);
        return;
    }
    const double gain = std::clamp(std::pow(10.0, -1.0 / 20.0) / peak, 0.0, 16.0);
    setClipGain(id, gain);
    emit status(tr("Clip gain %1 dB (peak at -1 dB).").arg(20.0 * std::log10(gain), 0, 'f', 1), 4000);
}

void Controller::moveClip(const std::string& id, double startS, int lane) {
    edit(tr("Move clip"), [&](Project& p) { fl::moveClip(p, id, startS, lane); });
}

void Controller::trimClip(const std::string& id, double startS, double endS) {
    edit(tr("Trim clip"), [&](Project& p) { fl::trimClip(p, id, startS, endS); });
}

void Controller::addWarpMarker(const std::string& clipId, double atS) {
    std::optional<int> added;
    edit(tr("Add warp marker"), [&](Project& p) { added = fl::addWarpMarker(p, clipId, atS); });
    if (!added) emit status(tr("A warp marker needs a little room from the clip's edges and the other markers."), 4000);
    else if (findClip(project_, clipId) && findClip(project_, clipId)->warp.size() == 1)
        emit status(tr("Warp marker added. Add markers on both sides, then drag one: the audio between them stretches "
                       "(Alt: off the grid, double-click a marker to remove it)."),
                    8000);
}

void Controller::moveWarpMarker(const std::string& clipId, int index, double toS) {
    edit(tr("Warp clip"), [&](Project& p) { fl::moveWarpMarker(p, clipId, index, toS); });
}

void Controller::removeWarpMarker(const std::string& clipId, int index) {
    edit(tr("Remove warp marker"), [&](Project& p) { fl::removeWarpMarker(p, clipId, index); });
}

void Controller::clearWarp(const std::string& clipId) {
    edit(tr("Clear warp markers"), [&](Project& p) { fl::clearWarp(p, clipId); });
}

void Controller::cutLoopRange() {
    if (!loop_) return;
    const auto [a, b] = *loop_;
    int n = 0;
    edit(tr("Cut audio"), [&](Project& p) { n = cutRange(p, a, b); });
    if (n == 0) emit status(tr("No audio in the loop range."), 4000);
}

void Controller::addRecordedTake(const QString& path, double startS, TakeMode mode, bool analyzeTake) {
    AudioTake take;
    std::shared_ptr<const AudioData> data;
    try {
        const auto file = fspath(path);
        data = std::make_shared<const AudioData>(loadAudioFile(file));
        if (data->frames() == 0) throw AudioError("The take contains no audio");
        take.id = newId();
        take.ref.path = pathToUtf8(file);
        take.ref.absolutePath = pathToUtf8(std::filesystem::absolute(file));
        take.ref.sampleRate = data->sampleRate;
        take.ref.channels = data->channels;
        take.ref.durationS = data->durationS();
    } catch (const std::exception& e) {
        emit errorOccurred(tr("Could not use the take"), QString::fromStdString(e.what()));
        return;
    }
    sources_[take.id] = data;
    sourcePeaks_[take.id] = std::make_shared<const WaveformPeaks>(data->mono(), data->sampleRate);
    if (analyzeTake) analyzeAfterMix_ = std::make_pair(startS, startS + take.ref.durationS);
    std::string clip;
    edit(mode == TakeMode::Overwrite ? tr("Record over") : tr("Record layer"),
         [&](Project& p) { clip = addTakeClip(p, take, startS, mode); });
    selectClip(clip);
    emit status(mode == TakeMode::Overwrite ? tr("The take replaces the recording from %1 s").arg(startS, 0, 'f', 1)
                                            : tr("The take is on a new lane from %1 s").arg(startS, 0, 'f', 1),
                5000);
}

void Controller::addRecordedTake(std::shared_ptr<const AudioData> data, const QString& path, double startS, int lane,
                                 bool analyzeTake, double passS) {
    if (!data || data->frames() == 0) return;
    AudioTake take;
    const auto file = fspath(path);
    take.id = newId();
    take.ref.path = pathToUtf8(file);
    take.ref.absolutePath = pathToUtf8(std::filesystem::absolute(file));
    take.ref.sampleRate = data->sampleRate;
    take.ref.channels = data->channels;
    take.ref.durationS = data->durationS();
    sources_[take.id] = data;
    sourcePeaks_[take.id] = std::make_shared<const WaveformPeaks>(data->mono(), data->sampleRate);
    const bool newLane = lane >= laneCount() || std::none_of(clips().begin(), clips().end(), [&](const AudioClip& c) {
                             return c.lane == lane;
                         });
    std::string clip;
    int placed = lane;
    int passes = 0;
    edit(passS > 0.0 ? tr("Record loop takes") : newLane ? tr("Record take") : tr("Record over %1").arg(laneName(lane)),
         [&](Project& p) {
             if (passS > 0.0) {
                 const std::vector<std::string> ids = addLoopTakeClips(p, take, startS, passS, lane);
                 passes = static_cast<int>(ids.size());
                 for (const std::string& id : ids)  // the heard pass
                     if (const AudioClip* c = findClip(p, id); c && !c->muted) clip = id;
             } else {
                 clip = addTakeClip(p, take, startS, TakeMode::Overwrite, lane);
             }
             if (const AudioClip* c = findClip(p, clip)) placed = c->lane;
         });
    selectClip(clip);
    if (analyzeTake && !clip.empty()) {
        AnalysisScope scope;
        scope.kind = AnalysisScope::Kind::Clip;
        scope.lane = placed;
        scope.clip = clip;
        analyzeScopeAfterMix_ = scope;  // once the take is mixed in (the clip has audio to show)
    }
    const int s = static_cast<int>(startS);
    if (passS > 0.0) {
        emit status(passes > 1 ? tr("%1 passes kept, each on its own lane; the last full pass is heard, the others are muted "
                                    "- Ctrl+Z removes them")
                                     .arg(passes)
                               : tr("One pass kept on %1 - Ctrl+Z removes it").arg(laneName(placed)),
                    8000);
        return;
    }
    emit status(tr("Take kept on %1 from %2:%3 (%4 s) - Ctrl+Z removes it")
                    .arg(newLane ? tr("lane %1").arg(placed + 1) : laneName(placed))
                    .arg(s / 60)
                    .arg(s % 60, 2, 10, QChar('0'))
                    .arg(take.ref.durationS, 0, 'f', 1),
                8000);
}

void Controller::beginRecordingPlayback(double startS, std::shared_ptr<const TrackBuffer> countIn, bool hearSong,
                                        bool loop) {
    if (auditionStage_ != 0) {
        auditionTimer_.stop();
        auditionStage_ = 0;
    }
    playWhenReady_ = false;
    transport_->pause();
    transport_->setFreeRun(true, loop);  // a take may run past the end of the song (or go round a loop)
    seek(startS);
    recordingMutesSong_ = !hearSong;
    if (metronome_) {
        // The click goes on for as long as the take may run (five minutes past the start).
        const double total = std::max(durationS(), startS + 300.0);
        auto click = std::make_shared<TrackBuffer>();
        click->channels = 1;
        click->samples = renderMetronome(playbackTempo(), total, outRate_);
        transport_->setTrack(track::kMetronome, click);
    }
    applyTrackStates();
    transport_->playWithCountIn(std::move(countIn));
    playStartS_ = startS;
    emit playStateChanged(true);
}

void Controller::endRecordingPlayback(double returnToS) {
    transport_->pause();
    transport_->setFreeRun(false);
    recordingMutesSong_ = false;
    applyTrackStates();
    if (metronome_) scheduleTabRender();  // the metronome back to the song's length
    seek(returnToS);
    emit playStateChanged(false);
}

double Controller::transportPositionS() const { return transportToSong(transport_->position()); }

std::string Controller::mixSignature() const {
    const bool plain = fl::laneSettings(project_, 0).gain == 1.0 && !fl::laneSettings(project_, 0).muted;
    if (clipsAreImplicit(project_) && plain) return sources_.count("") ? "implicit" : "implicit-none";
    std::string s = "clips";
    for (const LaneSettings& l : project_.lanes) s += "#" + std::to_string(l.gain) + (l.muted ? "m" : "");
    for (const AudioClip& c : effectiveClips(project_)) {
        s += '|' + c.id + ',' + c.take + ',' + std::to_string(c.startS) + ',' + std::to_string(c.sourceStartS) + ',' +
             std::to_string(c.lengthS) + ',' + std::to_string(c.lane) + (c.muted ? ",m" : ",") +
             std::to_string(c.gain) + (sources_.count(c.take) ? ",1" : ",0");
        for (const WarpMarker& m : c.warp) s += ",w" + std::to_string(m.sourceS) + ":" + std::to_string(m.timeS);
    }
    return s;
}

void Controller::ensureTakeSources() {
    for (const AudioTake& t : project_.takes) {
        if (sources_.count(t.id) || loadingTakes_.count(t.id)) continue;
        const auto file = resolveTakePath(t, filePath_ ? *filePath_ : std::filesystem::path());
        if (!file) {
            loadingTakes_.insert(t.id);  // do not retry every change
            emit status(tr("Recorded take not found: %1").arg(QString::fromStdString(t.ref.path)), 8000);
            continue;
        }
        loadingTakes_.insert(t.id);
        const uint64_t session = sessionGeneration_;
        const std::string id = t.id;
        workers_.run([this, file = *file, id, session] {
            std::shared_ptr<const AudioData> data;
            std::shared_ptr<const WaveformPeaks> peaks;
            try {
                data = std::make_shared<const AudioData>(loadAudioFile(file));
                peaks = std::make_shared<const WaveformPeaks>(data->mono(), data->sampleRate);
            } catch (const std::exception&) {
                data.reset();
            }
            QMetaObject::invokeMethod(
                this,
                [this, id, session, data, peaks] {
                    if (session != sessionGeneration_) return;
                    if (!data) {
                        emit status(tr("Could not load a recorded take"), 6000);
                        return;
                    }
                    loadingTakes_.erase(id);
                    sources_[id] = data;
                    sourcePeaks_[id] = peaks;
                    if (mixSignature() != mixedSignature_) scheduleMix();
                    emit audioChanged();
                },
                Qt::QueuedConnection);
        });
    }
}

void Controller::scheduleMix() {
    mixedSignature_ = mixSignature();  // set now: further changes before the result reschedule
    const uint64_t gen = ++mixGeneration_;
    const LaneSettings lane0 = fl::laneSettings(project_, 0);
    const bool implicit = clipsAreImplicit(project_) && lane0.gain == 1.0 && !lane0.muted;
    const std::vector<AudioClip> clips = audibleClips(project_);
    const auto sources = sources_;
    const auto main = sources_.count("") ? sources_.at("") : nullptr;
    const auto mainPeaks = sourcePeaks_.count("") ? sourcePeaks_.at("") : nullptr;
    int rate = main ? main->sampleRate : 0, channels = 1;
    for (const auto& [id, src] : sources) {
        if (!src) continue;
        if (rate == 0) rate = src->sampleRate;
        channels = std::max(channels, std::min(2, src->channels));
    }
    if (rate == 0) return;
    const int outRate = outRate_;
    const auto cachedOut = outSources_;
    setBusy("mix", true, tr("Mixing audio clips…"));
    workers_.run([this, gen, implicit, clips, sources, main, mainPeaks, rate, channels, outRate, cachedOut] {
        std::shared_ptr<const WaveformPeaks> peaks;
        std::shared_ptr<const TrackBuffer> out;
        std::map<std::string, std::shared_ptr<const AudioData>> converted;  // new output-rate sources
        if (implicit && main) {
            peaks = mainPeaks;
            out = toOutput(*main, outRate);
        } else {
            // What the waveform shows and the analysis hears: the mix at the recording's rate.
            const AudioData a = mixClips(clips, sources, rate, 1);
            if (a.frames() > 0) peaks = std::make_shared<const WaveformPeaks>(a.mono(), a.sampleRate);
            // What is heard: the same clips mixed from sources already at the output rate
            // (each converted once and kept), so moving or trimming a clip is quick.
            std::map<std::string, std::shared_ptr<const AudioData>> atOut;
            for (const auto& [take, src] : sources) {
                if (!src) continue;
                if (const auto it = cachedOut.find(take); it != cachedOut.end() && it->second) {
                    atOut[take] = it->second;
                    continue;
                }
                auto conv = std::make_shared<const AudioData>(atOutputRate(*src, outRate));
                atOut[take] = conv;
                converted[take] = conv;
            }
            AudioData o = mixClips(clips, atOut, outRate, channels);
            if (o.frames() > 0) {
                auto buf = std::make_shared<TrackBuffer>();
                buf->channels = o.channels;
                buf->samples = std::move(o.interleaved);
                out = buf;
            }
        }
        QMetaObject::invokeMethod(
            this,
            [this, gen, peaks, out, converted, outRate] {
                if (outRate == outRate_)
                    for (const auto& [take, conv] : converted)
                        if (sources_.count(take)) outSources_[take] = conv;
                if (gen != mixGeneration_) return;
                setBusy("mix", false);
                setAudioBuffers(peaks, out);
                if (analyzeAfterMix_ && hasAudio() && !analysisRunning_) {
                    const auto r = *analyzeAfterMix_;
                    analyzeAfterMix_.reset();
                    analyze(std::make_pair(std::max(0.0, r.first), std::min(r.second, audioDurationS())));
                }
                if (analyzeScopeAfterMix_ && !analysisRunning_) {
                    const AnalysisScope scope = *analyzeScopeAfterMix_;
                    analyzeScopeAfterMix_.reset();
                    analyze(std::nullopt, scope);
                }
            },
            Qt::QueuedConnection);
    });
}

// ------------------------------------------------------------------ analysis

double Controller::analysisPhaseS() const {
    if (!analysisRunning_ || !motion::enabled() || !analysisClock_.isValid()) return 0.0;
    return 1e-3 * static_cast<double>(analysisClock_.elapsed()) + 1e-3;
}

QString Controller::modelPath() {
    return QDir(QCoreApplication::applicationDirPath()).filePath("models/basic_pitch.onnx");
}

QString Controller::guitarModelPath() {
    return QDir(QCoreApplication::applicationDirPath()).filePath("models/guitar_gaps.onnx");
}

bool Controller::guitarModelAvailable() { return QFileInfo::exists(guitarModelPath()); }

void Controller::analyze(std::optional<std::pair<double, double>> range, AnalysisScope scope) {
    if (analysisRunning_) return;
    if (!hasAudio() && (sources_.empty() || scope.kind == AnalysisScope::Kind::Mix)) {
        emit errorOccurred(tr("No audio"), tr("Import a recording first (File › Import Audio)."));
        return;
    }
    // What to listen to: the heard mix as it is, or the clips of the scope mixed on a worker.
    bool ownMix = scope.kind != AnalysisScope::Kind::Mix;
    if (!ownMix)
        for (int l = 0; l < laneCount(); ++l) {
            const LaneSettings s = fl::laneSettings(project_, l);
            if (s.muted || s.reference || s.gain != 1.0) ownMix = true;
        }
    std::vector<AudioClip> clips;
    if (ownMix) {
        clips = scopeClips(project_, scope);
        const auto span = scopeSpan(project_, scope);
        if (clips.empty() || !span) {
            emit errorOccurred(tr("Nothing to analyse"),
                               scope.kind == AnalysisScope::Kind::Mix
                                   ? tr("Every lane is muted or reference only.")
                                   : tr("The selected clip or lane has no audible audio."));
            return;
        }
        if (scope.kind != AnalysisScope::Kind::Mix) {
            if (range) range = std::make_pair(std::max(range->first, span->first), std::min(range->second, span->second));
            else range = span;
            if (range->second - range->first < 0.05) {
                emit errorOccurred(tr("Nothing to analyse"), tr("The range does not overlap the selected audio."));
                return;
            }
        }
    }
    const int sourceLane = scopeLane(project_, scope);
    const bool onlyThatLane = scope.kind != AnalysisScope::Kind::Mix;
    analysisRunning_ = true;
    analysisCancel_ = false;
    {
        std::optional<std::pair<double, double>> span = range;
        if (!span && ownMix) span = scopeSpan(project_, scope);
        analysisSpan_ = span ? *span : std::make_pair(0.0, audioDurationS());
    }
    analysisFraction_ = 0.0;
    analysisClock_.start();
    if (motion::enabled()) analysisAnim_.start();
    emit analysisStarted();
    AnalysisRequest req;
    if (!ownMix) {
        req.mono = peaks().samples();
        req.sampleRate = peaks().sampleRate();
    }
    req.range = range;
    req.settings = project_.settings.analysis;
    if (req.settings.noteModel == NoteModel::Guitar && !guitarModelAvailable()) {
        // The guitar model file is optional: fall back to Basic Pitch rather than fail.
        req.settings.noteModel = NoteModel::BasicPitch;
        emit status(tr("The guitar model is not installed, so Basic Pitch is used (see tools/fetch_guitar_model.sh)."),
                    8000);
    }
    req.instrument = project_.instrument;
    req.modelPath = fspath(modelPath());
    const std::filesystem::path guitarPath = fspath(guitarModelPath());
    const double duration = audioDurationS();
    const int rate = peaks().sampleRate();  // the heard mix's rate
    workers_.run([this, req = std::move(req), duration, guitarPath, ownMix, clips, sources = sources_, rate, sourceLane,
                  onlyThatLane]() mutable {
        QString err;
        std::optional<AnalysisResult> result;
        try {
            if (ownMix) {
                const AudioData a = mixClips(clips, sources, rate, 1);
                req.mono = a.mono();
                req.sampleRate = a.sampleRate;
            }
            if (!model_) model_ = std::make_unique<BasicPitchModel>(req.modelPath);
            if (req.settings.noteModel == NoteModel::Guitar && !guitarModel_)
                guitarModel_ = std::make_unique<GuitarModel>(guitarPath);
            result = analyzeRecording(
                req, *model_,
                [this](double p) {
                    QMetaObject::invokeMethod(
                        this,
                        [this, p] {
                            analysisFraction_ = p;
                            emit analysisProgress(p);
                        },
                        Qt::QueuedConnection);
                },
                &analysisCancel_, guitarModel_.get());
        } catch (const AnalysisCancelled&) {
            err = "cancelled";
        } catch (const std::exception& e) {
            err = QString::fromStdString(e.what());
        }
        QMetaObject::invokeMethod(
            this,
            [this, result = std::move(result), err, duration, sourceLane, onlyThatLane] {
                analysisRunning_ = false;
                if (!result) {
                    const bool cancelled = err == "cancelled";
                    emit analysisFinished(false, cancelled ? tr("Analysis cancelled") : err);
                    return;
                }
                const bool whole =
                    !onlyThatLane && result->analysedStartS <= 0.01 && result->analysedEndS >= duration - 0.01;
                edit(onlyThatLane ? tr("Analyze %1").arg(laneName(sourceLane))
                     : whole      ? tr("Analyze recording")
                                  : tr("Analyze section"),
                     [&](Project& p) { applyAnalysis(p, *result, duration, sourceLane, onlyThatLane); });
                clearSelection();
                if (whole) startInstrumentSuggestion();
                if (onlyThatLane) {
                    // Notes the tab already has (same pitch, same time) are not added twice.
                    int added = 0;
                    for (const TabNote& n : project_.notes)
                        added += n.sourceLane == sourceLane && n.source == NoteSource::Detected &&
                                 n.onsetS >= result->analysedStartS && n.onsetS < result->analysedEndS;
                    const int dup = static_cast<int>(result->notes.size()) - added;
                    emit analysisFinished(true, dup > 0 ? tr("%1: %2 notes added (%3 were in the tab already)")
                                                              .arg(laneName(sourceLane))
                                                              .arg(added)
                                                              .arg(dup)
                                                        : tr("%1: %2 notes added").arg(laneName(sourceLane)).arg(added));
                    return;
                }
                emit analysisFinished(true, tr("%1 notes detected · %2 BPM (confidence %3 %)")
                                                .arg(result->notes.size())
                                                .arg(project_.tempoMap.averageBpm(), 0, 'f', 1)
                                                .arg(std::lround(100 * project_.analysis.tempoConfidence)));
            },
            Qt::QueuedConnection);
    });
}

void Controller::analyzeSelection() {
    const int lane = selectedLane();
    const bool hasLoop = loop_ && loop_->second - loop_->first > 0.05;
    if (lane < 0) {
        analyze(hasLoop ? loop_ : std::nullopt);
        return;
    }
    AnalysisScope scope;
    scope.lane = lane;
    if (hasLoop) {  // the section you cut out, in the selected lane
        scope.kind = AnalysisScope::Kind::Lane;
        analyze(loop_, scope);
    } else if (!selectedClip_.empty() && !clipsAreImplicit(project_)) {
        scope.kind = AnalysisScope::Kind::Clip;
        scope.clip = selectedClip_;
        analyze(std::nullopt, scope);
    } else {
        scope.kind = AnalysisScope::Kind::Lane;
        analyze(std::nullopt, scope);
    }
}

QString Controller::selectionScopeText() const {
    const int lane = selectedLane();
    const bool hasLoop = loop_ && loop_->second - loop_->first > 0.05;
    if (lane < 0) return hasLoop ? tr("Analyze Loop Range") : tr("Analyze Recording");
    if (hasLoop) return tr("Analyze Loop in %1").arg(laneName(lane));
    if (!selectedClip_.empty() && !clipsAreImplicit(project_)) return tr("Analyze Clip");
    return tr("Analyze %1").arg(laneName(lane));
}

void Controller::cancelAnalysis() { analysisCancel_ = true; }

// ------------------------------------------------------------------ editing

bool Controller::edit(const QString& label, const std::function<void(Project&)>& fn, const std::string& mergeKey) {
    Project before = project_;
    try {
        fn(project_);
    } catch (const std::exception& e) {
        project_ = std::move(before);
        emit status(QString::fromStdString(e.what()), 5000);
        return false;
    }
    if (project_ == before) return true;
    const bool wasClean = history_.isClean();
    history_.record(label.toStdString(), std::move(before), mergeKey);
    autosaveDirty_ = true;
    // Drop selected ids that no longer exist.
    IdSet keep;
    for (const auto& id : selection_)
        if (findNote(project_, id)) keep.insert(id);
    if (keep != selection_) {
        selection_ = keep;
        if (!findNote(project_, primary_)) primary_ = selection_.empty() ? std::string() : *selection_.begin();
        emit selectionChanged();
    }
    if (wasClean) emit dirtyChanged(true);
    afterChange();
    return true;
}

double Controller::nudgeVelocity(const std::string& hoveredId, double delta) {
    if (!findNote(project_, hoveredId)) return -1;
    const IdSet ids = selection_.count(hoveredId) ? selection_ : IdSet{hoveredId};
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (ids != velocityIds_ || now - velocityLastMs_ > 1500) ++velocityGesture_;
    velocityIds_ = ids;
    velocityLastMs_ = now;
    edit(
        ids.size() > 1 ? tr("Change velocities") : tr("Change velocity"),
        [&](Project& p) {
            for (const auto& id : ids)
                if (const TabNote* n = findNote(p, id)) setVelocity(p, {id}, n->velocity + delta);
        },
        "velocity:" + std::to_string(velocityGesture_));
    const TabNote* n = findNote(project_, hoveredId);
    return n ? n->velocity : -1;
}

void Controller::undo() {
    if (!history_.canUndo()) return;
    const QString label = undoText();
    project_ = history_.undo(project_);
    autosaveDirty_ = true;
    syncAudioWithProject();
    emit status(tr("Undo: %1").arg(label), 2500);
    emit dirtyChanged(isDirty());
    emit fileChanged();
    afterChange();
}

void Controller::redo() {
    if (!history_.canRedo()) return;
    const QString label = redoText();
    project_ = history_.redo(project_);
    autosaveDirty_ = true;
    syncAudioWithProject();
    emit status(tr("Redo: %1").arg(label), 2500);
    emit dirtyChanged(isDirty());
    emit fileChanged();
    afterChange();
}

QString Controller::undoText() const { return QString::fromStdString(history_.undoLabel()); }
QString Controller::redoText() const { return QString::fromStdString(history_.redoLabel()); }

void Controller::afterChange(bool tabAudioChanged) {
    IdSet keep;
    for (const auto& id : selection_)
        if (findNote(project_, id)) keep.insert(id);
    if (keep != selection_) {
        selection_ = keep;
        if (!findNote(project_, primary_)) primary_ = selection_.empty() ? std::string() : *selection_.begin();
        emit selectionChanged();
    }
    // How hard each visible note is to play as written (cheap: one pass over the notes).
    difficulty_.clear();
    {
        const std::vector<TabNote> shown = visibleNotes(project_);
        const std::vector<NoteDifficulty> d = assessPlayability(shown, project_.instrument);
        for (size_t i = 0; i < shown.size(); ++i)
            if (d[i].difficulty > 0) difficulty_[shown[i].id] = d[i];
    }
    if (!selectedClip_.empty()) {
        const std::vector<AudioClip> all = clips();
        if (std::none_of(all.begin(), all.end(), [&](const AudioClip& c) { return c.id == selectedClip_; })) {
            selectedClip_.clear();
            emit clipSelectionChanged();
        }
    }
    ensureTakeSources();
    if (mixSignature() != mixedSignature_ && !sources_.empty()) scheduleMix();
    emit projectChanged();
    if (tabAudioChanged) scheduleTabRender();
}

// ------------------------------------------------------------------ notes from repeated bars

void Controller::suggestNotesFromRepeats() {
    if (!hasAudio() || project_.notes.empty()) {
        emit status(tr("Analyze a recording first."), 5000);
        return;
    }
    PatternFillSettings s;
    s.confidence = 0.35;  // shown as doubtful until you keep it (benchmark: about half are right)
    std::set<std::string> before;
    for (const TabNote& n : project_.notes) before.insert(n.id);
    int added = 0;
    edit(tr("Suggest notes from repeated bars"), [&](Project& p) {
        added = fillFromPatterns(p, peaks().samples(), peaks().sampleRate(), 0.0, 0.0, audioDurationS(), s);
        if (added > 0) reoptimizeFingering(p);
    });
    if (added == 0) {
        emit status(tr("No missing notes found: the repeated bars agree with the audio."), 6000);
        return;
    }
    IdSet ids;
    for (const TabNote& n : project_.notes)
        if (!before.count(n.id)) ids.insert(n.id);
    select(ids, ids.empty() ? std::string() : *ids.begin());
    emit status(tr("%n note(s) suggested from repeated bars and selected - listen, then keep them or press Delete. "
                   "About half of such suggestions are right on the benchmark.",
                   nullptr, added),
                12000);
}

// ------------------------------------------------------------------ tuning & capo suggestion

void Controller::startInstrumentSuggestion() {
    const uint64_t gen = ++suggestionGeneration_;
    if (suggestion_) {
        suggestion_.reset();
        emit instrumentSuggestionChanged();
    }
    std::vector<TabNote> notes = visibleNotes(project_);
    for (TabNote& n : notes) n.locked = false;
    const Instrument inst = project_.instrument;
    const FingeringWeights w = weightsFor(project_.settings.fingering, project_.settings.targetPosition);
    workers_.run([this, gen, notes = std::move(notes), inst, w] {
        std::optional<InstrumentGuess> s = suggestInstrument(notes, inst, w);
        QMetaObject::invokeMethod(
            this,
            [this, gen, s = std::move(s), inst] {
                // Only if nothing changed the instrument meanwhile.
                if (gen != suggestionGeneration_ || !(project_.instrument == inst)) return;
                suggestion_ = s;
                emit instrumentSuggestionChanged();
            },
            Qt::QueuedConnection);
    });
}

void Controller::applyInstrumentSuggestion() {
    if (!suggestion_) return;
    const InstrumentGuess g = *suggestion_;
    const int lowestBefore = project_.instrument.lowestPitch();
    suggestion_.reset();
    ++suggestionGeneration_;
    emit instrumentSuggestionChanged();
    edit(tr("Suggested tuning and capo"), [&](Project& p) {
        setTuning(p, g.tuning);
        setCapo(p, g.capo);
    });
    // A lower tuning can play notes the analysis left out (below the old lowest string).
    if (project_.instrument.lowestPitch() < lowestBefore && hasAudio() && !analysisRunning_) {
        emit status(tr("The new tuning goes lower: analysing again to find the low notes."), 6000);
        analyze();
    }
}

void Controller::dismissInstrumentSuggestion() {
    ++suggestionGeneration_;
    if (!suggestion_) return;
    suggestion_.reset();
    emit instrumentSuggestionChanged();
}

// ------------------------------------------------------------------ playability

const NoteDifficulty* Controller::difficulty(const std::string& noteId) const {
    const auto it = difficulty_.find(noteId);
    return it == difficulty_.end() ? nullptr : &it->second;
}

bool Controller::isHard(const std::string& noteId) const {
    const NoteDifficulty* d = difficulty(noteId);
    return d && d->difficulty >= kHardNote;
}

void Controller::setHighlightHard(bool on) {
    if (on == highlightHard_) return;
    highlightHard_ = on;
    QSettings().setValue("view/highlightHard", on);
    emit highlightChanged();
}

QString Controller::difficultyText(const std::string& noteId) const {
    if (!isHard(noteId)) return {};
    const NoteDifficulty* d = difficulty(noteId);
    return tr("\nHard to play: %1 (%2)").arg(tr(describe(d->issue)), QString::fromStdString(d->detail));
}

std::vector<std::string> Controller::hardNotes() const {
    std::vector<std::string> ids;
    for (const TabNote& n : project_.notes)
        if (isHard(n.id)) ids.push_back(n.id);
    return ids;
}

std::vector<std::string> Controller::reviewNotes() const {
    std::vector<const TabNote*> notes;
    for (const TabNote& n : project_.notes) {
        if (!isVisible(project_, n)) continue;
        const bool doubtful = n.source == NoteSource::Detected && n.confidence < kDoubtful;
        if (doubtful || isHard(n.id)) notes.push_back(&n);
    }
    std::stable_sort(notes.begin(), notes.end(), [](const TabNote* a, const TabNote* b) { return a->onsetS < b->onsetS; });
    std::vector<std::string> ids;
    for (const TabNote* n : notes) ids.push_back(n->id);
    return ids;
}

bool Controller::reviewStep(int dir) {
    const std::vector<std::string> ids = reviewNotes();
    if (ids.empty()) return false;
    double from = positionS_;
    std::string current;
    if (const TabNote* p = primaryTabNote()) {
        from = p->onsetS;
        current = p->id;
    }
    const TabNote* pick = nullptr;
    for (const std::string& id : ids) {
        const TabNote* n = findNote(project_, id);
        if (!n || n->id == current) continue;
        const bool after = n->onsetS > from + 1e-6 || (std::abs(n->onsetS - from) <= 1e-6 && n->id > current);
        const bool before = n->onsetS < from - 1e-6 || (std::abs(n->onsetS - from) <= 1e-6 && n->id < current);
        if (dir > 0 && after && (!pick || n->onsetS < pick->onsetS)) pick = n;
        if (dir < 0 && before && (!pick || n->onsetS > pick->onsetS)) pick = n;
    }
    if (!pick) pick = findNote(project_, dir > 0 ? ids.front() : ids.back());  // wrap around
    if (!pick) return false;
    const std::string id = pick->id;
    select(IdSet{id}, id);
    auditionNote(id);
    return true;
}

void Controller::auditionNote(const std::string& noteId) {
    const TabNote* n = findNote(project_, noteId);
    if (!n) return;
    if (auditionStage_ == 0) {
        auditionMode_ = mode_;
        auditionLoop_ = loopEnabled_;
    }
    auditionTimer_.stop();
    auditionNoteS_ = n->onsetS;
    auditionFromS_ = std::max(0.0, n->onsetS - 0.35);
    auditionLenS_ = 0.35 + std::clamp(n->durationS, 0.4, 1.2);
    if (!hasAudio()) {  // nothing to compare with: just the tab
        auditionStage_ = 1;
        auditionTimer_.start(0);
        return;
    }
    if (loopEnabled_) setLoopEnabled(false);
    auditionStage_ = 1;
    setMode(PlaybackMode::Original);
    seek(auditionFromS_);
    play();
    auditionTimer_.start(static_cast<int>(1000.0 * auditionLenS_ / std::max(0.1, speed_)));
}

void Controller::cancelAudition() {
    if (auditionStage_ == 0) return;
    auditionTimer_.stop();
    auditionStage_ = 0;
    pause();
}

// ------------------------------------------------------------------ selection & clipboard

const TabNote* Controller::primaryTabNote() const { return primary_.empty() ? nullptr : findNote(project_, primary_); }

void Controller::select(IdSet ids, std::string primary) {
    if (!primary.empty() && !ids.count(primary)) ids.insert(primary);
    if (primary.empty() && !ids.empty()) primary = *ids.begin();
    if (ids == selection_ && primary == primary_) return;
    selection_ = std::move(ids);
    primary_ = std::move(primary);
    emit selectionChanged();
}

void Controller::clearSelection() { select({}, {}); }

void Controller::copySelection() {
    clipboard_.clear();
    for (const TabNote& n : project_.notes)
        if (selection_.count(n.id)) clipboard_.push_back(n);
    if (!clipboard_.empty()) {
        lastCopyWasClip_ = false;
        emit clipboardChanged();
    }
    if (!clipboard_.empty()) emit status(tr("Copied %1 note(s)").arg(clipboard_.size()), 2000);
}

void Controller::paste(Tick at) {
    if (clipboard_.empty()) return;
    std::vector<std::string> ids;
    edit(tr("Paste"), [&](Project& p) { ids = pasteNotes(p, clipboard_, at); });
    select(IdSet(ids.begin(), ids.end()), ids.empty() ? std::string() : ids.front());
}

// ------------------------------------------------------------------ playback

double Controller::transportToSong(size_t frames) const {
    return static_cast<double>(frames) / outRate_ * speed_;
}

size_t Controller::songToTransport(double s) const {
    return static_cast<size_t>(std::max(0.0, s / speed_ * outRate_));
}

TempoMap Controller::playbackTempo() const {
    if (std::abs(speed_ - 1.0) < 1e-6) return project_.tempoMap;
    std::vector<double> beats = project_.tempoMap.beatTimes();
    for (double& b : beats) b /= speed_;
    return TempoMap(std::move(beats), project_.tempoMap.timeSignature());
}

bool Controller::isPlaying() const { return transport_->playing(); }

void Controller::togglePlay() {
    if (recorder_ && recorder_->active()) {  // Space while recording: stop and keep the take
        recorder_->stop(true);
        return;
    }
    if (auditionStage_ != 0) {  // stop the review snippet, back to the listening mode
        const PlaybackMode m = auditionMode_;
        const bool loop = auditionLoop_;
        cancelAudition();
        setMode(m);
        setLoopEnabled(loop);
        return;
    }
    if (playWhenReady_) {  // Play again while waiting for the audio: do not start after all
        playWhenReady_ = false;
        emit status(tr("Playback will not start by itself"), 2000);
        emit playbackSettingsChanged();
        return;
    }
    if (isPlaying()) {
        pause();
        if (returnToStart_) seek(playStartS_);
    } else {
        play();
    }
}

bool Controller::audioLoading() const {
    for (const char* key : {"audio", "lane", "mix", "stretch"})
        if (busy_.count(key)) return true;
    return false;
}

void Controller::play() {
    if (!output_.isOpen()) {
        emit errorOccurred(tr("No audio output"), tr("No audio output device is available: %1")
                                                      .arg(QString::fromStdString(output_.error())));
        return;
    }
    // The recording is still being loaded (or mixed, or stretched to the speed): start as soon
    // as it is in, instead of playing nothing or only the tab.
    const bool audioExpected = project_.audio.has_value() || !project_.takes.empty();
    const bool tabExpected = !project_.notes.empty() && busy_.count("tab");
    if ((audioExpected && !transport_->hasTrack(track::kOriginal) && audioLoading()) ||
        (transport_->lengthFrames() == 0 && (audioLoading() || tabExpected))) {
        if (!playWhenReady_) {
            playWhenReady_ = true;
            emit status(tr("%1 Playback starts when it is ready.").arg(busyText()), 4000);
            emit playbackSettingsChanged();
        }
        return;
    }
    if (transport_->lengthFrames() == 0) {
        emit status(tr("Nothing to play yet — import audio or add notes."), 3000);
        return;
    }
    playWhenReady_ = false;
    transport_->play();
    playStartS_ = transportToSong(transport_->position());  // after a loop jump, the loop start
    emit playStateChanged(true);
}

void Controller::pause() {
    if (recorder_ && recorder_->active()) {
        recorder_->stop(true);
        return;
    }
    playWhenReady_ = false;
    transport_->pause();
    emit playStateChanged(false);
}

void Controller::stop() {
    if (!transport_) return;
    if (recorder_ && recorder_->active()) {
        recorder_->stop(true);
        return;
    }
    playWhenReady_ = false;
    transport_->stop();
    positionS_ = transportToSong(transport_->position());
    emit playStateChanged(false);
    emit positionChanged(positionS_);
}

void Controller::addFlag(std::optional<double> timeS) {
    const double t = std::clamp(timeS.value_or(positionS_), 0.0, std::max(0.0, durationS()));
    int number = 0;
    if (edit(tr("Add flag"), [&](Project& p) { number = fl::addFlag(p, t); }) && number > 0)
        emit status(tr("Flag %1 - Shift+%1 plays from here").arg(number), 3000);
}

bool Controller::playFromFlag(int number) {
    if (recorder_ && recorder_->active()) return false;
    const std::optional<double> t = flagTime(project_, number);
    if (!t || durationS() <= 0) {
        emit status(tr("There is no flag %1 (Alt+T puts one at the playhead)").arg(number), 2500);
        return false;
    }
    if (auditionStage_ != 0) cancelAudition();
    seek(std::min(*t, durationS()));
    if (!isPlaying()) play();
    emit status(tr("Playing from flag %1").arg(number), 1500);
    return true;
}

void Controller::seek(double songS) {
    transport_->seek(static_cast<long>(songToTransport(std::max(0.0, songS))));
    positionS_ = transportToSong(transport_->position());
    if (isPlaying()) playStartS_ = positionS_;  // a click while playing moves the start too
    lastFrame_ = transport_->position();
    emit positionChanged(positionS_);
}

void Controller::pollPosition() {
    if (++watchdogTicks_ >= 66) {  // about once a second
        watchdogTicks_ = 0;
        checkOutputDevice();
    }
    const bool playing = transport_->playing();
    if (playing != wasPlaying_) {
        wasPlaying_ = playing;
        emit playStateChanged(playing);
    }
    if (!playing) return;
    const size_t frame = transport_->position();
    // A/B: alternate between original and tab on every loop pass (or every two bars).
    if (mode_ == PlaybackMode::AB) {
        bool flip = false;
        if (loopEnabled_ && loop_ && frame < lastFrame_) flip = true;
        if (!(loopEnabled_ && loop_)) {
            const double bars = project_.tempoMap.secondsToTicks(transportToSong(frame)) /
                                static_cast<double>(project_.tempoMap.timeSignature().ticksPerBar());
            const bool tabHalf = static_cast<long>(std::floor(bars / 2.0)) % 2 != 0;
            flip = tabHalf != abTab_;
        }
        if (flip) {
            abTab_ = !abTab_;
            applyTrackStates();
            emit playbackSettingsChanged();
        }
    }
    lastFrame_ = frame;
    const double audible = output_.audiblePositionS() * speed_;
    positionS_ = audible;
    emit positionChanged(positionS_);
}

void Controller::applyTrackStates() {
    bool origOn = true, tabOn = true;
    switch (mode_) {
        case PlaybackMode::Original: tabOn = false; break;
        case PlaybackMode::Tab: origOn = false; break;
        case PlaybackMode::Both: break;
        case PlaybackMode::AB:
            origOn = !abTab_;
            tabOn = abTab_;
            break;
    }
    // With no tab to hear (a new project, notes not analysed yet), Hear Tab and A/B would be
    // silence: the recording plays instead.
    if (!transport_->hasTrack(track::kTab)) origOn = true;
    if (recordingMutesSong_) origOn = tabOn = false;  // recording without playing along
    auto apply = [&](const std::string& name, bool modeOn) {
        const TrackPrefs& p = prefs_[name];
        transport_->setGain(name, p.gain);
        transport_->setMuted(name, p.muted || !modeOn);
        transport_->setSoloed(name, p.soloed);
    };
    apply(track::kOriginal, origOn);
    apply(track::kTab, tabOn);
    apply(track::kMetronome, metronome_);
}

void Controller::resetListening() {
    // Solos (focus), mutes and the source are listening states of the last song: a new or
    // opened project starts with everything audible. Volumes and the metronome stay.
    bool changed = mode_ != PlaybackMode::Both || abTab_;
    for (auto& [name, p] : prefs_) {
        changed |= p.muted || p.soloed;
        p.muted = p.soloed = false;
    }
    mode_ = PlaybackMode::Both;
    abTab_ = false;
    applyTrackStates();
    if (changed) emit playbackSettingsChanged();
}

void Controller::checkOutputDevice() {
    if (!output_.isOpen() || output_.ensureRunning()) return;
    // The device stopped and does not start again (unplugged, taken by another program, a
    // driver reset): open the default device anew.
    const bool wasPlaying = isPlaying();
    pause();
    output_.setTransport(nullptr);
    if (!output_.open()) {
        emit status(tr("The audio output stopped and could not be reopened: %1").arg(QString::fromStdString(output_.error())),
                    10000);
        return;
    }
    const int rate = output_.sampleRate();
    if (rate != outRate_) {
        // Another device rate: every buffer is rebuilt at it.
        const double at = positionS_;
        outRate_ = rate;
        transport_ = std::make_unique<Transport>(outRate_, 2);
        tabOut_.reset();  // the new transport has no tab yet (and maybe another rate)
        outSources_.clear();
        originalOut_.reset();
        applyTrackStates();
        setLoopRange(loop_);
        setLoopEnabled(loopEnabled_);
        mixedSignature_.clear();
        if (!sources_.empty()) scheduleMix();
        startTabRender();
        seek(at);
    }
    output_.setTransport(transport_.get());
    emit status(tr("Audio output reopened: %1").arg(audioDeviceDescription()), 6000);
    if (wasPlaying) play();
}

void Controller::setMode(PlaybackMode m) {
    mode_ = m;
    abTab_ = false;
    applyTrackStates();
    emit playbackSettingsChanged();
}

void Controller::setLoopRange(std::optional<std::pair<double, double>> r) {
    if (r && r->second - r->first < 0.05) r.reset();
    loop_ = r;
    if (r) transport_->setLoop(songToTransport(r->first), songToTransport(r->second));
    else transport_->clearLoop();
    if (r && !loopEnabled_) setLoopEnabled(true);
    emit playbackSettingsChanged();
}

void Controller::setLoopEnabled(bool on) {
    loopEnabled_ = on;
    transport_->setLoopEnabled(on);
    emit playbackSettingsChanged();
}

void Controller::setReturnToStart(bool on) {
    if (on == returnToStart_) return;
    returnToStart_ = on;
    QSettings().setValue("playback/returnToStart", on);
    emit playbackSettingsChanged();
    emit status(on ? tr("Return to start: stopping puts the playhead back where playback started")
                   : tr("Return to start off: stopping leaves the playhead where it is"), 3000);
}

void Controller::setMetronome(bool on) {
    metronome_ = on;
    applyTrackStates();
    emit playbackSettingsChanged();
}

void Controller::setTrackGain(const std::string& t, float g) {
    prefs_[t].gain = g;
    applyTrackStates();
}
float Controller::trackGain(const std::string& t) const { return prefs_.count(t) ? prefs_.at(t).gain : 1.f; }
void Controller::setTrackMuted(const std::string& t, bool m) {
    prefs_[t].muted = m;
    applyTrackStates();
    emit playbackSettingsChanged();
}
bool Controller::trackMuted(const std::string& t) const { return prefs_.count(t) && prefs_.at(t).muted; }
void Controller::setTrackSoloed(const std::string& t, bool s) {
    prefs_[t].soloed = s;
    applyTrackStates();
    emit playbackSettingsChanged();
}
bool Controller::trackSoloed(const std::string& t) const { return prefs_.count(t) && prefs_.at(t).soloed; }

bool Controller::trackFocused(const std::string& t) const {
    if (!trackSoloed(t)) return false;
    for (const auto& [name, p] : prefs_)
        if (name != t && p.soloed) return false;
    return true;
}

void Controller::focusTrack(const std::string& t) {
    const bool off = trackFocused(t);
    for (auto& [name, p] : prefs_) p.soloed = !off && name == t;
    if (!off) {
        prefs_[t].muted = false;
        if (t == track::kOriginal && mode_ == PlaybackMode::Tab) mode_ = PlaybackMode::Both;
        if (t == track::kTab && mode_ == PlaybackMode::Original) mode_ = PlaybackMode::Both;
        if (mode_ == PlaybackMode::AB && t != track::kMetronome) mode_ = PlaybackMode::Both;
        if (t == track::kMetronome) metronome_ = true;
    }
    applyTrackStates();
    emit playbackSettingsChanged();
    static const std::map<std::string, QString> names = {
        {track::kOriginal, tr("the recording")}, {track::kTab, tr("the tab")}, {track::kMetronome, tr("the metronome")}};
    const auto it = names.find(t);
    const QString who = it != names.end() ? it->second : QString::fromStdString(t);
    emit status(off ? tr("Focus off: hearing every track") : tr("Focus: hearing only %1 (the same key again hears everything)").arg(who),
                3000);
}

void Controller::toggleTrackMuted(const std::string& t) { setTrackMuted(t, !trackMuted(t)); }

void Controller::resetMix() {
    for (auto& [name, p] : prefs_) p.muted = p.soloed = false;
    applyTrackStates();
    emit playbackSettingsChanged();
    emit status(tr("Mix: no mutes, no solos"), 2500);
}

float Controller::takeTrackPeak(const std::string& t) { return transport_ ? transport_->takePeak(t) : 0.f; }

void Controller::setSpeed(double speed) {
    speed = std::clamp(speed, 0.25, 1.5);
    if (std::abs(speed - speed_) < 1e-6) return;
    const double song = positionS_;
    const bool wasPlaying = isPlaying();
    pause();
    speed_ = speed;
    if (originalOut_) startStretch();
    startTabRender();
    setLoopRange(loop_);
    seek(song);
    if (wasPlaying) play();
    emit playbackSettingsChanged();
}

QStringList Controller::voiceNames() const {
    QStringList out;
    for (const VoiceEntry& v : voices_) out << QString::fromStdString(v.name);
    return out;
}

QString Controller::soundFontPath(const std::string& file) {
    return QDir(QCoreApplication::applicationDirPath()).filePath("soundfonts/" + QString::fromStdString(file));
}

std::shared_ptr<const SoundFont> Controller::fontFor(const VoiceEntry& entry, bool load) {
    if (!entry.sampled()) return nullptr;
    std::lock_guard lock(soundFontMutex_);
    if (auto it = soundFonts_.find(entry.font); it != soundFonts_.end()) return it->second;
    if (!load || soundFontsFailed_.count(entry.font)) return nullptr;
    try {
        auto font = loadSoundFont(fspath(soundFontPath(entry.font)));
        soundFonts_[entry.font] = font;
        return font;
    } catch (const std::exception&) {
        soundFontsFailed_.insert(entry.font);
        return nullptr;
    }
}

void Controller::setVoice(int voiceIndex) {
    SoundSettings s = sound_;
    s.profile = voiceIndex;
    setSound(s);
}

void Controller::setSound(const SoundSettings& in) {
    SoundSettings s = in;
    s.profile = std::clamp(s.profile, 0, static_cast<int>(voices_.size()) - 1);
    if (s == sound_) return;
    sound_ = s;
    QSettings q;
    q.setValue("playback/voiceName", QString::fromStdString(voices_[static_cast<size_t>(s.profile)].name));
    for (const SoundField& f : soundFields()) q.setValue(QStringLiteral("playback/") + f.key, f.get(s));
    if (!tabPreviewThrottle_.isActive()) tabPreviewThrottle_.start();
    soundDebounce_.start();
    emit playbackSettingsChanged();
}

QString Controller::audioDeviceDescription() const {
    if (!output_.isOpen()) return tr("No audio output (%1)").arg(QString::fromStdString(output_.error()));
    return QString::fromStdString(output_.info().describe());
}

void Controller::startStretch() {
    if (!originalOut_) return;
    if (stretchCancel_) stretchCancel_->store(true);
    if (std::abs(speed_ - 1.0) < 1e-6) {
        transport_->setTrack(track::kOriginal, originalOut_);
        return;
    }
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    stretchCancel_ = cancel;
    const uint64_t gen = ++stretchGeneration_;
    const double speed = speed_;
    const int rate = outRate_;
    auto src = originalOut_;
    setBusy("stretch", true, tr("Preparing original at %1 %…").arg(std::lround(speed * 100)));
    workers_.run([this, src, speed, rate, cancel, gen] {
        auto buf = std::make_shared<TrackBuffer>();
        buf->channels = src->channels;
        buf->samples = timeStretch(src->samples, src->channels, rate, speed, cancel.get());
        if (cancel->load()) return;
        QMetaObject::invokeMethod(
            this,
            [this, buf, gen] {
                if (gen != stretchGeneration_) return;
                setBusy("stretch", false);
                transport_->setTrack(track::kOriginal, buf);
            },
            Qt::QueuedConnection);
    });
}

void Controller::scheduleTabRender() { renderDebounce_.start(); }

Controller::TabJob Controller::tabJob() {
    TabJob job;
    job.inst = project_.instrument;
    job.tempo = playbackTempo();
    job.sound = sound_;
    job.entry = voices_[static_cast<size_t>(std::clamp(sound_.profile, 0, static_cast<int>(voices_.size()) - 1))];
    job.rate = outRate_;
    job.serial = ++settingsSerial_;
    // Muted notes are not played. Humanizing is cheap (about a millisecond for 400 notes).
    job.perf = humanize(tabToPerformance(soundingNotes(project_), job.inst, job.tempo), job.sound.tone);
    if (dry_.mono && dry_.rate == job.rate && dry_.profile == job.sound.profile && dry_.tone == job.sound.tone &&
        dry_.perf == job.perf)
        job.dry = dry_.mono;
    return job;
}

void Controller::publishTab(std::shared_ptr<const TrackBuffer> tab, uint64_t serial, bool full) {
    ++tabUpdates_;
    tabOut_ = tab;
    publishedSerial_ = serial;
    publishedFull_ = full;
    if (!tab) transport_->removeTrack(track::kTab);
    else transport_->setTrack(track::kTab, std::move(tab));
}

namespace {

constexpr double kTabWindowS = 6.0;  // what a quick render covers from the playhead

// The voice for a render, or the built-in synth when its SoundFont is missing.
std::unique_ptr<GuitarVoice> voiceFor(const VoiceEntry& entry, std::shared_ptr<const SoundFont> font, int rate,
                                      const ToneSettings& tone, bool* fellBack = nullptr) {
    std::unique_ptr<GuitarVoice> v = makeVoice(entry, font, rate, tone);
    if (!v) {
        if (fellBack) *fellBack = true;
        v = makeVoice(VoiceEntry{"", 0}, nullptr, rate, tone);
    }
    return v;
}

// The tab track with [fromS, fromS + kTabWindowS) rendered anew and laid into `base`.
std::shared_ptr<TrackBuffer> tabWindow(const std::shared_ptr<const TrackBuffer>& base, const std::vector<PerformanceNote>& perf,
                                       const GuitarVoice& voice, int strings, const std::vector<float>* dry,
                                       const SoundSettings& sound, double bpm, double fromS) {
    const int rate = voice.sampleRate();
    const std::vector<float> part = renderTabWindow(perf, voice, strings, dry, sound, bpm, {fromS, fromS + kTabWindowS});
    auto out = std::make_shared<TrackBuffer>();
    out->channels = 2;
    out->samples = spliceStereo(base->samples, part, static_cast<size_t>(std::lround(fromS * rate)),
                                static_cast<size_t>(0.015 * rate));
    return out;
}

}  // namespace

void Controller::startTabRender() { renderTab(true); }

void Controller::renderTab(bool window) {
    renderDebounce_.stop();
    soundDebounce_.stop();
    const uint64_t gen = ++tabGeneration_;
    TabJob job = tabJob();
    if (tabCancel_) tabCancel_->store(true);  // an older render stops at its next step
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    tabCancel_ = cancel;
    const double total = durationS() / speed_ + 1.0;
    // The quick part first, from the playhead, when there is a track to lay it into.
    std::shared_ptr<const TrackBuffer> base = window && tabOut_ && tabOut_->channels == 2 ? tabOut_ : nullptr;
    const double fromS = static_cast<double>(transport_->position()) / std::max(1, job.rate);
    setBusy("tab", true, tr("Rendering tab audio…"));
    workers_.run([this, gen, job = std::move(job), total, base, fromS, cancel] {
        const std::shared_ptr<const SoundFont> font = fontFor(job.entry);  // loads it on first use
        auto tab = std::make_shared<TrackBuffer>();
        tab->channels = 2;
        bool fellBack = false;
        const double bpm = job.tempo.averageBpm();
        if (!job.perf.empty()) {
            const std::unique_ptr<GuitarVoice> v = voiceFor(job.entry, font, job.rate, job.sound.tone, &fellBack);
            const int strings = job.inst.stringCount();
            if (base) {
                auto quick = tabWindow(base, job.perf, *v, strings, job.dry.get(), job.sound, bpm, fromS);
                if (cancel->load()) return;
                QMetaObject::invokeMethod(
                    this,
                    [this, quick, base, serial = job.serial] {
                        if (base == tabOut_ && serial > publishedSerial_) publishTab(quick, serial, false);
                    },
                    Qt::QueuedConnection);
            }
            std::shared_ptr<const std::vector<float>> mono = job.dry;
            if (!mono) {
                mono = std::make_shared<const std::vector<float>>(renderPerformance(job.perf, *v, strings, 0.0));
                QMetaObject::invokeMethod(
                    this,
                    [this, mono, perf = job.perf, profile = job.sound.profile, tone = job.sound.tone, rate = job.rate] {
                        dry_ = DryTab{perf, profile, tone, rate, mono};
                    },
                    Qt::QueuedConnection);
            }
            if (cancel->load()) return;
            tab->samples = processTabSound(*mono, job.rate, job.sound, bpm);
            if (cancel->load()) return;
        }
        if (fellBack)
            QMetaObject::invokeMethod(
                this,
                [this, file = QString::fromStdString(job.entry.font)] {
                    emit status(tr("This guitar needs soundfonts/%1 (tools/fetch_soundfont*.sh); playing the "
                                   "built-in synth instead")
                                    .arg(file),
                                8000);
                },
                Qt::QueuedConnection);
        auto click = std::make_shared<TrackBuffer>();
        click->channels = 1;
        click->samples = renderMetronome(job.tempo, total, job.rate);
        QMetaObject::invokeMethod(
            this,
            [this, gen, tab, click, serial = job.serial] {
                if (gen != tabGeneration_) return;
                setBusy("tab", false);
                publishTab(tab->samples.empty() ? nullptr : tab, serial, true);
                transport_->setTrack(track::kMetronome, click);
                applyTrackStates();
            },
            Qt::QueuedConnection);
    });
}

void Controller::startTabPreview() {
    if (!tabOut_ || tabOut_->channels != 2) return;  // the full render makes the first track
    if (tabPreviewRunning_) {
        tabPreviewPending_ = true;  // again with the newest settings when this one is done
        return;
    }
    tabPreviewRunning_ = true;
    TabJob job = tabJob();
    const std::shared_ptr<const TrackBuffer> base = tabOut_;
    const double fromS = static_cast<double>(transport_->position()) / std::max(1, job.rate);
    workers_.run([this, job = std::move(job), base, fromS] {
        const std::shared_ptr<const SoundFont> font = fontFor(job.entry);
        std::shared_ptr<TrackBuffer> quick;
        if (!job.perf.empty()) {
            const std::unique_ptr<GuitarVoice> v = voiceFor(job.entry, font, job.rate, job.sound.tone);
            quick = tabWindow(base, job.perf, *v, job.inst.stringCount(), job.dry.get(), job.sound,
                              job.tempo.averageBpm(), fromS);
        }
        QMetaObject::invokeMethod(
            this,
            [this, quick, base, serial = job.serial] {
                tabPreviewRunning_ = false;
                if (quick && serial > publishedSerial_) {
                    if (base == tabOut_) publishTab(quick, serial, false);
                    else tabPreviewPending_ = true;  // a full render came in between: lay it in again
                }
                if (tabPreviewPending_) {
                    tabPreviewPending_ = false;
                    startTabPreview();
                }
            },
            Qt::QueuedConnection);
    });
}

// ------------------------------------------------------------------ export

bool Controller::exportPdf(const QString& path, const PdfOptions& options, QString* error) {
    try {
        PdfOptions o = options;
        o.appVersion = FL_VERSION;
        const PdfResult r = fl::exportPdf(project_, fspath(path), o);
        emit status(r.printedBars < r.bars ? tr("Exported PDF: %1 bar(s) written as %2 with repeats, on %3 page(s)").arg(r.bars).arg(r.printedBars).arg(r.pages)
                                           : tr("Exported PDF: %1 bar(s) on %2 page(s)").arg(r.bars).arg(r.pages),
                    5000);
        return true;
    } catch (const std::exception& e) {
        if (error) *error = QString::fromStdString(e.what());
        return false;
    }
}

void Controller::exportVideo(const VideoRequest& request, QObject* context, std::function<void(double)> progress,
                             std::function<void(bool, QString)> done) {
    QPointer<QObject> guard(context);
    if (videoRunning_) {
        if (done) done(false, tr("A video is already being made"));
        return;
    }
    videoRunning_ = true;
    videoCancel_ = false;
    // Everything the worker needs, taken now (the project may change meanwhile).
    const Project project = project_;
    const bool wantRec = request.sound != VideoSound::Tab && originalOut_;
    const bool wantTab = request.sound != VideoSound::Recording;
    const std::shared_ptr<const TrackBuffer> rec = wantRec ? originalOut_ : nullptr;
    const float recGain = trackGain(track::kOriginal), tabGain = trackGain(track::kTab);
    const int rate = outRate_;
    const SoundSettings sound = sound_;
    const VoiceEntry entry = voices_[static_cast<size_t>(std::clamp(sound.profile, 0, static_cast<int>(voices_.size()) - 1))];
    VideoOptions o;
    o.width = request.width;
    o.height = request.height;
    o.fps = 30;
    if (request.range) {
        o.fromS = request.range->first;
        o.toS = request.range->second;
    } else {
        o.toS = durationS();
    }
    o.subtitle = (request.sound == VideoSound::Recording ? tr("the recording")
                  : request.sound == VideoSound::Tab     ? tr("played by FretLogic")
                                                         : tr("recording and tab"))
                     .toStdString();
    const std::filesystem::path file = fspath(request.path);
    setBusy("video", true, tr("Making the video…"));
    workers_.run([this, guard, project, rec, wantTab, recGain, tabGain, rate, sound, entry, o, file, progress, done] {
        bool ok = true;
        QString message;
        try {
            // The sound: the recording and/or the tab at normal speed, at the Mix volumes.
            VideoAudio audio;
            audio.rate = rate;
            if (rec) {
                audio.stereo.resize(rec->frames() * 2);
                for (size_t i = 0; i < rec->frames(); ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        audio.stereo[2 * i + static_cast<size_t>(ch)] =
                            recGain * rec->samples[i * static_cast<size_t>(rec->channels) + static_cast<size_t>(std::min(ch, rec->channels - 1))];
            }
            const std::vector<TabNote> notes = soundingNotes(project);
            if (wantTab && !notes.empty()) {
                std::unique_ptr<GuitarVoice> v = makeVoice(entry, fontFor(entry), rate, sound.tone);
                if (!v) v = makeVoice(VoiceEntry{"", 0}, nullptr, rate, sound.tone);
                const Instrument& inst = project.instrument;
                const std::vector<float> mono = renderPerformance(
                    humanize(tabToPerformance(notes, inst, project.tempoMap), sound.tone), *v, inst.stringCount(), 0.0);
                const std::vector<float> tab = processTabSound(mono, rate, sound, project.tempoMap.averageBpm());
                if (audio.stereo.size() < tab.size()) audio.stereo.resize(tab.size(), 0.f);
                for (size_t i = 0; i < tab.size(); ++i) audio.stereo[i] += tabGain * tab[i];
            }
            if (rate != 44100 && rate != 48000) {
                audio.stereo = resampleInterleaved(audio.stereo, 2, rate, 48000);
                audio.rate = 48000;
            }
            auto lastPost = std::chrono::steady_clock::now();
            fl::exportVideo(project, audio, file, o, [&](double f) {
                const auto now = std::chrono::steady_clock::now();
                if (progress && (now - lastPost > std::chrono::milliseconds(100) || f >= 1.0)) {
                    lastPost = now;
                    QMetaObject::invokeMethod(
                        this, [guard, progress, f] { if (guard) progress(f); }, Qt::QueuedConnection);
                }
                return !videoCancel_.load();
            });
        } catch (const std::exception& e) {
            ok = false;
            message = videoCancel_ ? tr("Cancelled") : QString::fromStdString(e.what());
        }
        QMetaObject::invokeMethod(
            this,
            [this, guard, done, ok, message, file] {
                videoRunning_ = false;
                setBusy("video", false);
                if (ok) emit status(tr("Exported video: %1").arg(QString::fromStdWString(file.filename().wstring())), 6000);
                if (guard && done) done(ok, message);
            },
            Qt::QueuedConnection);
    });
}

bool Controller::exportMidi(const QString& path, QString* error) {
    try {
        fl::exportMidi(project_, fspath(path));
        emit status(tr("Exported MIDI: %1").arg(QFileInfo(path).fileName()), 5000);
        return true;
    } catch (const std::exception& e) {
        if (error) *error = QString::fromStdString(e.what());
        return false;
    }
}

// ------------------------------------------------------------------ autosave, recovery, recent files

void Controller::autosaveNow() {
    if (!autosaveDirty_ || !isDirty()) return;
    try {
        ProjectPackage pkg{project_, {}};
        if (project_.audio && project_.audio->embedded) pkg.embeddedAudio = embeddedAudio_;
        if (pkg.project.audio && pkg.project.audio->embedded && pkg.embeddedAudio.empty()) pkg.project.audio->embedded = false;
        autosave_.save(pkg, filePath_ ? pathToUtf8(*filePath_) : std::string(), FL_VERSION);
        autosaveDirty_ = false;
    } catch (const std::exception& e) {
        emit status(tr("Autosave failed: %1").arg(QString::fromStdString(e.what())), 6000);
    }
}

bool Controller::recover(const RecoveryEntry& entry, QString* error) {
    try {
        ProjectPackage pkg = readProjectFile(entry.autosaveFile);
        std::optional<std::filesystem::path> original;
        if (!entry.originalPath.empty()) original = utf8ToPath(entry.originalPath);
        std::vector<uint8_t> bytes = std::move(pkg.embeddedAudio);
        Project p = std::move(pkg.project);
        resetSession(Project{}, original);
        // Make the recovered state an undoable, unsaved change on top of an empty session.
        edit(tr("Recover autosave"), [&](Project& cur) { cur = p; });
        AutosaveStore::remove(entry);
        if (project_.audio) {
            if (project_.audio->embedded && !bytes.empty()) {
                embeddedAudio_ = bytes;
                loadAudioAsync({}, std::move(bytes), false, tr("embedded audio"));
            } else if (auto resolved = resolveAudioPath(project_, original ? *original : entry.autosaveFile)) {
                loadAudioAsync(*resolved, {}, false, qpath(resolved->filename()));
            } else if (!project_.audio->absolutePath.empty() &&
                       std::filesystem::exists(utf8ToPath(project_.audio->absolutePath))) {
                loadAudioAsync(utf8ToPath(project_.audio->absolutePath), {}, false, tr("audio"));
            } else {
                audioMissing_ = true;
                emit audioChanged();
            }
        }
        emit fileChanged();
        emit status(tr("Recovered unsaved work from %1").arg(QString::fromStdString(entry.savedAt)), 8000);
        return true;
    } catch (const std::exception& e) {
        if (error) *error = QString::fromStdString(e.what());
        return false;
    }
}

void Controller::markShutdownClean() { autosave_.discard(); }

QStringList Controller::recentFiles() const {
    QStringList out;
    for (const QString& f : QSettings().value("recentFiles").toStringList())
        if (QFileInfo::exists(f)) out << f;
    return out;
}

void Controller::addRecentFile(const QString& path) {
    QSettings s;
    QStringList list = s.value("recentFiles").toStringList();
    const QString abs = QFileInfo(path).absoluteFilePath();
    list.removeAll(abs);
    list.prepend(abs);
    while (list.size() > 10) list.removeLast();
    s.setValue("recentFiles", list);
    emit recentFilesChanged();
}

void Controller::setBusy(const QString& key, bool on, const QString& text) {
    if (on) busy_[key] = text;
    else busy_.erase(key);
    emit busyChanged(busy_.empty() ? QString() : busy_.begin()->second);
    if (!on && playWhenReady_) {
        // After the caller has put the new audio in place (it clears the busy flag first).
        QTimer::singleShot(0, this, [this] {
            if (playWhenReady_ && !audioLoading() && !(busy_.count("tab") && transport_->lengthFrames() == 0)) {
                playWhenReady_ = false;
                play();
                emit playbackSettingsChanged();
            }
        });
    }
}

}  // namespace fl::ui

namespace fl::ui {

void Controller::previewNote(int pitch, FretPosition position) {
    if (!output_.isOpen() || voices_.empty()) return;
    const VoiceEntry entry = voices_[static_cast<size_t>(std::clamp(sound_.profile, 0, static_cast<int>(voices_.size()) - 1))];
    const std::shared_ptr<const SoundFont> font = fontFor(entry, false);  // loaded by the first tab render; the synth until then
    // Rendered on a worker (a drag across pitches asks for many in a row); only the newest
    // one is played.
    const unsigned gen = ++previewGen_;
    const int rate = outRate_;
    const int strings = project_.instrument.stringCount();
    const ToneSettings tone = sound_.tone;
    const float gain = trackGain(track::kTab);
    workers_.run([this, gen, entry, font, rate, strings, tone, gain, pitch, position] {
        if (gen != previewGen_) return;
        std::unique_ptr<GuitarVoice> v = makeVoice(entry, font, rate, tone);
        if (!v) v = makeVoice(VoiceEntry{"", 0}, nullptr, rate, tone);
        PerformanceNote n;
        n.pitch = pitch;
        n.string = position.string;
        n.fret = position.fret;
        n.durationS = 0.45;
        n.velocity = 0.75;
        std::vector<float> mono = v->renderNote(n, strings);
        mono.resize(std::min(mono.size(), static_cast<size_t>(0.9 * rate)));
        for (size_t i = 0; i < mono.size(); ++i) {  // fade out the tail
            const double left = static_cast<double>(mono.size() - i) / (0.1 * rate);
            if (left < 1.0) mono[i] *= static_cast<float>(left);
        }
        auto buf = std::make_shared<TrackBuffer>();
        buf->channels = 1;
        buf->samples = std::move(mono);
        if (gen == previewGen_) transport_->playPreview(buf, gain);  // Transport is thread-safe
    });
}

}  // namespace fl::ui

namespace fl::ui {

void Controller::renderSoundPreview(const SoundSettings& sound, double heldS, QObject* context,
                                    std::function<void(std::vector<float>, int)> done) {
    if (voices_.empty()) return;
    const VoiceEntry entry = voices_[static_cast<size_t>(std::clamp(sound.profile, 0, static_cast<int>(voices_.size()) - 1))];
    const int rate = output_.isOpen() ? outRate_ : 44100;
    const int strings = project_.instrument.stringCount();
    QPointer<QObject> guard(context);
    workers_.run([this, entry, sound, heldS, rate, strings, guard, done = std::move(done)] {
        std::unique_ptr<GuitarVoice> v = makeVoice(entry, fontFor(entry), rate, sound.tone);
        if (!v) v = makeVoice(VoiceEntry{"", 0}, nullptr, rate, sound.tone);
        PerformanceNote n;
        n.string = std::min(3, strings);
        n.fret = 2;
        n.pitch = 57;  // A3
        n.durationS = heldS;
        n.velocity = 0.8;
        std::vector<float> mono = v->renderNote(n, strings);
        QMetaObject::invokeMethod(
            this,
            [guard, done, mono = std::move(mono), rate]() mutable {
                if (guard) done(std::move(mono), rate);
            },
            Qt::QueuedConnection);
    });
}

void Controller::auditionPreview(const std::vector<float>& mono, int rate) {
    if (!output_.isOpen() || mono.empty() || rate != outRate_) return;
    auto buf = std::make_shared<TrackBuffer>();
    buf->channels = 2;
    buf->samples = processTabSound(mono, rate, sound_, playbackTempo().averageBpm());
    transport_->playPreview(buf, trackGain(track::kTab));
}

}  // namespace fl::ui
