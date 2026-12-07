// SPDX-License-Identifier: GPL-3.0-only
// Placeholder for veyra_vfg_overlap_tests. The VFG capture overlap it tested
// (include/veyra/pipeline/VfgOverlap.h) was reverted in 99d7d70b (PR #72), but
// .github/workflows/windows-build.yml still builds and runs this target by
// name. Keeping the name lets that workflow reach the remaining unit tests.
// Delete this file and its CMake lines once the workflow drops the name.
#include <cstdio>

int main() {
    std::printf("veyra_vfg_overlap_tests: VFG capture overlap was removed; nothing to test\n");
    return 0;
}
