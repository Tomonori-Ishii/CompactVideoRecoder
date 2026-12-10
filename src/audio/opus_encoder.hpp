#pragma once

// Opus の符号化（libopus、libavcodec 経由）。docs2/design.md 8.2 章。
// 48kHz、モノラル、128kbps、VBR、960 サンプル（20ms）ごと。入力は f32。

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "video/h264_encoder.hpp"  // EncodedPacket を共用する

namespace vr::audio {

using vr::video::EncodedPacket;

class OpusEncoder {
public:
    struct Impl;
    static std::unique_ptr<OpusEncoder> open(int sampleRate, int bitrate, std::string& errorText);
    ~OpusEncoder();
    OpusEncoder(const OpusEncoder&) = delete;
    OpusEncoder& operator=(const OpusEncoder&) = delete;

    // frameSamples 個（960）のモノラル f32 を符号化する。pts は時間基準 1/sampleRate。
    bool encode(const float* samples, int frameSamples, std::int64_t pts, std::vector<EncodedPacket>& out);
    bool flush(std::vector<EncodedPacket>& out);

    // OpusHead（mp4 の extradata）。
    const std::vector<std::uint8_t>& extradata() const;
    int frameSize() const;

private:
    explicit OpusEncoder(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace vr::audio
