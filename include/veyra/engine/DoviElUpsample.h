#pragma once
// Dolby Vision Profile 7 的 EL 空间上采样，按 ETSI GS CCM 001 V1.1.1 Annex B
// （informative，EL and BL spatial resampling）实现。
//
// P7 的增强层通常是半分辨率（EL 1920x1080 / BL 3840x2160），重建之前要先放大到
// BL 的栅格。规范给了两条路径：栅格相同则直接引用原样本，倍率恰好为 2 则用
// Annex B 的定点滤波器。两条都在这里实现；其余几何不属于 Annex B 的范围，由调用
// 方决定怎么退化（GPU 版保留双线性兜底）。
//
// 顺序是**先垂直后水平**，每一步各自 Clip3(0, 0xFFFF, ...)，越界样本按像素复制。
// 系数都是定点：BL 水平 8 抽头和 4096（>>12），EL 亮度垂直 4 抽头和 128（>>7），
// EL 色度垂直 2 抽头和 256（>>8）。水平一律复用 BL 的 8 抽头，EL 三个分量同一条。
//
// 纯整数、无状态、不依赖 FFmpeg——GPU 版照着搬这个东西，两边必须逐位移一致。
#include <cstdint>

namespace veyra::engine {

// 越界样本按像素复制（Annex B 的边界规则）。
inline int doviAnnexBTap(int v, int size) {
    if (v < 0) return 0;
    if (v >= size) return size - 1;
    return v;
}

// Clip3(0, 0xFFFF, acc >> shift)。负数右移是实现定义行为，而 Clip3 的下界会把它
// 吃成 0，所以先按符号短路，结果与定点定义完全一致。
inline uint16_t doviAnnexBShift(int64_t acc, int shift) {
    if (acc <= 0) return 0;
    const int64_t q = acc >> shift;
    return uint16_t(q > 0xFFFF ? 0xFFFF : q);
}

// B.3：EL 亮度垂直，4 抽头两相位。x 必须已在界内，y2 是输出行号。
inline uint16_t doviElLumaVertical(const uint16_t* src, int w, int h, int x, int y2) {
    const int n = y2 >> 1;
    auto at = [&](int row) { return int64_t(src[int64_t(doviAnnexBTap(row, h)) * w + x]); };
    if ((y2 & 1) == 0) {
        return doviAnnexBShift(-3 * at(n - 2) + 29 * at(n - 1) + 111 * at(n) - 9 * at(n + 1) + 64, 7);
    }
    return doviAnnexBShift(-9 * at(n - 1) + 111 * at(n) + 29 * at(n + 1) - 3 * at(n + 2) + 64, 7);
}

// B.3：EL 色度垂直，2 抽头两相位。w/h 是色度平面的尺寸。
inline uint16_t doviElChromaVertical(const uint16_t* src, int w, int h, int x, int y2) {
    const int n = y2 >> 1;
    auto at = [&](int row) { return int64_t(src[int64_t(doviAnnexBTap(row, h)) * w + x]); };
    if ((y2 & 1) == 0) return doviAnnexBShift(64 * at(n - 1) + 192 * at(n) + 128, 8);
    return doviAnnexBShift(192 * at(n) + 64 * at(n + 1) + 128, 8);
}

// B.2：8 抽头水平，作用在已经垂直放大好的样本上。偶数相位是纯复制。
// colFn(列号) 负责取那一列垂直放大的结果；w 是水平方向的源宽度。
template <typename ColFn>
inline uint16_t doviAnnexBHorizontal(ColFn colFn, int w, int x2) {
    const int n = x2 >> 1;
    if ((x2 & 1) == 0) return colFn(doviAnnexBTap(n, w));
    auto at = [&](int col) { return int64_t(colFn(doviAnnexBTap(col, w))); };
    return doviAnnexBShift(22 * at(n - 3) + 94 * at(n - 2) - 524 * at(n - 1) + 2456 * at(n) +
                               2456 * at(n + 1) - 524 * at(n + 2) + 94 * at(n + 3) + 22 * at(n + 4) + 2048,
                           12);
}

// 一次算一个 EL 亮度样本（垂直+水平，各步自带裁剪）。为了逐步对账，这里按规范
// 顺序现算而不缓存中间行；批量路径在 GPU 侧，那边才需要两趟中间纹理。
inline uint16_t doviUpsampleElLuma(const uint16_t* src, int w, int h, int x2, int y2) {
    return doviAnnexBHorizontal(
        [&](int col) { return doviElLumaVertical(src, w, h, col, y2); }, w, x2);
}

// 一次算一个 EL 色度样本。w/h 是色度平面尺寸。
inline uint16_t doviUpsampleElChroma(const uint16_t* src, int w, int h, int x2, int y2) {
    return doviAnnexBHorizontal(
        [&](int col) { return doviElChromaVertical(src, w, h, col, y2); }, w, x2);
}

} // namespace veyra::engine
