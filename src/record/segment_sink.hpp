#pragma once

// セグメントへの書き出しを 1 か所にまとめる（スレッド安全）。
// 映像フレーム番号から、3 分（1800 フレーム）ごとの区切りを決める（design.md 10.1 章）。

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <vector>

#include "record/segment.hpp"

namespace vr::record {

class SegmentSink {
public:
    explicit SegmentSink(std::filesystem::path dir);

    // CONFIG（avcC、OpusHead）。最初のセグメントの先頭に書く。
    void setConfig(std::vector<Record> configs);

    // 映像フレーム番号に対応するセグメントへ切り替える。
    bool selectForFrame(std::uint64_t tick);   // tick は時間の単位（config::kTickRate）

    bool write(const Record& record);
    bool close();

    // 書いたバイト数（閉じたものと開いているものの合計）。
    std::uint64_t bytesWritten() const;

private:
    bool openSegment(std::uint32_t index);

    std::filesystem::path dir_;
    mutable std::mutex mu_;
    std::vector<Record> configs_;
    std::optional<SegmentWriter> current_;
    std::uint32_t currentIndex_ = 0;
    std::uint64_t closedBytes_ = 0;
    bool failed_ = false;
};

}  // namespace vr::record
