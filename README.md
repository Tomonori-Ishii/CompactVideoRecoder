# Video Recoder

画面（プライマリ画面）の映像と、マイク・スピーカーの音を、1 本の mp4 に録画する小さなデスクトップ向けのツールです。C++17 で作っています。

- 映像: H.264（libx264）、1920×1080、既定 10fps（CPU 使用率が上限を超えると、8fps、5fps に下がる）、約 3Mbps
- 音声: Opus（libopus）、48kHz、モノラル、128kbps。マイクとスピーカーの音を混ぜる
- 保存先: Downloads フォルダ。ファイル名は `screen_YYYYMMDD_HHMMSS.mp4`（録画を開始した時刻）
- 上限: 2 時間で自動的に止め、ここまでの分を保存する
- 窓: 234×80 の枠なしの窓。ボタン以外の場所をドラッグすると動かせる

## 対応状況

| OS | 状態 |
|---|---|
| Linux（X11） | 実装済み。この環境（X11 の VM）で確認 |
| Wayland | 未対応。起動時に「Wayland is not supported.」と表示し、開始ボタンを無効にする |
| Windows | 未実装（設計のみ） |
| macOS | 未実装（設計のみ） |

## 必要なもの（Linux）

- CMake 3.20 以上、C++17 のコンパイラ（GCC 11 以上、または Clang 14 以上）、pkg-config
- FFmpeg の開発用ライブラリ（libavcodec、libavformat、libswscale、libavutil）。**libx264 と libopus を含むビルド**であること
- X11 の開発用ライブラリ（libX11、libXext、libXrandr）と、raylib が使う libXinerama、libXcursor、libXi
- 音声: PulseAudio または PipeWire（`pactl` でスピーカーの音を取る）
- マイク（録音に必要）
- raylib 5.5 と miniaudio は、ビルド時に CMake が取得する（miniaudio は `third_party/` に同梱）。ビルドには、インターネット接続が要る

Debian / Ubuntu では、例えば次のように入れます（パッケージ名は、ディストリビューションによって異なることがあります）。

```bash
sudo apt install build-essential cmake pkg-config \
  libavcodec-dev libavformat-dev libswscale-dev libavutil-dev \
  libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
  pulseaudio-utils
```

libx264 と libopus が使えるかは、次のコマンドで確認できます。どちらも表示されれば、準備は整っています。

```bash
ffmpeg -hide_banner -encoders | grep -E "libx264|libopus"
```

## ビルドと起動

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/VideoRecoder
```

Linux では、アプリが描画を CPU で行うように、起動時に `LIBGL_ALWAYS_SOFTWARE=1` を設定します（GPU は使いません）。

## テスト

```bash
cd build && ctest --output-on-failure
```

テストは、状態遷移、エラーの文言、保存形式、空き容量の判定、掃除、映像と音声の処理を確認します。結合テスト（`tests/test_integration.cpp`）は、合成した画面と正弦波の音声で短い録画を作り、多重化した mp4 を `ffprobe` と `ffmpeg` で検査します。`ffprobe` と `ffmpeg` が無い環境では、その検査だけを省きます。実機の録画は、アプリを起動して操作し、結果の mp4 を `ffprobe` で確認します。

## 使い方

1. **●（開始）** を押すと録画が始まります。窓のタイトルに経過時間が出ます（例: `Video Recoder - 0:01:02`）。
2. **❚❚（一時停止）** と **▶（再開）** で、一時停止と再開ができます。一時停止中の時間は録画に含まれません。
3. **■（停止）** を押すと録画が終わり、mp4 を Downloads に作ります。保存中は `Saving... NN%` と進み具合が出ます。終わると `Saved: <保存先のパス>` が出ます。
4. **マイクのミュート** は、録画中と一時停止中に使えます。
5. マイク名をクリックすると、次の入力に切り替わります。録画中は切り替えられません（ただし、マイクが切断されている間は切り替えられます）。
6. 起動時は、窓が作業領域（パネルを除いた画面）の左下に置かれます。

起動時に古い中間ファイルを掃除しています。掃除が終わるまで、開始ボタンは押せません。

### マイクの切断

録画中にマイクが切断されると、録画は止まらず、無音で録り続けます。画面には `Microphone disconnected` と出ます。同じマイクが戻ると、自動で録音を再開します。別のマイクを選んで切り替えることもできます。

### 録画できない場合

| 状況 | 表示 | 動作 |
|---|---|---|
| 空き容量が 6GB 未満 | `Not enough free disk space to start recording.` | 録画を始めません |
| 録画中に空き容量が不足 | `Not enough free disk space, so recording was stopped. The recording was not saved.` | 録画を止めます。mp4 は作りません。録画は残りません |
| 停止時に空き容量が足りない | 上と同じ表示 | mp4 は作りません。録画は残りません |
| mp4 の作成に失敗 | `Failed to create the mp4 file.` | mp4 は作りません |

mp4 が作られるのは、停止時の処理が成功したときだけです。中間ファイルは、次回の起動時に消えます。

## 制限

- **Linux（X11）だけに対応しています。** Wayland では録画できません。
- **画面は、プライマリ画面だけを録画します。**
- **スピーカーの音は、既定の出力先（sink）のモニター入力から取ります。** 録画中に既定の出力先が変わると、取り込み先も変わります。
- **録画中は窓が最小化されます。** 一時停止と停止のボタンは、窓を戻してから押します（タスクバーから戻す）。
- **ハードウェア符号化は使いません。** 符号化は libx264 で行います。
- **CPU 使用率が全コアの 10% を超えると、fps を下げます**（10 → 8 → 5fps。一度下げたら戻しません）。通常の録画では下がりません（10fps・20 秒の計測で、全コアの約 3.8%）。
- **表示フォント（Lato、英数字）は、実行ファイルに埋め込んでいます。** ビルド時に `third_party/fonts/` のファイルを C++ の配列に変換します。
- 再生機能、保存先の選択、画面の選択、fps の手動の変更は、ありません。

## 文書

- 設計書: [docs2/design.md](docs2/design.md)
- Linux の設計: [docs2/platform/linux.md](docs2/platform/linux.md)
- 実装の状況と決定: [docs2/status.md](docs2/status.md)
- 機能の一覧: [docs2/features.json](docs2/features.json)

## フォルダ構成

```
.
├── CMakeLists.txt
├── src/
│   ├── main.cpp            窓、操作、描画の呼び出し
│   ├── config.hpp          録画の定数（解像度、fps、ビットレート、容量の上限など）
│   ├── strings.hpp         画面とログの文字列（英語）
│   ├── app/                録画の状態、エラー、録画の流れ
│   ├── audio/              マイクとスピーカーの取り込み、混合、Opus 符号化
│   ├── video/              画面の縮小、H.264 符号化
│   ├── record/             セグメント、mp4 の作成
│   ├── storage/            保存先、空き容量、state.json、掃除
│   ├── platform/           OS 固有の処理（Linux は X11、PulseAudio）
│   └── ui/                 画面の配置と描画（raylib）
├── tests/                  単体テスト（vr_tests）と、確認用のプログラム
├── third_party/            miniaudio、フォント（Lato のサブセット）、ライセンス
└── docs2/                  設計書、OS ごとの設計、機能の一覧、実装の状況
```
