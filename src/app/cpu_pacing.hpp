#pragma once

#include <cstdint>

// 録画中の CPU 使用率の監視と、fps の段階的な変更（設計 6.3 章）。
namespace vr::pacing {

// fps の段。上から順に下げる（戻さない）。
inline constexpr int kFpsLevels[] = {10, 8, 5};
inline constexpr int kFpsLevelCount = 3;

// 上限（%、全体基準。全コア数で割った値）。超えたら一段下げる。
inline constexpr double kCpuLimitPercent = 10.0;

// CPU 使用率（%、全体基準）。cpuSeconds と wallSeconds は同じ区間の値。
double cpuPercent(double cpuSeconds, double wallSeconds, int cores);

// 使用率が上限を超えたら一段下げる。次の段の番号を返す（最後の段より下には行かない）。
int nextLevel(int level, double percent);

// 1 フレームの長さ（時間の単位）。
int frameStepTicks(int fps);

}  // namespace vr::pacing
