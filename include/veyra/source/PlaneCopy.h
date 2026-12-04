#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace veyra::source {
// One plane of a capture sample. When the source and destination share a
// positive pitch, the plane is a single memcpy: a 2160p NV12 luma plane is
// otherwise two thousand row copies on the capture callback. Pixels outside
// `rowBytes` (driver row padding) are copied only on that contiguous path;
// consumers read `rowBytes` of each row. A mismatched or negative destination
// pitch keeps the row loop, which is what a flipped or 1080p upload (1920
// into a 2048-byte D3D12 pitch) still needs.
inline void copyPlaneRows(uint8_t* dst, ptrdiff_t dstPitch, const uint8_t* src,
                          size_t srcPitch, size_t rowBytes, unsigned rows) {
    if (rows == 0 || rowBytes == 0 || dst == nullptr || src == nullptr) return;
    if (dstPitch > 0 && size_t(dstPitch) == srcPitch) {
        std::memcpy(dst, src, srcPitch * rows);
        return;
    }
    for (unsigned y = 0; y < rows; ++y)
        std::memcpy(dst + dstPitch * ptrdiff_t(y), src + srcPitch * y, rowBytes);
}
}
