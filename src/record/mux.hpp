#pragma once

// 中間ファイル（セグメント）から mp4 を作る（docs2/design.md 11 章）。再符号化はしない。

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace vr::record {

struct MuxResult {
    bool ok = false;
    std::string error;
    std::uint64_t videoFrames = 0;
};

// dir の seg-NNNN.bin を順に読み、outPath（.partial）へ書く。
// progress は 0.0〜1.0 で呼ばれる（0.5 秒ごと、または映像フレームごとの間引き）。
MuxResult muxToMp4(const std::filesystem::path& dir, const std::filesystem::path& outPath,
                   const std::function<void(double)>& progress, std::uint64_t totalFrames);

}  // namespace vr::record
