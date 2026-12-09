// Linux の保存先、空き容量、表示の設定。

#include <sys/resource.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <cstdlib>
#include <string>

#include "platform/platform.hpp"

namespace vr::platform {

namespace {

// HOME を読む。無ければ NotFound。
Result homeDir(std::filesystem::path& out) {
    const char* home = std::getenv("HOME");
    if (!home || !*home) return Result::NotFound;
    out = home;
    return Result::Ok;
}

}  // namespace

Result userDataDir(std::filesystem::path& out) {
    std::filesystem::path base;
    const char* xdg = std::getenv("XDG_DATA_HOME");
    if (xdg && *xdg) {
        base = xdg;
    } else {
        std::filesystem::path home;
        if (homeDir(home) != Result::Ok) return Result::NotFound;
        base = home / ".local" / "share";
    }
    out = base / "VideoRecoder";
    std::error_code ec;
    std::filesystem::create_directories(out, ec);
    return ec ? Result::Failed : Result::Ok;
}

Result downloadsDir(std::filesystem::path& out) {
    std::filesystem::path home;
    if (homeDir(home) != Result::Ok) return Result::NotFound;
    out = home / "Downloads";
    std::error_code ec;
    std::filesystem::create_directories(out, ec);
    return ec ? Result::Failed : Result::Ok;
}

void renameReplace(const std::filesystem::path& from, const std::filesystem::path& to,
                   std::error_code& ec) {
    std::filesystem::rename(from, to, ec);
}

Result freeBytes(const std::filesystem::path& path, std::uint64_t& out) {
    struct statvfs st {};
    if (statvfs(path.c_str(), &st) != 0) return Result::Failed;
    out = static_cast<std::uint64_t>(st.f_bavail) * static_cast<std::uint64_t>(st.f_frsize);
    return Result::Ok;
}

Result processCpuSeconds(double& out) {
    struct rusage ru {};
    if (getrusage(RUSAGE_SELF, &ru) != 0) return Result::Failed;
    out = static_cast<double>(ru.ru_utime.tv_sec) + static_cast<double>(ru.ru_utime.tv_usec) / 1e6 +
          static_cast<double>(ru.ru_stime.tv_sec) + static_cast<double>(ru.ru_stime.tv_usec) / 1e6;
    return Result::Ok;
}

int logicalCores() {
    const long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? static_cast<int>(n) : 1;
}

double dpiScale() { return 1.0; }          // 論理 DPI 96 を前提（linux.md 2 章）
bool isWaylandSession() {
    // Wayland は対象外（linux.md 1 章、O-5）。XDG_SESSION_TYPE か WAYLAND_DISPLAY で判定する
    const char* type = std::getenv("XDG_SESSION_TYPE");
    if (type && std::string(type) == "wayland") return true;
    const char* display = std::getenv("WAYLAND_DISPLAY");
    return display && *display;
}

bool prefersLightTheme() { return true; }  // ライト固定（linux.md 8 章。決定: 2026-12-10）
bool reduceMotion() { return false; }      // 常に流す（linux.md 8 章）

std::vector<std::string> hwEncoderCandidates() { return {}; }   // 第 1 版は libx264 のみ

}  // namespace vr::platform
