#include "storage/naming.hpp"

#include <cstdio>

namespace vr {

std::string formatTimestamp(const std::tm& t) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d%02d%02d_%02d%02d%02d",
                  t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                  t.tm_hour, t.tm_min, t.tm_sec);
    return buf;
}

std::string screenFileName(const std::tm& t) {
    return "screen_" + formatTimestamp(t) + ".mp4";
}

std::string recordingDirName(const std::tm& t) {
    return "recording-" + formatTimestamp(t);
}

std::string segmentFileName(std::uint32_t index) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "seg-%04u.bin", static_cast<unsigned>(index));
    return buf;
}

std::tm localTime(std::time_t t) {
    std::tm out{};
#if defined(_WIN32)
    localtime_s(&out, &t);
#else
    localtime_r(&t, &out);
#endif
    return out;
}

}  // namespace vr
