#pragma once

#include <cstdint>
#include <vector>

namespace vr {

// H.264 の RBSP を組み立てるビット書き込み（スキップスライスで使う。design.md 8.4）。
class BitWriter {
public:
    void putBit(bool bit);
    void putBits(std::uint32_t value, int count);   // 上位ビットから count 個
    void putUe(std::uint32_t value);                // Exp-Golomb（符号なし）
    void putSe(std::int32_t value);                 // Exp-Golomb（符号あり）
    void trailingBits();                            // rbsp_trailing_bits

    const std::vector<std::uint8_t>& bytes() const { return bytes_; }

private:
    std::vector<std::uint8_t> bytes_;
    int used_ = 0;   // 最後のバイトで使ったビット数（0 のときは新しいバイトが必要）
};

// 0x000000〜0x000003 の並びに emulation_prevention_three_byte を入れる。
std::vector<std::uint8_t> addEmulationPrevention(const std::vector<std::uint8_t>& rbsp);

}  // namespace vr
