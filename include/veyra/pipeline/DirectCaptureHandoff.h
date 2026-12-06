#pragma once
#include <cstdint>

namespace veyra::pipeline {

// The fields EnhanceGraph already requires before it treats a capture frame
// as a device upload buffer (CopyTextureRegion from the frame, no memcpy
// into the graph's mapped RGB heap).
struct DirectCaptureUploadProbe {
    bool hasUpload = false;
    bool direct = false;
    bool proxyValid = false;
    int planes = 0;
    bool sameDevice = false;
    bool dataIsMapped = false;
    bool extentMatches = false;
    bool pitchFits = false;
    bool pixelBytesMatch = false;
};

constexpr bool directCaptureUpload(DirectCaptureUploadProbe probe) noexcept {
    return probe.hasUpload && probe.direct && probe.proxyValid && probe.planes == 1
        && probe.sameDevice && probe.dataIsMapped && probe.extentMatches
        && probe.pitchFits && probe.pixelBytesMatch;
}

// A direct frame does not write the graph's mapped upload heap. The previous
// frame's GPU reads of the textures this frame will overwrite are ordered
// with a queue wait. The memcpy path still has to see that fence on the CPU
// before it writes the mapped heap.
constexpr bool captureReuseNeedsCpuFence(bool directUpload) noexcept {
    return !directUpload;
}

}
