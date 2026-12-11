#include "export/mp4_writer.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace fl {

#ifdef _WIN32

namespace {

template <class T>
void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

std::string hr(HRESULT h) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%08lX", static_cast<unsigned long>(h));
    return buf;
}

void check(HRESULT h, const char* what) {
    if (FAILED(h)) throw std::runtime_error(std::string(what) + " failed (" + hr(h) + ")");
}

constexpr LONGLONG kUnits = 10000000;  // Media Foundation time: 100 ns

}  // namespace

struct Mp4Writer::Impl {
    bool started = false;  // MFStartup done
    bool comInit = false;
    IMFSinkWriter* writer = nullptr;
    DWORD video = 0, audio = 0;
    ~Impl() {
        release(writer);
        if (started) MFShutdown();
        if (comInit) CoUninitialize();
    }
};

Mp4Writer::Mp4Writer() : d_(std::make_unique<Impl>()) {}
Mp4Writer::~Mp4Writer() = default;

void Mp4Writer::open(const std::filesystem::path& file, const Mp4Format& format) {
    f_ = format;
    f_.width &= ~1;
    f_.height &= ~1;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    d_->comInit = SUCCEEDED(co);
    check(MFStartup(MF_VERSION, MFSTARTUP_FULL), "Starting Media Foundation");
    d_->started = true;

    auto tryOpen = [&](bool hardware) -> HRESULT {
        release(d_->writer);
        IMFAttributes* attr = nullptr;
        HRESULT h = MFCreateAttributes(&attr, 2);
        if (SUCCEEDED(h)) attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware ? TRUE : FALSE);
        if (SUCCEEDED(h)) attr->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
        if (SUCCEEDED(h)) h = MFCreateSinkWriterFromURL(file.wstring().c_str(), nullptr, attr, &d_->writer);
        release(attr);
        // Video: H.264 out, RGB32 in (top row first: a positive stride).
        IMFMediaType* out = nullptr;
        IMFMediaType* in = nullptr;
        if (SUCCEEDED(h)) h = MFCreateMediaType(&out);
        if (SUCCEEDED(h)) h = out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(h)) h = out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        if (SUCCEEDED(h)) h = out->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(f_.videoKbps) * 1000);
        if (SUCCEEDED(h)) h = out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        if (SUCCEEDED(h)) h = MFSetAttributeSize(out, MF_MT_FRAME_SIZE, f_.width, f_.height);
        if (SUCCEEDED(h)) h = MFSetAttributeRatio(out, MF_MT_FRAME_RATE, f_.fps, 1);
        if (SUCCEEDED(h)) h = MFSetAttributeRatio(out, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        if (SUCCEEDED(h)) h = d_->writer->AddStream(out, &d_->video);
        if (SUCCEEDED(h)) h = MFCreateMediaType(&in);
        if (SUCCEEDED(h)) h = in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(h)) h = in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        if (SUCCEEDED(h)) h = in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        if (SUCCEEDED(h)) h = in->SetUINT32(MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(f_.width * 4));
        if (SUCCEEDED(h)) h = MFSetAttributeSize(in, MF_MT_FRAME_SIZE, f_.width, f_.height);
        if (SUCCEEDED(h)) h = MFSetAttributeRatio(in, MF_MT_FRAME_RATE, f_.fps, 1);
        if (SUCCEEDED(h)) h = MFSetAttributeRatio(in, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        if (SUCCEEDED(h)) h = d_->writer->SetInputMediaType(d_->video, in, nullptr);
        release(out);
        release(in);
        // Audio: AAC out (192 kbit/s), 16-bit PCM in.
        if (SUCCEEDED(h)) h = MFCreateMediaType(&out);
        if (SUCCEEDED(h)) h = out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        if (SUCCEEDED(h)) h = out->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
        if (SUCCEEDED(h)) h = out->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (SUCCEEDED(h)) h = out->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, static_cast<UINT32>(f_.sampleRate));
        if (SUCCEEDED(h)) h = out->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, static_cast<UINT32>(f_.channels));
        if (SUCCEEDED(h)) h = out->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
        if (SUCCEEDED(h)) h = d_->writer->AddStream(out, &d_->audio);
        if (SUCCEEDED(h)) h = MFCreateMediaType(&in);
        if (SUCCEEDED(h)) h = in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        if (SUCCEEDED(h)) h = in->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        if (SUCCEEDED(h)) h = in->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (SUCCEEDED(h)) h = in->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, static_cast<UINT32>(f_.sampleRate));
        if (SUCCEEDED(h)) h = in->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, static_cast<UINT32>(f_.channels));
        if (SUCCEEDED(h)) h = in->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, static_cast<UINT32>(2 * f_.channels));
        if (SUCCEEDED(h)) h = in->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, static_cast<UINT32>(2 * f_.channels * f_.sampleRate));
        if (SUCCEEDED(h)) h = d_->writer->SetInputMediaType(d_->audio, in, nullptr);
        release(out);
        release(in);
        if (SUCCEEDED(h)) h = d_->writer->BeginWriting();
        return h;
    };
    HRESULT h = tryOpen(f_.hardware);
    if (FAILED(h) && f_.hardware) h = tryOpen(false);  // some graphics drivers refuse: Windows' own encoder
    if (FAILED(h)) {
        release(d_->writer);
        std::error_code ec;
        std::filesystem::remove(file, ec);
        if (h == MF_E_TOPO_CODEC_NOT_FOUND || h == static_cast<HRESULT>(0xC00D5212))
            throw std::runtime_error("Windows has no H.264/AAC encoder here (Windows N editions need the Media Feature Pack)");
        check(h, "Setting up the video encoder");
    }
}

void Mp4Writer::writeFrame(const QImage& frame) {
    if (!d_->writer) throw std::runtime_error("The video file is not open");
    QImage img = frame.format() == QImage::Format_RGB32 && frame.width() == f_.width && frame.height() == f_.height
                     ? frame
                     : frame.scaled(f_.width, f_.height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_RGB32);
    const DWORD stride = static_cast<DWORD>(f_.width * 4), size = stride * static_cast<DWORD>(f_.height);
    IMFMediaBuffer* buffer = nullptr;
    IMFSample* sample = nullptr;
    HRESULT h = MFCreateMemoryBuffer(size, &buffer);
    BYTE* data = nullptr;
    if (SUCCEEDED(h)) h = buffer->Lock(&data, nullptr, nullptr);
    if (SUCCEEDED(h)) {
        for (int y = 0; y < f_.height; ++y) std::memcpy(data + static_cast<size_t>(y) * stride, img.constScanLine(y), stride);
        buffer->Unlock();
    }
    if (SUCCEEDED(h)) h = buffer->SetCurrentLength(size);
    if (SUCCEEDED(h)) h = MFCreateSample(&sample);
    if (SUCCEEDED(h)) h = sample->AddBuffer(buffer);
    if (SUCCEEDED(h)) h = sample->SetSampleTime(frames_ * kUnits / f_.fps);
    if (SUCCEEDED(h)) h = sample->SetSampleDuration(kUnits / f_.fps);
    if (SUCCEEDED(h)) h = d_->writer->WriteSample(d_->video, sample);
    release(sample);
    release(buffer);
    check(h, "Encoding a video frame");
    ++frames_;
}

void Mp4Writer::writeAudio(const int16_t* interleaved, size_t frames) {
    if (!d_->writer) throw std::runtime_error("The video file is not open");
    if (frames == 0) return;
    const DWORD size = static_cast<DWORD>(frames * static_cast<size_t>(f_.channels) * 2);
    IMFMediaBuffer* buffer = nullptr;
    IMFSample* sample = nullptr;
    HRESULT h = MFCreateMemoryBuffer(size, &buffer);
    BYTE* data = nullptr;
    if (SUCCEEDED(h)) h = buffer->Lock(&data, nullptr, nullptr);
    if (SUCCEEDED(h)) {
        std::memcpy(data, interleaved, size);
        buffer->Unlock();
    }
    if (SUCCEEDED(h)) h = buffer->SetCurrentLength(size);
    if (SUCCEEDED(h)) h = MFCreateSample(&sample);
    if (SUCCEEDED(h)) h = sample->AddBuffer(buffer);
    if (SUCCEEDED(h)) h = sample->SetSampleTime(audioFrames_ * kUnits / f_.sampleRate);
    if (SUCCEEDED(h)) h = sample->SetSampleDuration(static_cast<LONGLONG>(frames) * kUnits / f_.sampleRate);
    if (SUCCEEDED(h)) h = d_->writer->WriteSample(d_->audio, sample);
    release(sample);
    release(buffer);
    check(h, "Encoding the sound");
    audioFrames_ += static_cast<int64_t>(frames);
}

void Mp4Writer::finish() {
    if (!d_->writer) return;
    const HRESULT h = d_->writer->Finalize();
    release(d_->writer);
    check(h, "Finishing the video file");
}

#else  // not Windows

struct Mp4Writer::Impl {};
Mp4Writer::Mp4Writer() : d_(std::make_unique<Impl>()) {}
Mp4Writer::~Mp4Writer() = default;
void Mp4Writer::open(const std::filesystem::path&, const Mp4Format&) {
    throw std::runtime_error("Video export needs Windows (Media Foundation)");
}
void Mp4Writer::writeFrame(const QImage&) {}
void Mp4Writer::writeAudio(const int16_t*, size_t) {}
void Mp4Writer::finish() {}

#endif

}  // namespace fl
