// 結合テスト（design.md 15 章）: 合成した画面と正弦波の音声で短い録画を作り、多重化して ffprobe で検査する。
// 画面と音声の取得は使わない（X11 と音声サーバーが要らない）。符号化、セグメント、多重化は本番と同じ経路を通る。

#include <unistd.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "audio/opus_encoder.hpp"
#include "config.hpp"
#include "harness.hpp"
#include "record/mux.hpp"
#include "record/segment.hpp"
#include "record/segment_sink.hpp"
#include "video/h264_encoder.hpp"

namespace {

// コマンドを実行し、標準出力の 1 行目を返す（前後の空白を除く）
std::string runCapture(const std::string& cmd) {
    std::string out;
    FILE* pipe = popen((cmd + " 2>/dev/null").c_str(), "r");
    if (!pipe) return out;
    char buf[256];
    while (std::fgets(buf, sizeof buf, pipe)) out += buf;
    pclose(pipe);
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ' || out.back() == '\r')) out.pop_back();
    const auto nl = out.find('\n');
    return nl == std::string::npos ? out : out.substr(0, nl);
}

// 画面の合成フレーム（YUV420p。縦に明るさが変わり、動きがあるように frameIndex で位置をずらす）
void makeFrame(std::vector<std::uint8_t>& yuv, int frameIndex) {
    const int w = vr::config::kVideoWidth;
    const int h = vr::config::kVideoHeight;
    for (int y = 0; y < h; ++y) {
        const auto v = static_cast<std::uint8_t>(16 + ((y + frameIndex * 8) % 200));
        for (int x = 0; x < w; ++x) yuv[static_cast<std::size_t>(y) * w + x] = v;
    }
    const std::size_t ySize = static_cast<std::size_t>(w) * h;
    for (std::size_t i = ySize; i < yuv.size(); ++i) yuv[i] = 128;
}

}  // namespace

TEST_CASE("結合: 合成の録画を多重化し、ffprobe で検査する（design.md 15.1 章）") {
#ifdef VR_NO_FFPROBE
    std::printf("  (ffprobe が無いため、この検査は省略)\n");
#else
    namespace fs = std::filesystem;
    const fs::path base = fs::temp_directory_path() / ("vr_integration_" + std::to_string(getpid()));
    const fs::path segDir = base / "rec";
    const fs::path partial = base / "out.mp4.partial";
    const fs::path mp4 = base / "out.mp4";
    std::error_code ec;
    fs::create_directories(segDir, ec);

    const int fps = vr::config::kVideoFps;
    const int frames = 40;                       // 4 秒（10fps）
    const int step = vr::config::kTickRate / fps;  // 1 フレームの長さ（tick）
    const int audioSeconds = 4;

    // 符号化器
    std::string err;
    auto h264 = vr::video::H264Encoder::open(vr::config::kVideoWidth, vr::config::kVideoHeight, fps,
                                             vr::config::kVideoBitrate, err);
    CHECK(h264 != nullptr);
    auto opus = vr::audio::OpusEncoder::open(vr::config::kAudioRate, vr::config::kAudioBitrate, err);
    CHECK(opus != nullptr);
    if (!h264 || !opus) {
        fs::remove_all(base, ec);
        return;
    }

    // 音声（正弦波 440Hz）を先に符号化する。960 サンプルごとに 1 パケット
    const int frameSamples = vr::config::kOpusFrameSamples;
    const int audioPackets = audioSeconds * vr::config::kAudioRate / frameSamples;
    std::vector<vr::video::EncodedPacket> audio;
    std::vector<float> pcm(static_cast<std::size_t>(frameSamples));
    std::int64_t sampleIndex = 0;
    for (int p = 0; p < audioPackets; ++p) {
        for (int i = 0; i < frameSamples; ++i) {
            const double t = static_cast<double>(sampleIndex + i) / vr::config::kAudioRate;
            pcm[static_cast<std::size_t>(i)] = static_cast<float>(0.3 * std::sin(2.0 * M_PI * 440.0 * t));
        }
        std::vector<vr::video::EncodedPacket> out;
        CHECK(opus->encode(pcm.data(), frameSamples, sampleIndex, out));
        audio.insert(audio.end(), out.begin(), out.end());
        sampleIndex += frameSamples;
    }
    CHECK(opus->flush(audio));

    // セグメントへ書く（録画と同じ順序。設定 → 映像（フレームごと）→ 音声）
    vr::record::SegmentSink sink(segDir);
    std::vector<vr::Record> configs;
    vr::Record avcc;
    avcc.type = vr::RecordType::Config;
    avcc.data.push_back(1);
    avcc.data.insert(avcc.data.end(), h264->extradata().begin(), h264->extradata().end());
    vr::Record head;
    head.type = vr::RecordType::Config;
    head.data.push_back(2);
    head.data.insert(head.data.end(), opus->extradata().begin(), opus->extradata().end());
    configs.push_back(avcc);
    configs.push_back(head);
    sink.setConfig(configs);

    std::vector<std::uint8_t> yuv(static_cast<std::size_t>(vr::config::kVideoWidth) * vr::config::kVideoHeight * 3 / 2);
    std::size_t nextAudio = 0;
    std::int64_t tick = 0;
    std::vector<vr::video::EncodedPacket> packets;
    for (int f = 0; f < frames; ++f) {
        CHECK(sink.selectForFrame(static_cast<std::uint64_t>(tick)));
        makeFrame(yuv, f);
        packets.clear();
        CHECK(h264->encode(yuv.data(), tick, packets));
        for (auto& p : packets) {
            vr::Record rec;
            rec.type = vr::RecordType::Video;
            rec.flags = p.keyframe ? vr::kFlagKeyframe : 0;
            rec.timestamp = p.pts;
            rec.data = std::move(p.data);
            CHECK(sink.write(rec));
        }
        // 1 フレーム（0.1 秒）ぶんの音声
        const std::size_t perFrame = static_cast<std::size_t>(vr::config::kAudioRate / fps / frameSamples);
        for (std::size_t k = 0; k < perFrame && nextAudio < audio.size(); ++k, ++nextAudio) {
            vr::Record rec;
            rec.type = vr::RecordType::Audio;
            rec.timestamp = audio[nextAudio].pts;
            rec.data = audio[nextAudio].data;
            CHECK(sink.write(rec));
        }
        tick += step;
    }
    packets.clear();
    CHECK(h264->flush(packets));
    for (auto& p : packets) {
        vr::Record rec;
        rec.type = vr::RecordType::Video;
        rec.flags = p.keyframe ? vr::kFlagKeyframe : 0;
        rec.timestamp = p.pts;
        rec.data = std::move(p.data);
        CHECK(sink.write(rec));
    }
    for (; nextAudio < audio.size(); ++nextAudio) {
        vr::Record rec;
        rec.type = vr::RecordType::Audio;
        rec.timestamp = audio[nextAudio].pts;
        rec.data = audio[nextAudio].data;
        CHECK(sink.write(rec));
    }
    CHECK(sink.close());

    // 多重化（再符号化しない）し、完成名へ変える
    const auto mux = vr::record::muxToMp4(segDir, partial, [](double) {}, static_cast<std::uint64_t>(frames));
    CHECK(mux.ok);
    if (!mux.ok) {
        std::printf("  mux error: %s\n", mux.error.c_str());
        fs::remove_all(base, ec);
        return;
    }
    fs::rename(partial, mp4, ec);
    CHECK(!ec);

    const std::string file = "'" + mp4.string() + "'";
    const std::string probe = "ffprobe -v error";
    const std::string videoInfo = runCapture(probe + " -select_streams v:0 -show_entries stream=codec_name,width,height,profile -of csv=p=0 " + file);
    const std::string audioInfo = runCapture(probe + " -select_streams a:0 -show_entries stream=codec_name,channels,sample_rate -of csv=p=0 " + file);
    // ffprobe は項目を固定の順（codec_name、profile、width、height など）で出す
    CHECK_EQ(videoInfo, std::string("h264,High,1920,1080"));
    CHECK_EQ(audioInfo, std::string("opus,48000,1"));
    CHECK_EQ(runCapture(probe + " -count_frames -select_streams v:0 -show_entries stream=nb_read_frames"
                                " -of csv=p=0 " + file),
             std::to_string(frames));
    const double duration = std::strtod(runCapture(probe + " -show_entries format=duration -of csv=p=0 " + file).c_str(),
                                        nullptr);
    CHECK(std::fabs(duration - static_cast<double>(frames) / fps) < 0.2);
    // 再生できる（デコードでエラーが出ない）
    CHECK_EQ(runCapture("ffmpeg -v error -i " + file + " -f null - 2>&1 | head -1"), std::string(""));

    fs::remove_all(base, ec);
#endif
}

namespace {

// コマンドの標準出力を全行返す
std::vector<std::string> runLines(const std::string& cmd) {
    std::vector<std::string> lines;
    FILE* pipe = popen((cmd + " 2>/dev/null").c_str(), "r");
    if (!pipe) return lines;
    std::string cur;
    int c = 0;
    while ((c = std::fgetc(pipe)) != EOF) {
        if (c == '\n') {
            lines.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(static_cast<char>(c));
        }
    }
    if (!cur.empty()) lines.push_back(cur);
    pclose(pipe);
    return lines;
}

}  // namespace

TEST_CASE("結合: 同一フレームの印を多重化すると、スキップの P スライスが同じ画面になる（design.md 8.4 章）") {
#ifdef VR_NO_FFPROBE
    std::printf("  (ffprobe が無いため、この検査は省略)\n");
#else
    namespace fs = std::filesystem;
    const fs::path base = fs::temp_directory_path() / ("vr_skip_" + std::to_string(getpid()));
    const fs::path segDir = base / "rec";
    const fs::path partial = base / "out.mp4.partial";
    const fs::path mp4 = base / "out.mp4";
    std::error_code ec;
    fs::create_directories(segDir, ec);

    const int fps = vr::config::kVideoFps;
    const int step = vr::config::kTickRate / fps;
    // 画面の内容の番号。前と同じ番号のフレームは同一フレーム（印だけを書く）
    const std::vector<int> content = {0, 1, 2, 2, 2, 3, 4, 5, 5, 6, 7, 8};
    const int frames = static_cast<int>(content.size());

    std::string err;
    auto h264 = vr::video::H264Encoder::open(vr::config::kVideoWidth, vr::config::kVideoHeight, fps,
                                             vr::config::kVideoBitrate, err);
    CHECK(h264 != nullptr);
    if (!h264) {
        fs::remove_all(base, ec);
        return;
    }
    // 多重化には OpusHead も要る（音声は無し）
    auto opus = vr::audio::OpusEncoder::open(vr::config::kAudioRate, vr::config::kAudioBitrate, err);
    CHECK(opus != nullptr);
    if (!opus) {
        fs::remove_all(base, ec);
        return;
    }
    vr::record::SegmentSink sink(segDir);
    std::vector<vr::Record> configs;
    vr::Record avcc;
    avcc.type = vr::RecordType::Config;
    avcc.data.push_back(1);
    avcc.data.insert(avcc.data.end(), h264->extradata().begin(), h264->extradata().end());
    vr::Record head;
    head.type = vr::RecordType::Config;
    head.data.push_back(2);
    head.data.insert(head.data.end(), opus->extradata().begin(), opus->extradata().end());
    configs.push_back(avcc);
    configs.push_back(head);
    sink.setConfig(configs);

    std::vector<std::uint8_t> yuv(static_cast<std::size_t>(vr::config::kVideoWidth) * vr::config::kVideoHeight * 3 / 2);
    std::vector<vr::video::EncodedPacket> packets;
    std::int64_t tick = 0;
    for (int f = 0; f < frames; ++f) {
        CHECK(sink.selectForFrame(static_cast<std::uint64_t>(tick)));
        if (f > 0 && content[static_cast<std::size_t>(f)] == content[static_cast<std::size_t>(f - 1)]) {
            vr::Record rec;
            rec.type = vr::RecordType::Repeat;
            rec.timestamp = tick;
            CHECK(sink.write(rec));
        } else {
            makeFrame(yuv, content[static_cast<std::size_t>(f)]);
            packets.clear();
            CHECK(h264->encode(yuv.data(), tick, packets));
            for (auto& p : packets) {
                vr::Record rec;
                rec.type = vr::RecordType::Video;
                rec.flags = p.keyframe ? vr::kFlagKeyframe : 0;
                rec.timestamp = p.pts;
                rec.data = std::move(p.data);
                CHECK(sink.write(rec));
            }
        }
        tick += step;
    }
    packets.clear();
    CHECK(h264->flush(packets));
    for (auto& p : packets) {
        vr::Record rec;
        rec.type = vr::RecordType::Video;
        rec.flags = p.keyframe ? vr::kFlagKeyframe : 0;
        rec.timestamp = p.pts;
        rec.data = std::move(p.data);
        CHECK(sink.write(rec));
    }
    CHECK(sink.close());

    const auto mux = vr::record::muxToMp4(segDir, partial, [](double) {}, static_cast<std::uint64_t>(frames));
    CHECK(mux.ok);
    if (!mux.ok) {
        std::printf("  mux error: %s\n", mux.error.c_str());
        fs::remove_all(base, ec);
        return;
    }
    fs::rename(partial, mp4, ec);
    CHECK(!ec);

    const std::string file = "'" + mp4.string() + "'";
    CHECK_EQ(runCapture("ffprobe -v error -count_frames -select_streams v:0 -show_entries stream=nb_read_frames"
                        " -of csv=p=0 " + file),
             std::to_string(frames));
    // 各フレームのハッシュ。同一フレームの位置では、直前のフレームと一致しなければならない
    std::vector<std::string> md5;   // フレームの行（# で始まる見出しは除く）
    for (auto& line : runLines("ffmpeg -v error -i " + file + " -f framemd5 -")) {
        if (!line.empty() && line[0] != '#') md5.push_back(line);
    }
    CHECK_EQ(md5.size(), static_cast<std::size_t>(frames));
    if (md5.size() == static_cast<std::size_t>(frames)) {
        auto hashAt = [&](int f) {
            const std::string& line = md5[static_cast<std::size_t>(f)];
            return line.substr(line.rfind(',') + 1);
        };
        for (int f = 1; f < frames; ++f) {
            const bool same = content[static_cast<std::size_t>(f)] == content[static_cast<std::size_t>(f - 1)];
            if (same) {
                CHECK_EQ(hashAt(f), hashAt(f - 1));
            } else {
                CHECK(hashAt(f) != hashAt(f - 1));
            }
        }
    }
    CHECK_EQ(runCapture("ffmpeg -v error -i " + file + " -f null - 2>&1 | head -1"), std::string(""));

    fs::remove_all(base, ec);
#endif
}

TEST_CASE("符号化: 指定したフレームは I フレーム（IDR）になる（設計 6.3 章）") {
    std::string err;
    auto h264 = vr::video::H264Encoder::open(vr::config::kVideoWidth, vr::config::kVideoHeight,
                                             vr::config::kVideoFps, vr::config::kVideoBitrate, err);
    CHECK(h264 != nullptr);
    if (!h264) return;
    std::vector<std::uint8_t> yuv(static_cast<std::size_t>(vr::config::kVideoWidth) * vr::config::kVideoHeight * 3 / 2);
    std::vector<vr::video::EncodedPacket> packets;
    // 画面は同じ。12 番目（時刻 48）だけ I フレームを要求する
    for (int f = 0; f < 15; ++f) {
        makeFrame(yuv, 0);
        CHECK(h264->encode(yuv.data(), f * (vr::config::kTickRate / vr::config::kVideoFps), packets, f == 12));
    }
    CHECK(h264->flush(packets));
    bool requestedKey = false;
    bool beforeKey = false;
    for (const auto& p : packets) {
        if (p.pts == 12 * (vr::config::kTickRate / vr::config::kVideoFps)) requestedKey = p.keyframe;
        if (p.pts == 11 * (vr::config::kTickRate / vr::config::kVideoFps)) beforeKey = p.keyframe;
    }
    CHECK(requestedKey);
    CHECK(!beforeKey);
}
