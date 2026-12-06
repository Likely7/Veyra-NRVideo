#pragma once

// GpuPassUtils - GPU helper facilities shared by the EnhanceGraph product
// library and the probes (R3.2). Moved verbatim from tools/player_probe
// main.cpp; the DescriptorStager's staging-heap SRV path encodes a proven
// driver workaround (RTX 5070 / 616.56: direct CreateShaderResourceView into
// a shader-visible heap corrupts flip-model Present; staged copies are safe).
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdint>
#include <format>
#include <initializer_list>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"
#include "veyra/pipeline/BarrierPolicy.h"

namespace veyra::pipeline {

template <typename T>
using ComPtr = Microsoft::WRL::ComPtr<T>;

inline ComPtr<ID3D12Resource> makeTexture(ID3D12Device* device, uint32_t w, uint32_t h,
                                          DXGI_FORMAT fmt, bool uav)
{
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w; td.Height = h; td.DepthOrArraySize = 1; td.MipLevels = 1;
    td.Format = fmt; td.SampleDesc.Count = 1;
    td.Flags = uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
    ComPtr<ID3D12Resource> r;
    const HRESULT hr = device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td,
        D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&r));
    if (FAILED(hr)) {
        veyra::log::error("gfx-util", std::format("texture alloc failed {}x{} hr=0x{:X}",
            w, h, static_cast<unsigned>(hr)));
        return nullptr;
    }
    return r;
}

inline ComPtr<ID3D12Resource> makeUploadBuffer(ID3D12Device* device, uint64_t size)
{
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = size; bd.Height = 1; bd.DepthOrArraySize = 1;
    bd.MipLevels = 1; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> r;
    const HRESULT hr = device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&r));
    if (FAILED(hr)) {
        veyra::log::error("gfx-util", std::format("upload buffer alloc failed size={} hr=0x{:X}",
            static_cast<uint64_t>(size), static_cast<unsigned>(hr)));
        return nullptr;
    }
    return r;
}

// Tracks the current D3D12 state of graph-owned resources and emits only the
// transitions that are actually needed. Supports zero-allocation barrier batching.
class StateTracker {
public:
    void set(ID3D12Resource* r, D3D12_RESOURCE_STATES s) { states_[r] = s; }
    D3D12_RESOURCE_STATES get(ID3D12Resource* r) const {
        const auto it = states_.find(r);
        return it != states_.end() ? it->second : D3D12_RESOURCE_STATE_COMMON;
    }
    void queueTransition(ID3D12GraphicsCommandList* list, ID3D12Resource* r,
                         D3D12_RESOURCE_STATES to) {
        const D3D12_RESOURCE_STATES from = get(r);
        if (from == to) return;
        if (pendingCount_ == kMaxBatch) flushBarriers(list);
        auto& b = pending_[pendingCount_++];
        b = {};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = r;
        b.Transition.StateBefore = from;
        b.Transition.StateAfter = to;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        set(r, to);
    }
    void queueUavBarrier(ID3D12GraphicsCommandList* list, ID3D12Resource* r) {
        if (pendingCount_ == kMaxBatch) flushBarriers(list);
        auto& b = pending_[pendingCount_++];
        b = {};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        b.UAV.pResource = r;
    }
    // Prepares a resource for a UAV dispatch: transitions to UAV if needed,
    // or emits a UAV barrier if it is already in UAV from an earlier pass.
    void queueUavAccess(ID3D12GraphicsCommandList* list, ID3D12Resource* r) {
        if (get(r) == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) queueUavBarrier(list, r);
        else queueTransition(list, r, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
    void flushBarriers(ID3D12GraphicsCommandList* list) {
        if (pendingCount_ == 0) return;
        list->ResourceBarrier(pendingCount_, pending_);
        pendingCount_ = 0;
    }
    void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* r,
                    D3D12_RESOURCE_STATES to) {
        if (pendingCount_ > 0) flushBarriers(list);
        const D3D12_RESOURCE_STATES from = get(r);
        if (from == to) return;
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = r;
        b.Transition.StateBefore = from;
        b.Transition.StateAfter = to;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        list->ResourceBarrier(1, &b);
        set(r, to);
    }
    // One ResourceBarrier call for several resources. Direct3D applies every
    // barrier in the call together, so the same resource must not appear twice.
    // Callers only group transitions that were already adjacent, so the GPU
    // still sees them before the next draw, dispatch, or copy.
    void transitionGroup(ID3D12GraphicsCommandList* list,
                         std::initializer_list<std::pair<ID3D12Resource*, D3D12_RESOURCE_STATES>> items) {
        D3D12_RESOURCE_BARRIER barriers[12]{};
        UINT count = 0;
        auto flush = [&]() {
            if (!count) return;
            list->ResourceBarrier(count, barriers);
            count = 0;
        };
        for (const auto& item : items) {
            const D3D12_RESOURCE_STATES from = get(item.first);
            if (from == item.second) continue;
            for (UINT i = 0; i < count; ++i) {
                if (barriers[i].Transition.pResource == item.first) {
                    flush();
                    break;
                }
            }
            if (count == 12) flush();
            D3D12_RESOURCE_BARRIER& barrier = barriers[count++];
            barrier = {};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = item.first;
            barrier.Transition.StateBefore = from;
            barrier.Transition.StateAfter = item.second;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            set(item.first, item.second);
        }
        flush();
    }
    void uavBarrier(ID3D12GraphicsCommandList* list, ID3D12Resource* r) {
        if (pendingCount_ > 0) flushBarriers(list);
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        b.UAV.pResource = r;
        list->ResourceBarrier(1, &b);
    }
    // The UAV writes are already ordered when the tracked state is UAV and
    // `to` leaves it. Otherwise both barriers are recorded, matching a
    // separate uavBarrier plus transition.
    void transitionFromUav(ID3D12GraphicsCommandList* list, ID3D12Resource* r,
                           D3D12_RESOURCE_STATES to) {
        if (uavWriteOrderedByTransition(static_cast<uint32_t>(get(r)), static_cast<uint32_t>(to))) {
            transition(list, r, to);
            return;
        }
        uavBarrier(list, r);
        transition(list, r, to);
    }

private:
    static constexpr UINT kMaxBatch = 32;
    D3D12_RESOURCE_BARRIER pending_[kMaxBatch]{};
    UINT pendingCount_ = 0;
    std::unordered_map<ID3D12Resource*, D3D12_RESOURCE_STATES> states_;
};

inline bool loadShaderBytes(const char* name, std::vector<uint8_t>& bytes)
{
    const auto path = runtime::shaderDirectory() / name;
    const HANDLE opened = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (opened == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        bytes.clear();
        veyra::log::error("gfx-util", std::format("cannot open shader {} (Win32 {})", runtime::pathUtf8(path), error));
        return false;
    }
    const std::unique_ptr<void, decltype(&CloseHandle)> file(opened, CloseHandle);
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(file.get(), &length) || length.QuadPart <= 0 || length.QuadPart > MAXDWORD) {
        bytes.clear();
        veyra::log::error("gfx-util", std::format("invalid length for shader {}", name));
        return false;
    }
    const auto size = static_cast<DWORD>(length.QuadPart);
    bytes.resize(size);
    DWORD read = 0;
    const bool complete = ReadFile(file.get(), bytes.data(), size, &read, nullptr) && read == size;
    if (!complete) {
        bytes.clear();
        veyra::log::error("gfx-util", std::format("short read for shader {} ({}/{})", name, read, size));
    }
    return complete;
}

// Compute pass helper (8 constants + SRV table + UAV table; single heap).
struct ComputePass {
    ComPtr<ID3D12RootSignature> rootSig;
    ComPtr<ID3D12PipelineState> pso;
    ComPtr<ID3D12DescriptorHeap> heap;
    UINT increment = 0, constantCount = 8, heapBase = 0;
    bool hasExtraSrv = false;

    bool loadShader(const char* name, std::vector<uint8_t>& bytes) const
    {
        return loadShaderBytes(name, bytes);
    }

    // extraSrvCount adds a second SRV table at a fixed register base (8): the
    // colour-grade tables. Passes that do not use it keep the original
    // three-parameter root signature. clampSamplers adds static samplers s0
    // (point) and s1 (bilinear), both clamp-addressed (anti-aliasing passes).
    bool create(ID3D12Device* device, const std::vector<uint8_t>& cs, UINT heapSlots,
                UINT srvCount = 3, UINT uavCount = 1, UINT constants = 8, UINT extraSrvCount = 0,
                bool clampSamplers = false)
    {
        if(constants==0||constants>60)return false;
        constantCount=constants;
        heapBase=0;
        hasExtraSrv=extraSrvCount>0;
        D3D12_DESCRIPTOR_RANGE1 srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = srvCount;
        srvRange.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
        D3D12_DESCRIPTOR_RANGE1 uavRange{};
        uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
        uavRange.NumDescriptors = uavCount;
        uavRange.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
        D3D12_ROOT_PARAMETER1 rp[4]{};   // 4th slot is the optional extra SRV table
        rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        rp[0].Constants.ShaderRegister = 0;
        rp[0].Constants.Num32BitValues = constantCount;
        rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        rp[1].DescriptorTable.NumDescriptorRanges = 1;
        rp[1].DescriptorTable.pDescriptorRanges = &srvRange;
        rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        rp[2].DescriptorTable.NumDescriptorRanges = 1;
        rp[2].DescriptorTable.pDescriptorRanges = &uavRange;
        D3D12_DESCRIPTOR_RANGE1 extraRange{};
        if(hasExtraSrv){
            extraRange.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            extraRange.NumDescriptors=extraSrvCount;
            extraRange.BaseShaderRegister=8;
            extraRange.Flags=D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
            rp[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            rp[3].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
            rp[3].DescriptorTable.NumDescriptorRanges=1;
            rp[3].DescriptorTable.pDescriptorRanges=&extraRange;
        }
        D3D12_STATIC_SAMPLER_DESC samplers[2]{};
        for(UINT i=0;i<2;++i){
            samplers[i].Filter=i?D3D12_FILTER_MIN_MAG_MIP_LINEAR:D3D12_FILTER_MIN_MAG_MIP_POINT;
            samplers[i].AddressU=samplers[i].AddressV=samplers[i].AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samplers[i].ComparisonFunc=D3D12_COMPARISON_FUNC_NEVER;
            samplers[i].MaxLOD=D3D12_FLOAT32_MAX;
            samplers[i].ShaderRegister=i;
            samplers[i].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        }
        D3D12_VERSIONED_ROOT_SIGNATURE_DESC rd{};
        rd.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        rd.Desc_1_1.NumParameters = hasExtraSrv?4:3;
        rd.Desc_1_1.pParameters = rp;
        if(clampSamplers){rd.Desc_1_1.NumStaticSamplers=2;rd.Desc_1_1.pStaticSamplers=samplers;}
        ComPtr<ID3DBlob> sig, err;
        const HRESULT serializeHr=D3D12SerializeVersionedRootSignature(&rd, &sig, &err);
        if (FAILED(serializeHr)) {
            veyra::log::error("gfx-util",std::format("root signature serialize failed hr=0x{:08X} msg={}",unsigned(serializeHr),
                err?std::string(static_cast<const char*>(err->GetBufferPointer()),err->GetBufferSize()):std::string()));
            return false;
        }
        if (FAILED(device->CreateRootSignature(0, sig->GetBufferPointer(),
                sig->GetBufferSize(), IID_PPV_ARGS(&rootSig)))) { veyra::log::error("gfx-util","CreateRootSignature failed"); return false; }
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = rootSig.Get();
        pd.CS.pShaderBytecode = cs.data();
        pd.CS.BytecodeLength = cs.size();
        if (FAILED(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&pso)))) { veyra::log::error("gfx-util",std::format("CreateComputePipelineState failed constants={} extra={}",constantCount,extraSrvCount)); return false; }
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = heapSlots;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)))) return false;
        increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        return true;
    }

    // `bindHeap` is false only when this command list already has `heap` bound
    // and nothing since then has called SetDescriptorHeaps. A repeated bind of
    // the same heap still switches descriptor heaps on NVIDIA if we record it.
    void bind(ID3D12GraphicsCommandList* list, const float* constants,
              uint64_t srvGpu, uint64_t uavGpu, uint64_t extraSrvGpu = 0, bool bindHeap = true) const
    {
        if(bindHeap){
            ID3D12DescriptorHeap* heaps[] = { heap.Get() };
            list->SetDescriptorHeaps(1, heaps);
        }
        list->SetComputeRootSignature(rootSig.Get());
        list->SetPipelineState(pso.Get());
        list->SetComputeRoot32BitConstants(0, constantCount, constants, 0);
        const D3D12_GPU_DESCRIPTOR_HANDLE srv{ srvGpu };
        const D3D12_GPU_DESCRIPTOR_HANDLE uav{ uavGpu };
        list->SetComputeRootDescriptorTable(1, srv);
        list->SetComputeRootDescriptorTable(2, uav);
        if(hasExtraSrv){
            const D3D12_GPU_DESCRIPTOR_HANDLE extra{ extraSrvGpu };
            list->SetComputeRootDescriptorTable(3, extra);
        }
    }

    void bindPipelineAndTables(ID3D12GraphicsCommandList* list,
                               uint64_t srvGpu, uint64_t uavGpu, uint64_t extraSrvGpu = 0) const
    {
        ID3D12DescriptorHeap* heaps[] = { heap.Get() };
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(rootSig.Get());
        list->SetPipelineState(pso.Get());
        list->SetComputeRootDescriptorTable(1, D3D12_GPU_DESCRIPTOR_HANDLE{ srvGpu });
        list->SetComputeRootDescriptorTable(2, D3D12_GPU_DESCRIPTOR_HANDLE{ uavGpu });
        if (hasExtraSrv) {
            list->SetComputeRootDescriptorTable(3, D3D12_GPU_DESCRIPTOR_HANDLE{ extraSrvGpu });
        }
    }

    void setConstants(ID3D12GraphicsCommandList* list, const float* constants) const
    {
        list->SetComputeRoot32BitConstants(0, constantCount, constants, 0);
    }
};

inline bool supportsTypedUavLoad(ID3D12Device* device, DXGI_FORMAT format)
{
    if (!device || format == DXGI_FORMAT_UNKNOWN) return false;
    D3D12_FEATURE_DATA_D3D12_OPTIONS opts{};
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &opts, sizeof(opts))) ||
        !opts.TypedUAVLoadAdditionalFormats) {
        return false;
    }
    D3D12_FEATURE_DATA_FORMAT_SUPPORT fmt{format};
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &fmt, sizeof(fmt))) &&
        (fmt.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD) &&
        (fmt.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE);
}

inline void makeSrv(ID3D12Device* device, ID3D12Resource* resource, DXGI_FORMAT fmt,
                    const D3D12_CPU_DESCRIPTOR_HANDLE& handle)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = fmt;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0;
    srv.Texture2D.MipLevels = 1;
    srv.Texture2D.PlaneSlice = 0;
    srv.Texture2D.ResourceMinLODClamp = 0.0f;
    device->CreateShaderResourceView(resource, &srv, handle);
}

inline void makeUav(ID3D12Device* device, ID3D12Resource* resource, DXGI_FORMAT fmt,
                    const D3D12_CPU_DESCRIPTOR_HANDLE& handle)
{
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
    uav.Format = fmt;
    uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    device->CreateUnorderedAccessView(resource, nullptr, &uav, handle);
}

// Driver workaround (evidenced by bare-present stages 5-9, 2026-09-04):
// on this driver (RTX 5070, 616.56), CreateShaderResourceView writing
// directly into a SHADER-VISIBLE CBV_SRV_UAV heap corrupts the flip-model
// Present path (fabricated DXGI_ERROR_DEVICE_REMOVED, removedReason
// DXGI_ERROR_INVALID_CALL, no DRED). Creating the SRV in a NON-shader-
// visible staging heap and CopyDescriptorsSimple into the visible heap is
// proven safe (stage 9: 600/600 presents). UAVs/CBVs direct into visible
// heaps are safe (stages 7/8) and stay direct.
class DescriptorStager {
public:
    bool initialize(ID3D12Device* device, UINT slots)
    {
        device_ = device;
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = slots;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap_)))) return false;
        increment_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        capacity_ = slots;
        return true;
    }

    // Creates an SRV for `resource` via the staging heap and copies it into
    // `targetSlot` of `visibleHeap`. srvDesc may be null for defaults.
    void stageSrv(ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC* srvDesc,
                  ID3D12DescriptorHeap* visibleHeap, UINT targetSlot)
    {
        const UINT stagingSlot = next_ % capacity_;
        next_ = (next_ + 1) % capacity_;
        const D3D12_CPU_DESCRIPTOR_HANDLE staging{
            heap_->GetCPUDescriptorHandleForHeapStart().ptr + stagingSlot * increment_ };
        device_->CreateShaderResourceView(resource, srvDesc, staging);
        const D3D12_CPU_DESCRIPTOR_HANDLE dst{
            visibleHeap->GetCPUDescriptorHandleForHeapStart().ptr + targetSlot * increment_ };
        device_->CopyDescriptorsSimple(1, dst, staging, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }

    ID3D12DescriptorHeap* heap() const { return heap_.Get(); }
    UINT increment() const { return increment_; }

private:
    ID3D12Device* device_ = nullptr;
    ComPtr<ID3D12DescriptorHeap> heap_;
    UINT increment_ = 0;
    UINT capacity_ = 0;
    UINT next_ = 0;
};

// Graphics present pass: fullscreen triangle blit onto a flip back buffer
// (flip buffers may only transition PRESENT <-> RENDER_TARGET).
struct GraphicsPass {
    ComPtr<ID3D12RootSignature> rootSig;
    ComPtr<ID3D12PipelineState> pso;
    ComPtr<ID3D12DescriptorHeap> heap;
    UINT increment = 0;

    // `constantCount` is the number of 32-bit root constants the pass declares at b0.
    // PresentBlit declares 16 including the optional HDR curve; callers write
    // all 16, including neutral values when the curve flag is off.
    //
    // `doviTable` adds a third root parameter: a single CBV root descriptor at b1.
    // It carries the Dolby Vision per-pixel expansion table (custom, full B). A root
    // descriptor rather than a heap slot because the table is one tiny buffer the
    // presenter rewrites every frame, and this pass's heap is already laid out
    // slot-for-slot across the output pool. Callers that do not opt in get exactly
    // the previous two-parameter signature, so their PSOs and signatures are
    // unchanged.
    bool create(ID3D12Device* device, const std::vector<uint8_t>& vs,
                const std::vector<uint8_t>& ps, UINT heapSlots, DXGI_FORMAT outputFormat=DXGI_FORMAT_R8G8B8A8_UNORM,
                UINT constantCount=16, bool doviTable=false)
    {
        if(constantCount==0||constantCount>62)return false;
        D3D12_DESCRIPTOR_RANGE1 srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 1;
        srvRange.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.ShaderRegister = 0;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_PARAMETER1 rp[3]{};
        rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        rp[0].Constants.ShaderRegister = 0;
        rp[0].Constants.Num32BitValues = constantCount;
        rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        rp[1].DescriptorTable.NumDescriptorRanges = 1;
        rp[1].DescriptorTable.pDescriptorRanges = &srvRange;
        UINT parameterCount = 2;
        if (doviTable) {
            rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            rp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            rp[2].Descriptor.ShaderRegister = 1;
            rp[2].Descriptor.RegisterSpace = 0;
            parameterCount = 3;
        }
        D3D12_VERSIONED_ROOT_SIGNATURE_DESC rd{};
        rd.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        rd.Desc_1_1.NumParameters = parameterCount;
        rd.Desc_1_1.pParameters = rp;
        rd.Desc_1_1.NumStaticSamplers = 1;
        rd.Desc_1_1.pStaticSamplers = &sampler;
        ComPtr<ID3DBlob> sig, err;
        if (FAILED(D3D12SerializeVersionedRootSignature(&rd, &sig, &err))) return false;
        if (FAILED(device->CreateRootSignature(0, sig->GetBufferPointer(),
                sig->GetBufferSize(), IID_PPV_ARGS(&rootSig)))) return false;
        if (!createPipelineState(device, vs, ps, outputFormat, pso)) return false;
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = heapSlots;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)))) return false;
        increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        return true;
    }

    // Additional shaders may use the same root signature and descriptors.
    bool createPipelineState(ID3D12Device* device, const std::vector<uint8_t>& vs,
                             const std::vector<uint8_t>& ps, DXGI_FORMAT outputFormat,
                             ComPtr<ID3D12PipelineState>& state) const
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = rootSig.Get();
        pd.VS.pShaderBytecode = vs.data();
        pd.VS.BytecodeLength = vs.size();
        pd.PS.pShaderBytecode = ps.data();
        pd.PS.BytecodeLength = ps.size();
        pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pd.SampleMask = UINT_MAX;
        pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pd.NumRenderTargets = 1;
        pd.RTVFormats[0] = outputFormat;
        pd.SampleDesc.Count = 1;
        return SUCCEEDED(device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(state.ReleaseAndGetAddressOf())));
    }
};

inline D3D12_CPU_DESCRIPTOR_HANDLE cpuHandleOf(const ComputePass& p, UINT slot)
{
    return D3D12_CPU_DESCRIPTOR_HANDLE{ p.heap->GetCPUDescriptorHandleForHeapStart().ptr + (p.heapBase + slot) * p.increment };
}

inline D3D12_GPU_DESCRIPTOR_HANDLE gpuHandleOf(const ComputePass& p, UINT slot)
{
    return D3D12_GPU_DESCRIPTOR_HANDLE{ p.heap->GetGPUDescriptorHandleForHeapStart().ptr + (p.heapBase + slot) * p.increment };
}

} // namespace veyra::pipeline
