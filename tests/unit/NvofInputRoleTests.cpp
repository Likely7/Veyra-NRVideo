#include "veyra/pipeline/NvofInputRole.h"

#include <cstdio>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}
using veyra::pipeline::nvofAdvance;
using veyra::pipeline::nvofWritesB;
}

int main() {
    // Textures hold the frame id written into them. 0 means never written.
    int textureA = 0;
    int textureB = 0;
    bool currentIsB = true;
    int previous = 0;
    for (int frame = 1; frame <= 6; ++frame) {
        const bool writeB = nvofWritesB(currentIsB);
        const int heldPrevious = writeB ? textureA : textureB;
        if (frame > 1) check(heldPrevious == previous, "the texture not being written still holds the previous frame");
        if (writeB) textureB = frame;
        else textureA = frame;
        previous = frame;
        currentIsB = nvofAdvance(currentIsB);
        check(writeB == (frame % 2 == 1), "odd frames write B and even frames write A");
    }
    check(textureA == 6 && textureB == 5, "after an even frame A is newest and B is the one before");
    check(!veyra::pipeline::flowPostRangesOverlap(), "densify, refine and fill descriptor ranges do not overlap");
    check(veyra::pipeline::kFlowPostHeapDescriptors == 30u, "the shared flow heap is the three ranges placed end to end");
    std::printf("%s nvof input role\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
