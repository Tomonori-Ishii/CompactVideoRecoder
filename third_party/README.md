# third_party

| ライブラリ | 版 | 取得元 | 形式 | ライセンス |
|---|---|---|---|---|
| miniaudio | 0.11.21 | https://github.com/mackron/miniaudio | 単一ヘッダ `miniaudio.h` | MIT または Public Domain（ヘッダ内の表記を参照） |
| raygui | 4.0 | https://github.com/raysan5/raygui | 単一ヘッダ `raygui.h` | zlib |
| raylib | 5.5 | https://github.com/raysan5/raylib/archive/refs/tags/5.5.tar.gz | CMake の FetchContent で取得（SHA-256 を CMakeLists.txt に記載） | zlib |

- `miniaudio.h` は `MINIAUDIO_IMPLEMENTATION` を定義した翻訳単位 1 つだけでコンパイルする。
- `raygui.h` は `RAYGUI_IMPLEMENTATION` を定義した翻訳単位 1 つだけでコンパイルする（C++ から使うときは `extern "C"` で囲む）。
- raylib のビルドには、GLFW が必要とする X11 の開発ヘッダ（Xinerama、Xcursor、Xi、Xrandr）が要る。
- raylib のソースは、リポジトリに含めない（取得は CMake が行う）。

## 動作確認（この Linux 環境）
- raylib 5.5 を静的ライブラリとしてビルドできた（`BUILD_EXAMPLES=OFF`、`BUILD_SHARED_LIBS=OFF`）。
- raylib、miniaudio、raygui を 1 つのプログラムにリンクでき、`miniaudio` の初期化と、窓（292×80、非表示）の作成まで確認した。
- この VM には GPU のドライバがないため、実行時は `LIBGL_ALWAYS_SOFTWARE=1` を付ける必要がある。付けないと、GLX のコンテキスト作成で失敗する。
