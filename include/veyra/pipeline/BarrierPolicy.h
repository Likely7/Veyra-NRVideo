#pragma once

#include <cstdint>

namespace veyra::pipeline {

// D3D12_RESOURCE_STATE_UNORDERED_ACCESS. Kept as a numeric flag so the rule can
// be tested without the Windows SDK. A transition whose source includes UAV and
// whose destination does not already orders those UAV writes before the new use
// (Direct3D 12 resource barriers). An extra UAV barrier in front of that
// transition drains the compute pipe on NVIDIA without changing the result.
inline constexpr uint32_t kUnorderedAccessState = 0x8u;

inline bool uavWriteOrderedByTransition(uint32_t from, uint32_t to) {
    return (from & kUnorderedAccessState) != 0u && (to & kUnorderedAccessState) == 0u;
}

// Distinct resources may share one ResourceBarrier call. Repeating a resource
// in that call is invalid because the second transition depends on the first.
inline bool transitionsShareOneCall(const uint32_t* resources, uint32_t count) {
    if (resources == nullptr || count < 2u) return false;
    for (uint32_t i = 0; i < count; ++i)
        for (uint32_t j = i + 1u; j < count; ++j)
            if (resources[i] == resources[j]) return false;
    return true;
}

}
