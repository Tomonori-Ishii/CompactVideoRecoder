# Linux 設計（X11）

- **版**: 1.0
- **日付**: 2026-12-09
- **共通設計**: [../design.md](../design.md)（インターフェースは第 17 章）
- **対象**: X11 セッション。Wayland は対象外（未決 O-5。第 12 章）。

---

- **実装の配置**: `src/platform/linux/`（C++17。第 17 章のインターフェースを実装する）

## 1. 対象と前提

- 対象の環境: X11 セッション（`echo $XDG_SESSION_TYPE` が `x11`）。
- 音声サーバー: PulseAudio、または PipeWire（`pipewire-pulse` による互換）。
- 対象外: Wayland（画面取得に ScreenCast ポータルと PipeWire が要るため、別に設計する）。Wayland のセッションで起動したら、画面取得の失敗として `ERR_CAPTURE_DENIED` を表示する。

---

## 2. 画面取得（第 17 章の実装）

- 方式: MIT-SHM の `XShmGetImage`。取得元はルートウィンドウ。
- 対象の矩形: RandR の**プライマリ出力**の矩形。`XRRGetOutputPrimary`、`XRRGetOutputInfo`、`XRRGetCrtcInfo` で位置と寸法を求める。
- 共有メモリが使えないときは `XGetImage` に戻す。
- 画素形式: 通常の 24bit または 32bit の TrueColor を BGRA に変換する。
- カーソル: `XGetImage` と `XShmGetImage` はカーソルを含まない。
- DPI 倍率: 1.0 とする（論理 DPI 96 を前提。`Xft.dpi` は読まない）。

---

## 3. 窓の映像からの除外（F-027）

- X11 には、窓を映像から除外する API がない（Windows の `WDA_EXCLUDEFROMCAPTURE` に当たるものがない）。
- 採用方式: 録画中は窓を最小化（iconify）する。タスクバーに残り、クリックで戻せる。戻す操作は窓マネージャーが行う。
- 実装:
  - 最小化: `XIconifyWindow` を、窓（クライアント）に対して呼ぶ。`WM_STATE` が `IconicState` になるまで確かめる。確かめられなければ `Unsupported`。
  - 戻す（停止時のアプリ側の操作）: `_NET_ACTIVE_WINDOW` のクライアントメッセージをルートに送る（タスクバーのクリックと同じ要求）。
  - 録画中の窓の操作: 利用者はタスクバーから戻して操作できる。戻すと映像に窓が映る。
  - raylib の設定: `FLAG_WINDOW_ALWAYS_RUN` を付ける。付けないと、最小化中は `PollInputEvents` が `glfwWaitEvents` で止まる（実機で確認）。
- 実機確認（xfwm4、1680×1050）:
  - 最小化で映像から窓が消えた（赤は背景ノイズの 101 画素のみ）。
  - `FLAG_WINDOW_ALWAYS_RUN` を付けると、最小化中もイベント処理と描画が続いた。
  - `_NET_ACTIVE_WINDOW` で戻すと、窓が映像に戻った（赤 23461 画素）。
  - タスクバーのクリックそのものは未確認（クリックと同じ要求を送って代用）。
- 前回の「移動による除外」は、xfwm4 が位置を補正したため不採用（L-1 は不合格）。
- 未決 O-3: 経過時間の表示は、最小化中は見えない。タスクバーから戻して確認する運用とする（表示の扱いは実装後に決める）。

---

## 4. スピーカー（システム音）の取得（F-022）

### 4.1 方式
- PulseAudio / PipeWire は、出力先（sink）ごとに**モニター入力**（`<sink名>.monitor`）を持つ。モニター入力は、その出力先で再生されている音を読める。
- miniaudio の PulseAudio バックエンドで、既定の出力先のモニターを入力として開く。

### 4.2 既定の出力先の決め方（未決 O-4）
- 録画開始時に、既定の出力先を問い合わせる（`pactl info` の `Default Sink`、または API）。
- その sink のモニターを、miniaudio のデバイス ID で指定する。
- 録画中に既定の出力先が変わったとき（ヘッドホンの抜き差し、HDMI の切り替えなど）:
  - 案 A: 録画中は変えず、次回の開始から反映する。
  - 案 B: 変化を購読して、モニターの入力を差し替える。
  - 第 1 版は案 A とする（案 B は実機で確かめてから）。
- 見つからないとき: マイクだけで録り、「スピーカーの音を取得できません」と表示する。

### 4.3 未確認の点
1. miniaudio がモニターを入力デバイスとして列挙するか。名前が sink 名とどう対応するか。
2. PipeWire の `pipewire-pulse` で、同じ名前のモニターが見えるか。
3. 既定の入力（通常はマイク）とモニターを取り違えないこと。名前で明示的に選ぶ。
4. Bluetooth やネットワークの sink のモニターが、安定して録れるか。

### 4.4 確認コマンド（実機）

```bash
pactl info | grep 'Default Sink'
pactl list short sources
```

`.monitor` で終わる名前が出れば、モニター入力が見えている。

---

## 5. マイク

- miniaudio の ALSA または PulseAudio バックエンドで開く。
- 既定の入力は、PulseAudio/PipeWire の既定の入力ソース（通常はマイク）。
- 許可: Linux には専用のマイク許可の仕組みは基本的にない（Flatpak などのサンドボックスは例外）。許可エラーは、`ERR_MIC_DENIED` として扱う。

---

## 6. 保存先と一時フォルダ（第 17 章の実装）

| 項目 | 場所 |
|---|---|
| userData | `$XDG_DATA_HOME/VideoRecoder`（未設定なら `~/.local/share/VideoRecoder`） |
| Downloads | `~/Downloads`（無ければ作る） |

- `XDG_DOWNLOAD_DIR` は読まない（既存版と同じ。Electron 時代の注意を引き継ぐ）。
- 注: 既存版の仕様は「Downloads に固定」。XDG の設定を読むかどうかは、第 1 版では読まないことにする（変更するなら共通設計で決める）。

---

## 7. 空き容量（第 17 章の実装）

- `statvfs` を使い、`f_bavail * f_frsize` を返す。

---

## 8. 表示（第 17 章の実装）

| 項目 | 実装 |
|---|---|
| DPI 倍率 | 1.0 |
| 描画 | CPU のみ。`main` で `InitWindow` の前に `LIBGL_ALWAYS_SOFTWARE=1` を設定する（GPU は使わない）。GPU の有無による判定はしない。この VM は GPU の GLX 設定がなく、GPU 描画は失敗するため |
| 窓の移動 | ボタン以外の左ボタンを押すと、押した時の窓の位置とカーソルの位置を覚える。動いている間は、`XQueryPointer`（X サーバーの画面全体の座標）で取ったカーソル位置の差だけ窓を動かす（`SetWindowPosition`）。窓マネージャーの移動要求（`_NET_WM_MOVERESIZE`）は、この環境の xfwm4 が無視したため使わない |
| 作業領域 | `_NET_WORKAREA`（パネルを除いた画面）。起動時の窓の位置に使う。左のパネルに窓が重なったため（実機の取り込みで確認） |
| テーマ | 既定はライト。ダークの検出は、`GTK_THEME` や `gsettings`（`org.gnome.desktop.interface color-scheme`）を読む案（第 1 版はライト固定でもよい。決める） |
| 動きを減らす | 無効（常に流す）。GNOME の `enable-animations` を読む案は、第 1 版では採らない |

---

## 9. HW 符号化（第 17 章の実装）

- 第 1 版: HW 符号化は使わず、libx264 だけ（候補は空）。
- 後で追加する候補: `h264_vaapi`（フレームコンテキストの設定が要る）、`h264_nvenc`（NVIDIA 環境のみ）。

---

## 10. エラーの変換（第 17 章の実装）

| 結果 | 共通の種別 |
|---|---|
| 権限（Flatpak などのサンドボックス） | `ERR_MIC_DENIED` |
| デバイスが無い | `ERR_MIC_NOT_FOUND` |
| 使用中（EBUSY 等） | `ERR_MIC_BUSY` |
| Wayland セッション | `ERR_CAPTURE_DENIED` |
| X11 の取得失敗 | `ERR_CAPTURE_FAILED` |

---

## 11. 検証項目（Linux）

| 番号 | 項目 | 対応 |
|---|---|---|
| L-1 | 窓の移動で録画の映像から窓が外れる。移動が拒否されないか | 3 章（O-3） |
| L-2 | 経過時間の表示の扱いを決め、実機で見やすさを確認 | 3 章（O-3） |
| L-3 | モニター入力が列挙され、名前で開けるか | 4.3（O-4） |
| L-4 | 既定の出力先が変わったときの挙動（案 A の確認） | 4.2 |
| L-5 | PipeWire 環境と PulseAudio 環境の両方で、スピーカーの音が入るか | 4.3 |
| L-6 | Wayland セッションでの起動時のエラー表示 | 1 章 |
| L-7 | CPU 使用率（10% 以下）の計測 | 共通 15.2 章 |

---

## 12. 未決（Linux）

| 番号 | 事項 |
|---|---|
| O-3 | 窓の除外の方法と、経過時間の表示の扱い（3 章） |
| O-4 | 既定の出力先の決め方と、変更時の挙動（4 章） |
| O-5 | Wayland 対応（別設計） |
| LX-1 | テーマの検出を第 1 版で行うか（8 章） |
