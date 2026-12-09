#include "video/h264_encoder.hpp"
#include "config.hpp"
#include "strings.hpp"

#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/opt.h>
#include <libavutil/pixfmt.h>
}

namespace vr::video {

namespace {

struct FrameDeleter { void operator()(AVFrame* f) const { av_frame_free(&f); } };
struct PacketDeleter { void operator()(AVPacket* p) const { av_packet_free(&p); } };
struct CodecDeleter { void operator()(AVCodecContext* c) const { avcodec_free_context(&c); } };

std::string errText(int code) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, buf, sizeof buf);
    return buf;
}

}  // namespace

struct H264Encoder::Impl {
    std::unique_ptr<AVCodecContext, CodecDeleter> ctx;
    std::unique_ptr<AVFrame, FrameDeleter> frame;
    std::unique_ptr<AVPacket, PacketDeleter> packet;
    std::vector<std::uint8_t> extradata;
    std::string name;
    int width = 0;
    int height = 0;

    // 受け取ったパケットを、テスト用の出力へコピーする。
    void drain(std::vector<EncodedPacket>& out) {
        for (;;) {
            const int r = avcodec_receive_packet(ctx.get(), packet.get());
            if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return;
            if (r < 0) return;
            EncodedPacket e;
            e.data.assign(packet->data, packet->data + packet->size);
            e.keyframe = (packet->flags & AV_PKT_FLAG_KEY) != 0;
            e.pts = packet->pts;
            out.push_back(std::move(e));
            av_packet_unref(packet.get());
        }
    }
};

H264Encoder::H264Encoder(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
H264Encoder::~H264Encoder() = default;

std::unique_ptr<H264Encoder> H264Encoder::open(int width, int height, int fps, std::int64_t bitrate,
                                               std::string& errorText) {
    // libx264 を優先し、無ければ開けない（HW 符号化器は後の段階で候補に加える）。
    const AVCodec* codec = avcodec_find_encoder_by_name("libx264");
    if (!codec) {
        errorText = text::kX264Missing;
        return nullptr;
    }
    auto impl = std::make_unique<Impl>();
    impl->name = "libx264";
    impl->width = width;
    impl->height = height;
    impl->ctx.reset(avcodec_alloc_context3(codec));
    if (!impl->ctx) {
        errorText = text::kEncoderAllocFailed;
        return nullptr;
    }
    AVCodecContext* c = impl->ctx.get();
    c->width = width;
    c->height = height;
    c->pix_fmt = AV_PIX_FMT_YUV420P;
    c->color_range = AVCOL_RANGE_MPEG;          // リミテッドレンジ
    // 色の情報（BT.601。libswscale の既定の変換と同じ）。VUI に書かれ、ffprobe で読める
    c->colorspace = AVCOL_SPC_SMPTE170M;
    c->color_primaries = AVCOL_PRI_SMPTE170M;
    c->color_trc = AVCOL_TRC_SMPTE170M;
    c->sample_aspect_ratio = AVRational{1, 1};
    c->time_base = AVRational{1, config::kTickRate};   // pts は時間の単位（fps が変わっても同じ刻み）
    c->framerate = AVRational{fps, 1};
    c->gop_size = 30;
    c->max_b_frames = 0;
    c->refs = 1;
    c->profile = AV_PROFILE_H264_HIGH;
    c->level = 40;
    c->bit_rate = bitrate;
    c->rc_max_rate = bitrate;
    c->rc_buffer_size = static_cast<int>(bitrate * 2);
    c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;    // avcC を extradata に入れる

    AVDictionary* opts = nullptr;
    av_dict_set(&opts, "preset", "veryfast", 0);
    // 入力の順に、遅れなく出す（先読みで出力が遅れると、同一フレームの印と順が合わなくなる。設計 8.4 章）
    av_dict_set(&opts, "tune", "zerolatency", 0);
    av_dict_set(&opts, "x264-params",
                "cabac=0:bframes=0:keyint=30:min-keyint=30:scenecut=0:ref=1:"
                "nal-hrd=none:repeat-headers=0", 0);
    const int r = avcodec_open2(c, codec, &opts);
    av_dict_free(&opts);
    if (r < 0) {
        errorText = std::string(text::kX264OpenFailed) + ": " + errText(r);
        return nullptr;
    }
    impl->extradata.assign(c->extradata, c->extradata + c->extradata_size);

    impl->frame.reset(av_frame_alloc());
    impl->packet.reset(av_packet_alloc());
    if (!impl->frame || !impl->packet) {
        errorText = text::kFrameAllocFailed;
        return nullptr;
    }
    impl->frame->format = AV_PIX_FMT_YUV420P;
    impl->frame->width = width;
    impl->frame->height = height;
    impl->frame->color_range = AVCOL_RANGE_MPEG;
    if (av_frame_get_buffer(impl->frame.get(), 0) < 0) {
        errorText = text::kFrameBufferAllocFailed;
        return nullptr;
    }
    return std::unique_ptr<H264Encoder>(new H264Encoder(std::move(impl)));
}

bool H264Encoder::encode(const std::uint8_t* yuv, std::int64_t pts, std::vector<EncodedPacket>& out,
                         bool forceKeyframe) {
    Impl& m = *impl_;
    if (av_frame_make_writable(m.frame.get()) < 0) return false;
    const int w = m.width;
    const int h = m.height;
    // Y
    for (int y = 0; y < h; ++y) {
        std::memcpy(m.frame->data[0] + static_cast<std::size_t>(y) * m.frame->linesize[0],
                    yuv + static_cast<std::size_t>(y) * w, static_cast<std::size_t>(w));
    }
    // U と V
    const std::uint8_t* uSrc = yuv + static_cast<std::size_t>(w) * h;
    const std::uint8_t* vSrc = uSrc + static_cast<std::size_t>(w / 2) * (h / 2);
    for (int y = 0; y < h / 2; ++y) {
        std::memcpy(m.frame->data[1] + static_cast<std::size_t>(y) * m.frame->linesize[1],
                    uSrc + static_cast<std::size_t>(y) * (w / 2), static_cast<std::size_t>(w / 2));
        std::memcpy(m.frame->data[2] + static_cast<std::size_t>(y) * m.frame->linesize[2],
                    vSrc + static_cast<std::size_t>(y) * (w / 2), static_cast<std::size_t>(w / 2));
    }
    m.frame->pts = pts;
    m.frame->pict_type = forceKeyframe ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
    if (avcodec_send_frame(m.ctx.get(), m.frame.get()) < 0) return false;
    m.drain(out);
    return true;
}

bool H264Encoder::flush(std::vector<EncodedPacket>& out) {
    Impl& m = *impl_;
    if (avcodec_send_frame(m.ctx.get(), nullptr) < 0) return false;
    m.drain(out);
    return true;
}

const std::vector<std::uint8_t>& H264Encoder::extradata() const { return impl_->extradata; }
const std::string& H264Encoder::name() const { return impl_->name; }

}  // namespace vr::video
