#include "app/errors.hpp"

namespace vr {

namespace {

// UTF-8 の文字（コードポイント）の先頭バイトかどうか。
bool isLeadByte(unsigned char c) { return (c & 0xC0) != 0x80; }

}  // namespace

std::string errorMessage(RecorderError error, const std::string& detail) {
    switch (error) {
        case RecorderError::MicDenied:
            return "マイクの使用が許可されていません。OSやアプリのマイク設定を確認してください。";
        case RecorderError::MicNotFound:
            return "マイクが見つかりません。マイクを接続してから再度お試しください。";
        case RecorderError::NoMicDevices:
            return "マイクが見つかりません。マイクを接続してください。";
        case RecorderError::MicBusy:
            return "マイクを使用できません。他のアプリがマイクを使用していないか確認してください。";
        case RecorderError::CaptureDenied:
            return "画面の録画が許可されていません。OSやアプリの画面収録の設定を確認してください。";
        case RecorderError::CaptureFailed:
            return "画面の取得に失敗しました。";
        case RecorderError::DiskStart:
            return "空き容量が不足しているため、録画を始められません。";
        case RecorderError::DiskStopped:
            return "空き容量が不足したため録画を止めました。途中の録画の場所: " + detail;
        case RecorderError::MuxFailed:
            return "mp4 の作成に失敗しました。";
        case RecorderError::WriteFailed:
            return "一時ファイルへの書き込みに失敗しました。";
        case RecorderError::AudioOverflow:
            return "音声の処理が追いつかなかったため、録画を止めました。";
        case RecorderError::Other:
            return "エラーが発生しました: " + detail;
    }
    return "エラーが発生しました: " + detail;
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
    return utf8.substr(0, end) + "…";
}

}  // namespace vr
