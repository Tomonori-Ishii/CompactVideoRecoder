# バイナリ（フォント）を C++ の配列の .cpp に変換する（ビルド時に実行する）。
# 使い方: cmake -DIN=<入力ファイル> -DOUT=<出力 .cpp> -DNAME=<配列名> -DSIZE_NAME=<サイズ名> -P bin2c.cmake
get_filename_component(OUT_DIR "${OUT}" DIRECTORY)
file(MAKE_DIRECTORY "${OUT_DIR}")
file(READ "${IN}" HEX HEX)
string(LENGTH "${HEX}" HEXLEN)
math(EXPR SIZE "${HEXLEN} / 2")

set(BODY "")
set(POS 0)
# 1 回に 32 バイト（64 文字）ずつ変換する
while(POS LESS HEXLEN)
  string(SUBSTRING "${HEX}" ${POS} 64 CHUNK)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," CHUNK "${CHUNK}")
  string(APPEND BODY "    ${CHUNK}\n")
  math(EXPR POS "${POS} + 64")
endwhile()

file(WRITE "${OUT}"
"// 自動生成（cmake/bin2c.cmake）。編集しない。
#include \"ui/font_data.hpp\"

namespace vr::ui {

extern const unsigned char ${NAME}[] = {
${BODY}};
extern const unsigned int ${SIZE_NAME} = ${SIZE};

}  // namespace vr::ui
")
