// Wrap rules of the enhancement hotkeys (src/ui/bridge/HotkeyCycle.h). No Qt, no GPU.
#include "../../src/ui/bridge/HotkeyCycle.h"
#include <cstdio>

namespace {
int assertions = 0, failures = 0;
void check(bool ok, const char* label) {
    ++assertions;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
    if (!ok) ++failures;
}
}

int main() {
    using veyra::ui::hotkey::cycleTarget;
    using veyra::ui::hotkey::nextMultiplier;
    const std::vector<int> vfg{2, 3, 4, 5, 6, 7, 8}, xess{2, 3, 4}, fsr{2}, dlssAda{2, 3, 4}, none{};
    check(nextMultiplier(vfg, 2) == 3 && nextMultiplier(vfg, 7) == 8, "VFG steps up one multiplier at a time");
    check(nextMultiplier(vfg, 8) == 2, "VFG 8X wraps to 2X");
    check(nextMultiplier(xess, 4) == 2, "XeSS 4X wraps to 2X");
    bool xessNeverAbove4 = true;
    for (int m = 0; m <= 8; ++m) xessNeverAbove4 &= nextMultiplier(xess, m) <= 4;
    check(xessNeverAbove4, "XeSS cycle never offers more than 4X");
    check(nextMultiplier(fsr, 2) == 2, "single-choice backend stays at its only multiplier");
    check(nextMultiplier(dlssAda, 6) == 2, "a stored multiplier above the backend limit wraps to the first choice");
    check(nextMultiplier(vfg, 1) == 2 && nextMultiplier(vfg, 0) == 2, "from 1X (off) the first choice is next");
    check(nextMultiplier(none, 2) == 0, "no choices gives 0");

    check(cycleTarget(4, 3, 1) == 0, "next from the last preset wraps to the first");
    check(cycleTarget(4, 0, -1) == 3, "previous from the first preset wraps to the last");
    check(cycleTarget(4, 1, 1) == 2 && cycleTarget(4, 2, -1) == 1, "middle presets step by one");
    check(cycleTarget(4, -1, 1) == 0, "no anchor: next starts at the first preset");
    check(cycleTarget(4, -1, -1) == 3, "no anchor: previous starts at the last preset");
    check(cycleTarget(4, 9, 1) == 0, "an anchor outside the list is treated as none");
    check(cycleTarget(1, 0, 1) == 0 && cycleTarget(1, 0, -1) == 0, "a single preset cycles to itself");
    check(cycleTarget(0, -1, 1) == -1, "an empty list has no target");
    check(cycleTarget(4, 1, 0) == -1, "a zero step has no target");
    std::printf("%s hotkey cycle assertions=%d failures=%d\n", failures ? "FAIL" : "PASS", assertions, failures);
    return failures ? 1 : 0;
}
