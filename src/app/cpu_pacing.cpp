#include "app/cpu_pacing.hpp"

#include "config.hpp"

namespace vr::pacing {

double cpuPercent(double cpuSeconds, double wallSeconds, int cores) {
    if (wallSeconds <= 0.0 || cores <= 0) return 0.0;
    return 100.0 * cpuSeconds / (wallSeconds * static_cast<double>(cores));
}

int nextLevel(int level, double percent) {
    if (percent > kCpuLimitPercent && level + 1 < kFpsLevelCount) return level + 1;
    return level;
}

int frameStepTicks(int fps) {
    return config::kTickRate / fps;
}

}  // namespace vr::pacing
