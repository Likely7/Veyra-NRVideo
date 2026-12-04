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
    const int sameVectors[9] = {7, 7, 7, 7, 7, 7, 7, 7, 7};
    const float sameCosts[9] = {0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f};
    check(veyra::pipeline::flowRefineWinner(sameVectors, sameCosts, 0.004f) == 4, "equal cells keep the centre vector");
    const int mixedVectors[9] = {1, 1, 1, 1, 2, 1, 1, 1, 1};
    const float mixedCosts[9] = {0.5f, 0.5f, 0.5f, 0.5f, 0.4f, 0.01f, 0.5f, 0.5f, 0.5f};
    check(veyra::pipeline::flowRefineWinner(mixedVectors, mixedCosts, 0.004f) == 5, "a cheaper neighbour still wins");
    check(veyra::pipeline::flowFillFartherCannotWin(0.004f, 0.002f, 4), "a close match beats every farther ring");
    check(!veyra::pipeline::flowFillFartherCannotWin(0.5f, 0.002f, 4), "a poor match can still lose to a farther pixel");
    check(!veyra::pipeline::flowFillFartherCannotWin(0.0f, -0.01f, 4), "a negative distance weight keeps the full search");
    const int radii[] = {2, 4, 8, 12, 16, 24, 32, 48, 64};
    for (int trial = 0; trial < 200; ++trial) {
        float colorCost[9][8];
        for (int r = 0; r < 9; ++r) for (int d = 0; d < 8; ++d)
            colorCost[r][d] = float((trial * 17 + r * 8 + d) % 50) * 0.01f;
        auto search = [&](bool early) {
            float best = 1e9f; int at = -1;
            for (int r = 0; r < 9; ++r) {
                for (int d = 0; d < 8; ++d) {
                    const float score = colorCost[r][d] + 0.002f * float(radii[r]);
                    if (score < best) { best = score; at = r * 8 + d; }
                }
                if (early && r + 1 < 9 && veyra::pipeline::flowFillFartherCannotWin(best, 0.002f, radii[r + 1])) break;
            }
            return at;
        };
        check(search(true) == search(false), "early fill stop picks the same sample as the full search");
    }
    std::printf("%s nvof input role\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
