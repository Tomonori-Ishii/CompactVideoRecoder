#pragma once

// 画面の描画（docs2/design.md 2、3、6.4 章）。

#include <cstdint>
#include <string>

#include "app/state_machine.hpp"
#include "raylib.h"
#include "ui/layout.hpp"

namespace vr::ui {

struct ViewModel {
    RecState state = RecState::Idle;
    bool muted = false;
    std::int64_t elapsedMs = 0;
    double db = -60.0;
    std::string micName;          // 表示名（無ければ「マイク N」）
    bool micAvailable = false;    // 入力デバイスが 1 つ以上ある
    bool startBlocked = false;    // 開始できない環境（Wayland など）。開始ボタンを無効に見せる
    bool speakerOk = true;        // スピーカーの音を取れているか
    std::string message;          // 下段のメッセージ（省略前の全文）
    bool messageIsSaved = false;  // 保存完了（ティッカーで流す）
    bool saving = false;          // 保存中（進み具合を表示する）
    double savingPercent = 0.0;   // 0〜100
    std::string hoverText;        // ツールチップ（空なら出さない）
    bool lightTheme = true;
};

struct TickerState {
    float offset = 0.0f;   // 流した距離（px）
};

// 1 フレーム分を描く。mouse はツールチップの位置、dt は前フレームからの秒数。
void drawFrame(const Layout& layout, const ViewModel& vm, Font font, TickerState& ticker, float dt,
               Vector2 mouse, const std::string& tooltip);

}  // namespace vr::ui
