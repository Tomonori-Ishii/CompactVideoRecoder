#include "ui/layout.hpp"

#include "config.hpp"

namespace vr::ui {

Layout layoutFor() {
    Layout l{};
    const float left = 8.0f;
    const float right = static_cast<float>(vr::config::kWindowWidth) - 8.0f;
    const float top = 6.0f;

    // 上段（高さ 20）
    l.elapsed = Rectangle{left, top, 72.0f, 20.0f};
    l.db = Rectangle{left + 72.0f, top, 52.0f, 20.0f};
    l.meter = Rectangle{left + 72.0f + 52.0f + 6.0f, top + 6.0f, right - (left + 72.0f + 52.0f + 6.0f), 8.0f};

    // 下段（高さ 20）。ボタンは右寄せに 4 個（30×20、間隔 6）
    const float rowY = top + 20.0f + 2.0f;
    const float btnW = 30.0f;
    const float gap = 6.0f;
    const float btnsWidth = 4 * btnW + 3 * gap;
    float x = right - btnsWidth;
    for (int i = 0; i < 4; ++i) {
        l.buttons[i] = Rectangle{x, rowY, btnW, 20.0f};
        x += btnW + gap;
    }
    l.mic = Rectangle{left, rowY, (right - btnsWidth) - left - 6.0f, 20.0f};

    // 最下段（高さ 13）
    l.message = Rectangle{left, rowY + 20.0f + 2.0f, right - left, 13.0f};
    return l;
}

std::optional<Button> hitTest(const Layout& l, Vector2 p) {
    if (CheckCollisionPointRec(p, l.mic)) return Button::Mic;
    const Button order[4] = {Button::Start, Button::PauseResume, Button::Stop, Button::Mute};
    for (int i = 0; i < 4; ++i) {
        if (CheckCollisionPointRec(p, l.buttons[i])) return order[i];
    }
    return std::nullopt;
}

}  // namespace vr::ui
