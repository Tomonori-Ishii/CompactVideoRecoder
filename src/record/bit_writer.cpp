#include "record/bit_writer.hpp"

namespace vr {

void BitWriter::putBit(bool bit) {
    if (used_ == 0) bytes_.push_back(0);
    if (bit) bytes_.back() |= static_cast<std::uint8_t>(0x80u >> used_);
    used_ = (used_ + 1) % 8;
}

void BitWriter::putBits(std::uint32_t value, int count) {
    for (int i = count - 1; i >= 0; --i) {
        putBit(((value >> i) & 1u) != 0);
    }
}

void BitWriter::putUe(std::uint32_t value) {
    // codeNum + 1 を 2 進で書き、先頭の 0 を (桁数 - 1) 個付ける。
    const std::uint64_t x = static_cast<std::uint64_t>(value) + 1;
    int bits = 0;
    while ((x >> bits) > 1) ++bits;          // x の最上位ビットの位置
    for (int i = 0; i < bits; ++i) putBit(false);
    for (int i = bits; i >= 0; --i) putBit(((x >> i) & 1u) != 0);
}

void BitWriter::putSe(std::int32_t value) {
    // 0, 1, -1, 2, -2 ... を codeNum 0, 1, 2, 3, 4 に対応させる。
    const std::uint32_t code = value > 0
        ? static_cast<std::uint32_t>(2 * static_cast<std::int64_t>(value) - 1)
        : static_cast<std::uint32_t>(-2 * static_cast<std::int64_t>(value));
    putUe(code);
}

void BitWriter::trailingBits() {
    putBit(true);
    while (used_ != 0) putBit(false);
}

std::vector<std::uint8_t> addEmulationPrevention(const std::vector<std::uint8_t>& rbsp) {
    std::vector<std::uint8_t> out;
    out.reserve(rbsp.size() + rbsp.size() / 64);
    int zeros = 0;
    for (std::uint8_t b : rbsp) {
        if (zeros >= 2 && b <= 0x03) {
            out.push_back(0x03);
            zeros = 0;
        }
        out.push_back(b);
        zeros = (b == 0) ? zeros + 1 : 0;
    }
    return out;
}

}  // namespace vr
