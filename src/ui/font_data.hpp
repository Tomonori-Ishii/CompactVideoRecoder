#pragma once

// 表示用フォントのデータ（埋め込み）。実体は cmake/bin2c.cmake が生成する。
namespace vr::ui {

extern const unsigned char kUiFontData[];
extern const unsigned int kUiFontDataSize;

}  // namespace vr::ui
