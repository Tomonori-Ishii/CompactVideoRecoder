#pragma once

// 起動時の掃除（docs2/design.md 12 章）。
// 中断された録画フォルダ（recording-*）を調べ、状態に応じて消す（design.md 12 章の表どおり）。

#include <filesystem>
#include <string>
#include <vector>

namespace vr {

struct CleanupResult {
    int removed = 0;
    int kept = 0;
    std::vector<std::string> log;   // 残した・失敗した理由を書く
};

CleanupResult cleanupRecordings(const std::filesystem::path& userDir);

}  // namespace vr
