#include "veyra/pipeline/VsrVfgHotPath.h"

#include <cstdint>
#include <cstdio>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}
}

int main() {
    using veyra::pipeline::VsrEncodedPresent;
    using veyra::pipeline::presentEncodedVsrOutput;
    using veyra::pipeline::vsrLinearRoundTripBytes;

    // PS5 SDR capture, RTX Video SR into an RGBA8 present/VFG texture of the
    // same extent, no NR, colour, video HDR or comparison reference.
    const VsrEncodedPresent sdr{
        true, false, false, true, false, false};
    check(presentEncodedVsrOutput(sdr), "SDR 1:1 VSR output is the present frame");

    check(!presentEncodedVsrOutput(VsrEncodedPresent{true, true, false, true, false, false}),
        "HDR working keeps the proxy restore");
    check(!presentEncodedVsrOutput(VsrEncodedPresent{true, false, true, true, false, false}),
        "HDR output is not RGBA8 sRGB");
    check(!presentEncodedVsrOutput(VsrEncodedPresent{false, false, false, true, false, false}),
        "10-bit and FP16 outputs stay on the encode blit");
    check(!presentEncodedVsrOutput(VsrEncodedPresent{true, false, false, false, false, false}),
        "a Lanczos resolve still needs the linear image");
    check(!presentEncodedVsrOutput(VsrEncodedPresent{true, false, false, true, true, false}),
        "NR, colour, video HDR or a comparison reference keep the linear image");
    check(!presentEncodedVsrOutput(VsrEncodedPresent{true, true, true, true, false, true}),
        "PQ10 HDR VSR keeps the PQ decode");
    check(!presentEncodedVsrOutput(VsrEncodedPresent{true, false, false, true, false, true}),
        "a PQ10 flag blocks the shortcut even if the other HDR flags are clear");
    check(!presentEncodedVsrOutput({}), "an empty query does not take the shortcut");

    check(vsrLinearRoundTripBytes(1920, 1080) == 49766400ull, "1080p round trip is 24 bytes a pixel");
    check(vsrLinearRoundTripBytes(2560, 1440) == 88473600ull, "1440p round trip is 24 bytes a pixel");
    check(vsrLinearRoundTripBytes(3840, 2160) == 199065600ull, "4K round trip is 24 bytes a pixel");
    check(vsrLinearRoundTripBytes(0, 2160) == 0, "a zero extent moves nothing");
    check(vsrLinearRoundTripBytes(1920, 1080) == uint64_t(1920) * 1080 * 24u, "24 is RGBA8 read, FP16 write, FP16 read, RGBA8 write");

    if (failures) {
        std::printf("%d failed\n", failures);
        return 1;
    }
    std::printf("ok vsr-vfg hot path\n");
    return 0;
}
