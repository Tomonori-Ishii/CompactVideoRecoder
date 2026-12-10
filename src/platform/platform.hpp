#pragma once

// OS 依存の処理の契約（docs2/design.md 第 17 章）。
// 実装は src/platform/<os>/ にあり、CMake が 1 つだけビルドする。
// 例外は使わず、失敗は Result または std::error_code で返す。

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "app/errors.hpp"

namespace vr::platform {

enum class Result { Ok, Unsupported, NotFound, Denied, Failed };

struct DisplayInfo {
    int widthPx = 0;
    int heightPx = 0;
    double dpiScale = 1.0;
};

// 1. 画面取得（プライマリ画面）
class ScreenCapture {
public:
    virtual ~ScreenCapture() = default;
    // 寸法を返す。以後 grab は、この寸法の BGRA（8bit × 4）を書く。
    virtual Result open(DisplayInfo& out) = 0;
    // dst は widthPx * heightPx * 4 バイト以上であること。
    virtual Result grab(std::uint8_t* dst, std::size_t bytes, int widthPx, int heightPx) = 0;
    // 録画中、自分の窓を映像から外す。外せない OS・環境では Unsupported。
    virtual Result setWindowExcluded(bool excluded) = 0;
};
// プライマリ画面の取得器を作る（OS ごとの実装）。
std::unique_ptr<ScreenCapture> createScreenCapture();

// マウスカーソルの画面上の位置（論理ピクセル）。窓を動かすときの基準にする。
Result cursorScreenPosition(float& x, float& y);
// 作業領域（パネルを除いた画面の部分）。画面全体の座標。対応しない OS では Unsupported。
Result workArea(int& x, int& y, int& w, int& h);

// 2. 音声デバイス
struct InputDevice {
    std::string id;     // 以後の指定に使う ID（Linux は PulseAudio のデバイス名）
    std::string name;   // 表示名
};
// 入力デバイスの一覧。モニター（スピーカーの出力の複製）は含めない。
std::vector<InputDevice> listInputDevices();

// スピーカー（システム音）の取得先。
struct LoopbackTarget {
    std::string deviceId;     // Linux: 既定の出力のモニター入力の名前
    bool useLoopbackApi;      // Windows: WASAPI ループバック。Linux は false
};
Result findLoopbackTarget(LoopbackTarget& out);
// 既定の出力先（sink）の名前。録画中の切り替えの確認に使う。
Result defaultSinkName(std::string& out);

// 3. 保存先とファイル操作
Result userDataDir(std::filesystem::path& out);
Result downloadsDir(std::filesystem::path& out);   // 無ければ作る
void renameReplace(const std::filesystem::path& from, const std::filesystem::path& to,
                   std::error_code& ec);
Result freeBytes(const std::filesystem::path& path, std::uint64_t& out);

// このプロセスが使った CPU 時間（秒、ユーザー + システム）。
Result processCpuSeconds(double& out);
// 論理コアの数（1 以上）。
int logicalCores();

// 4. 表示
double dpiScale();
bool prefersLightTheme();
// Wayland のセッションか（対象外。Linux だけが判定する。他の OS は false）。
bool isWaylandSession();
bool reduceMotion();

// 5. エラーの変換と HW 符号化
RecorderError errorFromNative(int nativeCode);
std::vector<std::string> hwEncoderCandidates();   // 優先順。空なら libx264 のみ

}  // namespace vr::platform
