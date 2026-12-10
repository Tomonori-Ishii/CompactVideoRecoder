#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "harness.hpp"
#include "miniaudio.h"
#include "platform/platform.hpp"

// 環境に依存しない確認だけを置く（画面・音声サーバーは使わない）。

TEST_CASE("Linux: 保存先は XDG_DATA_HOME を使う") {
    const auto dir = std::filesystem::temp_directory_path() / "vr_test_xdg";
    std::filesystem::remove_all(dir);
    setenv("XDG_DATA_HOME", dir.c_str(), 1);

    std::filesystem::path data;
    CHECK(vr::platform::userDataDir(data) == vr::platform::Result::Ok);
    CHECK_EQ(data, dir / "VideoRecoder");
    CHECK(std::filesystem::is_directory(data));

    unsetenv("XDG_DATA_HOME");
    std::filesystem::remove_all(dir);
}

TEST_CASE("Linux: 空き容量を取得できる") {
    std::uint64_t free = 0;
    CHECK(vr::platform::freeBytes(std::filesystem::temp_directory_path(), free) == vr::platform::Result::Ok);
    CHECK(free > 0);
    CHECK(vr::platform::freeBytes("/path/that/does/not/exist", free) == vr::platform::Result::Failed);
}

TEST_CASE("Linux: 原子的な置き換えの名前変更（.partial → .mp4）") {
    const auto dir = std::filesystem::temp_directory_path() / "vr_test_rename";
    std::filesystem::create_directories(dir);
    const auto partial = dir / "screen.mp4.partial";
    const auto mp4 = dir / "screen.mp4";
    { std::ofstream(partial) << "a"; }
    { std::ofstream(mp4) << "old"; }

    std::error_code ec;
    vr::platform::renameReplace(partial, mp4, ec);
    CHECK(!ec);
    CHECK(!std::filesystem::exists(partial));
    CHECK_EQ(std::filesystem::file_size(mp4), std::uintmax_t{1});
    std::filesystem::remove_all(dir);
}

TEST_CASE("Linux: miniaudio のエラーを共通の種別に変換する") {
    CHECK(vr::platform::errorFromNative(MA_ACCESS_DENIED) == vr::RecorderError::MicDenied);
    CHECK(vr::platform::errorFromNative(MA_NO_DEVICE) == vr::RecorderError::MicNotFound);
    CHECK(vr::platform::errorFromNative(MA_BUSY) == vr::RecorderError::MicBusy);
    CHECK(vr::platform::errorFromNative(MA_ERROR) == vr::RecorderError::Other);
}

TEST_CASE("Linux: 第 1 版は HW 符号化の候補を持たない") {
    CHECK(vr::platform::hwEncoderCandidates().empty());
    CHECK(!vr::platform::reduceMotion());
    CHECK(vr::platform::prefersLightTheme());
}
