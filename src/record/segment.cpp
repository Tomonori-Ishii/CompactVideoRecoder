#include "record/segment.hpp"

#include <cstring>
#include <utility>

namespace vr {

namespace {

constexpr char kMagic[4] = {'V', 'R', 'S', 'G'};
constexpr std::uint32_t kVersion = 1;
constexpr std::size_t kFileHeaderSize = 16;
constexpr std::size_t kRecordHeaderSize = 16;
constexpr std::uint32_t kMaxRecordBytes = 64u * 1024u * 1024u;   // 読み込みの上限

void putU32(std::uint8_t* p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
void putU64(std::uint8_t* p, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
std::uint32_t getU32(const std::uint8_t* p) {
    std::uint32_t v = 0;
    for (int i = 3; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}
std::uint64_t getU64(const std::uint8_t* p) {
    std::uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}

}  // namespace

std::optional<SegmentWriter> SegmentWriter::create(const std::filesystem::path& path, std::uint32_t index) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return std::nullopt;
    std::uint8_t header[kFileHeaderSize] = {};
    std::memcpy(header, kMagic, 4);
    putU32(header + 4, kVersion);
    putU32(header + 8, index);
    putU32(header + 12, 0);
    out.write(reinterpret_cast<const char*>(header), kFileHeaderSize);
    if (!out) return std::nullopt;
    SegmentWriter writer(std::move(out));
    writer.bytes_ = kFileHeaderSize;
    return writer;
}

bool SegmentWriter::write(const Record& record) {
    std::uint8_t header[kRecordHeaderSize] = {};
    header[0] = static_cast<std::uint8_t>(record.type);
    header[1] = record.flags;
    putU32(header + 4, static_cast<std::uint32_t>(record.data.size()));
    putU64(header + 8, static_cast<std::uint64_t>(record.timestamp));
    out_.write(reinterpret_cast<const char*>(header), kRecordHeaderSize);
    if (!record.data.empty()) {
        out_.write(reinterpret_cast<const char*>(record.data.data()),
                   static_cast<std::streamsize>(record.data.size()));
    }
    if (!out_) return false;
    bytes_ += kRecordHeaderSize + record.data.size();
    return true;
}

bool SegmentWriter::close() {
    out_.flush();
    const bool ok = static_cast<bool>(out_);
    out_.close();
    return ok && !out_.fail();
}

std::optional<SegmentReader> SegmentReader::open(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::uint8_t header[kFileHeaderSize] = {};
    in.read(reinterpret_cast<char*>(header), kFileHeaderSize);
    if (!in || std::memcmp(header, kMagic, 4) != 0 || getU32(header + 4) != kVersion) {
        return std::nullopt;
    }
    SegmentReader reader(std::move(in));
    reader.index_ = getU32(header + 8);
    return reader;
}

bool SegmentReader::next(Record& out) {
    if (!ok_) return false;
    std::uint8_t header[kRecordHeaderSize];
    in_.read(reinterpret_cast<char*>(header), kRecordHeaderSize);
    if (in_.gcount() == 0) return false;               // 正常な終端
    if (in_.gcount() != static_cast<std::streamsize>(kRecordHeaderSize)) {
        ok_ = false;                                    // ヘッダが途中で切れている
        return false;
    }
    const std::uint32_t size = getU32(header + 4);
    if (size > kMaxRecordBytes) {
        ok_ = false;
        return false;
    }
    out.type = static_cast<RecordType>(header[0]);
    out.flags = header[1];
    out.timestamp = static_cast<std::int64_t>(getU64(header + 8));
    out.data.assign(size, 0);
    if (size > 0) {
        in_.read(reinterpret_cast<char*>(out.data.data()), static_cast<std::streamsize>(size));
        if (in_.gcount() != static_cast<std::streamsize>(size)) {
            ok_ = false;
            return false;
        }
    }
    return true;
}

}  // namespace vr
