#include "storage/cleanup.hpp"
#include "strings.hpp"

#include "storage/state_file.hpp"

namespace vr {

CleanupResult cleanupRecordings(const std::filesystem::path& userDir) {
    CleanupResult result;
    std::error_code ec;
    if (!std::filesystem::is_directory(userDir, ec)) return result;

    for (const auto& entry : std::filesystem::directory_iterator(userDir, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::string name = entry.path().filename().string();
        if (name.rfind("recording-", 0) != 0) continue;

        const auto info = readStateFile(entry.path());
        if (!info) {
            ++result.kept;
            result.log.push_back(std::string(text::kLogStateUnreadable) + ": " + entry.path().string());
            continue;
        }
        const std::string& s = info->state;
        if (s != "saved" && s != "recording" && s != "stopping" && s != "stopped-space" && s != "failed") {
            ++result.kept;
            result.log.push_back(text::kLogUnknownStateOpen + s + text::kLogUnknownStateClose + entry.path().string());
            continue;
        }

        // 途中の .partial は、state.json に書かれたものだけを消す（Downloads の他のファイルには触れない）。
        if (info->partialPath && info->partialPath->size() > 8 &&
            info->partialPath->compare(info->partialPath->size() - 8, 8, ".partial") == 0) {
            std::error_code pe;
            std::filesystem::remove(*info->partialPath, pe);
        }
        std::error_code re;
        std::filesystem::remove_all(entry.path(), re);
        if (re) {
            ++result.kept;
            result.log.push_back(std::string(text::kLogDeleteFailed) + ": " + entry.path().string() + " (" + re.message() + ")");
        } else {
            ++result.removed;
        }
    }
    return result;
}

}  // namespace vr
