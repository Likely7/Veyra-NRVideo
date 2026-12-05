#pragma once
#include <cstdint>

namespace veyra::pipeline {
// Byte size of one capture upload buffer. This is the layout
// allocCaptureUploadFrame commits: row pitch aligned to 256, and the chroma
// plane of a semiplanar format placed on a 512-byte boundary.
struct CaptureUploadLayout {
    uint32_t rowBytes = 0;
    uint32_t pitch = 0;
    unsigned chromaRows = 0;
    uint64_t chromaOffset = 0;
    uint64_t bytes = 0;
};

inline CaptureUploadLayout captureUploadLayout(unsigned width, unsigned height, uint32_t pixelBytes,
                                              bool semiplanar, bool fullHeightChroma) {
    CaptureUploadLayout out;
    if (!width || !height || !pixelBytes) return out;
    out.rowBytes = (width * pixelBytes + 3u) & ~3u;
    out.pitch = (out.rowBytes + 255u) & ~255u;
    out.chromaRows = fullHeightChroma ? height : (height + 1) / 2;
    out.chromaOffset = semiplanar ? (uint64_t(out.pitch) * height + 511u) & ~uint64_t(511) : 0;
    out.bytes = semiplanar ? out.chromaOffset + uint64_t(out.pitch) * out.chromaRows : uint64_t(out.pitch) * height;
    return out;
}

// Which upload slot the next frame may write. Slot 0 is the original buffer:
// it stays selected while the GPU has finished with it, so a fast graph keeps
// the historical single-buffer path. Slot 1 is used only while slot 0 is still
// being read. -1 means both are busy and the caller must use the CPU planes.
// Pass slot1Busy=true when the second buffer was not created.
inline int pickUploadSlot(bool slot0Busy, bool slot1Busy) {
    if (!slot0Busy) return 0;
    if (!slot1Busy) return 1;
    return -1;
}
}
