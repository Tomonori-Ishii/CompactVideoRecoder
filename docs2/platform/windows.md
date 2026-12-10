# Windows 設計

- **版**: 1.0
- **日付**: 2026-12-09
- **共通設計**: [../design.md](../design.md)（インターフェースは第 17 章）
- **対象**: Windows 10 2004 以降（窓の映像からの除外のため）。Windows 11 で確認する。

---

- **実装の配置**: `src/platform/windows/`（C++17。第 17 章のインターフェースを実装する）

## 1. 対象と前提

- 対象 OS: Windows 10 2004（ビルド 19041）以降。`WDA_EXCLUDEFROMCAPTURE` が使えるための下限。
- 文字コード: UTF-16（`W` 付きの API）で統一し、内部は UTF-8 で持つ。
- ビルド: MSVC 19.37 以上（Visual Studio 2022）。

---

## 2. 画面取得（第 17 章の実装）

### 2.1 方式
- GDI。画面の DC から `BitBlt`（`SRCCOPY`）で取る。`CAPTUREBLT` は付けない（付けるとレイヤーの窓も入り、カーソル処理も変わるため）。
- 理由: 10fps の全画面取得は GDI で足りる。DXGI Desktop Duplication は COM の呼び出しが多く、第 1 版では採らない（性能が足りなければ後で切り替える）。

### 2.2 DPI
- プロセスは起動時に `SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)` を呼ぶ。
- 取得の寸法は `GetDeviceCaps(HORZRES / VERTRES)`（プライマリモニタの実ピクセル）。
- 窓の寸法: 234×80 の論理ピクセルを、`GetDpiForWindow` の倍率で掛けて実寸にする。

### 2.3 プライマリモニタ
- `MonitorFromPoint((0,0), MONITOR_DEFAULTTOPRIMARY)` で HMONITOR を得る。`GetMonitorInfo` で矩形を得る。

---

## 3. 窓の映像からの除外（F-027）

- `SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)` を、録画中だけ設定する。停止後に `WDA_NONE` に戻す。
- 対象: DWM を経由する取得（ScreenCapture 系の API、画面共有）。GDI の `BitBlt` で取った場合も除外されるかは未確認（W-2）。
- 注意: 除外は、録画を行うプロセス自身の窓にだけ使う。

---

## 4. スピーカー（システム音）の取得（F-022）

- WASAPI のループバック（既定の再生デバイスのミックスを読む）。miniaudio の `ma_device_type_loopback` を使う。
- 既定の再生デバイスが変わったときは、次回の開始から反映する（第 1 版）。
- 取得できないとき（デバイスが無い、排他モードで使用中など）は、マイクだけで録り、「スピーカーの音を取得できません」と表示する。

---

## 5. マイク

- miniaudio の WASAPI バックエンドで開く。
- 許可: Windows 10/11 の「プライバシー」設定で、デスクトップアプリのマイクが許可されているか。拒否されている場合は `ERR_MIC_DENIED`（許可のエラー）。
- 既定の入力デバイスを初期値にする。

---

## 6. 保存先と一時フォルダ（第 17 章の実装）

| 項目 | 場所 |
|---|---|
| userData | `%LOCALAPPDATA%\VideoRecoder` |
| Downloads | `SHGetKnownFolderPath(FOLDERID_Downloads, ...)`（無ければ作る） |
| 置き換えの移動 | `MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING)` |

- パスは `\` 区切りで扱い、長いパス（260 文字超）は `\\?\` 付きの絶対パスを使う（録画の一時フォルダ名は短いので、実際には起きにくい）。

---

## 7. 空き容量（第 17 章の実装）

- `GetDiskFreeSpaceExW` の「呼び出し元が使える空き」（`lpFreeBytesAvailableToCaller`）を返す。

---

## 8. 表示（第 17 章の実装）

| 項目 | 実装 |
|---|---|
| DPI 倍率 | `GetDpiForWindow / 96.0` |
| テーマ | `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize` の `AppsUseLightTheme`（1 がライト） |
| 動きを減らす | `SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, ...)` が FALSE のとき、ティッカーを止める |

---

## 9. HW 符号化（第 17 章の実装）

- 候補（この順に試す）: `h264_nvenc`（NVIDIA）、`h264_qsv`（Intel）、`h264_amf`（AMD）、`h264_mf`（Media Foundation。上の 3 つが開けないときの汎用）。
- 開けたものを使う。開けなければ libx264。
- 入力は NV12 の system memory frame（ハードウェアフレームコンテキストは使わない）。
- 判定の限界: 開けたことと、実際にハードウェアで動いたことは別（共通 C-6）。記録は開けた名前を残す。

---

## 10. エラーの変換（第 17 章の実装）

| 結果 | 共通の種別 |
|---|---|
| プライバシー設定でマイクが拒否（`MA_ACCESS_DENIED`） | `ERR_MIC_DENIED` |
| デバイスが無い（`MA_NO_DEVICE`） | `ERR_MIC_NOT_FOUND` |
| 使用中（`MA_BUSY`、排他モード） | `ERR_MIC_BUSY` |
| `BitBlt` の失敗（最初の取得） | `ERR_CAPTURE_DENIED` |
| `BitBlt` の失敗（録画中の連続） | `ERR_CAPTURE_FAILED` |

---

## 11. 検証項目（Windows）

| 番号 | 項目 | 対応 |
|---|---|---|
| W-1 | GDI の `BitBlt` で、10fps・1080p の CPU 使用率が 10% 以下か | 2.1、共通 15.2 章 |
| W-2 | `WDA_EXCLUDEFROMCAPTURE` が GDI の `BitBlt` で取った映像からも窓を外すか | 3 章 |
| W-3 | WASAPI ループバックで、再生中の音が入るか（排他モードのアプリがある場合を含む） | 4 章 |
| W-4 | `h264_nvenc`、`h264_qsv`、`h264_amf`、`h264_mf` のうち、どれが開けるか（各 GPU） | 9 章 |
| W-5 | `SPI_GETCLIENTAREAANIMATION` と、テーマの値が正しく読めるか | 8 章 |
| W-6 | 高 DPI（150%、200%）で、窓と取得の寸法が一致するか | 2.2 章 |
| W-7 | 録画中に既定の再生デバイスを変えた場合の挙動（次回反映の確認） | 4 章 |

---

## 12. 未決（Windows）

| 番号 | 事項 |
|---|---|
| W-2 | GDI で取った映像からの窓の除外（上の表） |
| W-7 | 既定の再生デバイスが変わったときの扱い（第 1 版は次回から反映） |
