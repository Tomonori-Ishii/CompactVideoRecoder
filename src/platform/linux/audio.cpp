// Linux の音声デバイス（PulseAudio / PipeWire の互換層を miniaudio 経由で使う）。
// ID は PulseAudio のデバイス名（ma_device_id.pulse）。

#include <cstdio>
#include <string>
#include <vector>

#include "miniaudio.h"
#include "platform/platform.hpp"

namespace vr::platform {

namespace {

// miniaudio のコンテキストを作って、確実に後始末する。
class AudioContext {
public:
    AudioContext() { ok_ = ma_context_init(nullptr, 0, nullptr, &ctx_) == MA_SUCCESS; }
    ~AudioContext() {
        if (ok_) ma_context_uninit(&ctx_);
    }
    bool ok() const { return ok_; }

    bool captureDevices(std::vector<ma_device_info>& out) {
        ma_device_info* playback = nullptr;
        ma_uint32 playbackCount = 0;
        ma_device_info* capture = nullptr;
        ma_uint32 captureCount = 0;
        if (ma_context_get_devices(&ctx_, &playback, &playbackCount, &capture, &captureCount) != MA_SUCCESS) {
            return false;
        }
        out.assign(capture, capture + captureCount);
        return true;
    }

private:
    ma_context ctx_{};
    bool ok_ = false;
};

bool endsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

}  // namespace

std::vector<InputDevice> listInputDevices() {
    std::vector<InputDevice> out;
    AudioContext ctx;
    if (!ctx.ok()) return out;
    std::vector<ma_device_info> devices;
    if (!ctx.captureDevices(devices)) return out;
    for (const auto& d : devices) {
        const std::string id = d.id.pulse;
        if (id.empty() || endsWith(id, ".monitor")) continue;   // モニターはマイクではない
        out.push_back({id, d.name});
    }
    return out;
}

Result defaultSinkName(std::string& out) {
    // 既定の出力先（sink）の名前を pactl で問い合わせる（O-4）
    FILE* pipe = popen("pactl get-default-sink 2>/dev/null", "r");
    if (!pipe) return Result::Failed;
    char buf[512] = {};
    const bool got = std::fgets(buf, sizeof buf, pipe) != nullptr;
    pclose(pipe);
    out = got ? trim(buf) : std::string();
    return out.empty() ? Result::NotFound : Result::Ok;
}

Result findLoopbackTarget(LoopbackTarget& out) {
    // 既定の出力先のモニター入力を使う（O-4）
    std::string sink;
    if (defaultSinkName(sink) != Result::Ok) return Result::NotFound;

    const std::string monitor = sink + ".monitor";
    AudioContext ctx;
    if (!ctx.ok()) return Result::Failed;
    std::vector<ma_device_info> devices;
    if (!ctx.captureDevices(devices)) return Result::Failed;
    for (const auto& d : devices) {
        if (monitor == d.id.pulse) {
            out = LoopbackTarget{monitor, false};
            return Result::Ok;
        }
    }
    return Result::NotFound;
}

RecorderError errorFromNative(int nativeCode) {
    switch (static_cast<ma_result>(nativeCode)) {
        case MA_ACCESS_DENIED:
            return RecorderError::MicDenied;
        case MA_NO_DEVICE:
            return RecorderError::MicNotFound;
        case MA_BUSY:
        case MA_DEVICE_NOT_STARTED:
            return RecorderError::MicBusy;
        default:
            return RecorderError::Other;
    }
}

}  // namespace vr::platform
