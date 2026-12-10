#include "video/letterbox.hpp"

#include <algorithm>
#include <cstring>

extern "C" {
#include <libswscale/swscale.h>
}

namespace vr::video {

struct Letterbox::Impl {
    SwsContext* sws = nullptr;
    int srcW = 0, srcH = 0, dstW = 0, dstH = 0;
    int fitW = 0, fitH = 0, offX = 0, offY = 0;
    ~Impl() {
        if (sws) sws_freeContext(sws);
    }
};

Letterbox::Letterbox(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Letterbox::~Letterbox() = default;

std::unique_ptr<Letterbox> Letterbox::create(int srcWidth, int srcHeight, int dstWidth, int dstHeight) {
    if (srcWidth <= 0 || srcHeight <= 0 || dstWidth <= 0 || dstHeight <= 0) return nullptr;
    auto impl = std::make_unique<Impl>();
    impl->srcW = srcWidth;
    impl->srcH = srcHeight;
    impl->dstW = dstWidth;
    impl->dstH = dstHeight;

    // 縦横比を保った最大の大きさ。色差は 2×2 単位なので、偶数に揃える。
    const double sx = static_cast<double>(dstWidth) / srcWidth;
    const double sy = static_cast<double>(dstHeight) / srcHeight;
    const double s = std::min(sx, sy);
    int fw = static_cast<int>(srcWidth * s) & ~1;
    int fh = static_cast<int>(srcHeight * s) & ~1;
    fw = std::max(2, std::min(fw, dstWidth));
    fh = std::max(2, std::min(fh, dstHeight));
    impl->fitW = fw;
    impl->fitH = fh;
    impl->offX = ((dstWidth - fw) / 2) & ~1;
    impl->offY = ((dstHeight - fh) / 2) & ~1;

    impl->sws = sws_getContext(srcWidth, srcHeight, AV_PIX_FMT_BGRA, fw, fh, AV_PIX_FMT_YUV420P,
                               SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!impl->sws) return nullptr;
    return std::unique_ptr<Letterbox>(new Letterbox(std::move(impl)));
}

std::size_t Letterbox::frameBytes() const {
    return static_cast<std::size_t>(impl_->dstW) * impl_->dstH * 3 / 2;
}

bool Letterbox::convert(const std::uint8_t* src, std::uint8_t* dst) {
    Impl& m = *impl_;
    const int W = m.dstW;
    const int H = m.dstH;
    const std::size_t ySize = static_cast<std::size_t>(W) * H;
    std::uint8_t* yPlane = dst;
    std::uint8_t* uPlane = dst + ySize;
    std::uint8_t* vPlane = uPlane + ySize / 4;

    // 余白を黒にする。
    std::memset(yPlane, 16, ySize);
    std::memset(uPlane, 128, ySize / 2);

    // 縮小して、中央の位置へ直接書く。
    const std::uint8_t* srcData[4] = {src, nullptr, nullptr, nullptr};
    const int srcStride[4] = {m.srcW * 4, 0, 0, 0};
    uint8_t* dstData[4] = {
        yPlane + static_cast<std::size_t>(m.offY) * W + m.offX,
        uPlane + static_cast<std::size_t>(m.offY / 2) * (W / 2) + m.offX / 2,
        vPlane + static_cast<std::size_t>(m.offY / 2) * (W / 2) + m.offX / 2,
        nullptr,
    };
    const int dstStride[4] = {W, W / 2, W / 2, 0};
    const int rows = sws_scale(m.sws, srcData, srcStride, 0, m.srcH, dstData, dstStride);
    return rows == m.fitH;
}

}  // namespace vr::video
