#pragma once
// An MP4 file with H.264 video and AAC audio, encoded by Windows' own Media Foundation (no
// extra library and no licence to ship: the encoders are part of Windows 8 and later; the
// "N" editions need the Media Feature Pack). Frames are RGB32 images, top row first; audio is
// interleaved 16-bit stereo at 44.1 or 48 kHz. Not thread-safe: one thread writes.

#include <QImage>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace fl {

struct Mp4Format {
    int width = 1920, height = 1080;  // even numbers
    int fps = 30;
    int videoKbps = 8000;
    int sampleRate = 48000;  // 44100 or 48000 (what the AAC encoder takes)
    int channels = 2;
    bool hardware = true;    // let Media Foundation use the graphics card's encoder if it has one
};

class Mp4Writer {
public:
    Mp4Writer();
    ~Mp4Writer();
    // Throws std::runtime_error with a readable reason when Windows cannot encode.
    void open(const std::filesystem::path& file, const Mp4Format& format);
    void writeFrame(const QImage& frame);                    // the next frame (any size: scaled)
    void writeAudio(const int16_t* interleaved, size_t frames);  // the next stretch of sound
    void finish();                                           // writes the file's index; then closed
    int64_t framesWritten() const { return frames_; }

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
    Mp4Format f_;
    int64_t frames_ = 0;
    int64_t audioFrames_ = 0;
};

}  // namespace fl
