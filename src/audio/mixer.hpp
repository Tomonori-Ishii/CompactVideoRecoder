#pragma once

// 音声の混合と音量（docs2/design.md 8.2 章）。
//   out = clamp(mic + speaker, -1, 1)。ミュートはマイクだけを 0 にする。

#include <cstddef>

namespace vr::audio {

// mic・speaker は n 個。out は n 個（mic と out が同じ領域でもよい）。
// muteMic が true のとき、マイクの値を 0 として扱う。
void mixFrame(const float* mic, const float* speaker, float* out, std::size_t n, bool muteMic);

// RMS から dB を求める（下限 -60dB）。
double rmsDb(const float* samples, std::size_t n);

}  // namespace vr::audio
