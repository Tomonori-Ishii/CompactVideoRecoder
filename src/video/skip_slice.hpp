#pragma once

// 同一フレームの省略（design.md 8.4 章）。同じ画面の時刻には、直前の参照フレームを
// そのまま使う P スライス（全マクロブロックが P_Skip）を置く。
// 符号化器の SPS と PPS から必要な値を読み、スライスを組み立てる。対応しない形式は扱わない。

#include <cstdint>
#include <vector>

namespace vr::video {

struct ParamSets {
    int log2MaxFrameNum = 4;          // log2_max_frame_num（frame_num の桁数）
    std::uint32_t picSizeInMbs = 0;   // PicSizeInMbs
    int chromaFormatIdc = 1;          // 0 のとき色差は無い
    int numRefIdxDefault = 1;         // num_ref_idx_l0_default_active_minus1 + 1
    bool weightedPred = false;        // weighted_pred_flag（P スライスに pred_weight_table が入る）
    bool deblockControl = false;      // deblocking_filter_control_present_flag
    bool redundantPicCnt = false;     // redundant_pic_cnt_present_flag
};

// avcC（符号化器の extradata）の SPS と PPS から値を読む。対応しない形式なら false。
// 対応: frame_mbs_only、POC の種類 2、CABAC なし、スライスグループなし、スケーリング行列なし。
bool parseAvcC(const std::vector<std::uint8_t>& avcc, ParamSets& out);

// 同じ画面の時刻に置く P スライス（Annex B、開始コード付き）。参照は直前のピクチャ。
std::vector<std::uint8_t> makeSkipPicture(const ParamSets& ps, std::uint32_t frameNum);

// Annex B の映像パケットに含まれるスライスの frame_num を書き換える。
// IDR（種別 5）を含むときは true を返す（frame_num は 0 にする）。
bool renumberFrames(std::vector<std::uint8_t>& annexb, const ParamSets& ps, std::uint32_t frameNum);

// 同じ frame_num の計算（ピクチャ番号と、直前の IDR の番号から）
std::uint32_t frameNumFor(std::uint64_t picIndex, std::uint64_t lastIdrIndex, int log2MaxFrameNum);

// 映像パケットに IDR を含むか
bool containsIdr(const std::vector<std::uint8_t>& annexb);

}  // namespace vr::video
