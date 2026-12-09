#include "video/repeat.hpp"

#include <cstring>

namespace vr {

bool RepeatDetector::isRepeat(const std::vector<std::uint8_t>& frame) {
    if (!prev_.empty() && prev_.size() == frame.size() &&
        std::memcmp(prev_.data(), frame.data(), frame.size()) == 0) {
        return true;
    }
    prev_ = frame;
    return false;
}

}  // namespace vr
