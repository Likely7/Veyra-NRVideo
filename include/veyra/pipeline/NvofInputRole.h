#pragma once

#include <cstdint>

namespace veyra::pipeline {

// Optical flow keeps two BGRA frames. The new frame is written into the texture
// that is not holding the previous one, so the previous frame does not have to
// be copied. `currentIsB` starts true: the first frame lands in B, and every
// later frame swaps which texture is current.
inline bool nvofWritesB(bool currentIsB) { return currentIsB; }

inline bool nvofAdvance(bool currentIsB) { return !currentIsB; }

// Densify, refine and fill run back to back and share one shader-visible heap.
// Each range is the pass's own slots, including the swapped previous/current table.
inline constexpr uint32_t kDensifyDescriptorCount = 12;
inline constexpr uint32_t kRefineDescriptorCount = 11;
inline constexpr uint32_t kFillDescriptorCount = 7;
inline constexpr uint32_t kRefineHeapBase = kDensifyDescriptorCount;
inline constexpr uint32_t kFillHeapBase = kRefineHeapBase + kRefineDescriptorCount;
inline constexpr uint32_t kFlowPostHeapDescriptors = kFillHeapBase + kFillDescriptorCount;

// FlowFill.hlsl: a sample at a farther ring scores at least distanceWeight times
// that ring's radius, and only a strictly better score replaces the vector.
// FlowRefine.hlsl: nine equal raw vectors collapse to the centre candidate.
// Its cost has no tie bias, so the other eight copies cannot win.
inline int flowRefineWinner(const int vectors[9], const float costs[9], float tieBias) {
    bool uniform = true;
    for (int i = 1; i < 9; ++i) if (vectors[i] != vectors[0]) uniform = false;
    float best = 1.0e9f;
    int at = 4;
    for (int k = 0; k < 9; ++k) {
        if (uniform && k != 4) continue;
        const float cost = costs[k] + (k == 4 ? 0.f : tieBias);
        if (cost < best) { best = cost; at = k; }
    }
    return at;
}

inline bool flowFillFartherCannotWin(float bestScore, float distanceWeight, int nextRadius) {
    return distanceWeight >= 0.f && bestScore <= distanceWeight * static_cast<float>(nextRadius);
}

inline bool flowPostRangesOverlap() {
    const uint32_t bases[] = {0u, kRefineHeapBase, kFillHeapBase};
    const uint32_t counts[] = {kDensifyDescriptorCount, kRefineDescriptorCount, kFillDescriptorCount};
    for (uint32_t i = 0; i < 3u; ++i)
        for (uint32_t j = i + 1u; j < 3u; ++j)
            if (bases[i] < bases[j] + counts[j] && bases[j] < bases[i] + counts[i]) return true;
    return false;
}

}
