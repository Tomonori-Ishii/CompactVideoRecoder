// Linux の OS 層を実機で確認する（DISPLAY と PulseAudio が必要）。
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "platform/platform.hpp"

int main() {
    using namespace vr::platform;

    DisplayInfo info;
    auto capture = createScreenCapture();
    const Result opened = capture->open(info);
    std::printf("open: %s (%dx%d, dpi %.2f)\n", opened == Result::Ok ? "ok" : "failed",
                info.widthPx, info.heightPx, info.dpiScale);
    if (opened == Result::Ok) {
        std::vector<std::uint8_t> frame(static_cast<std::size_t>(info.widthPx) * info.heightPx * 4);
        const auto t0 = std::chrono::steady_clock::now();
        const Result grabbed = capture->grab(frame.data(), frame.size(), info.widthPx, info.heightPx);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
        double sum = 0;
        for (std::size_t i = 0; i < frame.size(); i += 4) sum += frame[i] + frame[i + 1] + frame[i + 2];
        std::printf("grab: %s in %lld ms, mean BGR %.1f\n", grabbed == Result::Ok ? "ok" : "failed",
                    static_cast<long long>(ms), sum / (frame.size() / 4 * 3.0));
    }

    for (const auto& d : listInputDevices()) {
        std::printf("input: id=%s name=%s\n", d.id.c_str(), d.name.c_str());
    }
    LoopbackTarget loop{};
    const Result lb = findLoopbackTarget(loop);
    std::printf("loopback: %s %s\n", lb == Result::Ok ? "ok" : "not found", loop.deviceId.c_str());

    std::filesystem::path data;
    std::filesystem::path downloads;
    std::uint64_t free = 0;
    std::printf("userData: %s\n", userDataDir(data) == Result::Ok ? data.c_str() : "(none)");
    std::printf("downloads: %s\n", downloadsDir(downloads) == Result::Ok ? downloads.c_str() : "(none)");
    std::printf("free: %s\n", freeBytes(data, free) == Result::Ok ? std::to_string(free).c_str() : "(none)");
    return 0;
}
