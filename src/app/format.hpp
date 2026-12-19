#pragma once

#include <cstdint>
#include <string>

namespace vr {

// 経過時間（ミリ秒）を "h:mm:ss.t" にする（F-007）。
std::string formatElapsedMs(std::int64_t ms);

// RMS から dB を求める。下限は -60.0（F-008）。
double dbFromRms(double rms);

// dB からバーの割合（0〜100）を求める。
double meterPercent(double db);

}  // namespace vr
