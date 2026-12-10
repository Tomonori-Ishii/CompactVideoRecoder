#pragma once

// 音声の取得（miniaudio）。48kHz・モノラル・f32 で、SampleRing へ入れる。
// deviceId は platform::listInputDevices() / findLoopbackTarget() の ID（空なら既定の入力）。

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "audio/sample_ring.hpp"

namespace vr::audio {

class AudioCapture {
public:
    struct Impl;
    // 開けなければ nullptr。native に miniaudio のエラーコードを入れる。
    static std::unique_ptr<AudioCapture> open(const std::string& deviceId, int sampleRate, SampleRing& dest,
                                              int& native);
    ~AudioCapture();
    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    bool start();
    void stop();
    // 最後にデータが届いてからの経過（ミリ秒）。切断の検出に使う（届き続けていれば小さい）。
    std::int64_t msSinceLastData() const;

private:
    explicit AudioCapture(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace vr::audio
