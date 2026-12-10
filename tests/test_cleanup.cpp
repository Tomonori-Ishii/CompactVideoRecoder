#include <filesystem>
#include <fstream>
#include <string>

#include "harness.hpp"
#include "storage/cleanup.hpp"
#include "storage/state_file.hpp"

namespace {

std::filesystem::path freshDir(const std::string& name) {
    const auto dir = std::filesystem::temp_directory_path() / ("vr_cleanup_" + name);
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

std::filesystem::path makeRecording(const std::filesystem::path& root, const std::string& name,
                                    const std::string& state, const std::string& partial = "") {
    const auto dir = root / name;
    std::filesystem::create_directories(dir);
    vr::StateInfo info;
    info.state = state;
    info.startedAt = "2026-12-09T10:00:00";
    info.encoder = "libx264";
    if (!partial.empty()) info.partialPath = partial;
    std::error_code ec;
    vr::writeStateFile(dir, info, ec);
    std::ofstream(dir / "seg-0001.bin") << "x";
    return dir;
}

}  // namespace

TEST_CASE("起動時の掃除: saved は消す") {
    const auto root = freshDir("saved");
    const auto dir = makeRecording(root, "recording-a", "saved");
    const auto r = vr::cleanupRecordings(root);
    CHECK_EQ(r.removed, 1);
    CHECK(!std::filesystem::exists(dir));
    std::filesystem::remove_all(root);
}

TEST_CASE("起動時の掃除: 異常終了（recording、stopping）は消し、.partial も消す") {
    const auto root = freshDir("crash");
    const auto partial = root / "screen_x.mp4.partial";
    { std::ofstream(partial) << "p"; }
    const auto a = makeRecording(root, "recording-a", "recording");
    const auto b = makeRecording(root, "recording-b", "stopping", partial.string());
    const auto r = vr::cleanupRecordings(root);
    CHECK_EQ(r.removed, 2);
    CHECK(!std::filesystem::exists(a));
    CHECK(!std::filesystem::exists(b));
    CHECK(!std::filesystem::exists(partial));
    std::filesystem::remove_all(root);
}

TEST_CASE("起動時の掃除: stopped-space と failed も消す（設計 12 章）") {
    const auto root = freshDir("stopped");
    const auto a = makeRecording(root, "recording-a", "stopped-space");
    const auto b = makeRecording(root, "recording-b", "failed");
    const auto r = vr::cleanupRecordings(root);
    CHECK_EQ(r.removed, 2);
    CHECK_EQ(r.kept, 0);
    CHECK(!std::filesystem::exists(a));
    CHECK(!std::filesystem::exists(b));
    std::filesystem::remove_all(root);
}

TEST_CASE("起動時の掃除: 読めないものは残し、録画以外のフォルダには触れない") {
    const auto root = freshDir("unreadable");
    const auto bad = root / "recording-bad";
    std::filesystem::create_directories(bad);
    { std::ofstream(bad / "state.json") << "{ broken"; }
    const auto other = root / "Documents";
    std::filesystem::create_directories(other);
    const auto r = vr::cleanupRecordings(root);
    CHECK_EQ(r.removed, 0);
    CHECK_EQ(r.kept, 1);
    CHECK(std::filesystem::exists(bad));
    CHECK(std::filesystem::exists(other));
    std::filesystem::remove_all(root);
}

TEST_CASE("起動時の掃除: .partial 以外のパスは消さない") {
    const auto root = freshDir("guard");
    const auto keep = root / "important.mp4";
    { std::ofstream(keep) << "k"; }
    makeRecording(root, "recording-a", "stopping", keep.string());
    vr::cleanupRecordings(root);
    CHECK(std::filesystem::exists(keep));
    std::filesystem::remove_all(root);
}
