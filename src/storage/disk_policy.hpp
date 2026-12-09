#pragma once

#include <cstdint>

namespace vr {

// 録画の開始前: 空き容量が 6GB 以上であること（F-035、仮）。
bool canStartRecording(std::uint64_t freeBytes);

// 録画中: 空き < 中間データ + 0.5GB なら止める（F-035、仮）。
bool shouldStopForSpace(std::uint64_t freeBytes, std::uint64_t intermediateBytes);

// 停止時: 空き >= 中間データ + 0.2GB のときだけ mp4 を作る（F-035、仮）。
bool canMux(std::uint64_t freeBytes, std::uint64_t intermediateBytes);

}  // namespace vr
