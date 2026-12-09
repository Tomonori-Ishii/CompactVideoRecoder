#include "strings.hpp"
#include "ui/draw.hpp"

#include <algorithm>
#include <cmath>

#include "app/errors.hpp"
#include "app/format.hpp"

namespace vr::ui {

namespace {

// 文字サイズは全て 14px。main.cpp の kFontBaseSize も同じ値にする。
constexpr float kFontSize = 14.0f;   // 14px

struct Palette {
    Color bg;
    Color text;
    Color subtle;
    Color meterBack;
    Color meterFill;
    Color accent;      // 開始ボタン（赤）
    Color button;
    Color tooltipBg;
    Color tooltipText;
};

Palette paletteFor(bool light) {
    if (light) {
        return Palette{
            Color{246, 246, 246, 255}, Color{34, 34, 34, 255}, Color{110, 110, 110, 255},
            Color{218, 218, 218, 255}, Color{120, 120, 120, 255}, Color{200, 40, 40, 255},
            Color{60, 60, 60, 255}, Color{40, 40, 40, 235}, Color{250, 250, 250, 255},
        };
    }
    return Palette{
        Color{30, 30, 30, 255}, Color{235, 235, 235, 255}, Color{150, 150, 150, 255},
        Color{70, 70, 70, 255}, Color{170, 170, 170, 255}, Color{230, 70, 70, 255},
        Color{210, 210, 210, 255}, Color{250, 250, 250, 235}, Color{30, 30, 30, 255},
    };
}

Color withAlpha(Color c, float a) {
    c.a = static_cast<unsigned char>(std::clamp(a, 0.0f, 1.0f) * c.a);
    return c;
}

void drawText(Font font, const std::string& s, Rectangle r, float size, Color c, bool rightAlign = false) {
    const Vector2 m = MeasureTextEx(font, s.c_str(), size, 0.0f);
    const float x = rightAlign ? r.x + r.width - m.x : r.x;
    const float y = r.y + (r.height - m.y) / 2.0f;
    DrawTextEx(font, s.c_str(), Vector2{x, y}, size, 0.0f, c);
}

// 表示幅に収まるまで、末尾を … にして短くする。
std::string fitToWidth(Font font, const std::string& text, float size, float width) {
    if (MeasureTextEx(font, text.c_str(), size, 0.0f).x <= width) return text;
    std::string s = text;
    // UTF-8 の文字境界で切る
    while (!s.empty()) {
        std::size_t cut = s.size() - 1;
        while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
        s.erase(cut);
        const std::string candidate = s + "…";
        if (MeasureTextEx(font, candidate.c_str(), size, 0.0f).x <= width) return candidate;
    }
    return "…";
}

void drawIconStart(Rectangle r, Color c) {
    DrawCircleV(Vector2{r.x + r.width / 2, r.y + r.height / 2}, 6.0f, c);
}

void drawIconPause(Rectangle r, Color c) {
    const float cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    DrawRectangleRec(Rectangle{cx - 4.0f, cy - 5.0f, 2.5f, 10.0f}, c);
    DrawRectangleRec(Rectangle{cx + 1.5f, cy - 5.0f, 2.5f, 10.0f}, c);
}

void drawIconResume(Rectangle r, Color c) {
    const float cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    DrawTriangle(Vector2{cx - 4.0f, cy - 6.0f}, Vector2{cx - 4.0f, cy + 6.0f}, Vector2{cx + 6.0f, cy}, c);
}

void drawIconStop(Rectangle r, Color c) {
    const float cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    DrawRectangleRec(Rectangle{cx - 5.0f, cy - 5.0f, 10.0f, 10.0f}, c);
}

// マイクの図形（ミュート中は斜線）
void drawIconMic(Rectangle r, Color c, bool muted) {
    const float cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    DrawRectangleRounded(Rectangle{cx - 3.5f, cy - 7.0f, 7.0f, 10.0f}, 0.5f, 6, c);
    DrawRing(Vector2{cx, cy + 1.0f}, 4.5f, 6.0f, 180.0f, 360.0f, 12, c);
    DrawLineEx(Vector2{cx, cy + 6.0f}, Vector2{cx, cy + 8.0f}, 1.5f, c);
    DrawLineEx(Vector2{cx - 3.0f, cy + 8.0f}, Vector2{cx + 3.0f, cy + 8.0f}, 1.5f, c);
    if (muted) DrawLineEx(Vector2{cx - 7.0f, cy - 8.0f}, Vector2{cx + 7.0f, cy + 8.0f}, 1.5f, c);
}

}  // namespace

void drawFrame(const Layout& l, const ViewModel& vm, Font font, TickerState& ticker, float dt,
               Vector2 mouse, const std::string& tooltip) {
    const Palette p = paletteFor(vm.lightTheme);
    ClearBackground(p.bg);

    // 経過時間（h:mm:ss.t）
    drawText(font, formatElapsedMs(vm.elapsedMs), l.elapsed, kFontSize, p.text);

    // dB 表示（幅 52、右揃え）
    drawText(font, formatDb(vm.db), l.db, kFontSize, p.subtle, true);

    // 音量バー（灰色 1 色）
    DrawRectangleRounded(l.meter, 0.5f, 8, p.meterBack);
    const float pct = static_cast<float>(meterPercent(vm.state == RecState::Paused ? -60.0 : vm.db));
    if (pct > 0.0f) {
        Rectangle fill = l.meter;
        fill.width = l.meter.width * pct / 100.0f;
        DrawRectangleRounded(fill, 0.5f, 8, p.meterFill);
    }

    // マイク選択
    const Enablement en = enablementFor(vm.state);
    const float micAlpha = en.micSelect && vm.micAvailable ? 1.0f : 0.45f;
    const std::string micLabel = vm.micAvailable ? vm.micName : vr::text::kMicNotFound;
    drawText(font, fitToWidth(font, micLabel, kFontSize, l.mic.width), l.mic, kFontSize, withAlpha(p.text, micAlpha));

    // ボタン
    const bool isPaused = vm.state == RecState::Paused;
    const bool startEnabled = en.start && !vm.startBlocked;
    const bool pauseEnabled = en.pauseResume;
    const bool stopEnabled = en.stop;
    const bool muteEnabled = en.mute;
    const float a0 = startEnabled ? 1.0f : 0.45f;
    drawIconStart(l.buttons[0], withAlpha(p.accent, a0));
    if (isPaused) {
        drawIconResume(l.buttons[1], withAlpha(p.button, pauseEnabled ? 1.0f : 0.45f));
    } else {
        drawIconPause(l.buttons[1], withAlpha(p.button, pauseEnabled ? 1.0f : 0.45f));
    }
    drawIconStop(l.buttons[2], withAlpha(p.button, stopEnabled ? 1.0f : 0.45f));
    drawIconMic(l.buttons[3], withAlpha(p.button, muteEnabled ? 1.0f : 0.45f), vm.muted);

    // メッセージ（保存完了はティッカー、それ以外は末尾を省略）
    std::string msg = vm.message;
    if (vm.saving) {
        msg = std::string(vr::text::kSaving) + std::to_string(static_cast<int>(std::round(vm.savingPercent))) + "%";
    }
    const float msgSize = kFontSize;
    const Color msgColor = withAlpha(p.subtle, 1.0f);
    if (vm.messageIsSaved && !msg.empty()) {
        const float textW = MeasureTextEx(font, msg.c_str(), msgSize, 0.0f).x;
        if (textW > l.message.width) {
            // 流す。1 周は文字の幅 + 3 文字分の空き。速さは 30px/秒。
            const float period = textW + 3.0f * msgSize;
            ticker.offset += 30.0f * dt;
            if (ticker.offset >= period) ticker.offset -= period;
            BeginScissorMode(static_cast<int>(l.message.x), static_cast<int>(l.message.y),
                             static_cast<int>(l.message.width), static_cast<int>(l.message.height));
            for (int k = 0; k < 2; ++k) {
                const float x = l.message.x - ticker.offset + k * period;
                DrawTextEx(font, msg.c_str(), Vector2{x, l.message.y + 1.0f}, msgSize, 0.0f, msgColor);
            }
            EndScissorMode();
        } else {
            drawText(font, msg, l.message, msgSize, msgColor);
        }
    } else if (!msg.empty()) {
        drawText(font, fitToWidth(font, msg, msgSize, l.message.width), l.message, msgSize, msgColor);
    }

    // ツールチップ（マウスの近く。窓の中に収める）
    if (!tooltip.empty()) {
        const float tipSize = kFontSize;
        const Vector2 m = MeasureTextEx(font, tooltip.c_str(), tipSize, 0.0f);
        float x = mouse.x + 8.0f;
        float y = mouse.y + 12.0f;
        x = std::min(x, 292.0f - m.x - 10.0f);
        y = std::min(y, 80.0f - m.y - 6.0f);
        DrawRectangleRounded(Rectangle{x - 4.0f, y - 2.0f, m.x + 8.0f, m.y + 4.0f}, 0.3f, 6, p.tooltipBg);
        DrawTextEx(font, tooltip.c_str(), Vector2{x, y}, tipSize, 0.0f, p.tooltipText);
    }
}

}  // namespace vr::ui
