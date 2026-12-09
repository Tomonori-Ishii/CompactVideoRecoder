#pragma once

// 画面、ログに出す文字列の定義。文言はこのファイルだけで変える。
// kFontTexts は、フォントに入れる文字の範囲を決める（画面に出る文字だけをここに置く）。

namespace vr::text {

// アプリ名、Wayland の案内（英語）
inline constexpr const char* kAppTitle = "Video Recoder";
inline constexpr const char* kWaylandNotSupported = "Wayland is not supported.";

// ボタン、マイク、保存の表示
inline constexpr const char* kStart = "開始";
inline constexpr const char* kPause = "一時停止";
inline constexpr const char* kResume = "再開";
inline constexpr const char* kStop = "停止";
inline constexpr const char* kMute = "ミュート";
inline constexpr const char* kUnmute = "ミュート解除";
inline constexpr const char* kMic = "マイク";
inline constexpr const char* kMicPrefix = "マイク ";        // 番号を続ける（マイク 1 など）
inline constexpr const char* kMicNotFound = "マイクが見つかりません";
inline constexpr const char* kSaving = "保存しています… ";
inline constexpr const char* kSaved = "保存しました: ";     // 続けてファイルの場所を書く
inline constexpr const char* kNoSpeaker = "スピーカーの音を取得できません";
inline constexpr const char* kPausedSuffix = " 一時停止";     // ウィンドウのタイトルに付ける
inline constexpr const char* kEllipsis = "…";

// 録画の状態の表示
inline constexpr const char* kNotRecording = "録画していない";
inline constexpr const char* kAlreadyRecording = "すでに録画中";
inline constexpr const char* kNoSaveDir = "保存先を作れない";
inline constexpr const char* kNoDownloadsDir = "Downloads を作れない";
inline constexpr const char* kNoRecordingDir = "録画フォルダを作れない";
inline constexpr const char* kNoVideoEncoder = "映像の符号化器を開けない";
inline constexpr const char* kRenameFailed = "名前の変更に失敗";

// 利用者向けのエラーの案内
inline constexpr const char* kErrMicDenied = "マイクの使用が許可されていません。OSやアプリのマイク設定を確認してください。";
inline constexpr const char* kErrMicNotFound = "マイクが見つかりません。マイクを接続してから再度お試しください。";
inline constexpr const char* kErrNoMicDevices = "マイクが見つかりません。マイクを接続してください。";
inline constexpr const char* kErrMicBusy = "マイクを使用できません。他のアプリがマイクを使用していないか確認してください。";
inline constexpr const char* kErrCaptureDenied = "画面の録画が許可されていません。OSやアプリの画面収録の設定を確認してください。";
inline constexpr const char* kErrCaptureFailed = "画面の取得に失敗しました。";
inline constexpr const char* kErrDiskStart = "空き容量が不足しているため、録画を始められません。";
inline constexpr const char* kErrDiskStoppedPrefix = "空き容量が不足したため録画を止めました。途中の録画の場所: ";  // 続けて場所を書く
inline constexpr const char* kErrMuxFailed = "mp4 の作成に失敗しました。";
inline constexpr const char* kErrWriteFailed = "一時ファイルへの書き込みに失敗しました。";
inline constexpr const char* kErrAudioOverflow = "音声の処理が追いつかなかったため、録画を止めました。";
inline constexpr const char* kErrOtherPrefix = "エラーが発生しました: ";  // 続けて詳細を書く

// 録画の処理の失敗（画面に出ることがある。": " と詳細を続けて書く）
inline constexpr const char* kNoSegment = "セグメントが無い";
inline constexpr const char* kCodecConfigMissing = "設定（avcC か OpusHead）が無い";
inline constexpr const char* kMp4Failed = "mp4 の作成に失敗";
inline constexpr const char* kStreamFailed = "ストリームの作成に失敗";
inline constexpr const char* kOpenFailed = "出力を開けない";
inline constexpr const char* kHeaderWriteFailed = "ヘッダの書き込みに失敗";
inline constexpr const char* kTrailerWriteFailed = "終端の書き込みに失敗";
inline constexpr const char* kSegmentOpenFailed = "セグメントを開けない";
inline constexpr const char* kSegmentTruncated = "セグメントが途中で切れている";
inline constexpr const char* kPacketAllocFailed = "パケットの確保に失敗";
inline constexpr const char* kWriteFailed = "書き込みに失敗";
inline constexpr const char* kFrameAllocFailed = "フレームの確保に失敗";

// 符号化器（ライブラリの読み込み）の失敗
inline constexpr const char* kOpusMissing = "libopus が無い";
inline constexpr const char* kOpusOpenFailed = "libopus を開けない";
inline constexpr const char* kX264Missing = "libx264 が無い";
inline constexpr const char* kX264OpenFailed = "libx264 を開けない";
inline constexpr const char* kEncoderAllocFailed = "符号化器の確保に失敗";
inline constexpr const char* kFrameBufferAllocFailed = "フレームの buffer 確保に失敗";

// 起動時の掃除（ログに出す）
inline constexpr const char* kLogStartupCleanup = "起動時の掃除: 削除 ";
inline constexpr const char* kLogKeptCount = " 件、残す ";
inline constexpr const char* kLogCountUnit = " 件\n";
inline constexpr const char* kLogStateUnreadable = "state.json を読めないため残す";  // 続けて ": " と場所
inline constexpr const char* kLogUnknownStateOpen = "状態が不明なため残す（";
inline constexpr const char* kLogUnknownStateClose = "）: ";
inline constexpr const char* kLogDeleteFailed = "削除に失敗";  // 続けて ": " と場所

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
