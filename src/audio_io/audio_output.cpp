#include "audio_io/audio_output.h"

#include <atomic>
#include <cstring>

#include "miniaudio.h"

namespace fl {

std::string OutputDeviceInfo::describe() const {
    std::string s = name + " (" + backend + ", " + std::to_string(sampleRate) + " Hz";
    if (latencyS > 0) s += ", " + std::to_string(static_cast<int>(latencyS * 1000 + 0.5)) + " ms";
    return s + ")";
}

struct AudioOutput::Impl {
    ma_context context{};
    ma_device device{};
    bool contextOk = false;
    bool deviceOk = false;
    std::atomic<Transport*> transport{nullptr};

    static void callback(ma_device* dev, void* out, const void*, ma_uint32 frames) {
        auto* self = static_cast<Impl*>(dev->pUserData);
        Transport* t = self->transport.load(std::memory_order_acquire);
        if (t) {
            t->render(static_cast<float*>(out), frames);
        } else {
            std::memset(out, 0, frames * dev->playback.channels * sizeof(float));
        }
    }
};

AudioOutput::AudioOutput() : impl_(std::make_unique<Impl>()) {}

AudioOutput::~AudioOutput() { close(); }

bool AudioOutput::open() {
    close();
    ma_backend backends[] = {ma_backend_wasapi, ma_backend_dsound, ma_backend_winmm};
    if (ma_context_init(backends, 3, nullptr, &impl_->context) != MA_SUCCESS) {
        error_ = "No audio backend available";
        return false;
    }
    impl_->contextOk = true;
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format = ma_format_f32;
    cfg.playback.channels = 2;
    cfg.sampleRate = 0;  // device native rate
    cfg.performanceProfile = ma_performance_profile_low_latency;
    cfg.periodSizeInMilliseconds = 10;
    cfg.dataCallback = &Impl::callback;
    cfg.pUserData = impl_.get();
    if (ma_device_init(&impl_->context, &cfg, &impl_->device) != MA_SUCCESS) {
        error_ = "Could not open the default audio output device";
        close();
        return false;
    }
    impl_->deviceOk = true;
    info_.name = impl_->device.playback.name;
    info_.backend = ma_get_backend_name(impl_->context.backend);
    info_.sampleRate = static_cast<int>(impl_->device.sampleRate);
    const double periodFrames = impl_->device.playback.internalPeriodSizeInFrames;
    const double periods = impl_->device.playback.internalPeriods;
    info_.latencyS = periodFrames * periods / std::max(1u, impl_->device.playback.internalSampleRate);
    if (ma_device_start(&impl_->device) != MA_SUCCESS) {
        error_ = "Could not start audio output";
        close();
        return false;
    }
    error_.clear();
    return true;
}

void AudioOutput::close() {
    if (impl_->deviceOk) {
        ma_device_uninit(&impl_->device);
        impl_->deviceOk = false;
    }
    if (impl_->contextOk) {
        ma_context_uninit(&impl_->context);
        impl_->contextOk = false;
    }
}

bool AudioOutput::isOpen() const { return impl_->deviceOk; }

bool AudioOutput::ensureRunning() {
    if (!impl_->deviceOk) return false;
    if (ma_device_get_state(&impl_->device) == ma_device_state_started) return true;
    return ma_device_start(&impl_->device) == MA_SUCCESS;
}

void AudioOutput::setTransport(Transport* transport) { impl_->transport.store(transport, std::memory_order_release); }

double AudioOutput::audiblePositionS() const {
    Transport* t = impl_->transport.load();
    if (!t) return 0.0;
    long frames = static_cast<long>(t->position());
    if (t->playing()) frames -= static_cast<long>(info_.latencyS * t->sampleRate());
    return std::max(0L, frames) / static_cast<double>(t->sampleRate());
}

}  // namespace fl
