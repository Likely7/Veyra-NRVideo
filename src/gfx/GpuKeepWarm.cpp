// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/gfx/GpuKeepWarm.h"
#include "veyra/Log.h"
#include <chrono>
#include <format>
#include <string_view>

namespace veyra::gfx {
namespace {
constexpr UINT64 kBytes = 128ull << 20; // ~0.3 ms per copy at RX 9070 XT bandwidth
double nowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
}

GpuKeepWarm::GpuKeepWarm(ID3D12Device* device, uint32_t vendorId) {
    // AMD only: the clock drop was measured on an RX 9070 XT; other vendors keep their
    // VRAM headroom and behaviour. VEYRA_REBUILD_KEEPWARM=0 turns it off, =1 forces it.
    char env[4]{};
    const bool set = GetEnvironmentVariableA("VEYRA_REBUILD_KEEPWARM", env, sizeof(env)) != 0;
    if (!device || (set && std::string_view(env) == "0") || (!set && vendorId != 0x1002)) return;
    D3D12_COMMAND_QUEUE_DESC qd{}; qd.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = kBytes; rd.Height = 1;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    bool ok = SUCCEEDED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_))) &&
        SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&a_))) &&
        SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&b_))) &&
        SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_))) &&
        (event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr)) != nullptr;
    // One copy per list, in alternating submissions: buffers promote from COMMON to
    // COPY_SOURCE/COPY_DEST implicitly and decay back between ExecuteCommandLists, so
    // no resource is read and written inside one submission and no barrier is needed.
    for (int i = 0; ok && i < 2; ++i) {
        ok = SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE, IID_PPV_ARGS(&allocators_[i]))) &&
            SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, allocators_[i].Get(), nullptr, IID_PPV_ARGS(&lists_[i])));
        if (ok) {
            lists_[i]->CopyBufferRegion(i ? a_.Get() : b_.Get(), 0, i ? b_.Get() : a_.Get(), 0, kBytes);
            ok = SUCCEEDED(lists_[i]->Close());
        }
    }
    if (!ok) { log::warn("keep-warm", "setup failed; rebuild runs without GPU keep-warm"); queue_.Reset(); return; }
    queue_->SetName(L"Veyra keep-warm");
    startedMs_ = nowMs();
    worker_ = std::thread([this] { run(); });
}

void GpuKeepWarm::run() noexcept {
    while (!stop_.load(std::memory_order_relaxed)) {
        ID3D12CommandList* list[] = {lists_[submits_ & 1].Get()};
        queue_->ExecuteCommandLists(1, list);
        const uint64_t value = submits_ + 1;
        if (FAILED(queue_->Signal(fence_.Get(), value))) break;
        submits_ = value; // only signalled values: stop() waits for exactly these
        if (fence_->GetCompletedValue() < value) {
            if (FAILED(fence_->SetEventOnCompletion(value, event_))) break;
            if (WaitForSingleObject(event_, 1000) != WAIT_OBJECT_0) break; // stop() still waits
        }
        Sleep(1); // ~half duty: enough load to hold clocks, not a power virus
    }
}

void GpuKeepWarm::stop() noexcept {
    if (!worker_.joinable()) return;
    stop_ = true; worker_.join();
    // Never release buffers or lists the GPU may still be copying (the worker gives up
    // waiting after 1 s; a removed device completes the fence immediately).
    if (fence_->GetCompletedValue() < submits_ && SUCCEEDED(fence_->SetEventOnCompletion(submits_, event_)))
        WaitForSingleObject(event_, INFINITE);
    log::info("keep-warm", std::format("GPU kept busy during the rebuild for {:.0f} ms ({} copies of {} MiB)",
        nowMs() - startedMs_, submits_, kBytes >> 20));
}

GpuKeepWarm::~GpuKeepWarm() {
    stop();
    if (event_) CloseHandle(event_);
}
}
