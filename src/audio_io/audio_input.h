#pragma once
// Audio input (recording) with miniaudio: WASAPI on Windows, the same backends as
// the output. The capture callback appends mono samples to chunked storage; the GUI
// and the live transcriber read them from another thread.

#include <memory>
#include <string>
#include <vector>

namespace fl {

struct InputDeviceInfo {
    std::string name;
    bool isDefault = false;
};

// Which input channel to record. A guitar plugged into input 1 of an audio
// interface arrives on the left channel only.
enum class InputChannel { Mix, Left, Right };

class AudioInput {
public:
    AudioInput();
    ~AudioInput();
    AudioInput(const AudioInput&) = delete;
    AudioInput& operator=(const AudioInput&) = delete;

    // Capture devices; the default device first. Empty (with error()) when none.
    std::vector<InputDeviceInfo> devices();

    // Starts recording from devices()[index] (-1 = the system default) at the
    // device's native rate. Clears the previous recording. False + error() on failure.
    bool start(int deviceIndex = -1, InputChannel channel = InputChannel::Mix);
    // A stand-in device for tests and smoke checks: plays `mono` into the recording in real
    // time (10 ms blocks from a thread), as if it came from a microphone.
    bool startSimulated(std::vector<float> mono, int sampleRate);
    void stop();
    bool isRecording() const;
    const std::string& error() const { return error_; }
    int sampleRate() const;     // valid after start()
    double latencyS() const;    // the device's buffering (captured audio arrives this late)
    std::string deviceName() const;

    size_t frames() const;  // mono samples recorded so far
    // Appends samples [from, frames()) to out; returns the new end (pass it as `from` next time).
    size_t read(size_t from, std::vector<float>& out) const;
    // The whole recording (mono).
    std::vector<float> recording() const;
    // Peak level (0..1) since the last call; for a level meter.
    float takePeak();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::string error_;
};

}  // namespace fl
