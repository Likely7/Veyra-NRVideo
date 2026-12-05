#include "veyra/pipeline/DirectCaptureHandoff.h"

#include <cstdio>

int main() {
    using veyra::pipeline::DirectCaptureUploadProbe;
    using veyra::pipeline::captureReuseNeedsCpuFence;
    using veyra::pipeline::directCaptureUpload;
    int failed = 0;
    const auto check = [&](bool ok, const char* label) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
        if (!ok) ++failed;
    };

    DirectCaptureUploadProbe ready;
    ready.hasUpload = true;
    ready.direct = true;
    ready.proxyValid = true;
    ready.planes = 1;
    ready.sameDevice = true;
    ready.dataIsMapped = true;
    ready.extentMatches = true;
    ready.pitchFits = true;
    ready.pixelBytesMatch = true;
    check(directCaptureUpload(ready), "a matching upload buffer is the direct path");
    check(!captureReuseNeedsCpuFence(true), "the direct path does not wait for the fence on the CPU");

    auto broken = ready;
    broken.direct = false;
    check(!directCaptureUpload(broken) && captureReuseNeedsCpuFence(false),
          "CPU-plane fallback still waits on the CPU");
    broken = ready;
    broken.proxyValid = false;
    check(!directCaptureUpload(broken), "a missing 64x36 proxy is not direct");
    broken = ready;
    broken.planes = 2;
    check(!directCaptureUpload(broken), "a second plane is not this packed path");
    broken = ready;
    broken.sameDevice = false;
    check(!directCaptureUpload(broken), "another device's upload heap is not direct");
    broken = ready;
    broken.dataIsMapped = false;
    check(!directCaptureUpload(broken), "a frame whose data pointer left the upload mapping is not direct");
    broken = ready;
    broken.extentMatches = false;
    check(!directCaptureUpload(broken), "a size mismatch is not direct");
    broken = ready;
    broken.pitchFits = false;
    check(!directCaptureUpload(broken), "a short pitch is not direct");
    broken = ready;
    broken.pixelBytesMatch = false;
    check(!directCaptureUpload(broken), "a pixel-size mismatch is not direct");
    check(!directCaptureUpload({}), "no upload object is not direct");

    if (failed) {
        std::printf("FAILED %d\n", failed);
        return 1;
    }
    std::printf("OK\n");
    return 0;
}
