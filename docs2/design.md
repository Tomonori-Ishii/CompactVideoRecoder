# VideoRecoder C++ 版 共通設計仕様書

- **版**: 3.1（C++17 に変更。macOS の画面取得は Objective-C++。H-1〜H-3、H-5 を決定、H-6 は未加入）
- **日付**: 2026-12-09
- **対象 OS**: Linux（X11）、Windows。macOS は対象に含めるが、方針は保留（[platform/macos.md](platform/macos.md)）。
- **OS ごとの設計**: [platform/linux.md](platform/linux.md)、[platform/windows.md](platform/windows.md)、[platform/macos.md](platform/macos.md)
- **機能一覧**: [features.json](features.json)（機能 ID は既存版の F-XXX を引き継ぐ。各機能に対象 OS と OS ごとの検証状況がある）

この文書は、OS に依存しない部分だけを書く。OS 依存の部分（画面の取得、音声デバイス、保存先、DPI など）は、`platform/` の文書と第 17 章のインターフェースで扱う。

---

## 1. 目的と範囲

### 1.1 目的

画面（プライマリ画面）の映像と、マイク・スピーカーの音声を、1 本の mp4 に録画する小さな常駐ツール。操作は「開始」「一時停止」「再開」「停止」「マイクのミュート」の 5 つだけ。

### 1.2 引き継ぐ仕様

- 映像: H.264、mp4、1920×1080、10fps（既定。CPU 使用率が上限を超えると 8fps、5fps へ下がる。6.3 章）、約 3Mbps（可変、目標値）。
- 音声: Opus、48kHz、モノラル、128kbps。マイクとスピーカーを混合して 1 トラックにする。
- 録画時間の上限: 2 時間で自動停止し、ここまでを保存する。
- 一時停止中は映像と音声を記録しない。mp4 の長さは、一時停止を除いた経過時間と一致する。
- 保存先は Downloads に固定。保存先のダイアログは出さない。ファイル名は `screen_YYYYMMDD_HHMMSS.mp4`（録画開始時刻）。
- 録画は、停止時に mp4 の作成が成功したときだけ見られる。
- 窓は固定サイズ 234×80（論理ピクセル）。リサイズ、最大化、全画面化はできない。
- 録画中は CPU 使用率 10% 以下を目標にする（全体基準: プロセスの CPU 時間を、全コア数で割った値。超えたらフレームレートを 10 → 8 → 5fps に一段ずつ下げる。戻さない。6.3 章）。
- 空き容量の確認、異常終了時の一時ファイルの掃除。

### 1.3 継承しない要素

- MP3 の出力（既存版で廃止済み）。
- Electron、React、Vite、Node.js、npm、lamejs、AudioWorklet、preload、IPC、`Blob`。
- pytest による静的検査（C++ 版は簡易ハーネスで検査する。第 15 章）。
- 「待機中」「録音中」などの状態ラベル（F-015）。

### 1.4 範囲外

- 画面の選択 UI（内部では表示 ID で扱う）。
- fps の変更手段（既定値 10。設定値の検査は実装する）。
- インストーラー、コード署名、配布パッケージ（OS ごとに後で決める）。
- Wayland 対応（第 1 版は X11 のみ。Wayland では起動時に英語で「Wayland is not supported.」と表示し、開始を無効にする。Linux 文書の O-5）。
- エコーキャンセル、ノイズ抑制、自動音量調整。

---

## 2. 機能要件

機能の一覧と受け入れ条件は [features.json](features.json) にある。ここでは、OS によらない振る舞いを書く。OS ごとの差は `platform/` の文書に書く。

### 2.1 操作

| 操作 | 条件 | 結果 |
|---|---|---|
| 開始 | 待機中 | 入力デバイス・画面取得・符号化を開始し、録画中へ |
| 一時停止 | 録画中 | 映像・音声の記録を止める。経過時間は進まない |
| 再開 | 一時停止中 | 同じ mp4 に続けて記録する |
| 停止 | 録画中 / 一時停止中 | 録画を終え、一時ファイルから mp4 を作る。完了後は待機中へ |
| ミュート | 待機中 / 録画中 / 一時停止中 | マイクの音を無音にする（時間軸は保つ）。待機中に設定したミュートは、開始時に引き継ぐ。停止のたびに解除される |

- 一時停止と再開の処理は、完了するまで同じボタンの入力を無視する（F-020）。
- 開始は、開始処理中または録画中に入力されても無視する（F-017）。
- 停止処理が失敗したら、エラーを表示し、デバイスと符号化器を解放して待機中に戻る（F-019）。

### 2.2 経過時間

- 表示形式は `h:mm:ss.t`（例: `0:00:00.0`、`0:01:02.7`）。`t` は 100ms 単位の切り捨て。
- 値は記録済みの時間から求める: `elapsed_ms = ticks * 1000 / 40`（`ticks` は記録した映像の長さの合計。時間の単位は 1/40 秒。一時停止中は増えない。fps が下がっても正しい）。
- 表示は描画のたびに更新する（描画は 60fps。`SetTargetFPS(60)`）。

### 2.3 音量

- 対象は録画中のマイクとスピーカーを混ぜた音声。ミュート中のマイクは無音として計算する。
- 音声スレッドの 1 フレーム（960 サンプル、20ms）ごとに RMS を計算する。画面は 0.1 秒ごとに最新の値を読んでバーに反映する（`config::kMeterIntervalS`）。
- `db = max(-60.0, 20 * log10(rms))`（rms が 0 のときは -60.0）。dB の数値は画面に出さず、バーの計算にだけ使う。
- バーの割合は `(db + 60) / 60 * 100` を 0〜100 に収めた値。
- 一時停止中は、バーを 0% に戻す。
- バーの色は灰色 1 色。

### 2.4 マイク

- 起動時と約 1 秒ごとに入力デバイスを列挙する。デバイス名がないものは「Mic N」（N は 1 から）と表示する。
- 録画中は、選択を変えられない。一時停止中は、名前をクリックして別のマイクを選べる（選んだマイクを開く）。ただし、録画中でもマイクが切断中は、名前をクリックして別のマイクを選べる（選んだマイクを開く）。
- マイクが切断されたら（届かない時間が約 1.5 秒続いたら）、無音のまま録り続ける。画面には英語で「Microphone disconnected」と表示する。同じマイクが戻ったら、自動で再開する。切断中に別のマイクを選んだら、それを開く。
- 選択は、マイク名をクリックすると次の入力へ回る（一覧のプルダウンは出さない。決定: 2026-12-10）。
- 前回の選択は保存しない。起動ごとに既定の入力デバイスを選ぶ。

### 2.5 エラーと保存のメッセージ

画面下の 1 行に表示する。表示文言は 3 OS で共通。

| エラー種別 | 表示するメッセージ |
|---|---|
| マイクの許可がない | Microphone access is denied. Check the microphone settings of the OS or the app. |
| マイクが見つからない | Microphone not found. Connect a microphone and try again. |
| マイクが使用中・読めない | Cannot use the microphone. Check that no other app is using it. |
| 画面の取得ができない | Screen recording is denied. Check the screen recording settings of the OS or the app. |
| 空き容量が足りない（開始時） | Not enough disk space to start. |
| 録画中・停止時の書き込みが失敗 | Failed to write the temporary file. |
| 音声の処理が追いつかない（溢れ） | Audio overflow. Recording not saved. |
| スピーカーの音が取れない（録画は続く） | Cannot capture the speaker audio |
| マイクが切断中（録画は続く） | Microphone disconnected |
| 空き容量不足で停止 | Disk full. Recording not saved. |
| 保存中 | Saving... NN% |
| 保存完了 | Saved: <絶対パス> |
| 2 時間の上限で止めて保存 | 2-hour limit reached. Saved: <絶対パス>（上限に達したことを示し、保存先も示す） |
| その他 | An error occurred: <詳細> |

- エラーは 1 行に収め、入りきらない部分は末尾を `…` で省略する。省略した部分を見せる手段（ツールチップなど）は設けない（決定: 2026-12-10。文言を短くして、全文が収まるようにする）。
- 保存完了のメッセージだけを流す（ティッカー。第 6.4 章）。
- デバイスが 1 つもないときは「Microphone not found. Please connect a microphone.」と表示する。

### 2.6 画面と窓

- 対象は、基本ディスプレイの全体のみ。拡張ディスプレイが接続されていても、録画に含めない（画面全体を並べた映像にしない）。内部では表示 ID で保持する（UI は作らない）。
- 基本ディスプレイが OS で設定されていないときは、位置が (0, 0) の画面を基本とみなす。
- マウスカーソルは映像に含めない。
- 録画中、窓は映像に映さない（OS ごとの方法は `platform/` の文書）。
- 窓は枠なし。ボタン以外の場所を左ドラッグすると、窓を動かせる（録画中も動かせる）。ボタン（開始、一時停止、停止、ミュート、マイク）の上では動かさない。
- 窓のタイトル: 録画中と一時停止中は「Video Recoder - h:mm:ss」（一時停止中は " (Paused)" を付ける）。最小化中も、タスクバーで経過時間が見える（O-3）。待機中は「Video Recoder」。
- 起動時の位置: 窓の左下を、作業領域（パネルを除いた画面）の左下に合わせる。作業領域が分からない OS では、窓がいる画面の左下に合わせる。

### 2.7 その他

- ボタンはアイコンで描く（図形。文字は使わない）。
- すべての文言は英語（画面とログ）。文言は `src/strings.hpp` に集約する。ウィンドウタイトルは「Video Recoder」で始まる。録画中と一時停止中は経過時間が付く（2.6 節）。

---

## 3. 画面レイアウト（共通）

### 3.1 寸法（論理ピクセル）

- 内容の領域: **234×80**。実ピクセルへの換算は、OS の DPI 倍率で行う（第 17 章）。
- 余白: 上 6、左右 8。下段は上段の下に間隔 2 で続き、最下段の下は余白にする。
- 上段（高さ 20）: 経過時間（左、幅 72）、音量バー（経過時間の右、高さ 8、角丸 4）。
- 下段（高さ 20）: マイク選択（左）、操作ボタン（右、30×20 を 4 個、間隔 6）。
- 最下段（高さ 13）: メッセージ（両列にまたがる、14px）。
- 文字の大きさは全て 14px（論理ピクセル）。経過時間、マイク名、メッセージ、ツールチップが同じ大きさ。
- 行の間隔 2。

### 3.2 ボタンの図形

| 操作 | 図形 | 有効時の色 |
|---|---|---|
| 開始 | 赤い円 | アクセント色で塗る |
| 一時停止 | 縦の 2 本線 | 通常色 |
| 再開 | 右向きの三角 | 通常色 |
| 停止 | 正方形 | 通常色 |
| ミュート | マイクの図形（ミュート中は斜線） | 通常色 |

- 無効時は不透明度 45%。
- ツールチップ: "Start"、"Pause"、"Resume"、"Stop"、"Mute"、"Unmute"。

### 3.3 色

- ライト 1 テーマに固定する。ダークへの切り替えはしない（決定: 2026-12-10。`prefersLightTheme()` は常に true）。
- 色の値は `src/ui/draw.cpp` に定数で置く。

---

## 4. 状態遷移（共通）

### 4.1 状態

| 状態 | 意味 |
|---|---|
| `IDLE` | 待機中 |
| `RECORDING` | 録画中 |
| `PAUSED` | 一時停止中（入力と符号化を止める。デバイスは開いたまま） |
| `STOPPING` | 停止して mp4 を作っている |

- `STOPPING` の間は、すべての操作ボタンを無効にする。
- `STOPPING` が終わると `IDLE` に戻る。失敗時もそこで `IDLE` に戻し、エラーを表示する。

### 4.2 停止のシーケンス

1. 状態を `STOPPING` にし、各スレッドに停止を通知する（映像スレッド、音声スレッドの順）。
2. 残りの符号化データを書き出し、中間ファイルを閉じる。
3. 録画中に異常が起きていたら（映像の取得失敗は `ERR_CAPTURE_FAILED`、書き込み失敗は `ERR_WRITE_FAILED`、音声の溢れは `ERR_AUDIO_OVERFLOW`）、mp4 を作らず、`state.json` を `failed` にして終える。中間ファイルは残し、次の起動で削除する（12 章）。
4. 空き容量を確認する（第 9 章）。足りなければ mp4 を作らず、`state.json` を `stopped-space` にして終える。
5. `state.json` を `stopping` にし、`partialPath` を書く。
6. 一時ファイルを先頭から読み、mp4 に多重化する（再符号化はしない）。進み具合は描画のたびに最新の値を画面へ反映する。
7. 多重化に失敗したら `.partial` を削除し、`state.json` を `failed` にする。中間ファイルは残す。
8. 多重化に成功したら、`.partial` を `.mp4` に変える（rename）。
9. rename に失敗したら、`.partial` を削除し、`state.json` を `failed` にする。中間ファイルは残す。エラーは `ERR_MUX_FAILED`（詳細は `Rename failed`）。
10. rename に成功したら、`state.json` を `saved` にしてから一時フォルダを削除する。

---

## 5. 構成（スレッドとデータの流れ、共通）

```
[UI スレッド]      描画、ボタン、表示の更新（SetTargetFPS(60)。経過時間は描画のたびに更新、音量は 0.1 秒ごと）
[映像スレッド]     fps の周期ごとに画面を取得（OS 依存）→ 1920×1080（letterbox）に縮小
                   → H.264 に符号化 → セグメントへ書き出す
[音声スレッド]     20ms（960 サンプル）ごとに、マイクとスピーカーのリングバッファから読む
                   → 混合 → Opus に符号化 → セグメントへ書き出す
[音声キャプチャ]   miniaudio のコールバック（マイクとスピーカー。それぞれ独立したリングバッファ（2 秒分））
[停止スレッド]     停止時の mp4 作成。UI は止めない
[掃除スレッド]     起動後に一時フォルダを掃除する。終わるまで「開始」は無効
```

- スレッド間の受け渡しは、リングバッファ（音声の入力）と、停止要求（`std::atomic<bool>`）だけで行う。映像と符号化の間にキューは置かない。書き出しは各スレッドが直接行う。
- 一時停止中は、映像の取得と符号化を行わない。音声は入力を捨てる。フレーム番号と音声サンプル数は、記録したものだけを数える。
- 音声のリングバッファが溢れたら録画を止め、`ERR_AUDIO_OVERFLOW` を表示する。

### 5.1 時刻の基準

- 映像: `tick`（時間基準 1/40）。記録したフレームの長さ（10fps は 4、8fps は 5、5fps は 8）だけ増える。fps が変わっても、時間の刻みは変わらない（6.3 章）。
- 音声: `sample_index`（時間基準 1/48000）。記録したサンプルごとに増える。
- 経過時間は映像の `tick` から求める（2.2）。

---

## 6. 映像（共通部分）

### 6.1 取得の周期と縮小

- 取得周期は fps に従う（既定 10fps で 100ms。CPU 監視で下がる。6.3 章）。取得が周期を超えたときは、過ぎた時刻を飛ばし、次の時刻に 1 回だけ取得する（遅れを取り戻すため連続で取らない）。取得そのものの方法は `platform/` の文書。
- 取得した画面を 1920×1080 に収める。縦横比を保ち、余白は黒（Y=16、U=V=128）。
- 縮小と色変換は libswscale で行い、出力は `yuv420p`（リミテッドレンジ）。`yuvj420p` は使わない。
- 色の情報は BT.601（SMPTE 170M）と書く。映像の VUI と mp4 の両方に書く（`color_range=tv`、`color_space=smpte170m`）。
- 取得した画素の形式は、OS ごとの取得関数が BGRA（8bit × 4）で渡す。

### 6.2 同一フレームの扱い

- 縮小後の `yuv420p` の全プレーンを `memcmp` で前フレームと比べる。完全に一致したときだけ「同じ」とする。
- 前のフレームと同じときは符号化せず、中間データに `REPEAT` の印（時刻だけ）を書く。符号化の CPU を使わない。
- 多重化のとき、印の位置に P スライス（全マクロブロック P_Skip）を組む（8.4 章）。見た目は直前のフレームと同じになる。
- 判定は `RepeatDetector`（`src/video/repeat.cpp`）を使う。SPS/PPS が読めない符号化器では、省略せず全フレームを符号化する。

### 6.3 符号化（H.264）

| 項目 | 値 |
|---|---|
| エンコーダー | HW 符号化器を候補順に試し、開けたものを使う。開けなければ libx264（OS ごとの候補は `platform/` の文書） |
| プロファイル / レベル | High / 4.0（`avc1.640028`） |
| 参照フレーム | 1（B フレームなし。`bframes=0`） |
| エントロピー符号化 | CAVLC（`cabac=0`。第 8.4 章の理由） |
| GOP | 3 秒ごとに I フレーム（時間で数える。同一フレームが続くときも、3 秒ごとに符号化して I フレームにする）。符号化器の `keyint=30` は符号化したフレームの数で、このほかに働く |
| 先読み | なし（`tune=zerolatency`）。入力の順に出力するため、`REPEAT` の印と映像の順が合う |
| ビットレート | 目標 3Mbps、上限 3Mbps（`bit_rate=3000000`、`rc_max_rate=3000000`、`rc_buffer_size=6000000`） |
| 時間基準 | 1/40（`kTickRate`）。fps が変わっても同じ |
| SPS/PPS | 符号化の出力には入れない（`repeat-headers=0`）。`avcC`（グローバルヘッダ）に入れ、mp4 の先頭に格納する |
| 入力の画素形式 | `yuv420p`（HW 符号化器には NV12 に変換して渡す場合がある） |

- HW 符号化器を開けるかどうか、どの候補を試すかは OS ごとに異なる（`platform/` の文書）。
- 使った符号化器の名前を、録画ごとに `state.json` に記録する（F-036）。
- CPU 使用率の監視: 録画中 1 秒ごとに、プロセスの CPU 使用率（全コア数で割った値）を計測する。10% を超えたら目標フレームレートを 1 段階（10 → 8 → 5fps）下げる。一度下げたら戻さない。
  - 時間の単位は 1/40 秒（`kTickRate`）。10・8・5fps の 1 フレームは、4・5・8 単位になる。フレームの時刻は、符号化したフレームの長さの合計で決まる（一時停止の時間は含まれない）。
  - 多重化では、フレームの長さを「次のフレームの時刻 − 今の時刻」にする（最後のフレームは直前の長さ）。
  - セグメントの区切り（3 分）は時間の単位で決める。上限（2 時間）も時間の単位で判定する。
  - 段を下げた時刻と、新しい fps を `state.json` の `fpsChanges` に記録する。最後の fps は `fps` に記録する。
- CPU 上限（F-036）は、10fps 固定（F-023）より優先する（10fps 固定は、CPU 使用率が上限以下のときの値）。

---

### 6.4 ティッカー（保存完了の表示）

- 保存完了メッセージの幅が表示枠を超えるときだけ流す。収まるときは流さない。
- 速度は 30px/秒。1 周の距離は `text_width + 3 * font_size`。文字を 2 つ並べて、切れ目なく流す。
- 流すのは保存完了メッセージだけ。エラーは末尾を `…` で省略する。
- 動きを減らす設定（第 17 章 `reduceMotion()`）が有効のときは流さず、先頭だけを表示する。

---

## 7. 画面取得（共通の枠）

- 取得の関数は OS ごとに実装し、第 17 章のインターフェースで呼ぶ。
- 取得の失敗: 最初の取得で失敗したら `ERR_CAPTURE_DENIED`（録画を始めない）。録画中に 3 秒以上連続で失敗したら `ERR_CAPTURE_FAILED` で止める。
- 窓の除外: 録画中だけ有効にする。有効にできない OS では、その事実を開始時に判定し、`platform/` の方法で代替する。

---

## 8. 音声（共通部分）

### 8.1 取得

- 入力: 選択中のマイク（モノラル、48kHz、`f32`）。
- スピーカー（システム音）: OS ごとの方法で取得する（`platform/` の文書）。取得できないときは、マイクだけで録画し、画面に「Cannot capture the speaker audio」と表示する（録画は止めない）。
- 2 系統は、それぞれ独立したリングバッファ（2 秒分）に入れる。

### 8.2 混合と符号化

- 混合: `out = clamp(mic * 1.0 + speaker * 1.0, -1.0, 1.0)`。どちらかが不足したときは、0 で埋める。
- ミュート: マイクの系統だけを 0 にする。スピーカーは変えない。
- フレーム: 960 サンプル（20ms）ごとに libopus で符号化（libavcodec 経由）。
- 目標ビットレート 128kbps。VBR は明示していない（FFmpeg の libopus の既定に従う）。
- 録画中の音量は、混合後の音声の RMS から計算する（2.3）。

### 8.3 タイムスタンプ

- 音声のパケットは `sample_index`（時間基準 1/48000）を付ける。1 パケットは 960 サンプルなので、960 ずつ増える。
- 一時停止中は、混合・符号化を行わず、`sample_index` を増やさない。

### 8.4 スキップフレームの作り方

- 状態: 実装済み（録画は `REPEAT` の印、多重化で P スライスを組む）。
- 内容: 同一フレームの時刻には、直前の参照フレームを参照する **P スライス（全マクロブロック P_Skip）** を、多重化で組み立てる。中間データには、その時刻の印だけを残す。
- 理由:
  - P_Skip は、動きベクトルが 0 で残差がないので、参照フレームのコピーになる。符号化器の再構成誤差が入らない。
  - スライスは、ビット列を手で組めば作れる。毎回の符号化は不要で、CPU を使わない。
  - CAVLC（`cabac=0`）にするのは、P_Skip のスライスを手で組めるようにするため（CABAC では、スキップの算術符号化の状態が要る）。
- 組み立ての要件:
  - SPS と PPS を `avcC`（extradata）から読み、`log2_max_frame_num`、`pic_order_cnt_type` と `log2_max_pic_order_cnt_lsb`、`deblocking_filter_control_present_flag`、`num_ref_idx_l0_default_active_minus1` のビット幅と値に合わせる。
  - スライスは `slice_type = P`（5）、`num_ref_idx_active_override_flag = 0`、`slice_qp_delta = 0`、`disable_deblocking_filter_idc = 0`、`mb_skip_run = PicSizeInMbs`（1080p は 8160）。
  - RBSP には emulation prevention byte を入れる。Annex B（開始コード付き）で渡し、多重化（libavformat）が mp4 の長さ付き NAL に変える。
  - 全ピクチャ（符号化と印の両方）を参照ピクチャとして数え、`frame_num` を付け直す。IDR は 0。POC は種類 2（`frame_num` から決まる）。
  - 対応する形式: frame_mbs_only、POC の種類 2、CABAC なし、スライスグループなし、スケーリング行列なし。外れる形式は省略しない。
- 確認: 結合テストで、省略したフレームが直前のフレームと同じ画像にデコードされ、違うフレームは違うことを確認する（実機の録画は未確認）。
- 採らない案: 同一フレームの時間を前のサンプルの長さに足す（stts）。ffprobe の平均フレームレートが 10 にならないため。

---

## 9. 空き容量（共通の判定）

| 判定 | 条件 | 動作 |
|---|---|---|
| 録画の開始前 | 空き ≥ 6 GiB（userData の場所） | 足りなければ `ERR_DISK_START`。録画を始めない |
| 録画中（10 秒ごと） | 空き < 現在の中間データ＋0.5 GiB | 録画を止める。mp4 は作らない。`stopped-space`。録画は残らない（12 章で次の起動時に消す） |
| 停止時 | 空き ≥ 中間データ＋0.2 GiB（Downloads の場所） | 足りれば mp4 を作る。足りなければ作らず、中間ファイルを残す（残しても 12 章で次の起動時に消すため、録画は残らない） |

- 空き容量の取得は OS の API（第 17 章）。
- 数値は既存版の仮の値を引き継ぐ。実測して決め直す（未決 C-2）。
- 見積もり（2 時間）: 中間データ約 2.8GB、mp4 約 2.8GB、停止時のピーク約 5.6GB。

---

## 10. 一時ファイルと状態ファイル（共通）

### 10.1 配置

```
<userData>/recording-YYYYMMDD_HHMMSS/     録画の開始時刻
  state.json                              状態（第 10.3 章）
  seg-0001.bin ... seg-NNNN.bin           3 分ごとのセグメント
<Downloads>/
  screen_YYYYMMDD_HHMMSS.mp4.partial      多重化中
  screen_YYYYMMDD_HHMMSS.mp4              完成
```

- `<userData>` と `<Downloads>` の実際の場所は OS ごとに決まる（第 17 章）。
- 映像の時刻が 3 分（7200 単位）の区切りを超えたら、次のセグメントを開く。
- セグメントの先頭が I フレームとは限らない（区切りは時刻で決めるため）。多重化は先頭から順に読むので、問題にならない。

### 10.2 セグメントのバイナリ形式（リトルエンディアン）

ファイル先頭（16 バイト）:

| オフセット | 型 | 内容 |
|---|---|---|
| 0 | `char[4]` | `"VRSG"` |
| 4 | `uint32` | 形式のバージョン（1） |
| 8 | `uint32` | セグメント番号（1 から） |
| 12 | `uint32` | 予約（0） |

レコード（先頭 16 バイト ＋ データ）:

| オフセット | 型 | 内容 |
|---|---|---|
| 0 | `uint8` | 種別（後述） |
| 1 | `uint8` | フラグ（bit0: 映像の I フレーム） |
| 2 | `uint16` | 予約（0） |
| 4 | `uint32` | データ長（バイト） |
| 8 | `int64` | タイムスタンプ（映像は tick（1/40 秒）、音声は sample_index（1/48000 秒）） |
| 16 | `uint8[]` | データ |

種別:

| 値 | 名前 | 内容 |
|---|---|---|
| 1 | `VIDEO` | H.264 のアクセスユニット（長さ付き NAL） |
| 2 | `AUDIO` | Opus のパケット |
| 3 | `REPEAT` | 同一フレームの印。長さ 0。映像の時刻だけを持つ（6.2 章） |
| 16 | `CONFIG` | 設定（タイムスタンプ 0）。先頭 1 バイトが種別（1 = avcC、2 = OpusHead）、続けて内容 |

- `CONFIG` は録画開始時に、セグメント 1 の先頭へ書く。
- 書き込みはレコード単位で行う。失敗は `ERR_WRITE_FAILED`。

### 10.3 state.json

```json
{
  "version": 1,
  "state": "recording",
  "startedAt": "2026-12-09T14:30:25",
  "encoder": "libx264",
  "partialPath": null,
  "framesRecorded": 0,
  "fps": 10,
  "fpsChanges": [[1200, 8], [3600, 5]]
}
```

- `state` の値: `recording`、`stopping`、`stopped-space`、`failed`、`saved`。
- 書き換えは、一時ファイル（`state.json.tmp`）に書いてから置き換える（rename。Windows は MoveFileEx の置き換え）。
- JSON パーサーは使わない。キーは上の 8 つに固定し、自前で書いて読む。
- `fps` は、いまの fps。`fpsChanges` は、fps を下げた時刻（tick）と新しい fps の組。段は戻さないので、順に並ぶ。

---

## 11. 停止時の mp4 作成（共通）

- libavformat（mp4 の muxer）を使う。映像と音声のパケットはコピーし、再符号化しない。
- 出力先: `<Downloads>/screen_<時刻>.mp4.partial`。開く前に `state.json` の `partialPath` を書く。
- ストリーム:
  - 映像: `codec_id = H264`、幅 1920、高さ 1080、`extradata = avcC`、時間基準 1/40（`kTickRate`）。フレームの長さは、次のフレームの時刻までの差（最後のフレームは直前の長さ）。
  - 音声: `codec_id = OPUS`、チャンネル 1、サンプルレート 48000、`extradata = OpusHead`、時間基準 1/48000。
- パケットの `pts` と `dts` は、タイムスタンプを使う（B フレームなし、dts = pts）。
- 進み具合: 書いた映像フレーム数 ÷ 録画全体のフレーム数。描画のたびに画面へ反映する。
- 完了後に `.partial` を `.mp4` に変える（rename。Windows は置き換えを許す移動）。
- 途中で失敗したら `.partial` を削除し、中間ファイルを残す。

---

## 12. 起動時の掃除（共通）

- 起動後、別スレッドで `<userData>/recording-*` を調べる。UI の表示は待たせない。

| state.json の状態 | 扱い |
|---|---|
| `recording` | 削除（異常終了） |
| `stopping` | 削除（異常終了）。`partialPath` の `.partial` も削除する（状態に関係なく、`partialPath` が書かれていれば削除する） |
| `stopped-space` | 削除（録画は残らない。停止の表示も「保存されていない」と出す） |
| `failed` | 削除 |
| `saved` | 削除 |
| 読めない | 削除せず、ログに残す |

- 掃除に失敗してもアプリは起動する。
- `.partial` は `partialPath` に書かれたものだけを削除する（Downloads の他のファイルには触れない）。

---

## 13. エラーの分類（共通）

- OS の結果コードは、`errorFromNative()`（第 17 章）で次の共通の種別に変換する。種別は `enum class RecorderError` の値（例: `RecorderError::MicDenied`）で、下の `ERR_*` 名に対応する。
  - `ERR_MIC_DENIED`: マイクの許可がない
  - `ERR_MIC_NOT_FOUND`: マイクが見つからない
  - `ERR_MIC_BUSY`: マイクが使用中・読めない
  - `ERR_MIC_NO_DEVICES`: マイクが 1 つもない（文言は 2.5 章の「デバイスが 1 つもないとき」の文）
  - `ERR_CAPTURE_DENIED` / `ERR_CAPTURE_FAILED`: 画面の取得
  - `ERR_DISK_START` / `ERR_DISK_STOPPED` / `ERR_MUX_FAILED` / `ERR_WRITE_FAILED` / `ERR_AUDIO_OVERFLOW`: 共通
  - `ERR_OTHER`: その他（詳細を表示）
- 文言は 2.5 の表のとおり。
- ログ: `stderr` に出す。起動時の掃除の結果と、開始・停止の失敗の詳細（種別と文言。詳細があれば後ろに付ける）。raylib のログは警告以上だけ出す。

---

## 14. 設定値（共通）

設定ファイルは持たない。次の値は `src/config.hpp` の `inline constexpr` 定数に置く。

| 定数 | 値 |
|---|---|
| `VIDEO_WIDTH` / `VIDEO_HEIGHT` | 1920 / 1080 |
| `VIDEO_FPS` | 10（既定。CPU 監視で 8、5 へ下がる。6.3 章） |
| `TICK_RATE` | 40（時間の単位、1/40 秒。10・8・5fps の 1 フレームが整数になる） |
| `VIDEO_BITRATE` | 3000000 |
| `AUDIO_RATE` / `AUDIO_CHANNELS` / `AUDIO_BITRATE` | 48000 / 1 / 128000 |
| `OPUS_FRAME_SAMPLES` | 960 |
| `SEGMENT_TICKS` | 7200（3 分） |
| `MAX_RECORDING_SECONDS` | 7200 |
| `DISK_CHECK_INTERVAL_S` | 10 |
| `DISK_START_MIN_BYTES` | 6 GiB |
| `DISK_STOP_MARGIN_BYTES` | 0.5 GiB |
| `DISK_MUX_MARGIN_BYTES` | 0.2 GiB |
| `WINDOW_WIDTH` / `WINDOW_HEIGHT` | 234 / 80（論理ピクセル） |

---

## 15. テスト（共通）

テストは `tests/` に置き、外部ライブラリを使わない簡易ハーネス（`tests/harness.hpp` の `CHECK` と `CHECK_EQ`）で書いて、CTest から実行する。

| 種類 | 対象 | 方法 | OS 依存か |
|---|---|---|---|
| 単体 | 経過時間の書式、dB の計算、バーの割合、ファイル名、エラーの分類 | 数値の入出力を比べる | なし |
| 単体 | セグメントの書き込み・読み込み（往復）、`state.json` | 一時フォルダで行う | なし |
| 単体 | 同一フレームの判定（`RepeatDetector`、`memcmp`） | 固定のフレームで比べる | なし |
| 単体 | 空き容量の判定（3 つの閾値） | 空き容量を引数で与える | なし |
| 単体 | 結果コードの変換（`errorFromNative`） | 各 OS の既知の値で確認 | あり |
| 結合 | 短い録画（合成した画面とサイン波の音声）の多重化 | 自動（`tests/test_integration.cpp`。CTest から実行）。`ffprobe` で検査（15.1 章） | なし |
| 手動 | 実機のマイク・スピーカー、窓の除外、ボタン操作 | OS ごとのチェックリスト | あり |

### 15.1 成果物の検査（ffprobe）

- フレームレート 10（既定）。段を下げた録画は、`state.json` の `fpsChanges` の段ごとに確かめる。H.264（High）、解像度 1920×1080、ビットレートの目安 3Mbps。
- 音声トラック 1 本、Opus、48kHz、モノラル。
- 長さが、一時停止を除いた経過時間と一致する（許容誤差 1 フレーム）。
- 再生できる（`ffmpeg -v error -i <file> -f null -` でエラーが出ない）。

### 15.2 性能の確認

- 録画中の CPU 使用率を計測し、10% 以下であることを記録する。基準は全体（全コア数で割った値）。
- 記録には、使った符号化器の名前（HW か libx264 か）と、OS の種類を含める。

---

## 16. ビルドと依存（共通）

### 16.1 言語と方針

- 言語: C++17（`-std=c++17`）。CMake 3.20 以上。
- macOS の画面取得の層だけ **Objective-C++**（`.mm`）。それ以外のファイルはすべて C++。
- コンパイラ: GCC 11 以上、Clang 14 以上、MSVC 19.30 以上（Visual Studio 2022）。macOS は Apple Clang（Xcode 14 以上）。
- 警告: `-Wall -Wextra -Wpedantic -Werror`（MSVC は `/W4 /WX`）。
- 例外: OS 層の境界を越えて例外を投げない。失敗は `Result` の列挙値、または `std::error_code` で返す。
- 資源: RAII で管理する。FFmpeg の `AVFormatContext`、`AVCodecContext`、`AVFrame`、`AVPacket` などは、独自の削除子を持つ `std::unique_ptr` で包む。`FILE` は、ファイルの書き出しには使わず、`std::ofstream` を使う。例外として、OS 層で外部コマンドの出力を読む処理（Linux の `pactl`）に限り `popen` と `FILE*` を使う。
- スレッド: `std::thread`、`std::mutex`、`std::condition_variable`、`std::atomic`。
- 名前空間: 共通は `vr`、OS 層は `vr::platform`。ヘッダで `using namespace` を使わない。
- 画面とログに出す文字列は、`src/strings.hpp`（`vr::text`）に集約する。ほかのファイルに直接書かない。画面の文字は英数字だけにする（フォントは ASCII と … の範囲）。
- C のライブラリ（FFmpeg、miniaudio、raylib、X11、Win32）は、C++ から直接 include して使う。
- OS の選択: CMake が `src/platform/<os>/` の対応するファイルだけをビルドする（`if(WIN32)` / `if(APPLE)` / `if(UNIX AND NOT APPLE)`）。

### 16.2 依存ライブラリ

| 役割 | ライブラリ | 取得 | 備考 |
|---|---|---|---|
| UI と描画 | raylib 5.5 | FetchContent | 3 OS 対応。描画方式は OS ごとに決める（mac / Windows は GPU が使えれば GPU、Linux は CPU のみ） |
| 音声の取得 | miniaudio 0.11 | `third_party/`（単一ヘッダ） | `MINIAUDIO_IMPLEMENTATION` は 1 つの `.cpp` だけ |
| 符号化と mp4 | FFmpeg（libavcodec、libavformat、libavutil、libswscale） | OS ごとに導入（16.4 章） | libx264、libopus を有効にしてビルドされたもの |
| 表示フォント | Lato Regular のサブセット（英数字、SIL OFL 1.1） | `third_party/fonts/`（ライセンス文を同梱）。ビルド時に `cmake/bin2c.cmake` で配列に変換し、実行ファイルに埋め込む | 日本語の表示はしない |
| テスト | 独自の簡易ハーネス（`tests/harness.hpp`） | 外部ライブラリなし | CTest から実行する |

- CMake は pkg-config で libavcodec、libavformat、libswscale、libavutil を確かめる（無ければ設定時にエラー）。`libx264` と `libopus` は、CMake では確かめず、符号化器を開けるかどうかで実行時に判定する（開けなければエラーを表示する）。

### 16.3 ディレクトリ構成

```
.
├── CMakeLists.txt
├── cmake/
│   └── bin2c.cmake         フォントのファイルを C++ の配列に変換する（ビルド時）
├── src/
│   ├── main.cpp            起動、メインループ
│   ├── config.hpp          定数（第 14 章。inline constexpr）
│   ├── strings.hpp         画面とログの文言（vr::text）
│   ├── app/                状態遷移、録画の制御、エラーの分類と文言、CPU 監視（cpu_pacing）（共通）
│   ├── ui/                 レイアウト、描画（色の定数を含む）、フォント（font_data.hpp は生成）（共通）
│   ├── video/              縮小、符号化、同一フレーム判定、スキップスライス（共通）
│   ├── audio/              混合、RMS、ミュート、Opus、リングバッファ（sample_ring.hpp）（共通）
│   ├── record/             セグメント、ビット書き込み（bit_writer）、多重化（共通）
│   ├── storage/            state.json、起動時の掃除、ファイル名、空き容量の判定（共通）
│   └── platform/
│       ├── platform.hpp    インターフェース（第 17 章。共通。Objective-C 型を含まない）
│       ├── linux/          Linux の実装（*.cpp）。第 1 版はここだけ
│       ├── windows/        Windows の実装（未実装）
│       └── macos/          macOS の実装（未実装。Apple API を使う *.mm を含む予定）
├── third_party/            miniaudio.h、フォント（Lato のサブセット）
└── tests/                  簡易ハーネス（harness.hpp）による単体テストと結合テスト
```

### 16.4 FFmpeg の導入

| OS | 方法（案） |
|---|---|
| Linux | システムのパッケージ（開発用ヘッダを含むもの） |
| Windows | vcpkg（`ffmpeg[x264,opus]`） |
| macOS | 保留（macos.md） |

---

## 17. プラットフォーム インターフェース（共通の契約）

OS 依存の処理は、`src/platform/platform.hpp` の抽象クラスと関数だけを通して呼ぶ。実装は `src/platform/<os>/` に置き、CMake が 1 つだけビルドする。共通層は、どの OS の実装かを知らない。ヘッダに Objective-C の型は出さない（macOS の `.mm` は実装の中に閉じる）。

```cpp
namespace vr::platform {

enum class Result { Ok, Unsupported, NotFound, Denied, Failed };

struct DisplayInfo { int widthPx; int heightPx; double dpiScale; };

// 1. 画面取得
class ScreenCapture {
public:
    virtual ~ScreenCapture() = default;
    virtual Result open(DisplayInfo& out) = 0;                 // プライマリ画面
    virtual Result grab(std::uint8_t* bgra, std::size_t bytes,  // BGRA、8bit × 4（C++17 のため span は使わない）
                        int widthPx, int heightPx) = 0;
    virtual Result setWindowExcluded(bool excluded) = 0;       // 未対応なら Unsupported
};
std::unique_ptr<ScreenCapture> createScreenCapture();

// 2. 音声デバイス
struct InputDevice { std::string id; std::string name; };
std::vector<InputDevice> listInputDevices();                   // 失敗時は空（理由はログ）

// スピーカー（システム音）の取得先。miniaudio への渡し方を OS ごとに決める。
struct LoopbackTarget {
    std::string deviceId;      // 再生デバイス（Windows）または モニター入力（Linux）の ID
    bool useLoopbackApi;       // true: WASAPI ループバック、false: 通常の入力として開く
};
Result findLoopbackTarget(LoopbackTarget& out);

// 3. 保存先とファイル操作
Result userDataDir(std::filesystem::path& out);
Result downloadsDir(std::filesystem::path& out);               // 無ければ作る
void renameReplace(const std::filesystem::path& from,
                   const std::filesystem::path& to,
                   std::error_code& ec);
Result freeBytes(const std::filesystem::path& p, std::uint64_t& out);

// 4. 表示
double dpiScale();
bool prefersLightTheme();
bool reduceMotion();

// 4b. 窓と状態の確認（Linux の実装が持つ。Windows と macOS は実装時に決める）
Result cursorScreenPosition(float& x, float& y);               // カーソルの位置（画面全体の座標）。窓のドラッグに使う
Result workArea(int& x, int& y, int& w, int& h);               // 作業領域（パネルを除いた画面）。起動時の窓の位置に使う
bool isWaylandSession();                                       // Wayland なら開始を無効にする（linux.md 1 章）
Result processCpuSeconds(double& out);                         // このプロセスの CPU 時間（秒）。CPU 監視に使う（6.3 章）
int logicalCores();                                            // 論理コアの数

// 4c. 音声の出力先（Linux）
Result defaultSinkName(std::string& out);                      // 既定の出力先の名前（録画中に変わったら差し替える。linux.md 4.2）

// 5. エラーと HW 符号化
RecorderError errorFromNative(int nativeCode);                 // 第 13 章の種別へ変換
std::vector<std::string> hwEncoderCandidates();                // 優先順。空なら libx264 のみ

}  // namespace vr::platform
```

- 戻り値は `Result` か `std::error_code`。例外は使わない。
- `RecorderError` は共通層の `enum class`（第 13 章）。
- 文字列のパスは `std::filesystem::path` で受け渡す。Windows の UTF-16 への変換は Windows 層の中で行う。

---

## 18. 未決事項（共通）

OS ごとの未決事項は各 `platform/` の文書にある。ここでは共通の未決だけを書く。

| 番号 | 事項 | 確認の方法 |
|---|---|---|
| C-1 | スキップスライスを含む mp4 の再生（8.4 章） | 決定（2026-12-10）: ffmpeg でデコードし、全フレームの一致を確認すれば足りる。他の再生ソフトでは確認しない |
| C-2 | 空き容量の閾値（6GB、0.5GB、0.2GB） | 決定（2026-12-10）: 現状のまま |
| C-3 | 映像の画質 | 決定（2026-12-10）: 現状のまま（1920×1080、10fps、3Mbps の CBR） |
| C-4 | 停止時の多重化の時間 | 決定（2026-12-10）: 計測しない。現状のままでよい（録画は最長 2 時間） |
| C-5 | Opus を mp4 に入れた場合の再生互換 | 決定（2026-12-10）: Opus のまま。古い再生ソフトの確認はしない |
| C-6 | HW 符号化器が開けても、実際に使われたかは分からない | 決定（2026-12-10）: 記録済みの符号化器の名前で足りる。CPU 使用率での判定はしない |

---

## 19. 既存版からの変更点（要約）

| 項目 | 既存版（JavaScript） | C++ 版（共通） |
|---|---|---|
| 言語・UI | JavaScript、React、Electron | C++17（macOS の画面取得のみ Objective-C++）、raylib（3 OS 共通） |
| 画面取得 | `getDisplayMedia` | OS ごと（platform/） |
| 映像の符号化 | WebCodecs `VideoEncoder` | FFmpeg の HW 符号化器（候補順）、なければ libx264 |
| 音声の取得 | Web Audio（AudioWorklet） | miniaudio（コールバック） |
| 音声の符号化 | WebCodecs `AudioEncoder`（Opus） | libopus（libavcodec 経由） |
| mp4 の作成 | 独自の多重化 | libavformat（mp4） |
| 保存 | メインプロセスがファイルへ直接書く | プロセス内で直接書く |
| 窓の除外 | `setContentProtection` | OS ごと（platform/） |
| スキップフレーム | 符号化器で作る | 印を残し、多重化で P スライスを組む（同一フレームは符号化しない） |
| 権限 | Electron のポリシー | OS ごと（platform/）。macOS は別途必要 |
| テスト | pytest | 簡易ハーネス（CTest から実行）と OS ごとの手動確認 |
