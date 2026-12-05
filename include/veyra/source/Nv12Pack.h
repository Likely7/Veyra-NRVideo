#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace veyra::source {
// Copy `rows` of `rowBytes` into `dst`. One memcpy when the plane is contiguous
// (pitch equals the bytes that are actually consumed). A wider pitch copies
// each row and does not write the destination padding, matching the old loop.
inline void packPlane(uint8_t* dst, size_t dstPitch, const uint8_t* src, size_t srcPitch,
                      size_t rowBytes, unsigned rows) {
    if (!dst || !src || rows == 0 || rowBytes == 0) return;
    if (dstPitch == srcPitch && dstPitch == rowBytes) {
        std::memcpy(dst, src, rowBytes * rows);
        return;
    }
    for (unsigned y = 0; y < rows; ++y)
        std::memcpy(dst + dstPitch * y, src + srcPitch * y, rowBytes);
}

// Tight NV12 (row pitch == width) from pitched luma and interleaved chroma.
// The export path used to pack into a scratch vector and memcpy that vector
// into the encoder buffer. This writes the tight image once.
inline void packTightNv12(uint8_t* dst, const uint8_t* y, size_t yPitch,
                          const uint8_t* uv, size_t uvPitch, unsigned width, unsigned height) {
    if (!dst || !y || !uv || width == 0 || height == 0) return;
    packPlane(dst, width, y, yPitch, width, height);
    packPlane(dst + size_t(width) * height, width, uv, uvPitch, width, height / 2);
}

inline uint64_t tightNv12Bytes(unsigned width, unsigned height) {
    return uint64_t(width) * height + uint64_t(width) * (height / 2);
}
}
