#include "app/errors.hpp"
#include "strings.hpp"

namespace vr {

namespace {

// UTF-8 の文字（コードポイント）の先頭バイトかどうか。
bool isLeadByte(unsigned char c) { return (c & 0xC0) != 0x80; }

}  // namespace

std::string errorMessage(RecorderError error, const std::string& detail) {
    switch (error) {
        case RecorderError::MicDenied:
            return text::kErrMicDenied;
        case RecorderError::MicNotFound:
            return text::kErrMicNotFound;
        case RecorderError::NoMicDevices:
            return text::kErrNoMicDevices;
        case RecorderError::MicBusy:
            return text::kErrMicBusy;
        case RecorderError::CaptureDenied:
            return text::kErrCaptureDenied;
        case RecorderError::CaptureFailed:
            return text::kErrCaptureFailed;
        case RecorderError::DiskStart:
            return text::kErrDiskStart;
        case RecorderError::DiskStopped:
            return text::kErrDiskStoppedPrefix + detail;
        case RecorderError::MuxFailed:
            return text::kErrMuxFailed;
        case RecorderError::WriteFailed:
            return text::kErrWriteFailed;
        case RecorderError::AudioOverflow:
            return text::kErrAudioOverflow;
        case RecorderError::Other:
            return text::kErrOtherPrefix + detail;
    }
    return text::kErrOtherPrefix + detail;
}

std::string truncateWithEllipsis(const std::string& utf8, std::size_t maxChars) {
    std::size_t chars = 0;
    for (unsigned char c : utf8) {
        if (isLeadByte(c)) ++chars;
    }
    if (chars <= maxChars) return utf8;
    if (maxChars == 0) return "";

    // 先頭から (maxChars - 1) 文字分のバイト位置を探す。
    const std::size_t keep = maxChars - 1;
    std::size_t seen = 0;
    std::size_t end = 0;
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        if (isLeadByte(static_cast<unsigned char>(utf8[i]))) {
            if (seen == keep) {
                end = i;
                break;
            }
            ++seen;
        }
        end = i + 1;
    }
    return utf8.substr(0, end) + text::kEllipsis;
}

}  // namespace vr
