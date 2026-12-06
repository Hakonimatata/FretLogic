#include "audio_io/audio_input.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <mutex>
#include <thread>

#include "miniaudio.h"

namespace fl {

namespace {
constexpr size_t kChunk = 1 << 16;  // samples per storage chunk (~1.4 s at 48 kHz)
}

struct AudioInput::Impl {
    ma_context context{};
    ma_device device{};
    bool contextOk = false;
    bool deviceOk = false;
    InputChannel channel = InputChannel::Mix;
    int sampleRate = 0;  // kept after stop (ma_device_uninit clears the device)
    double latencyS = 0.0;
    std::string name;
    std::vector<ma_device_id> ids;  // from the last devices() call
    // The simulated device (startSimulated): a thread feeding samples in real time.
    std::thread simThread;
    std::atomic<bool> simRunning{false};

    mutable std::mutex mutex;
    std::vector<std::unique_ptr<float[]>> chunks;
    size_t frames = 0;
    std::atomic<float> peak{0.f};

    bool ensureContext() {
        if (contextOk) return true;
        ma_backend backends[] = {ma_backend_wasapi, ma_backend_dsound, ma_backend_winmm};
        contextOk = ma_context_init(backends, 3, nullptr, &context) == MA_SUCCESS;
        return contextOk;
    }

    void append(const float* in, ma_uint32 count, ma_uint32 channels) {
        float pk = 0.f;
        std::lock_guard lock(mutex);
        for (ma_uint32 i = 0; i < count; ++i) {
            const float* f = in + static_cast<size_t>(i) * channels;
            float v;
            if (channels == 1) v = f[0];
            else if (channel == InputChannel::Left) v = f[0];
            else if (channel == InputChannel::Right) v = f[1];
            else {
                v = 0.f;
                for (ma_uint32 c = 0; c < channels; ++c) v += f[c];
                v /= static_cast<float>(channels);
            }
            if (frames % kChunk == 0 && frames / kChunk == chunks.size())
                chunks.push_back(std::make_unique<float[]>(kChunk));
            chunks[frames / kChunk][frames % kChunk] = v;
            ++frames;
            pk = std::max(pk, std::abs(v));
        }
        float old = peak.load();
        while (pk > old && !peak.compare_exchange_weak(old, pk)) {
        }
    }

    static void callback(ma_device* dev, void*, const void* in, ma_uint32 count) {
        if (in) static_cast<Impl*>(dev->pUserData)->append(static_cast<const float*>(in), count, dev->capture.channels);
    }
};

AudioInput::AudioInput() : impl_(std::make_unique<Impl>()) {}

AudioInput::~AudioInput() {
    stop();
    if (impl_->contextOk) ma_context_uninit(&impl_->context);
}

std::vector<InputDeviceInfo> AudioInput::devices() {
    std::vector<InputDeviceInfo> out;
    impl_->ids.clear();
    if (!impl_->ensureContext()) {
        error_ = "No audio backend available";
        return out;
    }
    ma_device_info* capture = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(&impl_->context, nullptr, nullptr, &capture, &count) != MA_SUCCESS || count == 0) {
        error_ = "No recording device found";
        return out;
    }
    for (ma_uint32 i = 0; i < count; ++i) {
        out.push_back({capture[i].name, capture[i].isDefault != 0});
        impl_->ids.push_back(capture[i].id);
    }
    // Default device first.
    for (size_t i = 1; i < out.size(); ++i)
        if (out[i].isDefault) {
            std::rotate(out.begin(), out.begin() + static_cast<long>(i), out.begin() + static_cast<long>(i) + 1);
            std::rotate(impl_->ids.begin(), impl_->ids.begin() + static_cast<long>(i),
                        impl_->ids.begin() + static_cast<long>(i) + 1);
        }
    return out;
}

bool AudioInput::start(int deviceIndex, InputChannel channel) {
    stop();
    if (!impl_->ensureContext()) {
        error_ = "No audio backend available";
        return false;
    }
    {
        std::lock_guard lock(impl_->mutex);
        impl_->chunks.clear();
        impl_->frames = 0;
    }
    impl_->peak = 0.f;
    impl_->channel = channel;
    ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
    cfg.capture.format = ma_format_f32;
    cfg.capture.channels = 0;  // native: Left/Right pick from it
    if (deviceIndex >= 0 && static_cast<size_t>(deviceIndex) < impl_->ids.size())
        cfg.capture.pDeviceID = &impl_->ids[static_cast<size_t>(deviceIndex)];
    cfg.sampleRate = 0;  // native rate
    cfg.periodSizeInMilliseconds = 20;
    cfg.dataCallback = &Impl::callback;
    cfg.pUserData = impl_.get();
    if (ma_device_init(&impl_->context, &cfg, &impl_->device) != MA_SUCCESS) {
        error_ = "Could not open the recording device";
        return false;
    }
    impl_->deviceOk = true;
    impl_->sampleRate = static_cast<int>(impl_->device.sampleRate);
    impl_->name = impl_->device.capture.name;
    impl_->latencyS = static_cast<double>(impl_->device.capture.internalPeriodSizeInFrames) *
                      impl_->device.capture.internalPeriods / std::max(1u, impl_->device.capture.internalSampleRate);
    if (ma_device_start(&impl_->device) != MA_SUCCESS) {
        error_ = "Could not start recording";
        stop();
        return false;
    }
    error_.clear();
    return true;
}

bool AudioInput::startSimulated(std::vector<float> mono, int sampleRate) {
    stop();
    {
        std::lock_guard lock(impl_->mutex);
        impl_->chunks.clear();
        impl_->frames = 0;
    }
    impl_->peak = 0.f;
    impl_->channel = InputChannel::Mix;
    impl_->sampleRate = sampleRate;
    impl_->latencyS = 0.0;
    impl_->name = "Simulated input";
    impl_->simRunning = true;
    impl_->simThread = std::thread([this, mono = std::move(mono), sampleRate] {
        const size_t block = static_cast<size_t>(sampleRate / 100);
        const auto t0 = std::chrono::steady_clock::now();
        size_t pos = 0;
        while (impl_->simRunning) {
            // Everything due by now (real time), then wait for the next block.
            const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            const size_t due = static_cast<size_t>(elapsed * sampleRate);
            while (pos + block <= due) {
                float buf[4800];
                const size_t n = std::min(block, sizeof(buf) / sizeof(float));
                for (size_t i = 0; i < n; ++i) buf[i] = pos + i < mono.size() ? mono[pos + i] : 0.f;
                impl_->append(buf, static_cast<ma_uint32>(n), 1);
                pos += n;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
    error_.clear();
    return true;
}

void AudioInput::stop() {
    if (impl_->deviceOk) {
        ma_device_uninit(&impl_->device);  // stops the device and waits for the callback
        impl_->deviceOk = false;
    }
    if (impl_->simThread.joinable()) {
        impl_->simRunning = false;
        impl_->simThread.join();
    }
}

bool AudioInput::isRecording() const { return impl_->deviceOk || impl_->simRunning; }

double AudioInput::latencyS() const { return impl_->latencyS; }

int AudioInput::sampleRate() const { return impl_->sampleRate; }

std::string AudioInput::deviceName() const { return impl_->name; }

size_t AudioInput::frames() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->frames;
}

size_t AudioInput::read(size_t from, std::vector<float>& out) const {
    std::lock_guard lock(impl_->mutex);
    for (size_t i = from; i < impl_->frames; ++i) out.push_back(impl_->chunks[i / kChunk][i % kChunk]);
    return std::max(from, impl_->frames);
}

std::vector<float> AudioInput::recording() const {
    std::vector<float> out;
    read(0, out);
    return out;
}

float AudioInput::takePeak() { return impl_->peak.exchange(0.f); }

}  // namespace fl
