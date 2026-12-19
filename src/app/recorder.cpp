#include "app/recorder.hpp"
#include "strings.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "app/cpu_pacing.hpp"
#include "app/format.hpp"
#include "audio/capture.hpp"
#include "audio/mixer.hpp"
#include "audio/opus_encoder.hpp"
#include "audio/sample_ring.hpp"
#include "config.hpp"
#include "platform/platform.hpp"
#include "record/mux.hpp"
#include "record/segment.hpp"
#include "record/segment_sink.hpp"
#include "storage/disk_policy.hpp"
#include "storage/naming.hpp"
#include "storage/state_file.hpp"
#include "video/h264_encoder.hpp"
#include "video/letterbox.hpp"
#include "video/repeat.hpp"
#include "video/skip_slice.hpp"

namespace vr {

using Clock = std::chrono::steady_clock;

struct Recorder::Impl {
    // 状態
    std::atomic<bool> running{false};
    std::atomic<bool> stopRequested{false};
    std::atomic<bool> paused{false};
    std::atomic<bool> muted{false};
    std::atomic<std::uint64_t> frames{0};
    std::atomic<std::int64_t> ticks{0};     // 記録済みの時間（config::kTickRate の単位）
    std::atomic<int> fpsNow{10};           // いまの fps（CPU 監視で下がる）
    std::atomic<double> level{-60.0};
    std::atomic<bool> speakerOk{false};
    std::atomic<double> muxProgress{0.0};
    std::atomic<int> stopCause{0};   // 0 なし、1 空き容量、2 取得失敗、3 書き込み失敗、4 音声の溢れ、5 上限（2 時間）
    std::mutex stateMu;

    // 資源
    std::unique_ptr<platform::ScreenCapture> capture;
    platform::DisplayInfo info;
    std::unique_ptr<video::Letterbox> letterbox;
    std::unique_ptr<video::H264Encoder> h264;
    std::unique_ptr<audio::OpusEncoder> opus;
    audio::SampleRing micRing{static_cast<std::size_t>(config::kAudioRate) * 2};
    audio::SampleRing speakerRing{static_cast<std::size_t>(config::kAudioRate) * 2};
    std::unique_ptr<audio::AudioCapture> mic;
    std::unique_ptr<audio::AudioCapture> speaker;
    bool wantMic = false;                  // マイクを録るか（録画開始時の設定）
    std::string micDevice;                 // いま録っているマイクの ID（音声スレッドだけが変える）
    std::atomic<bool> micLost{false};      // マイクが切断された（無音で録り続け、画面に表示する）
    std::mutex micReqMu;
    std::string micRequest;                // 切断中に利用者が選んだマイク（空なら元のマイク）
    void checkMic();                       // 切断の検出と、再接続・切り替え（音声スレッド）
    bool wantSpeaker = false;          // スピーカーを録るか（録画開始時の設定）
    std::string speakerDevice;         // いま録っているモニターの ID（空なら無し）
    void checkSpeakerSwitch();         // 既定の出力先が変わったら、モニターを開き直す（音声スレッド）
    std::unique_ptr<record::SegmentSink> sink;
    std::thread videoThread;
    std::thread audioThread;

    std::filesystem::path baseDir;      // userData
    std::filesystem::path downloads;    // 出力先
    std::filesystem::path recDir;
    std::string startedAt;
    std::string encoderName;
    bool excludedWindow = false;

    StateInfo state;

    void saveState(const char* name, const std::optional<std::string>& partial) {
        std::lock_guard<std::mutex> lock(stateMu);
        state.state = name;
        state.partialPath = partial;
        state.framesRecorded = frames.load();
        state.fps = fpsNow.load();
        std::error_code ec;
        writeStateFile(recDir, state, ec);
    }

    void videoLoop();
    void audioLoop();
};

void Recorder::Impl::videoLoop() {
    const std::size_t srcBytes = static_cast<std::size_t>(info.widthPx) * info.heightPx * 4;
    std::vector<std::uint8_t> bgra(srcBytes);
    std::vector<std::uint8_t> yuv(letterbox->frameBytes());
    std::vector<video::EncodedPacket> packets;
    // 同一フレームの省略は、SPS と PPS が読める符号化器のときだけ使う
    video::ParamSets ps;
    const bool omitDuplicates = video::parseAvcC(h264->extradata(), ps);
    RepeatDetector repeats;
    std::int64_t lastKeyTick = -config::kIdrIntervalTicks;   // 直前の I フレームの時刻（最初のフレームは必ず I）

    std::int64_t tick = 0;                    // 次のフレームの時刻（config::kTickRate の単位）
    std::uint64_t frameCount = 0;             // 符号化したフレームの数
    int level = 0;                            // fps の段（pacing::kFpsLevels の番号）
    int fps = pacing::kFpsLevels[level];
    int step = pacing::frameStepTicks(fps);
    auto period = std::chrono::microseconds(1000000 / fps);
    fpsNow = fps;
    int failedGrabs = 0;
    auto lastDiskCheck = Clock::now();
    auto next = Clock::now();

    // CPU 使用率の監視（1 秒ごと。全コア数で割った値）
    const int cores = platform::logicalCores();
    double cpuLast = 0.0;
    bool cpuOk = platform::processCpuSeconds(cpuLast) == platform::Result::Ok;
    auto cpuSampleAt = Clock::now();

    while (!stopRequested.load()) {
        next += period;
        // 遅れた周期は取り戻さない（続けて取らない）。過ぎた時刻は飛ばし、次の時刻に 1 回だけ取る（設計 6.1 章）
        const auto late = Clock::now();
        while (next <= late) next += period;
        std::this_thread::sleep_until(next);
        if (paused.load()) {
            cpuSampleAt = Clock::now();   // 一時停止中の CPU は数えない
            if (cpuOk) cpuOk = platform::processCpuSeconds(cpuLast) == platform::Result::Ok;
            continue;
        }

        const auto now = Clock::now();
        if (cpuOk && now - cpuSampleAt >= std::chrono::seconds(1)) {
            double cpuNow = 0.0;
            if (platform::processCpuSeconds(cpuNow) == platform::Result::Ok) {
                const double wall = std::chrono::duration<double>(now - cpuSampleAt).count();
                const double percent = pacing::cpuPercent(cpuNow - cpuLast, wall, cores);
                const int nextLv = pacing::nextLevel(level, percent);
                if (nextLv != level) {
                    level = nextLv;
                    fps = pacing::kFpsLevels[level];
                    step = pacing::frameStepTicks(fps);
                    period = std::chrono::microseconds(1000000 / fps);
                    fpsNow = fps;
                    std::lock_guard<std::mutex> lock(stateMu);
                    state.fpsChanges.emplace_back(tick, fps);   // 変えた時刻と、新しい fps を記録する
                }
                cpuLast = cpuNow;
                cpuSampleAt = now;
            } else {
                cpuOk = false;   // CPU 時間が読めない環境では監視しない
            }
        }

        // 取得（失敗が 3 秒以上続いたら止める）
        if (capture->grab(bgra.data(), bgra.size(), info.widthPx, info.heightPx) != platform::Result::Ok) {
            if (++failedGrabs >= fps * 3) {
                stopCause = 2;
                stopRequested = true;
                break;
            }
            continue;
        }
        failedGrabs = 0;
        letterbox->convert(bgra.data(), yuv.data());

        if (!sink->selectForFrame(static_cast<std::uint64_t>(tick))) {
            stopCause = 3;
            stopRequested = true;
            break;
        }
        // 前の時刻と同じ画面は符号化せず、印（REPEAT）だけを残す。多重化のときにスキップスライスを組む（設計 8.4 章）。
        // ただし、前の I フレームから 3 秒以上たったら、同じ画面でも I フレームを作る（途中からの再生と、シークのため）
        const bool keyDue = tick - lastKeyTick >= config::kIdrIntervalTicks;
        const bool same = omitDuplicates && repeats.isRepeat(yuv);
        if (same && !keyDue) {
            Record rec;
            rec.type = RecordType::Repeat;
            rec.timestamp = tick;
            if (!sink->write(rec)) {
                stopCause = 3;
                stopRequested = true;
                break;
            }
        } else {
            packets.clear();
            if (!h264->encode(yuv.data(), tick, packets, keyDue)) {
                stopCause = 3;
                stopRequested = true;
                break;
            }
            for (auto& p : packets) {
                if (p.keyframe) lastKeyTick = p.pts;
                Record rec;
                rec.type = RecordType::Video;
                rec.flags = p.keyframe ? kFlagKeyframe : 0;
                rec.timestamp = p.pts;
                rec.data = std::move(p.data);
                if (!sink->write(rec)) {
                    stopCause = 3;
                    stopRequested = true;
                    break;
                }
            }
        }
        tick += step;
        ++frameCount;
        frames = frameCount;
        ticks = tick;

        // 10 秒ごとに空き容量を確かめる（design.md 9 章）
        if (Clock::now() - lastDiskCheck >= std::chrono::seconds(config::kDiskCheckIntervalS)) {
            lastDiskCheck = Clock::now();
            std::uint64_t freeB = 0;
            if (platform::freeBytes(baseDir, freeB) == platform::Result::Ok &&
                shouldStopForSpace(freeB, sink->bytesWritten())) {
                stopCause = 1;
                stopRequested = true;
            }
        }
        if (tick >= static_cast<std::int64_t>(config::kMaxRecordingSeconds) * config::kTickRate) {
            if (stopCause.load() == 0) stopCause = 5;   // ほかの理由が先に立っていれば、それを残す
            stopRequested = true;   // 上限（2 時間）
        }
    }
}

// 既定の出力先が変わっていたら、新しいモニターを開く。開けなければスピーカーは無し（マイクだけで録る）。
void Recorder::Impl::checkSpeakerSwitch() {
    std::string sink;
    if (platform::defaultSinkName(sink) != platform::Result::Ok) return;
    const std::string monitor = sink + ".monitor";
    if (monitor == speakerDevice) return;

    // 切り替えの前の音は捨てる（先に止めてから空にする）
    if (speaker) speaker->stop();
    speaker.reset();
    speakerRing.clear();
    speakerOk = false;
    speakerDevice.clear();

    int native = 0;
    auto next = audio::AudioCapture::open(monitor, config::kAudioRate, speakerRing, native);
    if (next && next->start()) {
        speaker = std::move(next);
        speakerDevice = monitor;
        speakerOk = true;
    }
}

// マイクの切断を見る。届かない時間が長ければ切断とみなし、無音で録り続ける。
// 切断中は、同じマイクが戻ったら再開し、利用者が別のマイクを選んだらそれを開く。
void Recorder::Impl::checkMic() {
    constexpr std::int64_t kLostMs = 1500;
    std::string request;
    {
        std::lock_guard<std::mutex> lock(micReqMu);
        request = micRequest;
    }
    // 切断していなくても、利用者が別のマイクを選んだら開き直す（一時停止中の切り替え）
    const bool switchRequested = !request.empty() && request != micDevice;
    if (!micLost.load() && !switchRequested) {
        if (mic && mic->msSinceLastData() > kLostMs) {
            mic->stop();
            micLost = true;
        }
        return;
    }
    const std::string target = request.empty() ? micDevice : request;
    bool present = false;
    for (const auto& d : platform::listInputDevices()) {
        if (d.id == target) {
            present = true;
            break;
        }
    }
    if (!present) return;

    mic.reset();
    micRing.clear();
    int native = 0;
    auto next = audio::AudioCapture::open(target, config::kAudioRate, micRing, native);
    if (next && next->start()) {
        mic = std::move(next);
        micDevice = target;
        micLost = false;
        std::lock_guard<std::mutex> lock(micReqMu);
        if (micRequest == target) micRequest.clear();
    } else {
        micLost = true;   // 開けなかったら切断中として表示し、次の確認で開き直す
    }
}

void Recorder::Impl::audioLoop() {
    constexpr std::size_t kSamples = config::kOpusFrameSamples;
    std::vector<float> mic(kSamples), spk(kSamples), out(kSamples);
    std::vector<video::EncodedPacket> packets;
    std::uint64_t sampleIndex = 0;
    auto next = Clock::now();
    const auto period = std::chrono::milliseconds(1000 * kSamples / config::kAudioRate);

    auto nextSinkCheck = Clock::now();
    auto nextMicCheck = Clock::now();

    while (!stopRequested.load()) {
        next += period;
        std::this_thread::sleep_until(next);
        if (wantMic && Clock::now() >= nextMicCheck) {
            nextMicCheck += std::chrono::seconds(1);
            checkMic();
        }
        if (wantSpeaker && Clock::now() >= nextSinkCheck) {
            nextSinkCheck += std::chrono::seconds(1);
            checkSpeakerSwitch();
        }
        micRing.pop(mic.data(), kSamples);
        speakerRing.pop(spk.data(), kSamples);
        if (speakerRing.overflowed() || micRing.overflowed()) {
            stopCause = 4;
            stopRequested = true;
            break;
        }
        if (paused.load()) continue;   // 一時停止中は入力を捨てる（時刻も進めない）

        audio::mixFrame(mic.data(), spk.data(), out.data(), kSamples, muted.load());
        level = audio::rmsDb(out.data(), kSamples);
        packets.clear();
        if (!opus->encode(out.data(), static_cast<int>(kSamples), static_cast<std::int64_t>(sampleIndex), packets)) {
            stopCause = 3;
            stopRequested = true;
            break;
        }
        for (auto& p : packets) {
            Record rec;
            rec.type = RecordType::Audio;
            rec.timestamp = p.pts;
            rec.data = std::move(p.data);
            if (!sink->write(rec)) {
                stopCause = 3;
                stopRequested = true;
                break;
            }
        }
        sampleIndex += kSamples;
    }
}

Recorder::Recorder() : impl_(std::make_unique<Impl>()) {}

Recorder::~Recorder() {
    if (impl_ && impl_->running) {
        RecorderError e{};
        std::string d;
        std::filesystem::path p;
        stop(e, d, p);
    }
}

bool Recorder::start(const RecordOptions& options, RecorderError& err, std::string& detail) {
    Impl& m = *impl_;
    if (m.running) {
        err = RecorderError::Other;
        detail = text::kAlreadyRecording;
        return false;
    }
    m.stopRequested = false;
    m.paused = false;
    m.frames = 0;
    m.stopCause = 0;
    m.speakerOk = false;

    // 保存先と空き容量（design.md 9、10.1 章）
    if (platform::userDataDir(m.baseDir) != platform::Result::Ok) {
        err = RecorderError::Other;
        detail = text::kNoSaveDir;
        return false;
    }
    if (platform::downloadsDir(m.downloads) != platform::Result::Ok) {
        err = RecorderError::Other;
        detail = text::kNoDownloadsDir;
        return false;
    }
    std::uint64_t freeB = 0;
    if (platform::freeBytes(m.baseDir, freeB) != platform::Result::Ok || !canStartRecording(freeB)) {
        err = RecorderError::DiskStart;
        detail = m.baseDir.string();
        return false;
    }

    const std::time_t now = std::time(nullptr);
    const std::tm tm = localTime(now);
    char iso[32] = {};
    std::strftime(iso, sizeof iso, "%Y-%m-%dT%H:%M:%S", &tm);
    m.startedAt = iso;   // design.md 10.3: "YYYY-MM-DDTHH:MM:SS"
    m.recDir = m.baseDir / recordingDirName(tm);
    std::error_code ec;
    std::filesystem::create_directories(m.recDir, ec);
    if (ec) {
        err = RecorderError::Other;
        detail = text::kNoRecordingDir;
        return false;
    }

    // 画面
    m.capture = platform::createScreenCapture();
    if (!m.capture || m.capture->open(m.info) != platform::Result::Ok) {
        err = RecorderError::CaptureDenied;
        detail.clear();
        return false;
    }

    // 符号化器
    std::string why;
    m.letterbox = video::Letterbox::create(m.info.widthPx, m.info.heightPx, config::kVideoWidth, config::kVideoHeight);
    m.h264 = video::H264Encoder::open(config::kVideoWidth, config::kVideoHeight, config::kVideoFps,
                                      config::kVideoBitrate, why);
    if (!m.letterbox || !m.h264) {
        err = RecorderError::Other;
        detail = why.empty() ? text::kNoVideoEncoder : why;
        return false;
    }
    m.encoderName = m.h264->name();
    m.opus = audio::OpusEncoder::open(config::kAudioRate, config::kAudioBitrate, why);
    if (!m.opus) {
        err = RecorderError::Other;
        detail = why;
        return false;
    }

    // セグメントの設定（avcC と OpusHead）
    m.sink = std::make_unique<record::SegmentSink>(m.recDir);
    std::vector<Record> configs;
    Record avcc;
    avcc.type = RecordType::Config;
    avcc.data.push_back(1);
    avcc.data.insert(avcc.data.end(), m.h264->extradata().begin(), m.h264->extradata().end());
    Record opusHead;
    opusHead.type = RecordType::Config;
    opusHead.data.push_back(2);
    opusHead.data.insert(opusHead.data.end(), m.opus->extradata().begin(), m.opus->extradata().end());
    configs.push_back(avcc);
    configs.push_back(opusHead);
    m.sink->setConfig(std::move(configs));

    // マイク（必要なとき）
    if (options.useMic) {
        std::string micId = options.micId;
        if (micId.empty()) {
            const auto inputs = platform::listInputDevices();
            if (inputs.empty()) {
                err = RecorderError::NoMicDevices;
                detail.clear();
                return false;
            }
            micId = inputs.front().id;
        }
        int native = 0;
        m.mic = audio::AudioCapture::open(micId, config::kAudioRate, m.micRing, native);
        if (!m.mic) {
            err = platform::errorFromNative(native);
            detail.clear();
            return false;
        }
        if (!m.mic->start()) {
            err = RecorderError::MicBusy;
            detail.clear();
            return false;
        }
        m.micDevice = micId;
    }
    m.wantMic = options.useMic;

    // スピーカー（取れなければマイクだけで録る）。録画中に既定の出力先が変わったら、音声スレッドで開き直す
    m.wantSpeaker = options.useSpeaker;
    if (options.useSpeaker) {
        platform::LoopbackTarget target{};
        if (platform::findLoopbackTarget(target) == platform::Result::Ok) {
            int native = 0;
            m.speaker = audio::AudioCapture::open(target.deviceId, config::kAudioRate, m.speakerRing, native);
            if (m.speaker && m.speaker->start()) {
                m.speakerOk = true;
                m.speakerDevice = target.deviceId;
            } else {
                m.speaker.reset();
            }
        }
    }

    // 録画中は窓を最小化する（映像に映らない。タスクバーから戻せる）
    m.excludedWindow = m.capture->setWindowExcluded(true) == platform::Result::Ok;

    m.state = StateInfo{};
    m.state.startedAt = m.startedAt;
    m.state.encoder = m.encoderName;
    m.saveState("recording", std::nullopt);

    m.running = true;
    m.videoThread = std::thread([&m] { m.videoLoop(); });
    m.audioThread = std::thread([&m] { m.audioLoop(); });
    return true;
}

void Recorder::setPaused(bool paused) { impl_->paused = paused; }
void Recorder::setMuted(bool muted) { impl_->muted = muted; }

bool Recorder::micLost() const { return impl_->micLost.load(); }

void Recorder::requestMic(const std::string& id) {
    std::lock_guard<std::mutex> lock(impl_->micReqMu);
    impl_->micRequest = id;
}

bool Recorder::stop(RecorderError& err, std::string& detail, std::filesystem::path& savedPath) {
    Impl& m = *impl_;
    if (!m.running) {
        err = RecorderError::Other;
        detail = text::kNotRecording;
        return false;
    }
    m.stopRequested = true;
    if (m.videoThread.joinable()) m.videoThread.join();
    if (m.audioThread.joinable()) m.audioThread.join();
    m.running = false;
    m.saveState("stopping", std::nullopt);

    // 録音を止め、符号化器を流し切る
    if (m.mic) m.mic->stop();
    if (m.speaker) m.speaker->stop();
    std::vector<video::EncodedPacket> packets;
    m.h264->flush(packets);
    for (auto& p : packets) {
        Record rec;
        rec.type = RecordType::Video;
        rec.flags = p.keyframe ? kFlagKeyframe : 0;
        rec.timestamp = p.pts;
        rec.data = std::move(p.data);
        m.sink->write(rec);
    }
    std::vector<video::EncodedPacket> audioPackets;
    m.opus->flush(audioPackets);
    for (auto& p : audioPackets) {
        Record rec;
        rec.type = RecordType::Audio;
        rec.timestamp = p.pts;
        rec.data = std::move(p.data);
        m.sink->write(rec);
    }
    const std::uint64_t intermediate = m.sink->bytesWritten();
    m.sink->close();
    if (m.excludedWindow) m.capture->setWindowExcluded(false);   // 窓を元に戻す
    m.capture.reset();

    const int cause = m.stopCause.load();
    if (cause == 2 || cause == 3 || cause == 4) {
        m.saveState("failed", std::nullopt);
        if (cause == 2) err = RecorderError::CaptureFailed;
        else if (cause == 3) err = RecorderError::WriteFailed;
        else err = RecorderError::AudioOverflow;
        detail.clear();
        return false;
    }

    // 空き容量（mp4 を作れるか。design.md 9 章）
    std::uint64_t freeB = 0;
    const bool enoughSpace = platform::freeBytes(m.downloads, freeB) == platform::Result::Ok &&
                             canMux(freeB, intermediate);
    if (cause == 1 || !enoughSpace) {
        m.saveState("stopped-space", std::nullopt);
        err = RecorderError::DiskStopped;
        detail.clear();
        return false;
    }

    // mp4 を作る（再符号化しない）
    const std::tm tm = localTime(std::time(nullptr));
    const std::filesystem::path finalPath = m.downloads / screenFileName(tm);
    const std::filesystem::path partial = finalPath.string() + ".partial";
    m.saveState("stopping", partial.string());
    m.muxProgress = 0.0;
    const auto mux = record::muxToMp4(m.recDir, partial,
                                      [&m](double p) { m.muxProgress = p; }, m.frames.load());
    if (!mux.ok) {
        std::error_code ec;
        std::filesystem::remove(partial, ec);
        m.saveState("failed", std::nullopt);
        err = RecorderError::MuxFailed;
        detail = mux.error;
        return false;
    }
    std::error_code ec;
    platform::renameReplace(partial, finalPath, ec);
    if (ec) {
        std::filesystem::remove(partial, ec);
        m.saveState("failed", std::nullopt);
        err = RecorderError::MuxFailed;
        detail = text::kRenameFailed;
        return false;
    }
    m.saveState("saved", std::nullopt);
    std::filesystem::remove_all(m.recDir, ec);
    savedPath = finalPath;
    return true;
}

bool Recorder::isRecording() const { return impl_->running.load(); }
bool Recorder::stoppedAtLimit() const { return impl_->stopCause.load() == 5; }
bool Recorder::autoStopRequested() const { return impl_->running.load() && impl_->stopRequested.load(); }
std::uint64_t Recorder::framesRecorded() const { return impl_->frames.load(); }

std::int64_t Recorder::elapsedMs() const {
    return impl_->ticks.load() * 1000 / config::kTickRate;
}
double Recorder::levelDb() const { return impl_->level.load(); }
bool Recorder::speakerAvailable() const { return impl_->speakerOk.load(); }
double Recorder::muxProgress() const { return impl_->muxProgress.load(); }
const std::string& Recorder::encoderName() const { return impl_->encoderName; }
const std::filesystem::path& Recorder::recordingDir() const { return impl_->recDir; }

}  // namespace vr
