// 起動、窓、操作の受け付け（docs2/design.md 2、3、4 章）。
// 停止の処理（mp4 の作成）は別スレッドで行い、画面は止めない。

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "app/errors.hpp"
#include "strings.hpp"
#include "ui/font_data.hpp"
#include "app/recorder.hpp"
#include "app/state_machine.hpp"
#include "config.hpp"
#include "platform/platform.hpp"
#include "storage/cleanup.hpp"
#include "raylib.h"
#include "ui/draw.hpp"
#include "ui/layout.hpp"

namespace {

// 表示用のフォント（Lato、SIL OFL 1.1。英数字のサブセット）。実行ファイルに埋め込んでいる。
constexpr float kFontBaseSize = 14.0f;   // 14px。UI の文字サイズと合わせる

Font loadUiFont() {
    // 表示に使う文字: ASCII と省略記号（…）
    std::vector<int> cps;
    for (int c = 32; c < 127; ++c) cps.push_back(c);
    cps.push_back(0x2026);
    Font f = LoadFontFromMemory(".ttf", vr::ui::kUiFontData, static_cast<int>(vr::ui::kUiFontDataSize),
                                static_cast<int>(kFontBaseSize), cps.data(), static_cast<int>(cps.size()));
    if (f.texture.id == 0) return GetFontDefault();   // 読めないときは既定のフォント
    SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
    return f;
}

std::string micLabel(const std::vector<vr::platform::InputDevice>& devices, std::size_t index) {
    if (devices.empty()) return "";
    const auto& d = devices[index % devices.size()];
    if (!d.name.empty()) return d.name;
    return vr::text::kMicPrefix + std::to_string(index % devices.size() + 1);
}

// 失敗の詳細を stderr に出す（design.md 13 章）。画面には、その種別の文言だけを出す
void logFailure(const char* where, vr::RecorderError err, const std::string& detail) {
    std::cerr << vr::text::kLogErrorPrefix << where << ": " << vr::errorMessage(err, detail);
    // 文言に詳細が入らない種別だけ、詳細を後ろに付ける
    const bool inMessage = err == vr::RecorderError::DiskStopped || err == vr::RecorderError::Other;
    if (!detail.empty() && !inMessage) std::cerr << " (" << detail << ")";
    std::cerr << "\n";
}

}  // namespace

int main() {
#if defined(__linux__)
    // Linux 版は CPU 描画のみ（GPU を使わない）。Mesa は OpenGL の初期化時にこの変数を読むため、
    // InitWindow より前に設定する。mac / Windows 版は GPU が使えれば既定で GPU を使う。
    setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
#endif
    // ALWAYS_RUN: 最小化中もループを止めない（録画中に最小化するため。raylib は既定では止める）
    SetConfigFlags(FLAG_WINDOW_UNDECORATED | FLAG_WINDOW_ALWAYS_RUN);
    SetTraceLogLevel(LOG_WARNING);   // raylib の INFO 行は出さない（stderr は失敗の詳細に使う）
    InitWindow(vr::config::kWindowWidth, vr::config::kWindowHeight, vr::text::kAppTitle);
    // 起動時の位置: 窓の左下を、作業領域（パネルを除いた画面）の左下に合わせる。
    // 作業領域が分からない OS では、窓がいる画面の左下に合わせる。
    {
        int ax = 0;
        int ay = 0;
        int aw = 0;
        int ah = 0;
        if (vr::platform::workArea(ax, ay, aw, ah) == vr::platform::Result::Ok) {
            SetWindowPosition(ax, ay + ah - GetScreenHeight());
        } else {
            const int monitor = GetCurrentMonitor();
            const Vector2 origin = GetMonitorPosition(monitor);
            const int bottom = static_cast<int>(origin.y) + GetMonitorHeight(monitor);
            SetWindowPosition(static_cast<int>(origin.x), bottom - GetScreenHeight());
        }
    }
    SetTargetFPS(60);
    const Font font = loadUiFont();

    // 起動時の掃除（別スレッド。終わるまで「開始」は無効）
    std::filesystem::path userDir;
    std::atomic<bool> cleanupDone{false};
    vr::CleanupResult cleanupResult;
    std::thread cleanupThread;
    if (vr::platform::userDataDir(userDir) == vr::platform::Result::Ok) {
        cleanupThread = std::thread([&]() {
            cleanupResult = vr::cleanupRecordings(userDir);
            std::ostream& log = std::cerr;   // ログは stderr に出す（design.md 13 章）
            log << vr::text::kLogStartupCleanup << cleanupResult.removed << vr::text::kLogKeptCount << cleanupResult.kept << vr::text::kLogLineEnd;
            for (const auto& line : cleanupResult.log) log << "  " << line << "\n";
            cleanupDone = true;
        });
    } else {
        cleanupDone = true;
    }

    vr::Recorder recorder;
    vr::ui::TickerState ticker;
    vr::RecState state = vr::RecState::Idle;
    std::vector<vr::platform::InputDevice> mics = vr::platform::listInputDevices();
    std::size_t micIndex = 0;
    std::string recMicName;   // 録音中のマイクの表示名（切断中も、切断前の名前を出し続ける）
    bool muted = false;
    // 開始できない環境（Wayland など）は、起動時に英語で知らせ、開始ボタンを無効にする
    const bool waylandSession = vr::platform::isWaylandSession();
    std::string message = waylandSession ? vr::text::kWaylandNotSupported : "";
    bool messageIsSaved = false;
    std::string lastTitle = vr::text::kAppTitle;
    double lastMicRefresh = GetTime();
    double lastLevelAt = -1.0;   // 音量を最後に読んだ時刻（未読のときは負）
    double shownDb = -60.0;      // 画面に出す音量（dB）
    // 窓の移動（ボタン以外を左ドラッグ）。押した時の窓の位置とカーソルの位置を覚えておき、
    // 動いた分だけ窓を動かす（カーソルは画面全体の座標で取る）
    bool dragging = false;
    Vector2 dragWinStart{0.0f, 0.0f};
    Vector2 dragCursorStart{0.0f, 0.0f};

    // 停止の処理（別スレッド）
    std::thread stopThread;
    std::atomic<bool> stopDone{false};
    bool stopOk = false;
    vr::RecorderError stopErr = vr::RecorderError::Other;
    std::string stopDetail;
    std::filesystem::path savedPath;

    auto beginStop = [&]() {
        state = vr::nextState(state, vr::RecEvent::Stop).value_or(state);
        muted = false;   // 次の開始は解除された状態から始まる（design.md 2.1）
        stopDone = false;
        stopThread = std::thread([&]() {
            stopOk = recorder.stop(stopErr, stopDetail, savedPath);
            stopDone = true;
        });
    };

    while (!WindowShouldClose()) {
        const float dt = GetFrameTime();

        // マイクの一覧は約 1 秒ごとに更新する（録画中と一時停止中は選択を変えない）
        if (GetTime() - lastMicRefresh >= 1.0) {
            lastMicRefresh = GetTime();
            // 待機中と、マイクの切断中は一覧を更新する（切断中は、別のマイクを選べるように）
            if (state == vr::RecState::Idle || recorder.micLost()) {
                mics = vr::platform::listInputDevices();
                if (micIndex >= mics.size()) micIndex = 0;
            }
        }

        const vr::ui::Layout layout = vr::ui::layoutFor();
        const Vector2 mouse = GetMousePosition();
        std::string tooltip;
        const auto hit = vr::ui::hitTest(layout, mouse);
        const vr::Enablement en = vr::enablementFor(state);

        // 操作
        if (hit) {
            switch (*hit) {
                case vr::ui::Button::Start: tooltip = vr::text::kStart; break;
                case vr::ui::Button::PauseResume:
                    tooltip = state == vr::RecState::Paused ? vr::text::kResume : vr::text::kPause;
                    break;
                case vr::ui::Button::Stop: tooltip = vr::text::kStop; break;
                case vr::ui::Button::Mute: tooltip = muted ? vr::text::kUnmute : vr::text::kMute; break;
                case vr::ui::Button::Mic: break;
            }
        }
        // 窓の移動
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !hit) {
            float cx = 0.0f;
            float cy = 0.0f;
            dragging = vr::platform::cursorScreenPosition(cx, cy) == vr::platform::Result::Ok;
            if (dragging) {
                dragWinStart = GetWindowPosition();
                dragCursorStart = Vector2{cx, cy};
            }
        }
        if (dragging) {
            float cx = 0.0f;
            float cy = 0.0f;
            if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
                vr::platform::cursorScreenPosition(cx, cy) == vr::platform::Result::Ok) {
                SetWindowPosition(static_cast<int>(dragWinStart.x + cx - dragCursorStart.x),
                                  static_cast<int>(dragWinStart.y + cy - dragCursorStart.y));
            } else {
                dragging = false;
            }
        }
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && hit) {
            switch (*hit) {
                case vr::ui::Button::Start:
                    if (en.start && cleanupDone.load() && !waylandSession) {
                        vr::RecordOptions opt;
                        if (!mics.empty()) opt.micId = mics[micIndex % mics.size()].id;
                        recMicName = micLabel(mics, micIndex);
                        opt.useMic = !mics.empty();
                        vr::RecorderError err{};
                        std::string detail;
                        if (recorder.start(opt, err, detail)) {
                            state = vr::nextState(state, vr::RecEvent::Start).value_or(state);
                            muted = false;
                            recorder.setMuted(false);
                            message.clear();
                            messageIsSaved = false;
                        } else {
                            logFailure("start", err, detail);
                            message = vr::errorMessage(err, detail);
                            messageIsSaved = false;
                        }
                    }
                    break;
                case vr::ui::Button::PauseResume:
                    if (en.pauseResume) {
                        const bool resume = state == vr::RecState::Paused;
                        state = vr::nextState(state, resume ? vr::RecEvent::Resume : vr::RecEvent::Pause)
                                    .value_or(state);
                        recorder.setPaused(!resume);
                    }
                    break;
                case vr::ui::Button::Stop:
                    if (en.stop) {
                        messageIsSaved = false;
                        beginStop();
                    }
                    break;
                case vr::ui::Button::Mute:
                    if (en.mute) {
                        muted = !muted;
                        recorder.setMuted(muted);
                    }
                    break;
                case vr::ui::Button::Mic:
                    // 録画中は切り替えない。ただし、マイクが切断中は別のマイクを選べる
                    if (!mics.empty() && (en.micSelect || (recorder.isRecording() && recorder.micLost()))) {
                        micIndex = (micIndex + 1) % mics.size();
                        if (recorder.isRecording() && !mics.empty()) {
                            recorder.requestMic(mics[micIndex].id);
                            recMicName = micLabel(mics, micIndex);
                        }
                    }
                    break;
            }
        }

        // 録画スレッドが止めた（空き容量、取得失敗、音声の溢れ、上限）ら、画面も停止する。
        // 停止の処理が理由を判定し、エラーがあれば下段に表示する。
        if ((state == vr::RecState::Recording || state == vr::RecState::Paused) &&
            recorder.autoStopRequested()) {
            messageIsSaved = false;
            beginStop();
        }

        // 停止の完了
        if (state == vr::RecState::Stopping && stopDone.load()) {
            stopThread.join();
            if (stopOk) {
                state = vr::nextState(state, vr::RecEvent::StopFinished).value_or(state);
                message = (recorder.stoppedAtLimit() ? vr::text::kSavedAtLimit : vr::text::kSaved) + savedPath.string();
                messageIsSaved = true;
                ticker.offset = 0.0f;
            } else {
                state = vr::nextState(state, vr::RecEvent::StopFailed).value_or(state);
                logFailure("stop", stopErr, stopDetail);
                message = vr::errorMessage(stopErr, stopDetail);
                messageIsSaved = false;
            }
        }

        // 表示
        vr::ui::ViewModel vm;
        vm.state = state;
        vm.muted = muted;
        vm.elapsedMs = state == vr::RecState::Recording || state == vr::RecState::Paused
                           ? recorder.elapsedMs()
                           : 0;
        // 窓のタイトルに経過時間を出す（最小化中もタスクバーで見える）。秒単位で更新する
        {
            std::string title = vr::text::kAppTitle;
            if (state == vr::RecState::Recording || state == vr::RecState::Paused) {
                const std::int64_t total = vm.elapsedMs / 1000;
                char buf[32];
                std::snprintf(buf, sizeof buf, " - %lld:%02lld:%02lld", static_cast<long long>(total / 3600),
                              static_cast<long long>(total / 60 % 60), static_cast<long long>(total % 60));
                title += buf;
                if (state == vr::RecState::Paused) title += vr::text::kPausedSuffix;
            }
            if (title != lastTitle) {
                SetWindowTitle(title.c_str());
                lastTitle = title;
            }
        }
        const bool live = state == vr::RecState::Recording;
        if (!live) {
            shownDb = -60.0;
            lastLevelAt = -1.0;
        } else if (lastLevelAt < 0.0 || GetTime() - lastLevelAt >= vr::config::kMeterIntervalS) {
            shownDb = recorder.levelDb();
            lastLevelAt = GetTime();
        }
        vm.db = shownDb;
        vm.micAvailable = !mics.empty();
        vm.startBlocked = waylandSession;
        // 録画中と一時停止中は、録音に使っているマイクの名前を出す
        vm.micName = (state == vr::RecState::Recording || state == vr::RecState::Paused) && !recMicName.empty()
                         ? recMicName
                         : micLabel(mics, micIndex);
        vm.speakerOk = recorder.speakerAvailable();
        vm.saving = state == vr::RecState::Stopping;
        vm.savingPercent = recorder.muxProgress() * 100.0;
        vm.messageIsSaved = messageIsSaved;
        vm.message = message;
        if (live && message.empty() && !vm.speakerOk) {
            vm.message = vr::text::kNoSpeaker;
        }
        // マイクの切断は英語で表示する（無音のまま録り続けていることを示す）
        if (recorder.isRecording() && recorder.micLost()) {
            vm.message = vr::text::kMicDisconnected;
            vm.messageIsSaved = false;
        }

        BeginDrawing();
        vr::ui::drawFrame(layout, vm, font, ticker, dt, mouse, tooltip);
        EndDrawing();
    }

    if (cleanupThread.joinable()) cleanupThread.join();
    // 終了時に録画中なら止める（mp4 を作る）
    if (state == vr::RecState::Recording || state == vr::RecState::Paused) {
        beginStop();
    }
    if (stopThread.joinable()) stopThread.join();

    if (font.texture.id != GetFontDefault().texture.id) UnloadFont(font);
    CloseWindow();
    return 0;
}
