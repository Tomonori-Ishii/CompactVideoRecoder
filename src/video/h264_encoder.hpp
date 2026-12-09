#pragma once

// H.264 の符号化（libx264）。docs2/design.md 6.3 章。
// 設定: High 4.0、CAVLC（cabac=0）、B フレームなし、GOP 30、CBR 3Mbps、yuv420p（リミテッド）。

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vr::video {

struct EncodedPacket {
    std::vector<std::uint8_t> data;   // 長さ付き NAL（AVCC）
    bool keyframe = false;
    std::int64_t pts = 0;            // 時間基準 1/fps
};

class H264Encoder {
public:
    struct Impl;

    // 開けなければ nullptr を返し、理由を errorText に入れる。
    static std::unique_ptr<H264Encoder> open(int width, int height, int fps, std::int64_t bitrate,
                                             std::string& errorText);
    ~H264Encoder();
    H264Encoder(const H264Encoder&) = delete;
    H264Encoder& operator=(const H264Encoder&) = delete;

    // yuv420p の 1 フレーム（幅 × 高さ × 3/2 バイト）を符号化する。
    // forceKeyframe のとき、このフレームを I フレーム（IDR）にする。
    bool encode(const std::uint8_t* yuv, std::int64_t pts, std::vector<EncodedPacket>& out,
                bool forceKeyframe = false);
    // 残りを出す。
    bool flush(std::vector<EncodedPacket>& out);

    // avcC（mp4 の extradata）。
    const std::vector<std::uint8_t>& extradata() const;
    const std::string& name() const;

private:
    explicit H264Encoder(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace vr::video
