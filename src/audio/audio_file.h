#pragma once
// Audio file decoding (WAV, FLAC, MP3 via miniaudio) and WAV writing.

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace fl {

class AudioError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct AudioData {
    std::vector<float> interleaved;  // -1..1
    int channels = 0;
    int sampleRate = 0;

    size_t frames() const { return channels ? interleaved.size() / static_cast<size_t>(channels) : 0; }
    double durationS() const { return sampleRate ? static_cast<double>(frames()) / sampleRate : 0.0; }
    std::vector<float> mono() const;
};

const std::vector<std::string>& supportedAudioExtensions();  // lower case, with dot
bool isSupportedAudioFile(const std::filesystem::path& p);

AudioData loadAudioFile(const std::filesystem::path& path);  // throws AudioError
AudioData decodeAudioMemory(const void* data, size_t size);  // throws AudioError

// 16-bit PCM WAV. Throws AudioError on I/O failure.
void writeWav16(const std::filesystem::path& path, const std::vector<float>& interleaved, int channels,
                int sampleRate);

}  // namespace fl
