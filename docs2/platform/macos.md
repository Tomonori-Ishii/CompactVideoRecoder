# macOS 設計

- **版**: 0.6（H-6 は未加入と確認。言語は H-1、最低バージョンは H-2（macOS 13 以上）、配布形態は H-3（`.app`）、FFmpeg の構成は H-5（LGPL）に決定）
- **日付**: 2026-12-09
- **共通設計**: [../design.md](../design.md)（インターフェースは第 17 章）
- **実装の配置**: `src/platform/macos/`（C++17。Apple の API を使う部分だけ `.mm`）

---

## 1. 決定と保留

| 番号 | 事項 | 状態 |
|---|---|---|
| H-1 | 画面取得の言語 | **決定**: C++17 の本体に、macOS の層だけ Objective-C++（`.mm`）を使う |
| H-2 | 最低の macOS バージョン | **決定**: macOS 13 以上。画面と音声を ScreenCaptureKit で取得し、仮想デバイスは使わない |
| H-3 | 配布の形態 | **決定**: `.app` バンドルとして配布する。Developer ID で署名し、公証を通す |
| H-5 | FFmpeg の構成とライセンス | **決定**: LGPL 構成。x264 を同梱せず、macOS は `h264_videotoolbox` を使う（4.2 章） |
| H-6 | Apple Developer Program への加入 | **未加入**。配布（署名・公証）の前に、利用者本人の名義で加入が必要 |
| H-4 | macOS を対象に含めるか | 決定: 含める（H-3 で配布対象が決まったため。利用者が確認） |

### 1.1 H-1 の決定の理由（要約）
- ScreenCaptureKit と権限の API は Objective-C（Swift）の API で、C++ からは直接呼べない。
- 必要な部分だけを `.mm` に閉じ込めれば、残りは C++17 のまま書ける。
- Objective-C だけで書く案は、Windows と Linux の部分が書けないため採らない。

---

## 2. 層の構造

```
src/platform/platform.hpp        インターフェース（C++。Objective-C の型を含まない）
src/platform/macos/
  screen_capture.cpp             ScreenCapture の実装（C++ 側。スレッドと待ち行列）
  screen_capture_sck.mm          ScreenCaptureKit の呼び出し（Objective-C++）
  permissions.mm                 マイクと画面収録の許可（Objective-C++）
  audio_devices.cpp              マイクの列挙（miniaudio の CoreAudio バックエンド）
  loopback.cpp                   スピーカー（ScreenCaptureKit の音声）
  paths.cpp                      userData、Downloads（Foundation の API を使う場合は .mm）
  display.cpp                    DPI、テーマ、動きの設定（Objective-C++ が要る場合は .mm）
  errors.cpp                     結果コードの変換
  hw.cpp                         HW 符号化の候補（h264_videotoolbox）
```

### 2.1 境界の決まり
- `.mm` の中では、Objective-C のオブジェクトを C++ 側へ渡さない。渡すのは `std::vector<std::uint8_t>` などの C++ の型だけ。
- `.mm` は `-fobjc-arc` でビルドする（ARC）。C++ 側の資源は RAII で管理する。
- `.mm` の中の例外（Objective-C の例外）は、境界の手前で捕まえ、`Result::Failed` に変換する。
- `NSError` は、`Result` と、ログ用の文字列に変換する。

---

## 3. OS 依存の内容（方針の決定後に確定する部分を含む）

| 項目 | 内容 | 状態 |
|---|---|---|
| 画面取得（第 17 章 `ScreenCapture`） | ScreenCaptureKit の `SCStream`。プライマリ画面のフィルタと、フレームの出力 | 決定（macOS 13 以上） |
| フレームの受け渡し | ScreenCaptureKit のデリゲートは専用のディスパッチキューで呼ばれる。最新の 1 枚を C++ 側の枠（mutex で守る）へ BGRA で書き、`grab()` が取り出す | 決定 |
| 窓の映像からの除外（第 17 章 `setWindowExcluded`） | 取得フィルタで自分のプロセスの窓を除外する。または `NSWindow.sharingType = .none` | 方式の確認（M-2） |
| スピーカー（第 17 章 `findLoopbackTarget`） | ScreenCaptureKit の音声（macOS 13 以上）。仮想デバイスは使わない | 決定（H-2） |
| マイク | miniaudio の CoreAudio バックエンド | 決定 |
| 許可（`permissions.mm`） | マイク（`NSMicrophoneUsageDescription`）、画面収録（`NSScreenCaptureUsageDescription`）。画面収録の確認には `CGPreflightScreenCaptureAccess` | 決定 |
| 保存先（`downloadsDir`） | `~/Downloads` | 決定 |
| userData（`userDataDir`） | `~/Library/Application Support/VideoRecoder` | 決定 |
| 空き容量（`freeBytes`） | `statfs` の `f_bavail * f_bsize` | 決定 |
| DPI（`dpiScale`） | Retina。取得は実ピクセル（`backingScaleFactor` で換算）。窓の寸法は points で扱う | 決定 |
| テーマ（`prefersLightTheme`） | `NSAppearance` | 決定 |
| 動きを減らす（`reduceMotion`） | `NSWorkspace.accessibilityDisplayShouldReduceMotion` | 決定 |
| HW 符号化（`hwEncoderCandidates`） | `h264_videotoolbox` を候補に入れる | 決定（M-5 で確認） |
| FFmpeg の導入 | 配布時は LGPL 構成の FFmpeg（x264 なし、libopus、VideoToolbox 有効）を同梱する。開発時は Homebrew でよい | 決定（H-5） |

### 3.1 Info.plist（バンドルの場合）
- `NSMicrophoneUsageDescription`: マイクの利用の説明
- `NSScreenCaptureUsageDescription`: 画面収録の利用の説明
- `LSMinimumSystemVersion`: `13.0`（H-2 の決定）

### 3.2 リンクするフレームワーク
- ScreenCaptureKit、CoreMedia、CoreVideo、AVFoundation（必要な場合）、AppKit、Foundation。
- CoreAudio と AudioToolbox は miniaudio が使う。

---

## 4. 権限と配布（H-3 = 決定: `.app` 配布）

- macOS は、権限の付与をアプリのバンドル単位で管理する。ターミナルから実行すると、ターミナルの権限が使われる。
- 署名と公証がないと、利用者の Mac で隔離属性がつき、起動できないことがある。
- 初回起動時に、マイクと画面収録の許可のダイアログが出る。画面収録は、システム設定での手動の許可が要る場合がある。

### 4.1 配布の必要条件（H-3 の決定から）
- Apple Developer Program への加入（H-6。**未加入**）。加入後に署名の証明書（Developer ID Application）を作成する。
- 加入までの作業: 開発とテストは、署名なしのビルドで自分の Mac 上で行える。他の Mac への配布（署名と公証）は加入後になる。
- Hardened Runtime を有効にし、マイク（`com.apple.security.device.audio-input`）の entitlement を付ける。
- 公証（`notarytool`）を通し、stapler で公証の結果を貼り付ける。
- 配布の形式は `.dmg`（案）。
- 同梱する FFmpeg の dylib も、同じ署名の対象にする（H-5 の結論に依る）。

### 4.2 FFmpeg の構成とライセンス（H-5 = 決定: LGPL 構成）
- x264 は GPL。x264 を含めてバイナリ配布すると、アプリ全体の配布条件が GPL の義務に従う（ソースの提供など）。
- 候補:
  - (A) **LGPL 構成**: x264 を使わず、macOS は `h264_videotoolbox`（Apple の HW 符号化）で H.264 を作る。FFmpeg は LGPL のまま同梱できる。
  - (B) **GPL 構成**: x264 を含めてアプリ全体を GPL として公開する。
- 決定: (A)。macOS の H.264 は `h264_videotoolbox` を使う。ソフトウェアの代替がないため、画質と負荷は実機で確認する（確認項目 M-5）。
- LGPL の条件に従う: FFmpeg は動的ライブラリ（dylib）として同梱し、ライセンス文と告知を添える。利用者がライブラリを差し替えられる構成にする。
- 帰結: LGPL 構成では x264 がないため、macOS の CPU フォールバックはない。`h264_videotoolbox` が開けない場合は、録画を開始しないエラーにする（共通 6.3 章の libx264 への戻しは macOS では行わない）。
- 確認項目 M-5 で、HW 符号化の画質とビットレート制御（3Mbps 目標）を確かめる。

---

## 5. 検証項目（macOS、保留が解ける後に実施）

| 番号 | 項目 |
|---|---|
| M-1 | 画面収録の許可の要求と、拒否時の表示（`Denied`） |
| M-2 | 窓の除外（取得フィルタまたは `sharingType`）が映像に効くか |
| M-3 | スピーカーの音の取得（ScreenCaptureKit の音声、macOS 13 以上で確認） |
| M-4 | Retina での寸法、フレームの向き、色のずれ |
| M-5 | `h264_videotoolbox` の動作と、CPU 使用率 |
| M-6 | 署名・公証を行った `.dmg` の、別の Mac での起動（Gatekeeper の警告が出ないこと） |
| M-7 | `.mm` と C++ の境界で、Objective-C のオブジェクトが漏れていないこと（ヘッダの確認） |

---

## 6. 未決（macOS）

| 番号 | 事項 |
|---|---|
| H-6 | Apple Developer Program への加入（未加入。配布の前に必要） |
| H-4 | macOS を対象に含めるか |
