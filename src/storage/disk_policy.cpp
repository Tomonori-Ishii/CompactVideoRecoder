#include "storage/disk_policy.hpp"

#include "config.hpp"

namespace vr {

namespace {

// 加算の溢れを避けた「a + b」。
std::uint64_t saturatingAdd(std::uint64_t a, std::uint64_t b) {
    return (a > UINT64_MAX - b) ? UINT64_MAX : a + b;
}

}  // namespace

bool canStartRecording(std::uint64_t freeBytes) {
    return freeBytes >= config::kDiskStartMinBytes;
}

bool shouldStopForSpace(std::uint64_t freeBytes, std::uint64_t intermediateBytes) {
    return freeBytes < saturatingAdd(intermediateBytes, config::kDiskStopMarginBytes);
}

bool canMux(std::uint64_t freeBytes, std::uint64_t intermediateBytes) {
    return freeBytes >= saturatingAdd(intermediateBytes, config::kDiskMuxMarginBytes);
}

}  // namespace vr
