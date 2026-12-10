#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>

#include "harness.hpp"
#include "storage/disk_policy.hpp"
#include "storage/naming.hpp"
#include "storage/state_file.hpp"

namespace {

constexpr std::uint64_t kGiB = 1024ull * 1024ull * 1024ull;

std::tm sampleTime() {
    std::tm t{};
    t.tm_year = 126;   // 2026
    t.tm_mon = 11;     // 12 月
    t.tm_mday = 9;
    t.tm_hour = 14;
    t.tm_min = 30;
    t.tm_sec = 25;
    return t;
}

}  // namespace

TEST_CASE("ファイル名（F-032、design.md 10.1）") {
    const auto t = sampleTime();
    CHECK_EQ(vr::formatTimestamp(t), std::string("20261209_143025"));
    CHECK_EQ(vr::screenFileName(t), std::string("screen_20261209_143025.mp4"));
    CHECK_EQ(vr::recordingDirName(t), std::string("recording-20261209_143025"));
    CHECK_EQ(vr::segmentFileName(1), std::string("seg-0001.bin"));
    CHECK_EQ(vr::segmentFileName(12), std::string("seg-0012.bin"));
}

TEST_CASE("空き容量の判定の境界（F-035）") {
    CHECK(vr::canStartRecording(6 * kGiB));
    CHECK(!vr::canStartRecording(6 * kGiB - 1));

    // 録画中: free < intermediate + 0.5GB で止める。
    CHECK(!vr::shouldStopForSpace(3 * kGiB, 2 * kGiB));       // 3 >= 2.5
    CHECK(vr::shouldStopForSpace(2 * kGiB, 2 * kGiB));        // 2 < 2.5

    // 停止時: free >= intermediate + 0.2GB のときだけ mux。
    const std::uint64_t mid = 2 * kGiB;
    CHECK(vr::canMux(mid + kGiB / 5, mid));
    CHECK(!vr::canMux(mid + kGiB / 5 - 1, mid));
}

TEST_CASE("state.json の往復（design.md 10.3）") {
    vr::StateInfo info;
    info.state = "stopping";
    info.startedAt = "2026-12-09T14:30:25";
    info.encoder = "h264_videotoolbox";
    info.partialPath = std::string("C:\\Users\\me\\\"Downloads\"\\screen.mp4.partial");
    info.framesRecorded = 1234;

    const auto parsed = vr::fromJson(vr::toJson(info));
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK_EQ(parsed->state, info.state);
        CHECK_EQ(parsed->startedAt, info.startedAt);
        CHECK_EQ(parsed->encoder, info.encoder);
        CHECK(parsed->partialPath == info.partialPath);
        CHECK_EQ(parsed->framesRecorded, info.framesRecorded);
    }

    vr::StateInfo noPartial = info;
    noPartial.partialPath.reset();
    const auto parsed2 = vr::fromJson(vr::toJson(noPartial));
    CHECK(parsed2.has_value());
    if (parsed2) CHECK(!parsed2->partialPath.has_value());

    CHECK(!vr::fromJson("{ broken").has_value());
}

TEST_CASE("state.json のファイル書き込みと読み込み") {
    const auto dir = std::filesystem::temp_directory_path() / "vr_test_state";
    std::filesystem::create_directories(dir);

    vr::StateInfo info;
    info.state = "recording";
    info.startedAt = "2026-12-09T14:30:25";
    info.encoder = "libx264";
    info.framesRecorded = 7;

    std::error_code ec;
    CHECK(vr::writeStateFile(dir, info, ec));
    CHECK(!ec);
    CHECK(!std::filesystem::exists(dir / "state.json.tmp"));

    const auto read = vr::readStateFile(dir);
    CHECK(read.has_value());
    if (read) CHECK_EQ(read->framesRecorded, std::uint64_t{7});

    std::filesystem::remove_all(dir);
}
