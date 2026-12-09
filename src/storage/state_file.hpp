#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>
#include <string>
#include <system_error>

namespace vr {

// 録画フォルダの state.json（design.md 10.3）。
struct StateInfo {
    int version = 1;
    std::string state;                         // recording / stopping / stopped-space / failed / saved
    std::string startedAt;                     // "YYYY-MM-DDTHH:MM:SS"
    std::string encoder;                       // 使った符号化器の名前
    std::optional<std::string> partialPath;    // 書き込み中の .partial のパス
    std::uint64_t framesRecorded = 0;
    int fps = 10;                              // いまの fps（CPU 監視で下がる）
    std::vector<std::pair<std::int64_t, int>> fpsChanges;   // 変えた時刻（時間の単位）と、新しい fps
};

std::string toJson(const StateInfo& info);
std::optional<StateInfo> fromJson(const std::string& json);

// dir/state.json を tmp 経由で原子的に置き換える。
bool writeStateFile(const std::filesystem::path& dir, const StateInfo& info, std::error_code& ec);
std::optional<StateInfo> readStateFile(const std::filesystem::path& dir);

}  // namespace vr
