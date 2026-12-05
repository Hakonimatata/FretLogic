#include "core/paths.h"
#include "audio/audio_file.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>

#include "miniaudio.h"

namespace fl {

std::vector<float> AudioData::mono() const {
    const size_t n = frames();
    std::vector<float> out(n);
    if (channels == 1) return interleaved;
    for (size_t i = 0; i < n; ++i) {
        float s = 0.f;
        for (int c = 0; c < channels; ++c) s += interleaved[i * static_cast<size_t>(channels) + static_cast<size_t>(c)];
        out[i] = s / static_cast<float>(channels);
    }
    return out;
}

const std::vector<std::string>& supportedAudioExtensions() {
    static const std::vector<std::string> ext = {".wav", ".flac", ".mp3"};
    return ext;
}

bool isSupportedAudioFile(const std::filesystem::path& p) {
    std::string e = pathToUtf8(p.extension());
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto& all = supportedAudioExtensions();
    return std::find(all.begin(), all.end(), e) != all.end();
}

namespace {

AudioData readAll(ma_decoder& dec, const std::string& label) {
    AudioData out;
    out.channels = static_cast<int>(dec.outputChannels);
    out.sampleRate = static_cast<int>(dec.outputSampleRate);
    if (out.channels <= 0 || out.sampleRate <= 0) throw AudioError(label + ": unsupported audio format");
    ma_uint64 total = 0;
    if (ma_decoder_get_length_in_pcm_frames(&dec, &total) == MA_SUCCESS && total > 0)
        out.interleaved.reserve(static_cast<size_t>(total) * static_cast<size_t>(out.channels));
    std::vector<float> chunk(4096 * static_cast<size_t>(out.channels));
    for (;;) {
        ma_uint64 read = 0;
        const ma_result r = ma_decoder_read_pcm_frames(&dec, chunk.data(), 4096, &read);
        out.interleaved.insert(out.interleaved.end(), chunk.begin(),
                               chunk.begin() + static_cast<long>(read) * out.channels);
        if (r != MA_SUCCESS || read == 0) break;
    }
    if (out.interleaved.empty()) throw AudioError(label + " contains no audio");
    return out;
}

}  // namespace

AudioData loadAudioFile(const std::filesystem::path& path) {
    const std::string label = pathToUtf8(path.filename());
    if (!std::filesystem::exists(path)) throw AudioError("File not found: " + pathToUtf8(path));
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 0, 0);
    ma_decoder dec;
#ifdef _WIN32
    const ma_result r = ma_decoder_init_file_w(path.wstring().c_str(), &cfg, &dec);
#else
    const ma_result r = ma_decoder_init_file(path.string().c_str(), &cfg, &dec);
#endif
    if (r != MA_SUCCESS) throw AudioError("Could not read " + label + " (unsupported or damaged file)");
    try {
        AudioData d = readAll(dec, label);
        ma_decoder_uninit(&dec);
        return d;
    } catch (...) {
        ma_decoder_uninit(&dec);
        throw;
    }
}

AudioData decodeAudioMemory(const void* data, size_t size) {
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 0, 0);
    ma_decoder dec;
    if (ma_decoder_init_memory(data, size, &cfg, &dec) != MA_SUCCESS)
        throw AudioError("Embedded audio could not be decoded");
    try {
        AudioData d = readAll(dec, "Embedded audio");
        ma_decoder_uninit(&dec);
        return d;
    } catch (...) {
        ma_decoder_uninit(&dec);
        throw;
    }
}

void writeWav16(const std::filesystem::path& path, const std::vector<float>& interleaved, int channels,
                int sampleRate) {
    std::ofstream f(path, std::ios::binary);
    if (!f) throw AudioError("Cannot write " + pathToUtf8(path));
    const uint32_t dataBytes = static_cast<uint32_t>(interleaved.size() * 2);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4);
    u32(36 + dataBytes);
    f.write("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(static_cast<uint16_t>(channels));
    u32(static_cast<uint32_t>(sampleRate));
    u32(static_cast<uint32_t>(sampleRate * channels * 2));
    u16(static_cast<uint16_t>(channels * 2));
    u16(16);
    f.write("data", 4);
    u32(dataBytes);
    for (float s : interleaved) {
        const auto v = static_cast<int16_t>(std::lround(std::clamp(s, -1.f, 1.f) * 32767.f));
        f.write(reinterpret_cast<const char*>(&v), 2);
    }
    if (!f) throw AudioError("Failed writing " + pathToUtf8(path));
}

}  // namespace fl
