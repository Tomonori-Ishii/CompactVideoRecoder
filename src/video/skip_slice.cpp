#include "video/skip_slice.hpp"

#include "record/bit_writer.hpp"

namespace vr::video {

namespace {

// Annex B の NAL 単位（開始コードを除く。末尾の 0 は取り除く）
std::vector<std::vector<std::uint8_t>> splitNals(const std::vector<std::uint8_t>& data) {
    std::vector<std::size_t> starts;
    for (std::size_t i = 0; i + 3 <= data.size();) {
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1) {
            starts.push_back(i + 3);
            i += 3;
        } else {
            ++i;
        }
    }
    std::vector<std::vector<std::uint8_t>> nals;
    for (std::size_t k = 0; k < starts.size(); ++k) {
        std::size_t end = k + 1 < starts.size() ? starts[k + 1] - 3 : data.size();
        while (end > starts[k] && data[end - 1] == 0) --end;
        nals.emplace_back(data.begin() + static_cast<std::ptrdiff_t>(starts[k]),
                          data.begin() + static_cast<std::ptrdiff_t>(end));
    }
    return nals;
}

// emulation_prevention_three_byte を取り除く（RBSP にする）
std::vector<std::uint8_t> unescapeRbsp(const std::uint8_t* p, std::size_t n) {
    std::vector<std::uint8_t> out;
    out.reserve(n);
    int zeros = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (zeros >= 2 && p[i] == 3) {
            zeros = 0;
            continue;
        }
        out.push_back(p[i]);
        zeros = p[i] == 0 ? zeros + 1 : 0;
    }
    return out;
}

// 読み取り用のビット列
class BitReader {
public:
    explicit BitReader(const std::vector<std::uint8_t>& b) : b_(b) {}
    bool bit(bool& out) {
        if (pos_ >= b_.size() * 8) return false;
        out = ((b_[pos_ >> 3] >> (7 - (pos_ & 7))) & 1) != 0;
        ++pos_;
        return true;
    }
    bool u(int n, std::uint32_t& out) {
        out = 0;
        for (int i = 0; i < n; ++i) {
            bool v = false;
            if (!bit(v)) return false;
            out = (out << 1) | (v ? 1u : 0u);
        }
        return true;
    }
    bool ue(std::uint32_t& out) {
        int zeros = 0;
        bool v = false;
        while (true) {
            if (!bit(v)) return false;
            if (v) break;
            if (++zeros > 31) return false;
        }
        std::uint32_t rest = 0;
        if (!u(zeros, rest)) return false;
        out = (1u << zeros) - 1 + rest;
        return true;
    }
    bool se(std::int32_t& out) {
        std::uint32_t k = 0;
        if (!ue(k)) return false;
        out = (k & 1) ? static_cast<std::int32_t>((k + 1) / 2) : -static_cast<std::int32_t>(k / 2);
        return true;
    }
    std::size_t pos() const { return pos_; }
    void seek(std::size_t p) { pos_ = p; }

private:
    const std::vector<std::uint8_t>& b_;
    std::size_t pos_ = 0;
};

bool isHighProfile(std::uint32_t p) {
    return p == 100 || p == 110 || p == 122 || p == 244 || p == 44 || p == 83 || p == 86 ||
           p == 118 || p == 128 || p == 138 || p == 139 || p == 134 || p == 135;
}

bool parseSps(const std::vector<std::uint8_t>& nal, ParamSets& ps) {
    const auto rbsp = unescapeRbsp(nal.data() + 1, nal.size() - 1);
    BitReader r(rbsp);
    std::uint32_t profile = 0, tmp = 0;
    if (!r.u(8, profile) || !r.u(8, tmp) || !r.u(8, tmp) || !r.ue(tmp)) return false;   // level、sps_id
    if (isHighProfile(profile)) {
        std::uint32_t chroma = 0;
        if (!r.ue(chroma)) return false;
        ps.chromaFormatIdc = static_cast<int>(chroma);
        if (chroma == 3) {
            bool separate = false;
            if (!r.bit(separate) || separate) return false;   // 色プレーンを分ける形式は扱わない
        }
        std::uint32_t bitDepthLuma = 0, bitDepthChroma = 0;
        bool bypass = false, scaling = false;
        if (!r.ue(bitDepthLuma) || !r.ue(bitDepthChroma) || bitDepthLuma != 0 || bitDepthChroma != 0) return false;
        if (!r.bit(bypass) || !r.bit(scaling) || scaling) return false;   // スケーリング行列は扱わない
    }
    std::uint32_t log2Fn = 0, pocType = 0, maxRef = 0, wMbs = 0, hMapUnits = 0;
    bool gaps = false, frameMbsOnly = false;
    if (!r.ue(log2Fn) || !r.ue(pocType) || pocType != 2) return false;
    if (!r.ue(maxRef) || !r.bit(gaps) || !r.ue(wMbs) || !r.ue(hMapUnits) || !r.bit(frameMbsOnly)) return false;
    if (!frameMbsOnly || log2Fn > 12) return false;
    ps.log2MaxFrameNum = static_cast<int>(log2Fn) + 4;
    ps.picSizeInMbs = (wMbs + 1) * (hMapUnits + 1);
    return true;
}

bool parsePps(const std::vector<std::uint8_t>& nal, ParamSets& ps) {
    const auto rbsp = unescapeRbsp(nal.data() + 1, nal.size() - 1);
    BitReader r(rbsp);
    std::uint32_t tmp = 0, groups = 0, refL0 = 0;
    bool entropy = false, bfo = false, weighted = false;
    std::uint32_t bipred = 0;
    std::int32_t stmp = 0;
    bool deblock = false, constrained = false, redundant = false;
    if (!r.ue(tmp) || !r.ue(tmp)) return false;                 // pps_id、sps_id
    if (!r.bit(entropy) || entropy) return false;               // CABAC は扱わない
    if (!r.bit(bfo) || !r.ue(groups) || groups != 0) return false;   // スライスグループは扱わない
    if (!r.ue(refL0) || !r.ue(tmp) || !r.bit(weighted) || !r.u(2, bipred)) return false;
    if (!r.se(stmp) || !r.se(stmp) || !r.se(stmp)) return false;
    if (!r.bit(deblock) || !r.bit(constrained) || !r.bit(redundant)) return false;
    ps.numRefIdxDefault = static_cast<int>(refL0) + 1;
    ps.weightedPred = weighted;
    ps.deblockControl = deblock;
    ps.redundantPicCnt = redundant;
    return true;
}

// 同じ NAL 単位の種類
int nalType(const std::vector<std::uint8_t>& nal) { return nal.empty() ? -1 : (nal[0] & 0x1f); }

}  // namespace

bool parseAvcC(const std::vector<std::uint8_t>& avcc, ParamSets& out) {
    // 符号化器の extradata は Annex B（開始コード付き）のこともある。その場合は SPS と PPS を探す
    if (avcc.size() >= 4 && avcc[0] == 0 && avcc[1] == 0 && (avcc[2] == 1 || (avcc[2] == 0 && avcc[3] == 1))) {
        std::vector<std::uint8_t> sps, pps;
        for (const auto& nal : splitNals(avcc)) {
            if (nalType(nal) == 7 && sps.empty()) sps = nal;
            if (nalType(nal) == 8 && pps.empty()) pps = nal;
        }
        ParamSets ps;
        if (sps.empty() || pps.empty() || !parseSps(sps, ps) || !parsePps(pps, ps)) return false;
        out = ps;
        return true;
    }
    // avcC: configurationVersion(1)、profile(3)、lengthSizeMinusOne(1)、numSPS(1 の下位 5 ビット)、
    // SPS（長さ 2 バイト + 本体）、numPPS(1)、PPS（長さ 2 バイト + 本体）
    if (avcc.size() < 7 || avcc[0] != 1) return false;
    std::size_t p = 5;
    const std::size_t numSps = avcc[p++] & 0x1f;
    if (numSps == 0) return false;
    const std::size_t spsLen = (static_cast<std::size_t>(avcc[p]) << 8) | avcc[p + 1];
    p += 2;
    if (p + spsLen > avcc.size() || spsLen < 2) return false;
    const std::vector<std::uint8_t> sps(avcc.begin() + static_cast<std::ptrdiff_t>(p),
                                        avcc.begin() + static_cast<std::ptrdiff_t>(p + spsLen));
    p += spsLen;
    if (p + 1 > avcc.size()) return false;
    const std::size_t numPps = avcc[p++];
    if (numPps == 0 || p + 2 > avcc.size()) return false;
    const std::size_t ppsLen = (static_cast<std::size_t>(avcc[p]) << 8) | avcc[p + 1];
    p += 2;
    if (p + ppsLen > avcc.size() || ppsLen < 2) return false;
    const std::vector<std::uint8_t> pps(avcc.begin() + static_cast<std::ptrdiff_t>(p),
                                        avcc.begin() + static_cast<std::ptrdiff_t>(p + ppsLen));
    ParamSets ps;
    if ((sps[0] & 0x1f) != 7 || (pps[0] & 0x1f) != 8) return false;
    if (!parseSps(sps, ps) || !parsePps(pps, ps)) return false;
    out = ps;
    return true;
}

std::vector<std::uint8_t> makeSkipPicture(const ParamSets& ps, std::uint32_t frameNum) {
    BitWriter w;
    w.putUe(0);                              // first_mb_in_slice
    w.putUe(5);                              // slice_type（5 = P。すべてのスライスが P）
    w.putUe(0);                              // pic_parameter_set_id
    w.putBits(frameNum, ps.log2MaxFrameNum); // frame_num
    if (ps.redundantPicCnt) w.putUe(0);      // redundant_pic_cnt
    w.putBit(false);                         // num_ref_idx_active_override_flag（PPS の既定を使う）
    w.putBit(false);                         // ref_pic_list_modification_flag_l0
    if (ps.weightedPred) {
        w.putUe(0);                          // luma_log2_weight_denom（既定の重み: 1）
        if (ps.chromaFormatIdc != 0) w.putUe(0);
        for (int i = 0; i < ps.numRefIdxDefault; ++i) {
            w.putBit(false);                 // luma_weight_l0_flag
            if (ps.chromaFormatIdc != 0) w.putBit(false);   // chroma_weight_l0_flag
        }
    }
    w.putBit(false);                         // adaptive_ref_pic_marking_mode_flag
    w.putSe(0);                              // slice_qp_delta
    if (ps.deblockControl) {
        w.putUe(0);                          // disable_deblocking_filter_idc（フィルタを使う）
        w.putSe(0);                          // slice_alpha_c0_offset_div2
        w.putSe(0);                          // slice_beta_offset_div2
    }
    w.putUe(ps.picSizeInMbs);                // mb_skip_run（全マクロブロックが P_Skip）
    w.trailingBits();

    std::vector<std::uint8_t> nal;
    nal.push_back(0x41);                     // nal_ref_idc = 2、nal_unit_type = 1（非 IDR スライス）
    const auto escaped = addEmulationPrevention(w.bytes());
    nal.insert(nal.end(), escaped.begin(), escaped.end());

    std::vector<std::uint8_t> out = {0, 0, 0, 1};
    out.insert(out.end(), nal.begin(), nal.end());
    return out;
}

bool renumberFrames(std::vector<std::uint8_t>& annexb, const ParamSets& ps, std::uint32_t frameNum) {
    std::vector<std::uint8_t> out;
    bool idr = false;
    for (const auto& nal : splitNals(annexb)) {
        const int t = nalType(nal);
        std::vector<std::uint8_t> piece = nal;
        if (t == 1 || t == 5) {
            if (t == 5) idr = true;
            const auto rbsp = unescapeRbsp(nal.data() + 1, nal.size() - 1);
            BitReader r(rbsp);
            std::uint32_t tmp = 0;
            if (r.ue(tmp) && r.ue(tmp) && r.ue(tmp)) {
                const std::size_t fnPos = r.pos();
                std::vector<std::uint8_t> fixed = rbsp;
                const std::uint32_t value = t == 5 ? 0 : frameNum;
                for (int i = 0; i < ps.log2MaxFrameNum; ++i) {
                    const std::size_t bit = fnPos + static_cast<std::size_t>(i);
                    const std::uint8_t mask = static_cast<std::uint8_t>(1u << (7 - (bit & 7)));
                    const bool on = ((value >> (ps.log2MaxFrameNum - 1 - i)) & 1) != 0;
                    if (on) fixed[bit >> 3] |= mask;
                    else fixed[bit >> 3] &= static_cast<std::uint8_t>(~mask);
                }
                piece.assign(1, nal[0]);
                const auto escaped = addEmulationPrevention(fixed);
                piece.insert(piece.end(), escaped.begin(), escaped.end());
            }
        }
        out.push_back(0);
        out.push_back(0);
        out.push_back(0);
        out.push_back(1);
        out.insert(out.end(), piece.begin(), piece.end());
    }
    annexb = std::move(out);
    return idr;
}

std::uint32_t frameNumFor(std::uint64_t picIndex, std::uint64_t lastIdrIndex, int log2MaxFrameNum) {
    const std::uint64_t mod = std::uint64_t{1} << log2MaxFrameNum;
    return static_cast<std::uint32_t>((picIndex - lastIdrIndex) % mod);
}

bool containsIdr(const std::vector<std::uint8_t>& annexb) {
    for (const auto& nal : splitNals(annexb)) {
        if (nalType(nal) == 5) return true;
    }
    return false;
}

}  // namespace vr::video
