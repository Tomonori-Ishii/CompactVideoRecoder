// Linux の保存先、空き容量、表示の設定。

#include <sys/statvfs.h>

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

double dpiScale() { return 1.0; }          // 論理 DPI 96 を前提（linux.md 2 章）
bool prefersLightTheme() { return true; }  // 既定はライト（linux.md 8 章）
bool reduceMotion() { return false; }      // 常に流す（linux.md 8 章）

std::vector<std::string> hwEncoderCandidates() { return {}; }   // 第 1 版は libx264 のみ

}  // namespace vr::platform
