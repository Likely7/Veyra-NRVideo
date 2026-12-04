#include "veyra/pipeline/FlowAdaptPolicy.h"

#include <cstdio>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}
using veyra::pipeline::flowAdaptIsCopy;
using veyra::pipeline::planFlowScale;
}

int main() {
    // NR + DLSS frame generation with edge refinement, no SR, no DLAA.
    // FG reads the refined field. The unrefined work-size scale is unused.
    const auto playback = planFlowScale(true, true, false, true, true, true, true, false, false);
    check(playback.nrFlow && !playback.baseFlow && !playback.copyBaseFromNr, "refined FG does not scale the unrefined work field");

    const auto sameSize = planFlowScale(true, true, true, true, true, true, true, false, true);
    check(sameSize.nrFlow && !sameSize.baseFlow && sameSize.copyBaseFromNr, "matching extents copy the NR field instead of scaling twice");

    const auto sr = planFlowScale(true, true, true, true, true, true, true, false, false);
    check(sr.nrFlow && sr.baseFlow && !sr.copyBaseFromNr, "SR at another size still scales the work field");

    const auto stockFg = planFlowScale(false, false, false, false, true, true, false, false, false);
    check(!stockFg.nrFlow && stockFg.baseFlow && !stockFg.copyBaseFromNr, "FG without refinement reads the work field");

    const auto dlaa = planFlowScale(false, false, false, false, true, true, true, true, true);
    check(!dlaa.nrFlow && dlaa.baseFlow && !dlaa.copyBaseFromNr, "work-size DLAA reads the work field");

    const auto idle = planFlowScale(false, false, false, false, false, false, false, false, false);
    check(!idle.nrFlow && !idle.baseFlow && !idle.copyBaseFromNr, "no consumer scales nothing");

    const auto unbound = planFlowScale(true, false, false, false, false, false, false, false, true);
    check(!unbound.nrFlow && !unbound.baseFlow && !unbound.copyBaseFromNr, "NR flow that no layer binds is not scaled");

    check(flowAdaptIsCopy(1920, 1080, 1920, 1080), "equal extents are a copy");
    check(flowAdaptIsCopy(2560, 1440, 2560, 1440), "1440p equal extents are a copy");
    check(!flowAdaptIsCopy(1920, 1080, 3840, 2160), "an upscale still runs the shader");
    check(!flowAdaptIsCopy(0, 1080, 0, 1080), "a zero extent is not a copy");

    std::printf("%s flow adapt policy\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
