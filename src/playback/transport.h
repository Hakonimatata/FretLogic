#pragma once
// Transport and mixer: state shared by the GUI thread and the audio callback.
//
// The audio callback only mixes pre-rendered buffers. Buffers are immutable and
// shared via shared_ptr, so replacing a track (e.g. after a tab edit) never
// touches memory the callback is reading. The lock is held for microseconds.

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace fl {

namespace track {
inline const std::string kOriginal = "original";
inline const std::string kTab = "tab";
inline const std::string kMetronome = "metronome";
}  // namespace track

struct TrackBuffer {
    std::vector<float> samples;  // interleaved
    int channels = 1;            // 1 or 2
    size_t frames() const { return channels ? samples.size() / static_cast<size_t>(channels) : 0; }
};

struct TrackState {
    std::shared_ptr<const TrackBuffer> buffer;
    float gain = 1.f;
    bool muted = false;
    bool soloed = false;
    // Loudest sample this track put into the mix (after gain) since the last takePeak().
    mutable float peak = 0.f;
};

class Transport {
public:
    explicit Transport(int sampleRate, int channels = 2);

    int sampleRate() const { return sampleRate_; }
    int channels() const { return channels_; }

    void setTrack(const std::string& name, std::shared_ptr<const TrackBuffer> buffer);
    void removeTrack(const std::string& name);
    bool hasTrack(const std::string& name) const;
    std::optional<TrackState> track(const std::string& name) const;
    void setGain(const std::string& name, float gain);
    void setMuted(const std::string& name, bool muted);
    void setSoloed(const std::string& name, bool soloed);
    // Level meter: the loudest sample the track put into the mix since the last call, then
    // reset (0 while stopped, muted or not heard because another track is soloed).
    float takePeak(const std::string& name);

    // Length of the material (longest track, or an explicit override).
    size_t lengthFrames() const;
    void setLengthOverride(std::optional<size_t> frames);

    bool playing() const;
    size_t position() const;
    void play();
    // Plays `clicks` first (a count-in) with the position held, then runs on from it. Also
    // starts when there is no material yet (the first take of an empty project).
    void playWithCountIn(std::shared_ptr<const TrackBuffer> clicks);
    bool countingIn() const;
    // Recording: the position runs on past the end of the material and ignores the loop,
    // unless keepLoop (a take recorded over a loop, one pass after the other).
    void setFreeRun(bool on, bool keepLoop = false);
    void pause();
    void stop();  // stop and return to loop start (if looping) or the beginning
    void seek(long frame);

    void setLoop(size_t start, size_t end);
    void clearLoop();
    std::optional<std::pair<size_t, size_t>> loop() const;
    bool loopEnabled() const;
    void setLoopEnabled(bool enabled);

    // A short sound heard at once, whether the transport plays or not (a note being drawn
    // in the piano roll). A new preview replaces the one still sounding.
    void playPreview(std::shared_ptr<const TrackBuffer> buffer, float gain = 1.f);

    // Audio thread: fill `frames` interleaved frames of `channels()` channels.
    void render(float* out, size_t frames);

private:
    size_t lengthLocked() const;
    int sampleRate_;
    int channels_;
    mutable std::mutex mutex_;
    std::map<std::string, TrackState> tracks_;
    size_t position_ = 0;
    bool playing_ = false;
    std::optional<std::pair<size_t, size_t>> loop_;
    bool loopEnabled_ = false;
    std::shared_ptr<const TrackBuffer> preview_;
    size_t previewPos_ = 0;
    float previewGain_ = 1.f;
    std::optional<size_t> lengthOverride_;
    std::shared_ptr<const TrackBuffer> countIn_;
    size_t countInPos_ = 0;
    bool freeRun_ = false;
    bool freeLoop_ = false;
};

}  // namespace fl
