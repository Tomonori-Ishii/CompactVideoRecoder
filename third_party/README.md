# third_party

| ライブラリ | 版 | 取得元 | 形式 | ライセンス |
|---|---|---|---|---|
| miniaudio | 0.11.21 | https://github.com/mackron/miniaudio | 単一ヘッダ `miniaudio.h` | MIT または Public Domain（ヘッダ内の表記を参照） |
| raylib | 5.5 | https://github.com/raysan5/raylib/archive/refs/tags/5.5.tar.gz | CMake の FetchContent で取得（SHA-256 を CMakeLists.txt に記載） | zlib |
| Lato（英数字のサブセット） | Regular | https://www.latofonts.com | `fonts/VideoRecoderLatin-Regular.ttf`（ASCII と … だけ。名前を変えてある） | SIL OFL 1.1（`fonts/LICENSE-Lato.txt`） |

- `miniaudio.h` は `MINIAUDIO_IMPLEMENTATION` を定義した翻訳単位 1 つだけでコンパイルする。
- raylib のビルドには、GLFW が必要とする X11 の開発ヘッダ（Xinerama、Xcursor、Xi、Xrandr）が要る。
- raylib のソースは、リポジトリに含めない（取得は CMake が行う）。

## 動作確認（この Linux 環境）
- raylib 5.5 を静的ライブラリとしてビルドできた（`BUILD_EXAMPLES=OFF`、`BUILD_SHARED_LIBS=OFF`）。
- raylib と miniaudio を 1 つのプログラムにリンクでき、`miniaudio` の初期化と、窓（292×80、非表示）の作成まで確認した。
- Linux 版は `src/main.cpp` で `LIBGL_ALWAYS_SOFTWARE=1` を設定し、CPU 描画のみで動く（GPU は使わない）。この VM には GPU のドライバがなく、GLX のコンテキスト作成が失敗するため。mac / Windows 版は GPU が使えれば既定で GPU を使う。
