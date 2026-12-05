#pragma once
#include <cstdint>

namespace veyra::pipeline {

// SDR RTX Video SR (NGX Feature_Reserved16, or Video Effects VideoSuperRes)
// reads and writes encoded RGBA8. The graph's working image is linear FP16,
// so the unreduced path decodes that RGBA8 result and encodes sRGB again into
// the texture VFG captures and the presenter samples.
//
// The encoded result is already that texture when VSR did not run the HDR
// proxy restore, the output was not Lanczos-resolved to a different extent,
// and nothing after VSR reads the linear image (NR, a colour/tail slot, video
// HDR, or a comparison reference). v1.8.3 PQ10 HDR VSR is R10G10B10A2 with a
// PQ decode, and in-place HUD composes generated frames from this encoded
// real frame afterwards; neither replaces the linear HDR path.
struct VsrEncodedPresent {
    bool outputIsRgba8 = false;
    bool hdrWorking = false;
    bool hdrOutput = false;
    bool sameExtent = false;
    bool postSrLinearConsumer = false;
    // Native 10-bit PQ Video SR (NGX v1.8.3). Its decode is PQ, not sRGB.
    bool pq10 = false;
};

constexpr bool presentEncodedVsrOutput(VsrEncodedPresent q) {
    return q.outputIsRgba8 && q.sameExtent && !q.hdrWorking && !q.hdrOutput && !q.postSrLinearConsumer && !q.pq10;
}

// Bytes moved by the skipped round trip, per frame: the decode reads RGBA8 and
// writes FP16, and the encode reads FP16 and writes RGBA8. A count of traffic,
// not a measured GPU time.
constexpr uint64_t vsrLinearRoundTripBytes(uint32_t width, uint32_t height) {
    const uint64_t pixels = uint64_t(width) * uint64_t(height);
    return pixels * (4u + 8u + 8u + 4u);
}

}
