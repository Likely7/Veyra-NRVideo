#pragma once
#include <cstdint>

namespace veyra::gfx {
enum class GpuPriority : int { Normal=2, High=4, Realtime=5 };
enum class GpuPriorityState { Pending, Applied, Unavailable, Rejected };
struct GpuPriorityStatus {
    GpuPriority requested=GpuPriority::High;
    int actual=-1;
    GpuPriorityState state=GpuPriorityState::Pending;
    uint32_t status=0;
    uint64_t revision=0;
    bool capped=false;   // the effective class is below `requested` (setGpuPriorityCap)
    bool overloadCapped=false; // the engine's overload guard holds a manual Realtime at High
    // "Auto" asked for this class (fullscreen Realtime). It is held at High until the
    // engine confirms the display shows Veyra without DWM composition (D1, 2.2.3 plan).
    bool automatic=false;
    bool autoHeld=false;       // automatic Realtime currently held at High for that reason
};
// Own process only. Does not create a device, adjust CPU priority, elevate or
// change another process. Pending requests are retried once a GPU session exists.
void requestGpuPriority(GpuPriority,bool automatic=false);
void applyRequestedGpuPriority();
GpuPriorityStatus gpuPriorityStatus();
// Highest class to use while another program shares the GPU (Realtime = no cap). The
// class applied is the lower of the request and the cap; `requested` keeps the request.
void setGpuPriorityCap(GpuPriority cap);
// Highest class an in-process compute runtime survives here (AMD HIP self-test,
// AmdHipPreflight.h). Independent of the cap above; the lowest of the three applies.
void setGpuPriorityComputeCap(GpuPriority cap);
// Highest class while the GPU is overloaded (engine GpuOverloadGuard, 2.2.3
// stabilisation P0-1): Realtime = no cap. Independent of the two caps above.
void setGpuPriorityOverloadCap(GpuPriority cap);
// D1 (2.2.3 plan, issue #437): an automatic Realtime request is held at High until the
// engine confirms the display is not reporting DWM composition (AutoRealtimeGate); under
// composition Realtime held Present -> scanout at P95 28 ms against 12 ms at High.
// false (the start) caps it at High.
void setGpuPriorityAutoRealtime(bool confirmed);
}
