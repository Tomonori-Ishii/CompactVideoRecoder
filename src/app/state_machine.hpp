#pragma once

#include <optional>

namespace vr {

// 録画の状態（docs2/design.md 第 4 章）。
enum class RecState { Idle, Recording, Paused, Stopping };

enum class RecEvent { Start, Pause, Resume, Stop, StopFinished, StopFailed };

// 状態の遷移。許されない操作は std::nullopt（無視する。F-017、F-020）。
std::optional<RecState> nextState(RecState state, RecEvent event);

// 状態ごとのボタンの有効・無効（design.md 2.1、F-010、F-041）。
struct Enablement {
    bool start;
    bool pauseResume;
    bool stop;
    bool mute;
    bool micSelect;
};
Enablement enablementFor(RecState state);

}  // namespace vr
