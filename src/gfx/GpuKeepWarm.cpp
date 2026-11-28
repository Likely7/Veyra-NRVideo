// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/gfx/GpuKeepWarm.h"
#include "veyra/Log.h"
#include <chrono>
#include <cstdlib>
#include <format>
#include <string_view>

namespace veyra::gfx {
namespace {
constexpr UINT64 kBytes = 256ull << 20; // ~0.5 ms per copy at RX 9070 XT bandwidth
double nowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
}

GpuKeepWarm::GpuKeepWarm(ID3D12Device* device) {
    char env[4]{};
    if (!device || (GetEnvironmentVariableA("VEYRA_REBUILD_KEEPWARM", env, sizeof(env)) && std::string_view(env) == "0")) return;
    D3D12_COMMAND_QUEUE_DESC qd{}; qd.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = kBytes; rd.Height = 1;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_))) ||
        FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE, IID_PPV_ARGS(&allocator_))) ||
        FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_))) ||
        FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&a_))) ||
        FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&b_))) ||
        FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_))) ||
        !(event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr))) {
        log::warn("keep-warm", "setup failed; rebuild runs without GPU keep-warm");
        queue_.Reset(); return;
    }
    queue_->SetName(L"Veyra keep-warm");
    // Buffers in COMMON promote to COPY_SOURCE/COPY_DEST implicitly and decay back after
    // each ExecuteCommandLists, so the list needs no barriers and can be replayed.
    list_->CopyBufferRegion(b_.Get(), 0, a_.Get(), 0, kBytes);
    list_->CopyBufferRegion(a_.Get(), 0, b_.Get(), 0, kBytes);
    if (FAILED(list_->Close())) { queue_.Reset(); return; }
    startedMs_ = nowMs();
    worker_ = std::thread([this] { run(); });
}

void GpuKeepWarm::run() noexcept {
    ID3D12CommandList* lists[] = {list_.Get()};
    while (!stop_.load(std::memory_order_relaxed)) {
        queue_->ExecuteCommandLists(1, lists);
        const uint64_t value = ++submits_;
        if (FAILED(queue_->Signal(fence_.Get(), value))) break;
        if (fence_->GetCompletedValue() < value) {
            if (FAILED(fence_->SetEventOnCompletion(value, event_))) break;
            if (WaitForSingleObject(event_, 1000) != WAIT_OBJECT_0) break;
        }
        Sleep(1); // ~half duty: enough load to hold clocks, not a power virus
    }
}

void GpuKeepWarm::stop() noexcept {
    if (!worker_.joinable()) return;
    stop_ = true; worker_.join();
    log::info("keep-warm", std::format("GPU kept busy during the rebuild for {:.0f} ms ({} copy batches of {} MiB)",
        nowMs() - startedMs_, submits_, 2 * (kBytes >> 20)));
}

GpuKeepWarm::~GpuKeepWarm() {
    stop();
    if (event_) CloseHandle(event_);
}
}
