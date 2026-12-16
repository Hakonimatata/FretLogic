#pragma once
// Application controller: owns the session (project, undo history, audio,
// playback, background jobs) and exposes it to the widgets via signals.
// Widgets never mutate the Project directly; every change goes through edit().

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <atomic>
#include <filesystem>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#include "app/edit_history.h"
#include "app/clips.h"
#include "app/editing.h"
#include "audio/audio_file.h"
#include "audio_io/audio_output.h"
#include "core/project.h"
#include "dsp/peaks.h"
#include "guitar/fingering.h"
#include "guitar/playability.h"
#include "export/pdf_export.h"
#include "playback/performance.h"
#include "playback/sound.h"
#include "playback/transport.h"
#include "playback/voices.h"
#include "project/autosave.h"

namespace fl {
class BasicPitchModel;
class GuitarModel;
}

namespace fl::ui {

class Recorder;

enum class PlaybackMode { Original, Tab, Both, AB };

// Small pool of joinable background threads (joined on destruction).
class Workers {
public:
    ~Workers();
    void run(std::function<void()> fn);

private:
    struct Job {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex mutex_;
    std::list<Job> jobs_;
};

class Controller : public QObject {
    Q_OBJECT
public:
    explicit Controller(QObject* parent = nullptr);
    ~Controller() override;

    // ---- session
    const Project& project() const { return project_; }
    // The mix of all audio clips (the main recording until clips are edited).
    bool hasAudio() const { return peaks().sampleRate() > 0; }
    const WaveformPeaks& peaks() const;
    double audioDurationS() const { return peaks().durationS(); }
    double durationS() const;  // timeline length: audio or the tab, whichever is longer
    const std::optional<std::filesystem::path>& filePath() const { return filePath_; }
    bool isDirty() const { return !history_.isClean(); }
    QString displayName() const;
    bool audioMissing() const { return audioMissing_; }

    void newProject();
    bool openProject(const QString& path, QString* error);
    bool saveProject(const QString& path, QString* error);
    // Asynchronous; analyzeWhenLoaded = start the analysis once the audio is in (a new take).
    void importAudio(const QString& path, bool analyzeWhenLoaded = false);
    bool relinkAudio(const QString& path, QString* error);
    void setEmbedAudio(bool embed);
    void setTitle(const QString& title);

    // ---- analysis
    bool analysisRunning() const { return analysisRunning_; }
    // While an analysis runs: the song span it listens to, how far it is (0 ... 1) and the
    // seconds since it began (0 with View > Animations off), for the "Transcribing" band
    // (gui/transcribing.h). analysisAnimated() asks the views to repaint it, 25 times a second.
    std::pair<double, double> analysisSpan() const { return analysisSpan_; }
    double analysisFraction() const { return analysisFraction_; }
    double analysisPhaseS() const;
    // scope: what to listen to (app/clips.h). Mix = every lane except muted and reference-only
    // ones. A clip or lane analysis replaces only the notes that lane gave before, and its
    // notes are tagged with the lane (tinted in the editors). range limits it further.
    void analyze(std::optional<std::pair<double, double>> range = std::nullopt, AnalysisScope scope = {});
    // The Analyze button: the loop range in the selected lane, else the selected clip or lane,
    // else the whole recording. scopeText() says which (for the button and its tooltip).
    void analyzeSelection();
    QString selectionScopeText() const;
    void cancelAnalysis();
    static QString modelPath();
    static QString guitarModelPath();  // optional; see tools/fetch_guitar_model.sh
    static bool guitarModelAvailable();

    // ---- editing
    // mergeKey: edits with the same key in a row are one undo step (see EditHistory::record).
    bool edit(const QString& label, const std::function<void(Project&)>& fn, const std::string& mergeKey = {});
    // Alt+wheel over a note (FL Studio): changes the velocity of the hovered note, or of the
    // whole selection when the note is part of it, by delta (0..1 scale). Notches on the same
    // notes less than 1.5 s apart are one undo step. Returns the hovered note's new velocity,
    // or -1 when there is no such note.
    double nudgeVelocity(const std::string& hoveredId, double delta);
    void undo();
    void redo();
    bool canUndo() const { return history_.canUndo(); }
    bool canRedo() const { return history_.canRedo(); }
    QString undoText() const;
    QString redoText() const;

    // Adds notes that the repetitions of a bar have and this bar lacks, when the audio
    // supports them (tab/pattern_fill.h), as doubtful notes, and selects them for review.
    void suggestNotesFromRepeats();

    // ---- audio clips and lanes (app/clips.h); every change can be undone
    std::vector<AudioClip> clips() const;
    int laneCount() const;
    const WaveformPeaks* sourcePeaks(const std::string& take) const;  // null while loading
    QString clipName(const AudioClip& c) const;  // "Recording", "Take 2", ...
    const std::string& selectedClip() const { return selectedClip_; }
    // The selected lane: the selected clip's, or one picked in the lane gutter (-1: none).
    int selectedLane() const;
    void selectLane(int lane);
    // Lane (channel) settings: volume, mute, reference only (heard, not analysed with the
    // recording), name. Undoable; fader drags on one lane merge into one step.
    LaneSettings laneSettings(int lane) const;
    QString laneName(int lane) const;
    void setLaneGain(int lane, double gain);
    void setLaneMuted(int lane, bool muted);
    void setLanesMuted(const std::vector<int>& lanes, bool muted);  // one undo step
    void soloLane(int lane);  // only this lane heard; again: every lane heard (app/clips.h)
    void setLaneReference(int lane, bool reference);
    void renameLane(int lane, const QString& name);
    // Adds an audio file on a new lane at 0 s (loaded in the background). With reference, the
    // lane is marked reference only. Into an empty project it becomes the recording.
    void importAudioLane(const QString& path, bool reference);
    void selectClip(const std::string& id);
    void splitClips();  // at the playhead: the selected clip, or every clip there
    void deleteClip(const std::string& id);
    // Audio clips on the clipboard (Ctrl+C / X / V / D in the timeline; app/clips.h). The
    // note clipboard is separate; lastCopyWasClip() says which of the two Ctrl+V pastes
    // when the waveform does not have the focus.
    void copyClip(const std::string& id);
    void cutClip(const std::string& id);
    void pasteClip(double atS, int lane);  // at the first free place from atS on the lane
    void duplicateClip(const std::string& id);
    bool canPasteClip() const { return clipClipboard_.has_value(); }
    bool lastCopyWasClip() const { return lastCopyWasClip_ && clipClipboard_.has_value(); }
    int clipClipboardLane() const { return clipClipboard_ ? clipClipboard_->lane : 0; }
    void setClipMuted(const std::string& id, bool muted);
    void setClipGain(const std::string& id, double gain);  // linear, 0 ... 16 (+24 dB)
    // Gain that brings the clip's loudest sample to -1 dBFS (a quiet take made usable).
    void normalizeClip(const std::string& id);
    void moveClip(const std::string& id, double startS, int lane);
    void trimClip(const std::string& id, double startS, double endS);
    // Warp markers (app/warp.h): fix a take's timing by stretching parts of it. Each is one
    // undo step; the notes transcribed from the clip's lane follow.
    void addWarpMarker(const std::string& clipId, double atS);
    void moveWarpMarker(const std::string& clipId, int index, double toS);
    void removeWarpMarker(const std::string& clipId, int index);
    void clearWarp(const std::string& clipId);
    void cutLoopRange();  // removes the audio in the loop range from every lane
    // A recorded take at startS (Layer: a new lane; Overwrite: replaces lane 0 there).
    // analyze = re-analyse the take's range once it is mixed in.
    void addRecordedTake(const QString& path, double startS, TakeMode mode, bool analyze);
    // A take recorded in the timeline (gui/recorder.h), already in memory and saved at path:
    // a clip at startS on `lane`, replacing what the lane has there (a lane past the last
    // one is a new lane). analyze = transcribe that clip once it is mixed in. One undo step.
    // passS > 0: recorded round a loop of that length, one clip per pass (addLoopTakeClips);
    // the heard pass is the one transcribed.
    void addRecordedTake(std::shared_ptr<const AudioData> data, const QString& path, double startS, int lane,
                         bool analyze, double passS = 0.0);

    // ---- recording into the timeline (gui/recorder.h)
    Recorder* recorder() const { return recorder_.get(); }
    // The transport for a take at startS: the count-in clicks first, then on from startS
    // past the end of the song; hearSong = false keeps the recording and the tab silent.
    void beginRecordingPlayback(double startS, std::shared_ptr<const TrackBuffer> countIn, bool hearSong,
                                bool loop = false);
    void endRecordingPlayback(double returnToS);
    double transportPositionS() const;  // where the transport is (not latency-compensated)
    bool countingIn() const { return transport_->countingIn(); }
    int outputRate() const { return outRate_; }

    // ---- tuning & capo suggestion (computed in the background after an analysis)
    const std::optional<InstrumentGuess>& instrumentSuggestion() const { return suggestion_; }
    void applyInstrumentSuggestion();  // sets tuning + capo; re-analyses if the range got lower
    void dismissInstrumentSuggestion();

    // ---- playability (hard-to-play notes, judged on the visible tab as written)
    const NoteDifficulty* difficulty(const std::string& noteId) const;  // null when easy
    bool isHard(const std::string& noteId) const;
    bool highlightHard() const { return highlightHard_; }
    void setHighlightHard(bool on);
    std::vector<std::string> hardNotes() const;  // ids of the hard notes
    // ---- review: step through the notes worth a second look (doubtful or hard to play)
    static constexpr double kDoubtful = 0.7;  // combined confidence below this = doubtful
    std::vector<std::string> reviewNotes() const;  // visible, in time order
    // Selects the next (dir > 0) or previous note to review after the selected note (or
    // the playhead) and auditions it. False when there is none.
    bool reviewStep(int dir);
    // Plays the recording around the note, then the tab over the same stretch.
    void auditionNote(const std::string& noteId);
    void cancelAudition();
    // "\nHard to play: <reason>" for tooltips; empty for easy notes.
    QString difficultyText(const std::string& noteId) const;

    // ---- selection & clipboard
    const IdSet& selection() const { return selection_; }
    const std::string& primaryNote() const { return primary_; }
    const TabNote* primaryTabNote() const;
    void select(IdSet ids, std::string primary);
    void clearSelection();
    void copySelection();
    bool canPaste() const { return !clipboard_.empty(); }
    void paste(Tick at);

    // ---- loading: audio still being decoded, mixed or time-stretched. Play pressed meanwhile
    // waits and starts by itself once the audio is in (playPending()); the transport bar shows
    // a loading symbol on the play button for as long as audioLoading() holds.
    bool audioLoading() const;
    bool playPending() const { return playWhenReady_; }
    QString busyText() const { return busy_.empty() ? QString() : busy_.begin()->second; }

    // ---- playback
    void togglePlay();
    void play();
    void pause();
    void stop();
    void seek(double songS);
    double positionS() const { return positionS_; }
    // How often the tab track was replaced (a quick part or the whole); smoke tests time sound changes.
    int tabUpdates() const { return tabUpdates_; }
    bool tabRendering() const { return busy_.count("tab") > 0; }
    bool isPlaying() const;
    void setMode(PlaybackMode m);
    PlaybackMode mode() const { return mode_; }
    bool abHearingTab() const { return abTab_; }
    void setLoopRange(std::optional<std::pair<double, double>> r);
    const std::optional<std::pair<double, double>>& loopRange() const { return loop_; }
    void setLoopEnabled(bool on);
    bool loopEnabled() const { return loopEnabled_; }
    void setMetronome(bool on);
    bool metronome() const { return metronome_; }
    // Return to start (FL Studio): stopping with Space puts the playhead back where playback
    // started (or where it was last clicked while playing). On by default; kept in the settings.
    void setReturnToStart(bool on);
    bool returnToStart() const { return returnToStart_; }
    void setTrackGain(const std::string& track, float gain);
    float trackGain(const std::string& track) const;
    void setTrackMuted(const std::string& track, bool muted);
    bool trackMuted(const std::string& track) const;
    void setTrackSoloed(const std::string& track, bool soloed);
    bool trackSoloed(const std::string& track) const;
    // Focus (Alt+1/2/3): hear only this track (an exclusive solo). Focusing the focused track
    // again hears everything. Focusing the recording or the tab also makes sure the source
    // (Hear Original/Tab) does not silence it; focusing the metronome switches it on.
    void focusTrack(const std::string& track);
    bool trackFocused(const std::string& track) const;  // the only soloed track
    void toggleTrackMuted(const std::string& track);
    void resetMix();  // no mutes, no solos (Alt+0)
    // Level meter: the loudest sample the track put into the output since the last call (0 ... ~1).
    float takeTrackPeak(const std::string& track);
    // Numbered flags in the ruler (app/flags.h). addFlag puts one at timeS (the playhead when
    // omitted) and says its number in the status bar; playFromFlag jumps to flag `number`
    // (1 = bar 1) and plays from there (Shift+number), as if playback had started there.
    void addFlag(std::optional<double> timeS = std::nullopt);
    bool playFromFlag(int number);
    void setSpeed(double speed);
    double speed() const { return speed_; }
    void setVoice(int voiceIndex);
    int voice() const { return sound_.profile; }
    // The guitars for SoundSettings::profile: sampled ones first when the SoundFont is
    // installed (tools/fetch_soundfont.sh), then the built-in synth.
    QStringList voiceNames() const;
    // soundfonts/<file> next to the program (GeneralUser GS when no file is given).
    static QString soundFontPath(const std::string& file = kGeneralUserFont);
    // Guitar, tone and reverb for tab playback (saved as an application preference).
    // Re-renders the tab track shortly after the last change.
    void setSound(const SoundSettings& s);
    // Plays one note at once with the tab's guitar (the piano roll while drawing).
    void previewNote(int pitch, FretPosition position);
    // The Guitar sound panel's envelope display: one note (A3 on the third string, held
    // `heldS`) rendered with `s` on a worker thread (loads the SoundFont if needed). `done`
    // runs on the GUI thread with the dry mono samples and their rate, unless `context` is gone.
    void renderSoundPreview(const SoundSettings& s, double heldS, QObject* context,
                            std::function<void(std::vector<float>, int)> done);
    // Plays a dry mono preview at once, through the reverb of the current sound settings.
    void auditionPreview(const std::vector<float>& mono, int rate);
    const SoundSettings& sound() const { return sound_; }
    QString audioDeviceDescription() const;
    bool audioOutputOk() const { return output_.isOpen(); }
    double outputLatencyS() const { return output_.isOpen() ? output_.info().latencyS : 0.0; }

    // ---- export
    bool exportPdf(const QString& path, const PdfOptions& options, QString* error);
    bool exportMidi(const QString& path, QString* error);
    // A video of the tab playing (export/video_export.h), made in the background. The sound
    // is the recording, the tab as FretLogic plays it, or both (at the Mix volumes, normal
    // speed). progress(0 ... 1) and done(ok, message) run on the GUI thread unless `context`
    // is gone. One at a time.
    enum class VideoSound { Recording, Tab, Both };
    struct VideoRequest {
        QString path;
        VideoSound sound = VideoSound::Tab;
        int width = 1920, height = 1080;
        std::optional<std::pair<double, double>> range;  // song seconds; none = the whole song
    };
    void exportVideo(const VideoRequest& request, QObject* context, std::function<void(double)> progress,
                     std::function<void(bool, QString)> done);
    void cancelVideoExport() { videoCancel_ = true; }
    bool videoExportRunning() const { return videoRunning_; }

    // ---- autosave / recovery / recent files
    std::vector<RecoveryEntry> pendingRecoveries() const { return autosave_.pendingRecoveries(); }
    bool recover(const RecoveryEntry& entry, QString* error);
    void discardRecovery(const RecoveryEntry& entry) { AutosaveStore::remove(entry); }
    QStringList recentFiles() const;
    void markShutdownClean();  // removes this session's autosave

signals:
    void projectChanged();
    void selectionChanged();
    void audioChanged();
    void positionChanged(double songS);
    void playStateChanged(bool playing);
    void analysisStarted();
    void analysisProgress(double fraction);
    void analysisFinished(bool ok, const QString& message);
    void analysisAnimated();
    void busyChanged(const QString& what);  // empty = idle
    void status(const QString& message, int timeoutMs = 4000);
    void errorOccurred(const QString& title, const QString& message);
    void dirtyChanged(bool dirty);
    void fileChanged();
    void playbackSettingsChanged();
    void recentFilesChanged();
    void highlightChanged();
    void instrumentSuggestionChanged();
    void clipSelectionChanged();
    void clipboardChanged();
    // New audio was opened or imported (not a re-mix after an edit): the views fit it once.
    void audioLoaded();  // notes or a clip copied (Paste may now be enabled)

private:
    void resetSession(Project p, std::optional<std::filesystem::path> file);
    void afterChange(bool tabAudioChanged = true);
    void setAudioBuffers(std::shared_ptr<const WaveformPeaks> peaks, std::shared_ptr<const TrackBuffer> out);
    std::string audioKey() const;   // identifies the project's audio source
    void syncAudioWithProject();    // after undo/redo: load or drop audio to match the project
    void loadAudioAsync(const std::filesystem::path& path, std::vector<uint8_t> bytes, bool newImport, QString label);
    void scheduleTabRender();
    // Renders the whole tab track: first a few seconds from the playhead, laid into the current
    // track so the change is heard at once, then the rest. A sound change that only touches the
    // effects or the reverb reuses the dry guitar (`dry_`).
    void startTabRender();
    void renderTab(bool window);  // window = false: no quick part first (a preview did it)
    // Only the part from the playhead (while knobs move); one at a time, the newest settings win.
    void startTabPreview();
    void startStretch();
    void applyTrackStates();
    void pollPosition();
    void autosaveNow();
    void addRecentFile(const QString& path);
    void setBusy(const QString& key, bool on, const QString& text = {});
    double transportToSong(size_t frames) const;
    size_t songToTransport(double s) const;
    TempoMap playbackTempo() const;

    Project project_;
    EditHistory history_;
    IdSet velocityIds_;           // the notes of the current velocity-wheel gesture
    qint64 velocityLastMs_ = 0;
    int velocityGesture_ = 0;
    std::optional<std::filesystem::path> filePath_;
    bool audioMissing_ = false;
    std::vector<uint8_t> embeddedAudio_;  // bytes of the audio file when embedded

    std::shared_ptr<const WaveformPeaks> peaks_;        // the mix, mono at the file's rate (also used for analysis)
    // Clip sources ("" = main recording, else take id), decoded at their own rate.
    std::map<std::string, std::shared_ptr<const AudioData>> sources_;
    std::map<std::string, std::shared_ptr<const WaveformPeaks>> sourcePeaks_;
    std::set<std::string> loadingTakes_;
    std::string mixedSignature_;  // clips + loaded sources of the current mix
    uint64_t mixGeneration_ = 0;
    std::optional<std::pair<double, double>> analyzeAfterMix_;
    std::optional<AnalysisScope> analyzeScopeAfterMix_;  // a recorded take's clip
    bool recordingMutesSong_ = false;  // recording without playing along
    std::unique_ptr<Recorder> recorder_;
    std::string selectedClip_;
    int selectedLane_ = -1;  // picked in the lane gutter (without a clip)
    std::string mixSignature() const;
    void ensureTakeSources();
    void scheduleMix();
    // The clip sources converted to the output rate (at most 2 channels), so a clip edit
    // re-mixes by adding samples instead of resampling the whole mix again.
    std::map<std::string, std::shared_ptr<const AudioData>> outSources_;
    std::shared_ptr<const TrackBuffer> originalOut_;    // stereo at the output rate, speed 1
    std::string loadedAudioKey_;                        // audioKey() of the loaded buffers

    void startInstrumentSuggestion();
    std::optional<InstrumentGuess> suggestion_;
    uint64_t suggestionGeneration_ = 0;
    std::map<std::string, NoteDifficulty> difficulty_;  // notes with any difficulty > 0
    bool highlightHard_ = true;

    IdSet selection_;
    std::string primary_;
    std::vector<TabNote> clipboard_;
    std::optional<AudioClip> clipClipboard_;
    bool lastCopyWasClip_ = false;
    bool fitPending_ = false;  // the next audio buffers are new audio: emit audioLoaded()

    AudioOutput output_;
    std::unique_ptr<Transport> transport_;
    int outRate_ = 48000;
    PlaybackMode mode_ = PlaybackMode::Both;
    bool abTab_ = false;
    std::optional<std::pair<double, double>> loop_;
    bool loopEnabled_ = false;
    bool metronome_ = false;
    bool returnToStart_ = true;
    double playStartS_ = 0;  // where the current playback started (return to start)
    double speed_ = 1.0;
    SoundSettings sound_;
    QTimer soundDebounce_;
    std::vector<VoiceEntry> voices_;
    // The SoundFont of a sampled voice, loaded on its first use (nullptr when missing or
    // broken, then the synth plays). With load = false only one already loaded.
    std::shared_ptr<const SoundFont> fontFor(const VoiceEntry& entry, bool load = true);
    std::map<std::string, std::shared_ptr<const SoundFont>> soundFonts_;  // by file name
    std::set<std::string> soundFontsFailed_;
    std::mutex soundFontMutex_;
    struct TrackPrefs {
        float gain = 1.f;
        bool muted = false;
        bool soloed = false;
    };
    std::map<std::string, TrackPrefs> prefs_;
    double positionS_ = 0.0;
    size_t lastFrame_ = 0;
    bool wasPlaying_ = false;
    bool playWhenReady_ = false;  // Play was pressed while the audio was still loading
    int watchdogTicks_ = 0;       // the output device is checked about once a second
    void checkOutputDevice();
    void resetListening();        // a new session starts audible: no solo, no mute, hear both
    QTimer positionTimer_;

    QTimer renderDebounce_;
    uint64_t tabGeneration_ = 0;
    // The tab render inputs taken on the GUI thread: the song's performance notes and the voice.
    struct TabJob {
        std::vector<PerformanceNote> perf;
        Instrument inst;
        TempoMap tempo;
        SoundSettings sound;
        VoiceEntry entry;
        int rate = 0;
        uint64_t serial = 0;  // settingsSerial_ when it was taken
        std::shared_ptr<const std::vector<float>> dry;  // the dry guitar, when still valid
    };
    TabJob tabJob();
    // The dry guitar of the last full render and what it was rendered from.
    struct DryTab {
        std::vector<PerformanceNote> perf;
        int profile = -1;
        ToneSettings tone;
        int rate = 0;
        std::shared_ptr<const std::vector<float>> mono;
    };
    DryTab dry_;
    std::shared_ptr<const TrackBuffer> tabOut_;   // the tab track the transport has now
    uint64_t settingsSerial_ = 0;                 // +1 on every change of the notes or the sound
    uint64_t publishedSerial_ = 0;                // the settings of tabOut_
    bool publishedFull_ = false;                  // tabOut_ is a whole render (not a window)
    bool tabPreviewRunning_ = false, tabPreviewPending_ = false;
    QTimer tabPreviewThrottle_;
    std::shared_ptr<std::atomic<bool>> tabCancel_;
    void publishTab(std::shared_ptr<const TrackBuffer> tab, uint64_t serial, bool full);
    int tabUpdates_ = 0;
    std::atomic<unsigned> previewGen_{0};  // the newest piano-roll note preview (rendered on a worker)
    std::shared_ptr<std::atomic<bool>> stretchCancel_;
    uint64_t stretchGeneration_ = 0;
    uint64_t audioGeneration_ = 0;
    uint64_t sessionGeneration_ = 0;  // bumped by resetSession (drops stale take loads)
    uint64_t analyzeAfterLoad_ = 0;  // audio generation to analyse when loaded (0 = none)

    std::unique_ptr<BasicPitchModel> model_;
    std::unique_ptr<GuitarModel> guitarModel_;
    std::atomic<bool> analysisCancel_{false};
    bool analysisRunning_ = false;
    std::pair<double, double> analysisSpan_{0.0, 0.0};
    double analysisFraction_ = 0.0;
    QElapsedTimer analysisClock_;
    QTimer analysisAnim_;

    AutosaveStore autosave_;
    QTimer autosaveTimer_;
    QTimer auditionTimer_;
    int auditionStage_ = 0;
    double auditionFromS_ = 0.0, auditionLenS_ = 0.0, auditionNoteS_ = 0.0;
    PlaybackMode auditionMode_ = PlaybackMode::Original;
    bool auditionLoop_ = false;
    bool autosaveDirty_ = false;
    std::map<QString, QString> busy_;

    std::atomic<bool> videoCancel_{false};
    std::atomic<bool> videoRunning_{false};

    Workers workers_;  // last member: joined first on destruction
};

}  // namespace fl::ui
