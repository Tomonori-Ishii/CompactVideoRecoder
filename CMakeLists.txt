cmake_minimum_required(VERSION 3.20)
project(VideoRecoder LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- 共通層（OS に依存しない部分） ---
add_library(vr_core STATIC
  src/app/errors.cpp
  src/app/format.cpp
  src/app/cpu_pacing.cpp
  src/app/state_machine.cpp
  src/record/bit_writer.cpp
  src/record/segment.cpp
  src/storage/disk_policy.cpp
  src/storage/naming.cpp
  src/storage/state_file.cpp
  src/storage/cleanup.cpp
  src/video/repeat.cpp
  src/video/skip_slice.cpp
)
target_include_directories(vr_core PUBLIC src)
if(MSVC)
  target_compile_options(vr_core PRIVATE /W4 /WX)
else()
  target_compile_options(vr_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

# --- 符号化・多重化（FFmpeg、libx264、libopus） ---
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavcodec libavformat libswscale libavutil)

add_library(vr_media STATIC
  src/video/h264_encoder.cpp
  src/video/letterbox.cpp
  src/audio/opus_encoder.cpp
  src/audio/mixer.cpp
  src/record/segment_sink.cpp
  src/record/mux.cpp
)
target_include_directories(vr_media PUBLIC src)
target_link_libraries(vr_media PUBLIC vr_core PkgConfig::FFMPEG)
target_compile_options(vr_media PRIVATE -Wall -Wextra -Wpedantic -Werror)

# --- OS 層（Linux） ---
if(UNIX AND NOT APPLE)
  find_package(X11 REQUIRED)
  find_library(XEXT_LIB Xext REQUIRED)
  find_library(XRANDR_LIB Xrandr REQUIRED)
  find_package(Threads REQUIRED)

  # miniaudio の実装は 1 つの翻訳単位だけ。ヘッダの警告は抑える。
  add_library(vr_miniaudio STATIC src/audio/miniaudio_impl.cpp)
  target_include_directories(vr_miniaudio PUBLIC third_party)
  target_compile_options(vr_miniaudio PRIVATE -w)
  target_link_libraries(vr_miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)

  add_library(vr_platform STATIC
    src/platform/linux/screen_capture.cpp
    src/platform/linux/audio.cpp
    src/platform/linux/system.cpp
  )
  target_include_directories(vr_platform PUBLIC src third_party)
  target_link_libraries(vr_platform PUBLIC vr_core vr_miniaudio X11::X11 ${XEXT_LIB} ${XRANDR_LIB})
  target_compile_options(vr_platform PRIVATE -Wall -Wextra -Wpedantic -Werror)

  # 録画の流れ（映像・音声の取得、符号化、保存、多重化）
  add_library(vr_app STATIC
    src/app/recorder.cpp
    src/audio/capture.cpp
  )
  target_include_directories(vr_app PUBLIC src third_party)
  target_link_libraries(vr_app PUBLIC vr_media vr_platform)
  target_compile_options(vr_app PRIVATE -Wall -Wextra -Wpedantic -Werror)

  add_executable(vr_record_smoke tests/record_smoke.cpp)
  target_link_libraries(vr_record_smoke PRIVATE vr_app)
endif()

# --- 画面（raylib）と本体 ---
if(TARGET vr_app)
  set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  include(FetchContent)
  FetchContent_Declare(raylib
    URL https://github.com/raysan5/raylib/archive/refs/tags/5.5.tar.gz
    URL_HASH SHA256=aea98ecf5bc5c5e0b789a76de0083a21a70457050ea4cc2aec7566935f5e258e
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(raylib)

  add_library(vr_ui STATIC
    src/ui/layout.cpp
    src/ui/draw.cpp
  )
  target_include_directories(vr_ui PUBLIC src)
  target_link_libraries(vr_ui PUBLIC vr_core raylib)
  target_compile_options(vr_ui PRIVATE -Wall -Wextra -Wpedantic -Werror)

  # 表示フォントを、実行ファイルに埋め込む（生成した .cpp を一緒にコンパイルする）
  set(UI_FONT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/VideoRecoderLatin-Regular.ttf")
  set(UI_FONT_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/ui_font_data.cpp")
  add_custom_command(
    OUTPUT "${UI_FONT_CPP}"
    COMMAND ${CMAKE_COMMAND} -DIN=${UI_FONT_FILE} -DOUT=${UI_FONT_CPP}
            -DNAME=kUiFontData -DSIZE_NAME=kUiFontDataSize
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/bin2c.cmake"
    DEPENDS "${UI_FONT_FILE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/bin2c.cmake"
    COMMENT "表示フォントを C++ の配列に変換"
    VERBATIM)

  add_executable(VideoRecoder src/main.cpp "${UI_FONT_CPP}")
  target_link_libraries(VideoRecoder PRIVATE vr_app vr_ui raylib)
  target_compile_options(VideoRecoder PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

# --- テスト ---
enable_testing()
add_executable(vr_tests
  tests/main.cpp
  tests/test_format_errors.cpp
  tests/test_state_machine.cpp
  tests/test_storage.cpp
  tests/test_record_video.cpp
  tests/test_cleanup.cpp
  tests/test_pacing.cpp
)
target_include_directories(vr_tests PRIVATE tests)
target_link_libraries(vr_tests PRIVATE vr_core)
if(TARGET vr_platform)
  target_sources(vr_tests PRIVATE tests/test_platform_linux.cpp)
  target_link_libraries(vr_tests PRIVATE vr_platform)
endif()
if(TARGET vr_media)
  target_sources(vr_tests PRIVATE tests/test_audio.cpp tests/test_integration.cpp)
  target_link_libraries(vr_tests PRIVATE vr_media)
  # 結合テストは ffprobe / ffmpeg を使う（design.md 15 章）。無い環境では、その検査だけを省く
  find_program(VR_FFPROBE ffprobe)
  find_program(VR_FFMPEG ffmpeg)
  if(NOT VR_FFPROBE OR NOT VR_FFMPEG)
    message(WARNING "ffprobe / ffmpeg が無いため、結合テストの検査を省きます")
    target_compile_definitions(vr_tests PRIVATE VR_NO_FFPROBE)
  endif()
endif()
add_test(NAME vr_tests COMMAND vr_tests)

if(TARGET vr_platform)
  # 実機の確認用（DISPLAY と音声サーバーが必要）。ctest では実行しない。
  add_executable(vr_platform_smoke tests/platform_smoke.cpp)
  target_link_libraries(vr_platform_smoke PRIVATE vr_platform)
endif()
