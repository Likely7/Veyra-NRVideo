#include "veyra/engine/EnhancementSettings.h"
#include <cstdio>

// Policy for the Ada VFG .low latch (#454). EngineController calls these
// functions. The UI rollback of vfgAutoRegulate and the QML switch are separate.
using namespace veyra::engine;

namespace {
int failures = 0;
void check(bool ok, const char* why) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", why);
    if (!ok) ++failures;
}
EnhancementSettings vfg(uint32_t quality, uint32_t multiplier, bool autoRegulate) {
    EnhancementSettings s;
    s.frameGenerationBackend = FrameGenerationBackend::Vfg;
    s.vfgQuality = quality;
    s.multiplier = multiplier;
    s.vfgAutoRegulate = autoRegulate;
    s.revision = 1;
    return s;
}
}

int main() {
    {
        auto s = vfg(2, 2, true);
        check(vfgRequestUsesMediumModel(s, true), "live 2X High+auto would load the medium fallback");
        check(applyVfgAdaLowLatch(s, true), "live 2X High+auto is adjusted");
        check(s.vfgQuality == 2 && !s.vfgAutoRegulate, "explicit High stays High and auto-regulate turns off");
        check(!applyVfgAdaLowLatch(s, true), "High without auto-regulate is not latched again");
    }
    {
        auto s = vfg(2, 2, true);
        check(!vfgRequestUsesMediumModel(s, false), "file playback High+auto does not load the medium model");
        check(!applyVfgAdaLowLatch(s, false) && s.vfgQuality == 2 && s.vfgAutoRegulate, "file playback High stays High with auto-regulate");
    }
    {
        auto s = vfg(2, 4, true);
        check(!applyVfgAdaLowLatch(s, true) && s.vfgQuality == 2 && s.vfgAutoRegulate, "4X High+auto does not load the 2X medium fallback");
        s = vfg(2, 8, true);
        check(!applyVfgAdaLowLatch(s, true) && s.vfgQuality == 2 && s.vfgAutoRegulate, "8X High+auto is not treated as medium");
    }
    {
        auto s = vfg(2, 2, false);
        check(!applyVfgAdaLowLatch(s, true) && s.vfgQuality == 2, "High alone is not a medium request");
    }
    {
        auto s = vfg(1, 2, true);
        check(applyVfgAdaLowLatch(s, false), "Medium is adjusted even for a file");
        check(s.vfgQuality == 0 && !s.vfgAutoRegulate, "Medium still drops to Low and clears auto-regulate");
        check(!applyVfgAdaLowLatch(s, true), "Low is not latched again");
    }
    {
        auto s = vfg(3, 2, false);
        check(applyVfgAdaLowLatch(s, false) && s.vfgQuality == 0, "High+Medium drops to Low");
        s = vfg(5, 4, true);
        check(applyVfgAdaLowLatch(s, true) && s.vfgQuality == 0 && !s.vfgAutoRegulate, "Medium+Low drops to Low");
    }
    {
        auto s = vfg(4, 2, true);
        check(!applyVfgAdaLowLatch(s, true) && s.vfgQuality == 4 && s.vfgAutoRegulate, "High+Low does not load the medium model");
    }
    {
        auto s = vfg(0, 2, true);
        check(!applyVfgAdaLowLatch(s, true) && s.vfgAutoRegulate, "already-Low leaves auto-regulate for the UI switch to clear");
    }
    {
        auto s = vfg(1, 2, false);
        s.frameGenerationBackend = FrameGenerationBackend::Dlss;
        check(!applyVfgAdaLowLatch(s, true) && s.vfgQuality == 1, "non-VFG backends are left alone");
    }
    std::printf("VFG Ada latch %s\n", failures ? "FAILED" : "OK");
    return failures ? 1 : 0;
}
