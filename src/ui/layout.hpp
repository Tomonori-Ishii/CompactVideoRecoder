#pragma once

// 画面のレイアウト（docs2/design.md 3.1 章）。論理ピクセル（292×80）で計算する。

#include <optional>

#include "raylib.h"

namespace vr::ui {

enum class Button { Start, PauseResume, Stop, Mute, Mic };

struct Layout {
    Rectangle elapsed;      // 経過時間（左上）
    Rectangle db;           // dB 表示（上段の中央、右揃え）
    Rectangle meter;        // 音量バー（上段の右）
    Rectangle mic;          // マイク選択（下段の左）
    Rectangle buttons[4];   // 開始・一時停止/再開・停止・ミュート（下段の右）
    Rectangle message;      // メッセージ（最下段）
};

Layout layoutFor();

// 点がどのボタン（マイク選択を含む）の上にあるか。
std::optional<Button> hitTest(const Layout& layout, Vector2 p);

}  // namespace vr::ui
