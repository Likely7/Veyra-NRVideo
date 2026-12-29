#pragma once
#include <cstdint>

namespace veyra::gfx {
enum class GpuPriority : int { Normal=2, High=4, Realtime=5 };
enum class GpuPriorityState { Pending, Applied, Unavailable, Rejected };
enum class GpuPriorityHoldReason : unsigned {
    None=0,
    AutoPending=1,
    DwmComposition=2,
    WindowOccluded=3,
    GpuOverload=4,
    ScanoutWait=5
};
struct GpuPriorityStatus {
    GpuPriority requested=GpuPriority::High;
    int actual=-1;
    GpuPriorityState state=GpuPriorityState::Pending;
    uint32_t status=0;
    uint64_t revision=0;
    bool capped=false;          // effective class is below `requested` due to a cap
    bool computeCapped=false;   // below `requested` due to computeCap (AMD HIP compatibility)
    bool areaFgCapped=false;    // below `requested` while area frame generation runs
    bool coRunningCapped=false; // below `requested` due to compatibility cap (OBS / Douyin / GameSub)
    bool overloadCapped=false;  // automatic Realtime held at High by engine GpuOverloadGuard
    // "Auto" asked for this class (fullscreen Realtime). It is held at High until the
    // engine confirms the display is not reporting explicit DWM composition.
    bool automatic=false;
    bool autoHeld=false;        // automatic Realtime currently held at High by AutoRealtimeGate
    GpuPriorityHoldReason overloadReason=GpuPriorityHoldReason::None;
    GpuPriorityHoldReason autoHoldReason=GpuPriorityHoldReason::None;
};
// Own process only. Does not create a device, adjust CPU priority, elevate or
// change another process. Pending requests are retried once a GPU session exists.
void requestGpuPriority(GpuPriority,bool automatic=false);
void applyRequestedGpuPriority();
GpuPriorityStatus gpuPriorityStatus();
// Hard co-running cap (explicit obsCompat=="on", Douyin live companion). Applies to
// both automatic and manual requests; Realtime = no cap.
void setGpuPriorityCap(GpuPriority cap);
// Automatic-only compatibility cap (automatic OBS compatibility / GameSub). Ignored for manual priority
// so a manual Realtime selection is a hard user override. Realtime = no cap.
void setGpuPriorityAutoCap(GpuPriority cap);
// Highest class an in-process compute runtime survives here (AMD HIP self-test,
// AmdHipPreflight.h). Hard hardware cap: applies to both automatic and manual requests.
void setGpuPriorityComputeCap(GpuPriority cap);
// Hard cap at High while area frame generation runs. It keeps the card busy for 30 ms at a time; at
// Realtime the desktop composition waited for that (144 fps in a window: 103-129 of 144 on screen, wait
// P95 up to 60 ms; at High 139-142 and 14 ms).
void setGpuPriorityAreaFgCap(bool on);
// Automatic-only overload cap (engine GpuOverloadGuard). Ignored when automatic == false.
// Realtime = no cap.
void setGpuPriorityOverloadCap(GpuPriority cap,GpuPriorityHoldReason reason=GpuPriorityHoldReason::GpuOverload);
// Automatic fullscreen Realtime gate (AutoRealtimeGate). Ignored when automatic == false.
// false (the start) caps automatic Realtime at High.
void setGpuPriorityAutoRealtime(bool confirmed,GpuPriorityHoldReason reason=GpuPriorityHoldReason::AutoPending);
}
