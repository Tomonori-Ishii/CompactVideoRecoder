#pragma once

#include <cstdint>

// 定数（docs2/design.md 第 14 章）。
namespace vr::config {

inline constexpr int kVideoWidth = 1920;
inline constexpr int kVideoHeight = 1080;
inline constexpr int kVideoFps = 10;
inline constexpr int kVideoBitrate = 3000000;

inline constexpr int kAudioRate = 48000;
inline constexpr int kAudioChannels = 1;
inline constexpr int kAudioBitrate = 128000;
inline constexpr int kOpusFrameSamples = 960;

inline constexpr int kTickRate = 40;                  // 時間の単位（1/40 秒）。10・8・5fps を整数で表せる
inline constexpr int kSegmentTicks = 180 * kTickRate;   // 3 分
inline constexpr int kIdrIntervalTicks = 3 * kTickRate;  // 3 秒ごとに I フレーム（同一フレームが続いても）
inline constexpr int kMaxRecordingSeconds = 7200;    // 2 時間

inline constexpr int kDiskCheckIntervalS = 10;

// 音量表示の更新間隔（秒）。音声は 20 ms ごとに計測し、画面は 0.1 秒ごとに読む。
inline constexpr double kMeterIntervalS = 0.1;

inline constexpr std::uint64_t kGiB = 1024ull * 1024ull * 1024ull;
inline constexpr std::uint64_t kDiskStartMinBytes = 6 * kGiB;
inline constexpr std::uint64_t kDiskStopMarginBytes = kGiB / 2;   // 0.5 GB
inline constexpr std::uint64_t kDiskMuxMarginBytes = kGiB / 5;    // 0.2 GB 相当

inline constexpr int kWindowWidth = 234;   // 論理ピクセル（292 から約 20% 狭めた）
inline constexpr int kWindowHeight = 80;

}  // namespace vr::config
