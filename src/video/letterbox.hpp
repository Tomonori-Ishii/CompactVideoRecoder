#pragma once

// BGRA の画面を 1920×1080 の yuv420p（リミテッド）に収める（docs2/design.md 6.1 章）。
// 縦横比を保ち、余白は黒（Y=16, U=V=128）。libswscale を使う。

#include <cstddef>
#include <cstdint>
#include <memory>

namespace vr::video {

class Letterbox {
public:
    struct Impl;
    ~Letterbox();
    Letterbox(const Letterbox&) = delete;
    Letterbox& operator=(const Letterbox&) = delete;

    // 失敗時は nullptr。
    static std::unique_ptr<Letterbox> create(int srcWidth, int srcHeight, int dstWidth, int dstHeight);

    // src は srcWidth × srcHeight × 4 バイト（BGRA）。dst は dstWidth × dstHeight × 3/2 バイト。
    bool convert(const std::uint8_t* src, std::uint8_t* dst);

    std::size_t frameBytes() const;

private:
    explicit Letterbox(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace vr::video
