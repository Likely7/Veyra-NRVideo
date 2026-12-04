#include "veyra/pipeline/BarrierPolicy.h"

#include <cstdio>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}
using veyra::pipeline::kUnorderedAccessState;
using veyra::pipeline::transitionsShareOneCall;
using veyra::pipeline::uavWriteOrderedByTransition;
}

int main() {
    check(kUnorderedAccessState == 0x8u, "UAV flag matches D3D12_RESOURCE_STATE_UNORDERED_ACCESS");
    check(uavWriteOrderedByTransition(0x8u, 0x40u), "UAV to shader-resource is ordered by the transition");
    check(uavWriteOrderedByTransition(0x8u, 0u), "UAV to COMMON is ordered by the transition");
    check(uavWriteOrderedByTransition(0x8u, 0x800u), "UAV to copy-source is ordered by the transition");
    check(!uavWriteOrderedByTransition(0x8u, 0x8u), "staying in UAV still needs a UAV barrier");
    check(!uavWriteOrderedByTransition(0x8u, 0x8u | 0x40u), "a destination that still includes UAV is not ordered by leaving it");
    check(!uavWriteOrderedByTransition(0x40u, 0x8u), "a resource that is not in UAV keeps the explicit barrier");
    check(!uavWriteOrderedByTransition(0u, 0x40u), "COMMON to shader-resource is not a UAV completion");
    const uint32_t distinct[] = {1u, 2u, 3u, 4u};
    check(transitionsShareOneCall(distinct, 4), "four different resources share one barrier call");
    const uint32_t repeated[] = {1u, 2u, 1u};
    check(!transitionsShareOneCall(repeated, 3), "one resource twice needs separate barrier calls");
    check(!transitionsShareOneCall(distinct, 1), "a single transition is not a batch");
    check(!transitionsShareOneCall(nullptr, 4), "a missing list is not a batch");
    std::printf("%s barrier policy\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
