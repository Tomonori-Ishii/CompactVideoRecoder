#pragma once

// 録画の流れ（docs2/design.md 4、5、10〜12 章）。
// 開始: 空き容量の確認、符号化器・音声の起動、録画フォルダの作成、窓の最小化。
// 録画中: 映像スレッド（100ms ごと）と音声スレッド（20ms ごと）が、セグメントへ書く。
// 停止: スレッドを止め、符号化器を流し切り、空き容量を確かめてから mp4 を作る。

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include "app/errors.hpp"

namespace vr {

struct RecordOptions {
    bool useMic = true;
    std::string micId;          // 空なら最初の入力
    bool useSpeaker = true;     // スピーカー（システム音）を取る。取れなければマイクだけで録る
};

class Recorder {
public:
    Recorder();
    ~Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    // 録画を始める。失敗時は err と detail（場所など）を返す。
    bool start(const RecordOptions& options, RecorderError& err, std::string& detail);

    void setPaused(bool paused);
    void setMuted(bool muted);
    // マイクが切断されたか（録画中。切断中は無音で録り続ける）。
    bool micLost() const;
    // 切断中に、使うマイクを選ぶ（空なら元のマイク）。再接続は音声スレッドが行う。
    void requestMic(const std::string& id);

    // 停止して mp4 を作る。成功なら savedPath に出力先を返す。
    bool stop(RecorderError& err, std::string& detail, std::filesystem::path& savedPath);

    bool isRecording() const;
    // 録画スレッドが停止を要求したか（空き容量、取得失敗、音声の溢れ、2 時間の上限）。
    // 画面は、これが true になったら stop() を呼ぶ。
    bool autoStopRequested() const;
    // 録画を止めた理由が上限（2 時間）だったか。停止が終わった後に読む。
    bool stoppedAtLimit() const;
    // 映像の記録済みフレーム数（時刻の基準は 1/10 秒）。
    std::uint64_t framesRecorded() const;
    // 記録済みの映像の長さ（ミリ秒。一時停止の時間は含まない。fps が変わっても正しい）
    std::int64_t elapsedMs() const;
    // 直近の音量（dB。-60〜0）。
    double levelDb() const;
    // スピーカーの音を取れているか（取れないときは画面に表示する）。
    bool speakerAvailable() const;
    // mp4 作成の進み具合（0.0〜1.0）。停止処理の中で更新する。
    double muxProgress() const;
    const std::string& encoderName() const;
    const std::filesystem::path& recordingDir() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace vr
