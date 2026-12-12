#pragma once

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <memory>
#include <new>
#include <utility>

namespace veyra::gfx {

// Single submission thread. Both graph queues own their local textures in
// COMMON before and after transfer(). The copy lists run on those same queues
// so the next source write and the first consumer read are already ordered.
// A graph changing queues must drain its old queue before handing over.
class DualGpuTransfer final {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    // One deadline covers both adapters and all three slots, including error
    // cleanup. Don't spend a full timeout on each outstanding command list.
    static constexpr ULONGLONG retireBudgetMs = 2000;
    struct Leg {
        Ptr<ID3D12Resource> buffer, texture;
        Ptr<ID3D12CommandAllocator> allocator;
        Ptr<ID3D12GraphicsCommandList> list;
        Ptr<ID3D12Fence> fence;
        Ptr<ID3D12CommandQueue> queue;
        D3D12_COMMAND_LIST_TYPE type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        UINT64 ticket = 0;
        bool signalled = false;

        HRESULT retire(HANDLE event, ULONGLONG deadline) {
            if (!queue) return S_OK;
            // ExecuteCommandLists has no HRESULT. If its following Signal
            // failed, never assume the list/allocator can be released.
            if (!signalled) {
                const HRESULT hr = queue->Signal(fence.Get(), ticket);
                if (FAILED(hr)) return hr;
                signalled = true;
            }
            UINT64 completed = fence->GetCompletedValue();
            if (completed < ticket) {
                if (!deadline) return HRESULT_FROM_WIN32(ERROR_IO_PENDING);
                const auto now = GetTickCount64();
                if (now >= deadline) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
                const HRESULT hr = fence->SetEventOnCompletion(ticket, event);
                if (FAILED(hr)) return hr;
                if (WaitForSingleObject(event, static_cast<DWORD>(deadline - now)) != WAIT_OBJECT_0)
                    return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
                completed = fence->GetCompletedValue();
            }
            if (completed == UINT64_MAX) return DXGI_ERROR_DEVICE_REMOVED;
            if (completed < ticket) return E_FAIL;
            texture.Reset();
            queue.Reset();
            return S_OK;
        }

        HRESULT record(ID3D12Device* device, ID3D12CommandQueue* nextQueue,
                       ID3D12Resource* frame, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& fp,
                       bool producer) {
            const auto nextType = nextQueue->GetDesc().Type;
            if (!list || type != nextType) {
                list.Reset();
                allocator.Reset();
                type = nextType;
                HRESULT hr = device->CreateCommandAllocator(type, IID_PPV_ARGS(&allocator));
                if (FAILED(hr)) return hr;
                hr = device->CreateCommandList(0, type, allocator.Get(), nullptr, IID_PPV_ARGS(&list));
                if (FAILED(hr)) return hr;
            } else {
                HRESULT hr = allocator->Reset();
                if (FAILED(hr)) return hr;
                hr = list->Reset(allocator.Get(), nullptr);
                if (FAILED(hr)) return hr;
            }
            texture = frame;
            D3D12_TEXTURE_COPY_LOCATION image{}, linear{};
            image.pResource = frame;
            image.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            linear.pResource = buffer.Get();
            linear.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            linear.PlacedFootprint = fp;
            // Buffers are promoted from COMMON and decay on completion of
            // ExecuteCommandLists. Local UAV textures need explicit barriers.
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = frame;
            barrier.Transition.Subresource = 0;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
            barrier.Transition.StateAfter = producer ? D3D12_RESOURCE_STATE_COPY_SOURCE : D3D12_RESOURCE_STATE_COPY_DEST;
            list->ResourceBarrier(1, &barrier);
            list->CopyTextureRegion(producer ? &linear : &image, 0, 0, 0,
                                    producer ? &image : &linear, nullptr);
            barrier.Transition.StateBefore = barrier.Transition.StateAfter;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
            list->ResourceBarrier(1, &barrier);
            return list->Close();
        }
        HRESULT submit(ID3D12CommandQueue* q) {
            queue = q;
            ++ticket;
            ID3D12CommandList* commands[] = {list.Get()};
            q->ExecuteCommandLists(1, commands);
            const HRESULT hr = q->Signal(fence.Get(), ticket);
            signalled = SUCCEEDED(hr);
            return hr;
        }
    };
    struct Slot {
        Leg source, destination;
        Ptr<ID3D12Fence> ready;
    };
    struct State {
        Ptr<ID3D12Device> src, dst;
        Ptr<ID3D12Heap> local, remote;
        std::array<Slot,3> slots;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        HANDLE event = nullptr;
        size_t next = 0;
        bool staged = false;
        ULONGLONG deadline = 0;
        std::unique_ptr<State> deferred;
        bool retire(ULONGLONG deadline) {
            for (auto& slot : slots) {
                // A lost adapter has no live submissions. Its peer may still
                // be executing. Never synthesize completion on a shared fence.
                if ((SUCCEEDED(src->GetDeviceRemovedReason()) && FAILED(slot.source.retire(event, deadline))) ||
                    (SUCCEEDED(dst->GetDeviceRemovedReason()) && FAILED(slot.destination.retire(event, deadline))))
                    return false;
            }
            return true;
        }
        ~State() { if (event) CloseHandle(event); }
    };
    std::unique_ptr<State> state_;
    HRESULT error_ = E_UNEXPECTED;
    // Only a queue timeout or an unacknowledged submission reaches this
    // quarantine. A later initialization polls for completion/device removal
    // before allocating another ring. No lock on the successful frame path.
    inline static SRWLOCK deferredLock_ = SRWLOCK_INIT;
    inline static std::unique_ptr<State> deferred_;
    static bool reclaim() {
        AcquireSRWLockExclusive(&deferredLock_);
        while (deferred_ && deferred_->retire(0)) {
            auto finished = std::move(deferred_);
            deferred_ = std::move(finished->deferred);
        }
        const bool ready = !deferred_;
        ReleaseSRWLockExclusive(&deferredLock_);
        return ready;
    }

    template<class T> static HRESULT share(ID3D12Device* src, ID3D12Device* dst, T* resource, Ptr<T>& opened) {
        HANDLE handle = nullptr;
        HRESULT hr = src->CreateSharedHandle(resource, nullptr, GENERIC_ALL, nullptr, &handle);
        if (FAILED(hr)) return hr;
        hr = dst->OpenSharedHandle(handle, IID_PPV_ARGS(&opened));
        CloseHandle(handle);
        return hr;
    }
    static HRESULT create(State& s, ID3D12Device* src, ID3D12Device* dst, UINT w, UINT h, DXGI_FORMAT format) {
        if (!src || !dst || !w || !h || w > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
            h > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
            (format != DXGI_FORMAT_R8G8B8A8_UNORM && format != DXGI_FORMAT_R10G10B10A2_UNORM))
            return E_INVALIDARG;
        const auto a = src->GetAdapterLuid(), b = dst->GetAdapterLuid();
        if (a.LowPart == b.LowPart && a.HighPart == b.HighPart) return E_INVALIDARG;
        s.src = src;
        s.dst = dst;
        s.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!s.event) return HRESULT_FROM_WIN32(GetLastError());
        D3D12_RESOURCE_DESC image{};
        image.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        image.Width = w;
        image.Height = h;
        image.DepthOrArraySize = image.MipLevels = 1;
        image.SampleDesc.Count = 1;
        image.Format = format;
        UINT64 bytes = 0;
        src->GetCopyableFootprints(&image, 0, 1, 0, &s.layout, nullptr, nullptr, &bytes);
        if (!bytes || bytes == UINT64_MAX || s.layout.Footprint.RowPitch < w * 4u) return E_INVALIDARG;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = UINT64(s.layout.Footprint.RowPitch) * h;
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        buffer.Flags = D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER;
        constexpr UINT64 align = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        const UINT64 stride = (buffer.Width + align - 1) & ~(align - 1);
        D3D12_HEAP_DESC heap{};
        heap.SizeInBytes = stride * s.slots.size();
        heap.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.Properties.CreationNodeMask = heap.Properties.VisibleNodeMask = 1;
        heap.Flags = D3D12_HEAP_FLAG_SHARED | D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER;
        HRESULT hr = src->CreateHeap(&heap, IID_PPV_ARGS(&s.local));
        if (FAILED(hr)) return hr;
        hr = share(src, dst, s.local.Get(), s.remote);
        if (FAILED(hr)) return hr;
        UINT64 offset = 0;
        for (auto& slot : s.slots) {
            hr = src->CreatePlacedResource(s.local.Get(), offset, &buffer, D3D12_RESOURCE_STATE_COMMON,
                                            nullptr, IID_PPV_ARGS(&slot.source.buffer));
            if (FAILED(hr)) return hr;
            hr = dst->CreatePlacedResource(s.remote.Get(), offset, &buffer, D3D12_RESOURCE_STATE_COMMON,
                                            nullptr, IID_PPV_ARGS(&slot.destination.buffer));
            if (FAILED(hr)) return hr;
            hr = src->CreateFence(0, D3D12_FENCE_FLAG_SHARED | D3D12_FENCE_FLAG_SHARED_CROSS_ADAPTER,
                                  IID_PPV_ARGS(&slot.source.fence));
            if (FAILED(hr)) return hr;
            hr = share(src, dst, slot.source.fence.Get(), slot.ready);
            if (FAILED(hr)) return hr;
            hr = dst->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&slot.destination.fence));
            if (FAILED(hr)) return hr;
            offset += stride;
        }
        return S_OK;
    }
    static bool matches(ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Resource* texture,
                        const D3D12_SUBRESOURCE_FOOTPRINT& fp) {
        if (!queue || !texture) return false;
        const auto type = queue->GetDesc().Type;
        if (type != D3D12_COMMAND_LIST_TYPE_DIRECT && type != D3D12_COMMAND_LIST_TYPE_COMPUTE) return false;
        const auto d = texture->GetDesc();
        Ptr<ID3D12Device> owner, submitter;
        return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.Width == fp.Width &&
               d.Height == fp.Height && d.SampleDesc.Count == 1 && d.DepthOrArraySize == 1 &&
               d.MipLevels == 1 && d.Format == fp.Format &&
               SUCCEEDED(texture->GetDevice(IID_PPV_ARGS(&owner))) && owner.Get() == device &&
               SUCCEEDED(queue->GetDevice(IID_PPV_ARGS(&submitter))) && submitter.Get() == device;
    }
    void drain(ULONGLONG deadline = GetTickCount64() + retireBudgetMs) {
        if (!state_) return;
        if (!state_->retire(deadline)) {
            AcquireSRWLockExclusive(&deferredLock_);
            state_->deferred = std::move(deferred_);
            deferred_ = std::move(state_);
            ReleaseSRWLockExclusive(&deferredLock_);
            return;
        }
        state_.reset();
    }
public:
    ~DualGpuTransfer() { drain(); }
    HRESULT error() const noexcept { return error_; }
    bool initialize(ID3D12Device* src, ID3D12Device* dst, UINT width, UINT height, DXGI_FORMAT format) {
        drain();
        if (!reclaim()) {
            error_ = HRESULT_FROM_WIN32(ERROR_BUSY);
            return false;
        }
        state_.reset(new (std::nothrow) State{});
        error_ = state_ ? create(*state_, src, dst, width, height, format) : E_OUTOFMEMORY;
        if (FAILED(error_)) state_.reset();
        return SUCCEEDED(error_);
    }
    // Only the source queue is submitted here. Its linear slot can fill
    // while the previous VFG batch still owns both consumer input textures.
    bool stageSource(ID3D12CommandQueue* srcQueue, ID3D12Resource* srcTexture) {
        if (!state_) return false;
        auto& s = *state_;
        if (s.staged) {
            error_ = HRESULT_FROM_WIN32(ERROR_BUSY);
            return false;
        }
        if (!matches(s.src.Get(), srcQueue, srcTexture, s.layout.Footprint)) {
            error_ = E_INVALIDARG;
            return false;
        }
        auto& slot = s.slots[s.next];
        const auto deadline = s.deadline = GetTickCount64() + retireBudgetMs;
        // Only block if this three-deep ring actually wraps onto live work.
        // Never release either texture while its command list is in flight.
        if (FAILED(error_ = s.src->GetDeviceRemovedReason()) ||
            FAILED(error_ = s.dst->GetDeviceRemovedReason()) ||
            FAILED(error_ = slot.destination.retire(s.event, deadline)) ||
            FAILED(error_ = slot.source.retire(s.event, deadline)) ||
            FAILED(error_ = slot.source.record(s.src.Get(), srcQueue, srcTexture, s.layout, true)) ||
            FAILED(error_ = slot.source.submit(srcQueue))) {
            drain(error_ == HRESULT_FROM_WIN32(ERROR_TIMEOUT) ? 0 : deadline);
            return false;
        }
        s.staged = true;
        return true;
    }
    // Cancellation suppresses the destination copy. The source list, fence
    // and texture stay in their slot until normal wraparound or shutdown.
    void cancelSource() noexcept {
        if (!state_ || !state_->staged) return;
        state_->staged = false;
        state_->next = (state_->next + 1) % state_->slots.size();
    }
    bool finishDestination(ID3D12CommandQueue* dstQueue, ID3D12Resource* dstTexture) {
        if (!state_) return false;
        auto& s = *state_;
        if (!s.staged) {
            error_ = E_UNEXPECTED;
            return false;
        }
        if (!matches(s.dst.Get(), dstQueue, dstTexture, s.layout.Footprint)) {
            cancelSource();
            error_ = E_INVALIDARG;
            return false;
        }
        auto& slot = s.slots[s.next];
        if (FAILED(error_ = s.src->GetDeviceRemovedReason()) ||
            FAILED(error_ = s.dst->GetDeviceRemovedReason()) ||
            FAILED(error_ = slot.destination.record(s.dst.Get(), dstQueue, dstTexture, s.layout, false)) ||
            FAILED(error_ = dstQueue->Wait(slot.ready.Get(), slot.source.ticket)) ||
            FAILED(error_ = slot.destination.submit(dstQueue))) {
            drain(error_ == HRESULT_FROM_WIN32(ERROR_TIMEOUT) ? 0 : s.deadline);
            return false;
        }
        s.staged = false;
        s.next = (s.next + 1) % s.slots.size();
        return true;
    }
    bool transfer(ID3D12CommandQueue* srcQueue, ID3D12Resource* srcTexture,
                  ID3D12CommandQueue* dstQueue, ID3D12Resource* dstTexture) {
        if (!state_) return false;
        // Preserve all-or-nothing argument validation for single-call users.
        if (!matches(state_->dst.Get(), dstQueue, dstTexture, state_->layout.Footprint)) {
            error_ = E_INVALIDARG;
            return false;
        }
        return stageSource(srcQueue, srcTexture) && finishDestination(dstQueue, dstTexture);
    }
};

} // namespace veyra::gfx
