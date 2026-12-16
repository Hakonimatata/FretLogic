#include "playback/transport.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace fl {

Transport::Transport(int sampleRate, int channels) : sampleRate_(sampleRate), channels_(channels) {}

void Transport::setTrack(const std::string& name, std::shared_ptr<const TrackBuffer> buffer) {
    std::lock_guard lock(mutex_);
    tracks_[name].buffer = std::move(buffer);
}

void Transport::removeTrack(const std::string& name) {
    std::lock_guard lock(mutex_);
    // Only the audio goes: the gain, mute and solo stay, so a track that comes back (the next
    // recording, a re-rendered tab) is heard as the mixer says.
    if (auto it = tracks_.find(name); it != tracks_.end()) it->second.buffer.reset();
}

bool Transport::hasTrack(const std::string& name) const {
    std::lock_guard lock(mutex_);
    auto it = tracks_.find(name);
    return it != tracks_.end() && it->second.buffer;
}

std::optional<TrackState> Transport::track(const std::string& name) const {
    std::lock_guard lock(mutex_);
    auto it = tracks_.find(name);
    if (it == tracks_.end()) return std::nullopt;
    return it->second;
}

void Transport::setGain(const std::string& name, float gain) {
    std::lock_guard lock(mutex_);
    tracks_[name].gain = std::max(0.f, gain);
}

void Transport::setMuted(const std::string& name, bool muted) {
    std::lock_guard lock(mutex_);
    tracks_[name].muted = muted;
}

void Transport::setSoloed(const std::string& name, bool soloed) {
    std::lock_guard lock(mutex_);
    tracks_[name].soloed = soloed;
}

size_t Transport::lengthLocked() const {
    if (lengthOverride_) return *lengthOverride_;
    size_t n = 0;
    for (const auto& [name, t] : tracks_)
        if (t.buffer && name != track::kMetronome) n = std::max(n, t.buffer->frames());
    return n;
}

size_t Transport::lengthFrames() const {
    std::lock_guard lock(mutex_);
    return lengthLocked();
}

void Transport::setLengthOverride(std::optional<size_t> frames) {
    std::lock_guard lock(mutex_);
    lengthOverride_ = frames;
}

bool Transport::playing() const {
    std::lock_guard lock(mutex_);
    return playing_;
}

size_t Transport::position() const {
    std::lock_guard lock(mutex_);
    return position_;
}

void Transport::play() {
    std::lock_guard lock(mutex_);
    const size_t length = lengthLocked();
    if (length == 0) return;
    if (position_ >= length) position_ = 0;
    if (loopEnabled_ && loop_ && (position_ < loop_->first || position_ >= loop_->second)) position_ = loop_->first;
    playing_ = true;
}

void Transport::playWithCountIn(std::shared_ptr<const TrackBuffer> clicks) {
    std::lock_guard lock(mutex_);
    // Unlike play(), an empty project may count in and run (a first recording): the length
    // then follows the position (render keeps going while counting or recording).
    if (loopEnabled_ && loop_ && (position_ < loop_->first || position_ >= loop_->second)) position_ = loop_->first;
    countIn_ = clicks && clicks->frames() > 0 ? std::move(clicks) : nullptr;
    countInPos_ = 0;
    playing_ = true;
}

bool Transport::countingIn() const {
    std::lock_guard lock(mutex_);
    return playing_ && countIn_ != nullptr;
}

void Transport::setFreeRun(bool on, bool keepLoop) {
    std::lock_guard lock(mutex_);
    freeRun_ = on;
    freeLoop_ = on && keepLoop;
}

void Transport::pause() {
    std::lock_guard lock(mutex_);
    playing_ = false;
    countIn_.reset();
}

void Transport::stop() {
    std::lock_guard lock(mutex_);
    playing_ = false;
    countIn_.reset();
    position_ = (loopEnabled_ && loop_) ? loop_->first : 0;
}

void Transport::seek(long frame) {
    std::lock_guard lock(mutex_);
    position_ = freeRun_ ? static_cast<size_t>(std::max(frame, 0L))
                         : static_cast<size_t>(std::clamp(frame, 0L, static_cast<long>(lengthLocked())));
}

void Transport::setLoop(size_t start, size_t end) {
    std::lock_guard lock(mutex_);
    if (end <= start) loop_.reset();
    else loop_ = std::make_pair(start, end);
}

void Transport::clearLoop() {
    std::lock_guard lock(mutex_);
    loop_.reset();
}

std::optional<std::pair<size_t, size_t>> Transport::loop() const {
    std::lock_guard lock(mutex_);
    return loop_;
}

bool Transport::loopEnabled() const {
    std::lock_guard lock(mutex_);
    return loopEnabled_;
}

void Transport::setLoopEnabled(bool enabled) {
    std::lock_guard lock(mutex_);
    loopEnabled_ = enabled;
}

namespace {

void mixInto(float* out, size_t frames, int outChannels, const std::vector<const TrackState*>& tracks, size_t pos) {
    bool anySolo = false;
    for (const TrackState* t : tracks) anySolo |= t->soloed;
    for (const TrackState* t : tracks) {
        if (!t->buffer || t->muted || (anySolo && !t->soloed) || t->gain == 0.f) continue;
        const TrackBuffer& b = *t->buffer;
        const size_t tf = b.frames();
        if (pos >= tf) continue;
        const size_t m = std::min(frames, tf - pos);
        const float g = t->gain;
        const float* src = b.samples.data() + pos * static_cast<size_t>(b.channels);
        float peak = t->peak;
        for (size_t i = 0; i < m; ++i)
            for (int c = 0; c < outChannels; ++c) {
                const int sc = b.channels == 1 ? 0 : std::min(c, b.channels - 1);
                const float v = g * src[i * static_cast<size_t>(b.channels) + static_cast<size_t>(sc)];
                out[i * static_cast<size_t>(outChannels) + static_cast<size_t>(c)] += v;
                peak = std::max(peak, std::abs(v));
            }
        t->peak = peak;
    }
}

}  // namespace

float Transport::takePeak(const std::string& name) {
    std::lock_guard lock(mutex_);
    const auto it = tracks_.find(name);
    if (it == tracks_.end()) return 0.f;
    const float p = it->second.peak;
    it->second.peak = 0.f;
    return p;
}

void Transport::playPreview(std::shared_ptr<const TrackBuffer> buffer, float gain) {
    std::lock_guard lock(mutex_);
    preview_ = std::move(buffer);
    previewPos_ = 0;
    previewGain_ = gain;
}

void Transport::render(float* out, size_t frames) {
    std::memset(out, 0, frames * static_cast<size_t>(channels_) * sizeof(float));
    std::lock_guard lock(mutex_);
    if (preview_) {
        const TrackBuffer& b = *preview_;
        const size_t n = std::min(frames, b.frames() - std::min(b.frames(), previewPos_));
        for (size_t i = 0; i < n; ++i)
            for (int c = 0; c < channels_; ++c) {
                const int src = b.channels == 1 ? 0 : std::min(c, b.channels - 1);
                out[i * static_cast<size_t>(channels_) + static_cast<size_t>(c)] +=
                    previewGain_ * b.samples[(previewPos_ + i) * static_cast<size_t>(b.channels) + static_cast<size_t>(src)];
            }
        previewPos_ += n;
        if (previewPos_ >= b.frames()) preview_.reset();
    }
    if (!playing_) return;
    size_t written = 0;
    if (countIn_) {
        // The count-in clicks first; the song position waits until they are done, then
        // starts within this same buffer (sample accurate).
        const TrackBuffer& b = *countIn_;
        const size_t n = std::min(frames, b.frames() - std::min(b.frames(), countInPos_));
        for (size_t i = 0; i < n; ++i)
            for (int c = 0; c < channels_; ++c) {
                const int src = b.channels == 1 ? 0 : std::min(c, b.channels - 1);
                out[i * static_cast<size_t>(channels_) + static_cast<size_t>(c)] +=
                    b.samples[(countInPos_ + i) * static_cast<size_t>(b.channels) + static_cast<size_t>(src)];
            }
        countInPos_ += n;
        written = n;
        if (countInPos_ >= b.frames()) countIn_.reset();
        if (written >= frames) return;
    }
    std::vector<const TrackState*> active;
    active.reserve(tracks_.size());
    for (const auto& [name, t] : tracks_) active.push_back(&t);
    // Free run (recording): the position keeps going past the end of the material.
    const size_t length = freeRun_ ? std::numeric_limits<size_t>::max() / 4 : lengthLocked();
    const auto loop = loopEnabled_ && (!freeRun_ || freeLoop_) ? loop_ : std::nullopt;
    size_t pos = position_;
    while (written < frames) {
        const size_t segEnd = (loop && pos >= loop->first && pos < loop->second) ? loop->second : length;
        if (segEnd <= pos) {
            if (loop && pos == loop->second) {
                pos = loop->first;
                continue;
            }
            playing_ = false;
            break;
        }
        const size_t count = std::min(frames - written, segEnd - pos);
        mixInto(out + written * static_cast<size_t>(channels_), count, channels_, active, pos);
        pos += count;
        written += count;
        if (loop && pos == loop->second) pos = loop->first;
    }
    position_ = pos;
}

}  // namespace fl
