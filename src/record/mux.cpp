#include "record/mux.hpp"
#include "strings.hpp"
#include "video/skip_slice.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <optional>
#include <vector>

#include "record/segment.hpp"
#include "config.hpp"

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
}

namespace vr::record {

namespace {

struct FormatDeleter {
    void operator()(AVFormatContext* c) const {
        if (c) {
            if (c->pb) avio_closep(&c->pb);
            avformat_free_context(c);
        }
    }
};
struct PacketDeleter { void operator()(AVPacket* p) const { av_packet_free(&p); } };

std::string errText(int code) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, buf, sizeof buf);
    return buf;
}

// 名前が seg-NNNN.bin のファイルを番号順に並べる。
std::vector<std::filesystem::path> segmentFiles(const std::filesystem::path& dir) {
    std::vector<std::pair<std::uint32_t, std::filesystem::path>> found;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string name = e.path().filename().string();
        if (name.size() == 12 && name.rfind("seg-", 0) == 0 && name.substr(8) == ".bin") {
            found.emplace_back(static_cast<std::uint32_t>(std::stoul(name.substr(4, 4))), e.path());
        }
    }
    std::sort(found.begin(), found.end());
    std::vector<std::filesystem::path> out;
    for (auto& f : found) out.push_back(f.second);
    return out;
}

// CONFIG の先頭 1 バイトが種別（1 = avcC、2 = OpusHead）。
bool findConfig(const std::vector<std::uint8_t>& data, std::uint8_t kind, std::vector<std::uint8_t>& out) {
    if (data.empty() || data[0] != kind) return false;
    out.assign(data.begin() + 1, data.end());
    return true;
}

}  // namespace

MuxResult muxToMp4(const std::filesystem::path& dir, const std::filesystem::path& outPath,
                   const std::function<void(double)>& progress, std::uint64_t totalFrames) {
    MuxResult result;
    const auto files = segmentFiles(dir);
    if (files.empty()) {
        result.error = text::kNoSegment;
        return result;
    }

    // 1. 設定（avcC と OpusHead）を読む。
    std::vector<std::uint8_t> avcc;
    std::vector<std::uint8_t> opusHead;
    for (const auto& f : files) {
        auto reader = SegmentReader::open(f);
        if (!reader) continue;
        Record rec;
        while (reader->next(rec)) {
            if (rec.type != RecordType::Config) continue;
            findConfig(rec.data, 1, avcc);
            findConfig(rec.data, 2, opusHead);
        }
        if (!avcc.empty() && !opusHead.empty()) break;
    }
    if (avcc.empty() || opusHead.empty()) {
        result.error = text::kCodecConfigMissing;
        return result;
    }
    // 同一フレームの印（REPEAT）を組むための値。avcC から読む
    video::ParamSets params;
    const bool haveParams = video::parseAvcC(avcc, params);

    // 2. mp4 を開き、2 本のストリームを作る。
    AVFormatContext* raw = nullptr;
    if (avformat_alloc_output_context2(&raw, nullptr, "mp4", outPath.string().c_str()) < 0 || !raw) {
        result.error = text::kMp4Failed;
        return result;
    }
    std::unique_ptr<AVFormatContext, FormatDeleter> ctx(raw);

    AVStream* vst = avformat_new_stream(ctx.get(), nullptr);
    AVStream* ast = avformat_new_stream(ctx.get(), nullptr);
    if (!vst || !ast) {
        result.error = text::kStreamFailed;
        return result;
    }
    const AVRational videoTb{1, config::kTickRate};
    const AVRational audioTb{1, config::kAudioRate};

    vst->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
    vst->codecpar->codec_id = AV_CODEC_ID_H264;
    vst->codecpar->width = config::kVideoWidth;
    vst->codecpar->height = config::kVideoHeight;
    vst->codecpar->format = AV_PIX_FMT_YUV420P;
    vst->codecpar->color_range = AVCOL_RANGE_MPEG;
    vst->codecpar->color_space = AVCOL_SPC_SMPTE170M;
    vst->codecpar->color_primaries = AVCOL_PRI_SMPTE170M;
    vst->codecpar->color_trc = AVCOL_TRC_SMPTE170M;
    vst->codecpar->extradata = static_cast<std::uint8_t*>(av_mallocz(avcc.size() + AV_INPUT_BUFFER_PADDING_SIZE));
    if (!vst->codecpar->extradata) return result;
    std::memcpy(vst->codecpar->extradata, avcc.data(), avcc.size());
    vst->codecpar->extradata_size = static_cast<int>(avcc.size());
    vst->time_base = videoTb;

    ast->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
    ast->codecpar->codec_id = AV_CODEC_ID_OPUS;
    ast->codecpar->sample_rate = config::kAudioRate;
    ast->codecpar->frame_size = config::kOpusFrameSamples;
    av_channel_layout_default(&ast->codecpar->ch_layout, config::kAudioChannels);
    ast->codecpar->extradata = static_cast<std::uint8_t*>(av_mallocz(opusHead.size() + AV_INPUT_BUFFER_PADDING_SIZE));
    if (!ast->codecpar->extradata) return result;
    std::memcpy(ast->codecpar->extradata, opusHead.data(), opusHead.size());
    ast->codecpar->extradata_size = static_cast<int>(opusHead.size());
    ast->time_base = audioTb;

    if (!(ctx->oformat->flags & AVFMT_NOFILE)) {
        const int r = avio_open(&ctx->pb, outPath.string().c_str(), AVIO_FLAG_WRITE);
        if (r < 0) {
            result.error = std::string(text::kOpenFailed) + ": " + errText(r);
            return result;
        }
    }
    int r = avformat_write_header(ctx.get(), nullptr);
    if (r < 0) {
        result.error = std::string(text::kHeaderWriteFailed) + ": " + errText(r);
        return result;
    }
    // muxer が時間基準を変えることがあるので、書く前に実際の値を取る。
    const AVRational vOut = ctx->streams[vst->index]->time_base;
    const AVRational aOut = ctx->streams[ast->index]->time_base;

    std::unique_ptr<AVPacket, PacketDeleter> pkt(av_packet_alloc());
    if (!pkt) return result;

    // 3. セグメントを先頭から順に多重化する。
    // 映像は次のフレームの時刻が分かってから書く（フレームの長さ = 次の時刻 - 今の時刻）。
    // fps が変わると長さも変わるため、フレームごとに長さを決める。
    struct PendingVideo {
        std::vector<std::uint8_t> data;
        std::int64_t pts = 0;
        bool key = false;
    };
    std::optional<PendingVideo> pending;
    std::int64_t lastStep = config::kTickRate / config::kVideoFps;   // 最後のフレームの長さ（既定 10fps）
    std::uint64_t written = 0;
    std::uint64_t picIndex = 0;      // 出力したピクチャの番号（スキップも数える）
    std::uint64_t lastIdr = 0;       // 直前の IDR のピクチャ番号
    auto lastReport = std::chrono::steady_clock::now();

    auto emit = [&](const std::vector<std::uint8_t>& data, std::int64_t pts, bool key,
                    std::int64_t duration, bool isVideo) -> bool {
        if (av_new_packet(pkt.get(), static_cast<int>(data.size())) < 0) {
            result.error = text::kPacketAllocFailed;
            return false;
        }
        std::memcpy(pkt->data, data.data(), data.size());
        pkt->stream_index = isVideo ? vst->index : ast->index;
        pkt->pts = pts;
        pkt->dts = pts;
        pkt->duration = duration;
        if (key) pkt->flags |= AV_PKT_FLAG_KEY;
        av_packet_rescale_ts(pkt.get(), isVideo ? videoTb : audioTb, isVideo ? vOut : aOut);
        const int wr = av_interleaved_write_frame(ctx.get(), pkt.get());
        av_packet_unref(pkt.get());
        if (wr < 0) {
            result.error = std::string(text::kWriteFailed) + ": " + errText(wr);
            return false;
        }
        return true;
    };
    auto reportProgress = [&]() {
        const auto now = std::chrono::steady_clock::now();
        if (progress && now - lastReport >= std::chrono::milliseconds(500)) {
            lastReport = now;
            progress(totalFrames ? static_cast<double>(written) / static_cast<double>(totalFrames) : 0.0);
        }
    };

    for (const auto& f : files) {
        auto reader = SegmentReader::open(f);
        if (!reader) {
            result.error = std::string(text::kSegmentOpenFailed) + ": " + f.string();
            return result;
        }
        Record rec;
        while (reader->next(rec)) {
            if (rec.type == RecordType::Repeat) {
                // 同一フレーム: 直前の参照を写す P スライスを組む（設計 8.4 章）
                if (!haveParams) {
                    result.error = std::string(text::kSegmentTruncated) + ": " + f.string();
                    return result;
                }
                rec.type = RecordType::Video;
                rec.flags = 0;
                rec.data = video::makeSkipPicture(
                    params, video::frameNumFor(picIndex, lastIdr, params.log2MaxFrameNum));
                ++picIndex;
            } else if (rec.type == RecordType::Video) {
                if (haveParams) {
                    if (rec.flags & kFlagKeyframe) lastIdr = picIndex;
                    video::renumberFrames(rec.data, params,
                                          video::frameNumFor(picIndex, lastIdr, params.log2MaxFrameNum));
                    ++picIndex;
                }
            }
            if (rec.type != RecordType::Video && rec.type != RecordType::Audio) continue;
            if (rec.data.empty()) continue;
            if (rec.type == RecordType::Video) {
                if (pending) {
                    const std::int64_t step = rec.timestamp - pending->pts;
                    if (step <= 0) {
                        result.error = std::string(text::kSegmentTruncated) + ": " + f.string();
                        return result;
                    }
                    lastStep = step;
                    if (!emit(pending->data, pending->pts, pending->key, step, true)) return result;
                    ++written;
                    reportProgress();
                }
                pending = PendingVideo{std::move(rec.data), rec.timestamp,
                                       (rec.flags & kFlagKeyframe) != 0};
            } else {
                if (!emit(rec.data, rec.timestamp, false, 1, false)) return result;
            }
        }
        if (!reader->ok()) {
            result.error = std::string(text::kSegmentTruncated) + ": " + f.string();
            return result;
        }
    }
    if (pending) {
        if (!emit(pending->data, pending->pts, pending->key, lastStep, true)) return result;
        ++written;
    }

    r = av_write_trailer(ctx.get());
    if (r < 0) {
        result.error = std::string(text::kTrailerWriteFailed) + ": " + errText(r);
        return result;
    }
    if (progress) progress(1.0);
    result.ok = true;
    result.videoFrames = written;
    return result;
}

}  // namespace vr::record
