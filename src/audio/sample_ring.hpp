#pragma once

// 音声の取得から混合までの、スレッド安全なリングバッファ（f32、モノラル）。
// 不足したときは 0 で埋める（docs2/design.md 8.2 章）。溢れたら捨て、溢れた事実を記録する。

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <vector>

namespace vr::audio {

class SampleRing {
public:
    explicit SampleRing(std::size_t capacity) : buf_(capacity, 0.0f) {}

    // 書き込む。入りきらない分は捨て、overflowed() を true にする。
    void push(const float* data, std::size_t n) {
        std::lock_guard<std::mutex> lock(mu_);
        for (std::size_t i = 0; i < n; ++i) {
            if (count_ == buf_.size()) {
                overflowed_ = true;
                return;
            }
            buf_[(head_ + count_) % buf_.size()] = data[i];
            ++count_;
        }
    }

    // n 個を読む。足りない分は 0 で埋める。読めた個数を返す。
    std::size_t pop(float* out, std::size_t n) {
        std::lock_guard<std::mutex> lock(mu_);
        const std::size_t take = std::min(n, count_);
        for (std::size_t i = 0; i < take; ++i) out[i] = buf_[(head_ + i) % buf_.size()];
        head_ = (head_ + take) % buf_.size();
        count_ -= take;
        std::fill(out + take, out + n, 0.0f);
        return take;
    }

    bool overflowed() const {
        std::lock_guard<std::mutex> lock(mu_);
        return overflowed_;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mu_);
        head_ = 0;
        count_ = 0;
        overflowed_ = false;
    }

private:
    mutable std::mutex mu_;
    std::vector<float> buf_;
    std::size_t head_ = 0;
    std::size_t count_ = 0;
    bool overflowed_ = false;
};

}  // namespace vr::audio
