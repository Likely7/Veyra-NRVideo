// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <chrono>

namespace veyra::engine {
enum class PreviewGpuCompletionResult { Ready, TimedOut, DeviceLost, Cancelled };

// Wait only for work already submitted. The caller owns the queue and decides
// how to wait for a cancel without submitting another frame.
template <typename Now, typename Cancelled, typename DeviceAlive, typename FenceReady, typename WaitUntil>
PreviewGpuCompletionResult waitForPreviewGpuCompletion(
    std::chrono::steady_clock::time_point deadline, Now now, Cancelled cancelled,
    DeviceAlive deviceAlive, FenceReady fenceReady, WaitUntil waitUntil) {
    constexpr auto pollInterval = std::chrono::milliseconds(25);
    while (!cancelled()) {
        if (!deviceAlive()) return PreviewGpuCompletionResult::DeviceLost;
        if (fenceReady()) return PreviewGpuCompletionResult::Ready;
        const auto current = now();
        if (current >= deadline) return PreviewGpuCompletionResult::TimedOut;
        waitUntil(std::min(deadline, current + pollInterval));
    }
    return PreviewGpuCompletionResult::Cancelled;
}
}
