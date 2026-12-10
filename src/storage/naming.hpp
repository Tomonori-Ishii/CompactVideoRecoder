#pragma once

#include <cstdint>
#include <ctime>
#include <string>

namespace vr {

// "YYYYMMDD_HHMMSS"（ローカル時刻の tm から）。
std::string formatTimestamp(const std::tm& t);

// "screen_YYYYMMDD_HHMMSS.mp4"（F-032）。
std::string screenFileName(const std::tm& t);

// "recording-YYYYMMDD_HHMMSS"（中間フォルダ。design.md 10.1）。
std::string recordingDirName(const std::tm& t);

// "seg-NNNN.bin"（1 から）。
std::string segmentFileName(std::uint32_t index);

// time_t をローカル時刻の tm に変換する（スレッドセーフ）。
std::tm localTime(std::time_t t);

}  // namespace vr
