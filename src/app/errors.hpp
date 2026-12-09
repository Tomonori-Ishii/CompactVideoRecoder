#pragma once

#include <cstddef>
#include <string>

namespace vr {

// 共通のエラー種別（docs2/design.md 第 13 章）。
enum class RecorderError {
    MicDenied,
    MicNotFound,
    NoMicDevices,
    MicBusy,
    CaptureDenied,
    CaptureFailed,
    DiskStart,
    DiskStopped,
    MuxFailed,
    WriteFailed,
    AudioOverflow,
    Other,
};

// 画面に出す文言（F-012、F-033 ほか）。detail は DiskStopped（場所）や Other（詳細）で使う。
std::string errorMessage(RecorderError error, const std::string& detail = {});

// UTF-8 の文字数で数え、maxChars を超えるときは末尾を "…" にする。
std::string truncateWithEllipsis(const std::string& utf8, std::size_t maxChars);

}  // namespace vr
