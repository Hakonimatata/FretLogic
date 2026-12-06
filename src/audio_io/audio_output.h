#pragma once
// Audio output device (miniaudio; WASAPI on Windows). The callback only asks the
// Transport for the next mixed block.

#include <memory>
#include <string>

#include "playback/transport.h"

namespace fl {

struct OutputDeviceInfo {
    std::string name;
    std::string backend;
    int sampleRate = 0;
    double latencyS = 0.0;
    std::string describe() const;
};

class AudioOutput {
public:
    AudioOutput();
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    // Opens the default output device at its native rate. Returns false and sets
    // error() on failure; the application keeps working without playback.
    bool open();
    void close();
    bool isOpen() const;
    // Watchdog: true while the device runs. A device Windows stopped (driver reset, another
    // app took it, the output was switched) is started again; false when that fails too, then
    // open() it again.
    bool ensureRunning();
    const OutputDeviceInfo& info() const { return info_; }
    const std::string& error() const { return error_; }
    int sampleRate() const { return info_.sampleRate; }

    void setTransport(Transport* transport);  // may be null
    // Transport position compensated for output latency (what is heard now).
    double audiblePositionS() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    OutputDeviceInfo info_;
    std::string error_;
};

}  // namespace fl
