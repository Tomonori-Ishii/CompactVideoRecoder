#include "audio/capture.hpp"

#include <cstring>

#include "miniaudio.h"

namespace vr::audio {

struct AudioCapture::Impl {
    ma_device device{};
    bool initialized = false;
    SampleRing* dest = nullptr;

    ~Impl() {
        if (initialized) ma_device_uninit(&device);
    }
};

namespace {

void onData(ma_device* device, void*, const void* input, ma_uint32 frameCount) {
    auto* impl = static_cast<AudioCapture::Impl*>(device->pUserData);
    if (impl && impl->dest && input) {
        impl->dest->push(static_cast<const float*>(input), frameCount);
    }
}

}  // namespace

AudioCapture::AudioCapture(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
AudioCapture::~AudioCapture() { stop(); }

std::unique_ptr<AudioCapture> AudioCapture::open(const std::string& deviceId, int sampleRate, SampleRing& dest,
                                                 int& native) {
    auto impl = std::make_unique<Impl>();
    impl->dest = &dest;

    ma_device_config cfg = ma_device_config_init(ma_device_type_capture);
    cfg.capture.format = ma_format_f32;
    cfg.capture.channels = 1;
    cfg.sampleRate = static_cast<ma_uint32>(sampleRate);
    cfg.dataCallback = onData;
    cfg.pUserData = impl.get();

    ma_device_id id{};
#if defined(__linux__)
    if (!deviceId.empty()) {
        std::strncpy(id.pulse, deviceId.c_str(), sizeof(id.pulse) - 1);
        cfg.capture.pDeviceID = &id;
    }
#else
    (void)deviceId;   // Windows（WASAPI）の ID は、その実装で扱う
#endif

    native = static_cast<int>(ma_device_init(nullptr, &cfg, &impl->device));
    if (native != MA_SUCCESS) return nullptr;
    impl->initialized = true;
    return std::unique_ptr<AudioCapture>(new AudioCapture(std::move(impl)));
}

bool AudioCapture::start() {
    return ma_device_start(&impl_->device) == MA_SUCCESS;
}

void AudioCapture::stop() {
    if (impl_ && impl_->initialized) ma_device_stop(&impl_->device);
}

}  // namespace vr::audio
