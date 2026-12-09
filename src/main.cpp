// 起動、窓、操作の受け付け（docs2/design.md 2、3、4 章）。
// 停止の処理（mp4 の作成）は別スレッドで行い、画面は止めない。

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <cstdio>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "app/errors.hpp"
#include "app/recorder.hpp"
#include "app/state_machine.hpp"
#include "config.hpp"
#include "platform/platform.hpp"
#include "storage/cleanup.hpp"
#include "raylib.h"
#include "ui/draw.hpp"
#include "ui/layout.hpp"

namespace {

// 表示用の日本語フォント（Noto Sans JP のサブセット、SIL OFL 1.1）。
// 配布時は埋め込み（bin2c）に置き換える。ビルド時に VR_FONT_PATH で場所を渡す。
#ifndef VR_FONT_PATH
#define VR_FONT_PATH "third_party/fonts/NotoSansJP-Subset.ttf"
#endif
constexpr const char* kFontPath = VR_FONT_PATH;
constexpr float kFontBaseSize = 14.0f;   // 14px。UI の文字サイズと合わせる

// 画面に出す日本語の文字（フォントに含める範囲）。
const char* const kUiStrings[] = {
    "開始", "一時停止", "再開", "停止", "ミュート", "ミュート解除", "マイク", "マイクが見つかりません",
    "保存しています… ", "保存しました: ", "スピーカーの音を取得できません", "録画していない",
    "すでに録画中", "保存先を作れない", "Downloads を作れない", "録画フォルダを作れない",
    "映像の符号化器を開けない", "セグメントが無い", "名前の変更に失敗", "パケットの確保に失敗",
    "書き込みに失敗", "ヘッダの書き込みに失敗", "終端の書き込みに失敗", "出力を開けない",
    "名前の変更に失敗", "mp4 の作成に失敗", "ストリームの作成に失敗", "フレームの確保に失敗",
    "設定（avcC か OpusHead）が無い", "セグメントが途中で切れている", "セグメントを開けない",
};

// フォントに入れる文字の集まり（ASCII、表示文言、エラー文言）
std::vector<int> collectCodepoints() {
    std::set<int> cps;
    for (int c = 32; c < 127; ++c) cps.insert(c);
    cps.insert(0x2026);   // …
    auto addText = [&cps](const std::string& s) {
        int count = 0;
        int* list = LoadCodepoints(s.c_str(), &count);
        for (int i = 0; i < count; ++i) cps.insert(list[i]);
        UnloadCodepoints(list);
    };
    for (const char* s : kUiStrings) addText(s);
    for (int e = 0; e <= static_cast<int>(vr::RecorderError::Other); ++e) {
        addText(vr::errorMessage(static_cast<vr::RecorderError>(e), "x"));
    }
    return std::vector<int>(cps.begin(), cps.end());
}

Font loadUiFont() {
    const std::vector<int> cps = collectCodepoints();
    Font f = LoadFontEx(kFontPath, static_cast<int>(kFontBaseSize), const_cast<int*>(cps.data()),
                        static_cast<int>(cps.size()));
    if (f.texture.id == 0) return GetFontDefault();   // 見つからないときは日本語が出ない
    SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
    return f;
}

std::string micLabel(const std::vector<vr::platform::InputDevice>& devices, std::size_t index) {
    if (devices.empty()) return "";
    const auto& d = devices[index % devices.size()];
    if (!d.name.empty()) return d.name;
    return "マイク " + std::to_string(index % devices.size() + 1);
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
    InitWindow(vr::config::kWindowWidth, vr::config::kWindowHeight, "Video Recoder");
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
            std::ofstream log(userDir / "recorder.log", std::ios::app);
            log << "起動時の掃除: 削除 " << cleanupResult.removed << " 件、残す " << cleanupResult.kept << " 件\n";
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
    std::string message = waylandSession ? "Wayland is not supported." : "";
    bool messageIsSaved = false;
    std::string lastTitle = "Video Recoder";
    double lastMicRefresh = GetTime();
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
                case vr::ui::Button::Start: tooltip = "開始"; break;
                case vr::ui::Button::PauseResume:
                    tooltip = state == vr::RecState::Paused ? "再開" : "一時停止";
                    break;
                case vr::ui::Button::Stop: tooltip = "停止"; break;
                case vr::ui::Button::Mute: tooltip = muted ? "ミュート解除" : "ミュート"; break;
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
                message = "保存しました: " + savedPath.string();
                messageIsSaved = true;
                ticker.offset = 0.0f;
            } else {
                state = vr::nextState(state, vr::RecEvent::StopFailed).value_or(state);
                message = vr::errorMessage(stopErr, stopDetail);
                messageIsSaved = false;
            }
        }

        // 表示
        vr::ui::ViewModel vm;
        vm.state = state;
        vm.muted = muted;
        vm.elapsedMs = state == vr::RecState::Recording || state == vr::RecState::Paused
                           ? static_cast<std::int64_t>(recorder.framesRecorded()) * 100
                           : 0;
        // 窓のタイトルに経過時間を出す（最小化中もタスクバーで見える）。秒単位で更新する
        {
            std::string title = "Video Recoder";
            if (state == vr::RecState::Recording || state == vr::RecState::Paused) {
                const std::int64_t total = vm.elapsedMs / 1000;
                char buf[32];
                std::snprintf(buf, sizeof buf, " - %lld:%02lld:%02lld", static_cast<long long>(total / 3600),
                              static_cast<long long>(total / 60 % 60), static_cast<long long>(total % 60));
                title += buf;
                if (state == vr::RecState::Paused) title += " 一時停止";
            }
            if (title != lastTitle) {
                SetWindowTitle(title.c_str());
                lastTitle = title;
            }
        }
        const bool live = state == vr::RecState::Recording;
        vm.db = live ? recorder.levelDb() : -60.0;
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
            vm.message = "スピーカーの音を取得できません";
        }
        // マイクの切断は英語で表示する（無音のまま録り続けていることを示す）
        if (recorder.isRecording() && recorder.micLost()) {
            vm.message = "Microphone disconnected";
            vm.messageIsSaved = false;
        }
        vm.lightTheme = vr::platform::prefersLightTheme();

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
