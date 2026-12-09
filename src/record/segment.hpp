#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>

namespace vr {

// セグメントのレコード（docs2/design.md 10.2）。
enum class RecordType : std::uint8_t {
    Video = 1,
    Audio = 2,
    Repeat = 3,
    Config = 16,
};

inline constexpr std::uint8_t kFlagKeyframe = 0x01;

struct Record {
    RecordType type = RecordType::Video;
    std::uint8_t flags = 0;
    std::int64_t timestamp = 0;
    std::vector<std::uint8_t> data;
};

class SegmentWriter {
public:
    static std::optional<SegmentWriter> create(const std::filesystem::path& path, std::uint32_t index);
    bool write(const Record& record);
    bool close();
    std::uint64_t bytesWritten() const { return bytes_; }

private:
    explicit SegmentWriter(std::ofstream out) : out_(std::move(out)) {}
    std::ofstream out_;
    std::uint64_t bytes_ = 0;
};

class SegmentReader {
public:
    static std::optional<SegmentReader> open(const std::filesystem::path& path);
    // 次のレコードを読む。終端は false。途中で切れていたら ok() が false になる。
    bool next(Record& out);
    bool ok() const { return ok_; }
    std::uint32_t index() const { return index_; }

private:
    explicit SegmentReader(std::ifstream in) : in_(std::move(in)) {}
    std::ifstream in_;
    std::uint32_t index_ = 0;
    bool ok_ = true;
};

}  // namespace vr
