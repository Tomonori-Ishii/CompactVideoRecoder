#include "app/format.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vr {

namespace {
constexpr double kFloorDb = -60.0;
}  // namespace

std::string formatElapsedMs(std::int64_t ms) {
    if (ms < 0) ms = 0;
    const std::int64_t tenths = ms / 100;
    const std::int64_t t = tenths % 10;
    const std::int64_t totalSec = tenths / 10;
    const std::int64_t h = totalSec / 3600;
    const std::int64_t m = (totalSec % 3600) / 60;
    const std::int64_t s = totalSec % 60;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%lld:%02lld:%02lld.%lld",
                  static_cast<long long>(h), static_cast<long long>(m),
                  static_cast<long long>(s), static_cast<long long>(t));
    return buf;
}

double dbFromRms(double rms) {
    if (!(rms > 0.0)) return kFloorDb;
    return std::max(kFloorDb, 20.0 * std::log10(rms));
}

std::string formatDb(double db) {
    const double clamped = std::clamp(db, kFloorDb, 0.0);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f dB", clamped);
    return buf;
}

double meterPercent(double db) {
    return std::clamp((db - kFloorDb) / (-kFloorDb) * 100.0, 0.0, 100.0);
}

}  // namespace vr
