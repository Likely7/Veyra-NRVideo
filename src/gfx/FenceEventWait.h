#pragma once

#include <algorithm>
#include <chrono>
#include <d3d12.h>

namespace veyra::gfx::detail {

inline DWORD waitForFenceEvent(ID3D12Device* device, ID3D12Fence* fence,
                               HANDLE event, UINT64 target, DWORD timeoutMs)
{
    using namespace std::chrono;
    const auto deadline = steady_clock::now() + milliseconds(timeoutMs);
    for (;;) {
        // An auto-reset event can still be signaled by an earlier registration
        // on this timeline. Only the completed value authorizes resource reuse.
        const auto completed = fence->GetCompletedValue();
        if (completed == UINT64_MAX) return WAIT_FAILED;
        if (completed >= target) return WAIT_OBJECT_0;

        const auto remaining = ceil<milliseconds>(deadline - steady_clock::now());
        if (remaining <= milliseconds::zero()) return WAIT_TIMEOUT;
        const auto slice = static_cast<DWORD>(std::min(remaining, milliseconds(25)).count());
        const auto wait = WaitForSingleObject(event, slice);
        if (wait != WAIT_OBJECT_0 && wait != WAIT_TIMEOUT) return wait;
        if (wait == WAIT_TIMEOUT && FAILED(device->GetDeviceRemovedReason())) return WAIT_FAILED;
    }
}

} // namespace veyra::gfx::detail
