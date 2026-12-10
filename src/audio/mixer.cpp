#include "audio/mixer.hpp"

#include <algorithm>
#include <cmath>

namespace vr::audio {

void mixFrame(const float* mic, const float* speaker, float* out, std::size_t n, bool muteMic) {
    for (std::size_t i = 0; i < n; ++i) {
        const float m = muteMic ? 0.0f : mic[i];
        const float s = speaker[i];
        out[i] = std::clamp(m + s, -1.0f, 1.0f);
    }
}

double rmsDb(const float* samples, std::size_t n) {
    if (n == 0) return -60.0;
    double sum = 0.0;
    for (std::size_t i = 0; i < n; ++i) sum += static_cast<double>(samples[i]) * samples[i];
    const double rms = std::sqrt(sum / static_cast<double>(n));
    if (rms <= 0.0) return -60.0;
    return std::max(-60.0, 20.0 * std::log10(rms));
}

}  // namespace vr::audio
