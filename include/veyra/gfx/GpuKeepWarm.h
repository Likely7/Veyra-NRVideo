// SPDX-License-Identifier: GPL-3.0-only
// keeps the GPU busy while a settings change rebuilds the graph.
//
// A rebuild leaves the GPU almost idle for ~0.45 s (FSR SR/FG contexts, optical flow,
// NR binding are CPU work). Field logs on an RX 9070 XT then show every GPU stage ~1.5x
// slower (SR, flow, FG and NR alike) for about a second before they snap back, the
// signature of the driver dropping clocks during the idle gap and ramping them up again.
// While alive this object streams buffer copies on its own compute queue (never the
// drained direct queue the graph is rebuilt on) at roughly half duty cycle. AMD only.
#pragma once
#include <d3d12.h>
#include <wrl/client.h>
#include <atomic>
#include <thread>

namespace veyra::gfx {
class GpuKeepWarm {
public:
    // Starts immediately on AMD (vendor 0x1002); does nothing elsewhere, when
    // VEYRA_REBUILD_KEEPWARM=0 or when setup fails (=1 forces it on any vendor).
    GpuKeepWarm(ID3D12Device* device, uint32_t vendorId);
    ~GpuKeepWarm();
    GpuKeepWarm(const GpuKeepWarm&) = delete;
    GpuKeepWarm& operator=(const GpuKeepWarm&) = delete;
    // Stops and waits for the last copy. Safe to call more than once.
    void stop() noexcept;

private:
    void run() noexcept;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocators_[2];
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> lists_[2];
    Microsoft::WRL::ComPtr<ID3D12Resource> a_, b_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    HANDLE event_ = nullptr;
    std::atomic<bool> stop_{false};
    std::thread worker_;
    uint64_t submits_ = 0;
    double startedMs_ = 0;
};
}
