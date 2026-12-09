#pragma once

// 画面、ログに出す文字列の定義。文言はこのファイルだけで変える。
// kFontTexts は、フォントに入れる文字の範囲を決める（画面に出る文字だけをここに置く）。

namespace vr::text {

// アプリ名、Wayland の案内
inline constexpr const char* kAppTitle = "Video Recoder";
inline constexpr const char* kWaylandNotSupported = "Wayland is not supported.";

// ボタン、マイク、保存の表示
inline constexpr const char* kStart = "Start";
inline constexpr const char* kPause = "Pause";
inline constexpr const char* kResume = "Resume";
inline constexpr const char* kStop = "Stop";
inline constexpr const char* kMute = "Mute";
inline constexpr const char* kUnmute = "Unmute";
inline constexpr const char* kMic = "Mic";
inline constexpr const char* kMicPrefix = "Mic ";          // 番号を続ける（Mic 1 など）
inline constexpr const char* kMicNotFound = "Microphone not found";
inline constexpr const char* kSaving = "Saving... ";
inline constexpr const char* kSaved = "Saved: ";            // 続けてファイルの場所を書く
inline constexpr const char* kNoSpeaker = "Cannot capture the speaker audio";
inline constexpr const char* kPausedSuffix = " (Paused)";   // ウィンドウのタイトルに付ける
inline constexpr const char* kEllipsis = "…";

// 録画の状態の表示
inline constexpr const char* kNotRecording = "Not recording";
inline constexpr const char* kAlreadyRecording = "Already recording";
inline constexpr const char* kNoSaveDir = "Cannot create the save folder";
inline constexpr const char* kNoDownloadsDir = "Cannot create the Downloads folder";
inline constexpr const char* kNoRecordingDir = "Cannot create the recording folder";
inline constexpr const char* kNoVideoEncoder = "Cannot open the video encoder";
inline constexpr const char* kRenameFailed = "Rename failed";

// 利用者向けのエラーの案内
inline constexpr const char* kErrMicDenied = "Microphone access is denied. Check the microphone settings of the OS or the app.";
inline constexpr const char* kErrMicNotFound = "Microphone not found. Connect a microphone and try again.";
inline constexpr const char* kErrNoMicDevices = "Microphone not found. Please connect a microphone.";
inline constexpr const char* kErrMicBusy = "Cannot use the microphone. Check that no other app is using it.";
inline constexpr const char* kErrCaptureDenied = "Screen recording is denied. Check the screen recording settings of the OS or the app.";
inline constexpr const char* kErrCaptureFailed = "Failed to capture the screen.";
inline constexpr const char* kErrDiskStart = "Not enough free disk space to start recording.";
inline constexpr const char* kErrDiskStoppedPrefix = "Not enough free disk space, so recording was stopped. Saved part: ";  // 続けて場所を書く
inline constexpr const char* kErrMuxFailed = "Failed to create the mp4 file.";
inline constexpr const char* kErrWriteFailed = "Failed to write the temporary file.";
inline constexpr const char* kErrAudioOverflow = "Audio processing could not keep up, so recording was stopped.";
inline constexpr const char* kErrOtherPrefix = "An error occurred: ";  // 続けて詳細を書く

// 録画の処理の失敗（画面に出ることがある。": " と詳細を続けて書く）
inline constexpr const char* kNoSegment = "No segments";
inline constexpr const char* kCodecConfigMissing = "Codec config (avcC or OpusHead) is missing";
inline constexpr const char* kMp4Failed = "Failed to create the mp4";
inline constexpr const char* kStreamFailed = "Failed to create the stream";
inline constexpr const char* kOpenFailed = "Cannot open the output";
inline constexpr const char* kHeaderWriteFailed = "Failed to write the header";
inline constexpr const char* kTrailerWriteFailed = "Failed to write the trailer";
inline constexpr const char* kSegmentOpenFailed = "Cannot open the segment";
inline constexpr const char* kSegmentTruncated = "The segment was cut off";
inline constexpr const char* kPacketAllocFailed = "Failed to allocate a packet";
inline constexpr const char* kWriteFailed = "Write failed";
inline constexpr const char* kFrameAllocFailed = "Failed to allocate a frame";

// 符号化器（ライブラリの読み込み）の失敗
inline constexpr const char* kOpusMissing = "libopus is missing";
inline constexpr const char* kOpusOpenFailed = "Cannot open libopus";
inline constexpr const char* kX264Missing = "libx264 is missing";
inline constexpr const char* kX264OpenFailed = "Cannot open libx264";
inline constexpr const char* kEncoderAllocFailed = "Failed to allocate the encoder";
inline constexpr const char* kFrameBufferAllocFailed = "Failed to allocate the frame buffer";

// 起動時の掃除（ログに出す）
inline constexpr const char* kLogStartupCleanup = "Startup cleanup: removed ";
inline constexpr const char* kLogKeptCount = ", kept ";
inline constexpr const char* kLogLineEnd = "\n";
inline constexpr const char* kLogStateUnreadable = "state.json cannot be read, kept";  // 続けて ": " と場所
inline constexpr const char* kLogUnknownStateOpen = "unknown state, kept (";
inline constexpr const char* kLogUnknownStateClose = "): ";
inline constexpr const char* kLogDeleteFailed = "Failed to delete";  // 続けて ": " と場所

// 画面に出る文字（フォントに入れる文字の範囲）。新しい画面の文字はここにも足す。
inline constexpr const char* kFontTexts[] = {
    kStart, kPause, kResume, kStop, kMute, kUnmute, kMic, kMicNotFound,
    kSaving, kSaved, kNoSpeaker, kNotRecording,
    kAlreadyRecording, kNoSaveDir, kNoDownloadsDir, kNoRecordingDir,
    kNoVideoEncoder, kNoSegment, kRenameFailed, kPacketAllocFailed,
    kWriteFailed, kHeaderWriteFailed, kTrailerWriteFailed, kOpenFailed,
    kMp4Failed, kStreamFailed, kFrameAllocFailed,
    kCodecConfigMissing, kSegmentTruncated, kSegmentOpenFailed,
};

}  // namespace vr::text
