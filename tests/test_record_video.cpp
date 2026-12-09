#include <cstdint>
#include <filesystem>
#include <vector>

#include "harness.hpp"
#include "record/bit_writer.hpp"
#include "record/segment.hpp"
#include "video/repeat.hpp"

TEST_CASE("セグメントの書き込みと読み込みの往復（design.md 10.2）") {
    const auto path = std::filesystem::temp_directory_path() / "vr_test_seg.bin";

    auto writer = vr::SegmentWriter::create(path, 3);
    CHECK(writer.has_value());
    if (!writer) return;

    vr::Record video{vr::RecordType::Video, vr::kFlagKeyframe, 0, {0xDE, 0xAD, 0xBE, 0xEF}};
    vr::Record audio{vr::RecordType::Audio, 0, 960, {1, 2, 3}};
    vr::Record repeat{vr::RecordType::Repeat, 0, 1, {}};
    CHECK(writer->write(video));
    CHECK(writer->write(audio));
    CHECK(writer->write(repeat));
    CHECK(writer->close());

    auto reader = vr::SegmentReader::open(path);
    CHECK(reader.has_value());
    if (!reader) return;
    CHECK_EQ(reader->index(), std::uint32_t{3});

    vr::Record r;
    CHECK(reader->next(r));
    CHECK(r.type == vr::RecordType::Video);
    CHECK_EQ(r.flags, vr::kFlagKeyframe);
    CHECK(r.data == (std::vector<std::uint8_t>{0xDE, 0xAD, 0xBE, 0xEF}));

    CHECK(reader->next(r));
    CHECK(r.type == vr::RecordType::Audio);
    CHECK_EQ(r.timestamp, std::int64_t{960});

    CHECK(reader->next(r));
    CHECK(r.type == vr::RecordType::Repeat);
    CHECK(r.data.empty());

    CHECK(!reader->next(r));
    CHECK(reader->ok());

    std::filesystem::remove(path);
}

TEST_CASE("途中で切れたセグメントを検出する") {
    const auto path = std::filesystem::temp_directory_path() / "vr_test_trunc.bin";
    {
        auto writer = vr::SegmentWriter::create(path, 1);
        CHECK(writer.has_value());
        if (!writer) return;
        CHECK(writer->write({vr::RecordType::Video, 0, 0, {1, 2, 3, 4, 5, 6, 7, 8}}));
        CHECK(writer->close());
    }
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 3);

    auto reader = vr::SegmentReader::open(path);
    CHECK(reader.has_value());
    if (!reader) return;
    vr::Record r;
    CHECK(!reader->next(r));
    CHECK(!reader->ok());
    std::filesystem::remove(path);
}

TEST_CASE("Exp-Golomb の符号化（スキップスライスの土台）") {
    // ue: 0→1, 1→010, 2→011, 3→00100。末尾の 1 と 0 埋めを含めて検査する。
    vr::BitWriter w;
    w.putUe(0);
    w.putUe(1);
    w.putUe(2);
    w.trailingBits();   // 1 010 011 1 → 1010 0111
    CHECK(w.bytes() == (std::vector<std::uint8_t>{0xA7}));

    vr::BitWriter s;
    s.putUe(3);
    s.trailingBits();   // 00100 1 00 → 0010 0100
    CHECK(s.bytes() == (std::vector<std::uint8_t>{0x24}));

    // se: 1→1（codeNum 1 = "010"）、-1→codeNum 2 = "011"。
    vr::BitWriter t;
    t.putSe(1);
    t.putSe(-1);
    t.trailingBits();   // 010 011 1 0 → 0100 1110
    CHECK(t.bytes() == (std::vector<std::uint8_t>{0x4E}));
}

TEST_CASE("emulation prevention（0x000000〜0x000003）") {
    const std::vector<std::uint8_t> rbsp = {0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x05};
    const auto out = vr::addEmulationPrevention(rbsp);
    const std::vector<std::uint8_t> expected = {0x00, 0x00, 0x03, 0x01, 0x00, 0x00, 0x03, 0x00, 0x05};
    CHECK(out == expected);
}

TEST_CASE("同一フレームの判定（F-037）") {
    vr::RepeatDetector d;
    const std::vector<std::uint8_t> a(1000, 16);
    std::vector<std::uint8_t> b = a;
    CHECK(!d.isRepeat(a));     // 最初は保存する
    CHECK(d.isRepeat(b));      // 全プレーン一致
    b[999] = 17;
    CHECK(!d.isRepeat(b));     // 1 画素でも違えば保存する
    CHECK(d.isRepeat(b));
}
