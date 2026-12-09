#pragma once

#include <cstdint>
#include <vector>

namespace vr {

// 同一フレームの判定（F-037、design.md 6.2）。
// 縮小後の全プレーン（yuv420p）を前フレームと memcmp で比べる。
class RepeatDetector {
public:
    // 直前と完全に一致すれば true（保存しない）。違えば内容を保持して false。
    bool isRepeat(const std::vector<std::uint8_t>& frame);
    void reset() { prev_.clear(); }

private:
    std::vector<std::uint8_t> prev_;
};

}  // namespace vr
