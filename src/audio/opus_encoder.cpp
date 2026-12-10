#include "audio/opus_encoder.hpp"
#include "strings.hpp"

#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>
}

namespace vr::audio {

namespace {

struct FrameDeleter { void operator()(AVFrame* f) const { av_frame_free(&f); } };
struct PacketDeleter { void operator()(AVPacket* p) const { av_packet_free(&p); } };
struct CodecDeleter { void operator()(AVCodecContext* c) const { avcodec_free_context(&c); } };

}  // namespace

struct OpusEncoder::Impl {
    std::unique_ptr<AVCodecContext, CodecDeleter> ctx;
    std::unique_ptr<AVFrame, FrameDeleter> frame;
    std::unique_ptr<AVPacket, PacketDeleter> packet;
    std::vector<std::uint8_t> extradata;
    int frameSize = 0;

    void drain(std::vector<EncodedPacket>& out) {
        for (;;) {
            const int r = avcodec_receive_packet(ctx.get(), packet.get());
            if (r == AVERROR(EAGAIN) || r == AVERROR_EOF || r < 0) return;
            EncodedPacket e;
            e.data.assign(packet->data, packet->data + packet->size);
            e.keyframe = true;   // Opus は全パケットが独立に復号できる
            e.pts = packet->pts;
            out.push_back(std::move(e));
            av_packet_unref(packet.get());
        }
    }
};

OpusEncoder::OpusEncoder(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
OpusEncoder::~OpusEncoder() = default;

std::unique_ptr<OpusEncoder> OpusEncoder::open(int sampleRate, int bitrate, std::string& errorText) {
    const AVCodec* codec = avcodec_find_encoder_by_name("libopus");
    if (!codec) {
        errorText = text::kOpusMissing;
        return nullptr;
    }
    auto impl = std::make_unique<Impl>();
    impl->ctx.reset(avcodec_alloc_context3(codec));
    if (!impl->ctx) return nullptr;
    AVCodecContext* c = impl->ctx.get();
    c->sample_rate = sampleRate;
    av_channel_layout_default(&c->ch_layout, 1);
    c->sample_fmt = AV_SAMPLE_FMT_FLT;
    c->time_base = AVRational{1, sampleRate};
    c->bit_rate = bitrate;
    c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;   // OpusHead を extradata に入れる
    const int r = avcodec_open2(c, codec, nullptr);
    if (r < 0) {
        char buf[AV_ERROR_MAX_STRING_SIZE] = {};
        av_strerror(r, buf, sizeof buf);
        errorText = std::string(std::string(text::kOpusOpenFailed) + ": ") + buf;
        return nullptr;
    }
    impl->frameSize = c->frame_size > 0 ? c->frame_size : 960;
    impl->extradata.assign(c->extradata, c->extradata + c->extradata_size);

    impl->frame.reset(av_frame_alloc());
    impl->packet.reset(av_packet_alloc());
    if (!impl->frame || !impl->packet) return nullptr;
    impl->frame->format = AV_SAMPLE_FMT_FLT;
    impl->frame->nb_samples = impl->frameSize;
    if (av_channel_layout_copy(&impl->frame->ch_layout, &c->ch_layout) < 0) return nullptr;
    impl->frame->sample_rate = sampleRate;
    if (av_frame_get_buffer(impl->frame.get(), 0) < 0) return nullptr;
    return std::unique_ptr<OpusEncoder>(new OpusEncoder(std::move(impl)));
}

bool OpusEncoder::encode(const float* samples, int frameSamples, std::int64_t pts,
                         std::vector<EncodedPacket>& out) {
    Impl& m = *impl_;
    if (frameSamples != m.frameSize) return false;
    if (av_frame_make_writable(m.frame.get()) < 0) return false;
    std::memcpy(m.frame->data[0], samples, sizeof(float) * static_cast<std::size_t>(frameSamples));
    m.frame->pts = pts;
    if (avcodec_send_frame(m.ctx.get(), m.frame.get()) < 0) return false;
    m.drain(out);
    return true;
}

bool OpusEncoder::flush(std::vector<EncodedPacket>& out) {
    if (avcodec_send_frame(impl_->ctx.get(), nullptr) < 0) return false;
    impl_->drain(out);
    return true;
}

const std::vector<std::uint8_t>& OpusEncoder::extradata() const { return impl_->extradata; }
int OpusEncoder::frameSize() const { return impl_->frameSize; }

}  // namespace vr::audio
