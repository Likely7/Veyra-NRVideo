#pragma once
#include <cstdint>

namespace veyra::source {
// Bytes FFmpeg requires past the last payload byte. CaptureCompressedDecoder
// static_asserts this against AV_INPUT_BUFFER_PADDING_SIZE from the FFmpeg it
// is built with. 64 has been the public value since the padding contract existed.
inline constexpr int kDecodePacketPadding = 64;

// Whether the next access unit can be copied into the packet buffer kept from
// the previous one. `capacity` is the retained AVBufferRef size in bytes
// (0 when there is no buffer). `writable` is false while the decoder still
// holds that buffer. `payload` is the access-unit size, not including padding.
// Reuse keeps the high-water allocation. A larger unit, or a buffer the
// decoder has not released, allocates again. The bytes submitted do not change.
struct DecodePacketPlan {
    bool reuse = false;
};

inline constexpr DecodePacketPlan planDecodePacket(int capacity, bool writable, int payload) {
    if (payload <= 0 || capacity < 0) return {};
    const long long need = static_cast<long long>(payload) + kDecodePacketPadding;
    if (writable && static_cast<long long>(capacity) >= need) return {true};
    return {};
}

// How many buffer allocations a sequence of access units needs when each
// buffer is released before the next unit (`held` false) or still held
// (`held` true). This is the plan above, not a timed run.
inline int countDecodePacketAllocations(const int* payloads, int count, bool held) {
    int capacity = 0;
    int allocations = 0;
    if (!payloads || count <= 0) return 0;
    for (int i = 0; i < count; ++i) {
        const bool writable = capacity > 0 && !held;
        if (!planDecodePacket(capacity, writable, payloads[i]).reuse) {
            if (payloads[i] <= 0) continue;
            ++allocations;
            const long long bytes = static_cast<long long>(payloads[i]) + kDecodePacketPadding;
            if (bytes > capacity) capacity = static_cast<int>(bytes);
        }
    }
    return allocations;
}
}
