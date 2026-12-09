#include "record/segment_sink.hpp"

#include "config.hpp"
#include "storage/naming.hpp"

namespace vr::record {

SegmentSink::SegmentSink(std::filesystem::path dir) : dir_(std::move(dir)) {}

void SegmentSink::setConfig(std::vector<Record> configs) {
    std::lock_guard<std::mutex> lock(mu_);
    configs_ = std::move(configs);
}

bool SegmentSink::openSegment(std::uint32_t index) {
    if (current_) {
        closedBytes_ += current_->bytesWritten();
        if (!current_->close()) failed_ = true;
        current_.reset();
    }
    auto w = SegmentWriter::create(dir_ / segmentFileName(index), index);
    if (!w) {
        failed_ = true;
        return false;
    }
    current_ = std::move(*w);
    currentIndex_ = index;
    if (index == 1) {
        for (const auto& c : configs_) {
            if (!current_->write(c)) {
                failed_ = true;
                return false;
            }
        }
    }
    return true;
}

bool SegmentSink::selectForFrame(std::uint64_t frameIndex) {
    std::lock_guard<std::mutex> lock(mu_);
    const auto want = static_cast<std::uint32_t>(frameIndex / static_cast<std::uint64_t>(config::kSegmentFrames) + 1);
    if (current_ && want == currentIndex_) return !failed_;
    return openSegment(want) && !failed_;
}

bool SegmentSink::write(const Record& record) {
    std::lock_guard<std::mutex> lock(mu_);
    if (failed_) return false;
    if (!current_) {
        if (!openSegment(1)) return false;
    }
    if (!current_->write(record)) {
        failed_ = true;
        return false;
    }
    return true;
}

bool SegmentSink::close() {
    std::lock_guard<std::mutex> lock(mu_);
    if (current_) {
        closedBytes_ += current_->bytesWritten();
        if (!current_->close()) failed_ = true;
        current_.reset();
    }
    return !failed_;
}

std::uint64_t SegmentSink::bytesWritten() const {
    std::lock_guard<std::mutex> lock(mu_);
    return closedBytes_ + (current_ ? current_->bytesWritten() : 0);
}

}  // namespace vr::record
