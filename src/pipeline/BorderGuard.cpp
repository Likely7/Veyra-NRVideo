// SPDX-License-Identifier: GPL-3.0-or-later
#include "BorderGuard.h"

#include "veyra/Log.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>

namespace veyra::pipeline {
namespace {
constexpr unsigned kHistoryStride = 3; // 2 SRVs + 1 UAV
constexpr unsigned kFastLumaStride = 2; // 1 SRV + 1 UAV
constexpr unsigned kFastFlowStride = 5; // 4 SRVs + 1 UAV
constexpr unsigned kEdgeVelStride = 2; // 1 SRV + 1 UAV
constexpr unsigned kSplatStride = 5;   // 4 SRVs + 1 UAV
constexpr unsigned kResolveStride = 7; // 5 SRVs + 2 UAVs (in-place generatedTex + diagCounters)
constexpr UINT64 kSampleStride = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
constexpr auto kReadState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kWriteState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr auto kCommonState = D3D12_RESOURCE_STATE_COMMON;

float bits(uint32_t v) { return std::bit_cast<float>(v); }

D3D12_TEXTURE_COPY_LOCATION subresourceLoc(ID3D12Resource* r) {
    D3D12_TEXTURE_COPY_LOCATION loc{};
    loc.pResource = r;
    loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    return loc;
}
} // namespace

BorderGuard::~BorderGuard() {
    if (diagnostics_ && diagnosticsMapped_) {
        const D3D12_RANGE noWrites{0, 0};
        diagnostics_->Unmap(0, &noWrites);
        diagnosticsMapped_ = nullptr;
    }
}

uint32_t BorderGuard::computeBandWidth(uint32_t workW) {
    if (workW < 4u) return 0u;
    const uint32_t b = uint32_t(std::ceil(0.08 * double(workW)));
    return std::min({b, 256u, workW / 2u});
}

uint32_t BorderGuard::computeBandHeight(uint32_t workH) {
    if (workH < 4u) return 0u;
    const uint32_t b = uint32_t(std::ceil(0.08 * double(workH)));
    return std::min({b, 160u, workH / 2u});
}

uint64_t BorderGuard::estimatedVramBytes(uint32_t workW, uint32_t workH, DXGI_FORMAT /*format*/,
                                         uint32_t flowW, uint32_t flowH) {
    const uint64_t fw = flowW ? uint64_t(flowW) : uint64_t(workW);
    const uint64_t fh = flowH ? uint64_t(flowH) : uint64_t(workH);
    const uint64_t flowBytes = fw * fh * 8u * 2u;               // 2x RGBA16F flow-extent borderFlow_
    const uint64_t splatBytes = uint64_t(workW) * workH * 4u;   // 1x R32_UINT splat_
    const uint64_t edgeBytes = uint64_t(std::max(workW, workH)) * 4u * 8u * 2u;
    return flowBytes + splatBytes + edgeBytes;
}

bool BorderGuard::initialize(ID3D12Device* device, DXGI_FORMAT format, uint32_t workW, uint32_t workH,
                             uint32_t confW, uint32_t confH, unsigned outputMode, unsigned generatedCount,
                             const char* backendName, bool ownHalfFlow, const char* cutMode,
                             bool useOwnFastFlow) {
    if (!supportsTypedUavLoad(device, format)) {
        log::warn("fg-border", std::format("typed UAV load unavailable for format={}", unsigned(format)));
        return false;
    }
    workW_ = workW; workH_ = workH;
    confW_ = std::max(1u, confW); confH_ = std::max(1u, confH);
    ownFastFlow_ = useOwnFastFlow;
    if (ownFastFlow_) {
        const double scale = std::min({0.5, 640.0 / double(workW), 360.0 / double(workH)});
        histW_ = std::max(64u, uint32_t(double(workW) * scale + 0.5) & ~3u);
        histH_ = std::max(64u, uint32_t(double(workH) * scale + 0.5) & ~3u);
        coarseW_ = std::max(32u, histW_ / 4u);
        coarseH_ = std::max(32u, histH_ / 4u);
    } else {
        histW_ = confW_; histH_ = confH_;
        coarseW_ = coarseH_ = 0;
    }
    outputMode_ = outputMode;
    generatedCount_ = generatedCount;
    bandW_ = computeBandWidth(workW);
    bandH_ = computeBandHeight(workH);
    maxDim_ = std::max(workW, workH);
    if (!bandW_ || !bandH_ || !generatedCount_) return false;

    if (ownFastFlow_) {
        for (unsigned i = 0; i < 2; ++i) {
            fastLuma_[i] = makeTexture(device, histW_, histH_, DXGI_FORMAT_R8G8B8A8_UNORM, true);
            coarseLuma_[i] = makeTexture(device, coarseW_, coarseH_, DXGI_FORMAT_R8G8B8A8_UNORM, true);
            if (!fastLuma_[i] || !coarseLuma_[i]) return false;
        }
        coarseFwd_ = makeTexture(device, coarseW_, coarseH_, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
        coarseBwd_ = makeTexture(device, coarseW_, coarseH_, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
        borderFlowRaw_ = makeTexture(device, histW_, histH_, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
        if (!coarseFwd_ || !coarseBwd_ || !borderFlowRaw_) return false;
    }
    for (unsigned i = 0; i < 2; ++i) {
        borderFlow_[i] = makeTexture(device, histW_, histH_, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
        if (!borderFlow_[i]) return false;
    }
    edgeVelRaw_ = makeTexture(device, maxDim_, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
    edgeVel_ = makeTexture(device, maxDim_, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
    splat_ = makeTexture(device, workW_, workH_, DXGI_FORMAT_R32_UINT, true);
    diagCounters_ = makeTexture(device, kCounterCount, 1, DXGI_FORMAT_R32_UINT, true);
    if (!edgeVelRaw_ || !edgeVel_ || !splat_ || !diagCounters_) return false;

    // 4-byte zero-initialized upload buffer used as dummy disableFlag when backend has none.
    {
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = 16;
        bd.Height = bd.DepthOrArraySize = bd.MipLevels = bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&zeroFlag_)))) return false;
        void* mapped = nullptr;
        if (SUCCEEDED(zeroFlag_->Map(0, nullptr, &mapped))) {
            std::memset(mapped, 0, 16);
            zeroFlag_->Unmap(0, nullptr);
        }
    }

    // Bounded async readback buffer for diagnostic counters, persistently mapped once.
    {
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = kSampleStride * kDiagnosticSlots;
        bd.Height = bd.DepthOrArraySize = bd.MipLevels = bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const HRESULT hr = device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&diagnostics_));
        if (FAILED(hr)) {
            log::warn("fg-border", std::format("counter readback unavailable hr=0x{:X}", unsigned(hr)));
        } else {
            void* mapped = nullptr;
            const D3D12_RANGE fullRange{0, size_t(bd.Width)};
            if (SUCCEEDED(diagnostics_->Map(0, &fullRange, &mapped))) {
                diagnosticsMapped_ = static_cast<const uint8_t*>(mapped);
            }
        }
    }

    // Non-shader-visible CPU descriptor heap for ClearUnorderedAccessViewUint (splat_ & diagCounters_).
    {
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = 2;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&cpuClearHeap_)))) return false;
        cpuClearStride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }

    std::vector<uint8_t> cs;
    const auto build = [&](ComputePass& pass, const char* name, unsigned tables, unsigned srvs, unsigned uavs, unsigned consts) {
        return pass.loadShader(name, cs) && pass.create(device, cs, tables * (srvs + uavs), srvs, uavs, consts);
    };
    if (ownFastFlow_) {
        if (!build(fastLumaPass_, "BorderGuardFastLuma.dxil", 4, 1, 1, 8) ||
            !build(fastFlowPass_, "BorderGuardFastFlow.dxil", 8, 4, 1, 12)) {
            return false;
        }
    } else {
        if (!build(historyPass_, "BorderGuardHistory.dxil", 2, 2, 1, 8)) {
            return false;
        }
    }
    if (!build(edgeVelPass_, "BorderGuardEdgeVel.dxil", 3, 1, 1, 8) ||
        !build(splatPass_, "BorderGuardSplat.dxil", 2, 4, 1, 16) ||
        !build(resolvePass_, "BorderGuardResolve.dxil", generatedCount_, 5, 2, 16)) {
        return false;
    }

    log::info("fg-border", std::format("enabled backend={} flow={} hist={}x{} band={}x{} cut={} inPlace=1",
        backendName ? backendName : "unknown",
        ownFastFlow_ ? "direct-fast-border" : (ownHalfFlow ? "own-half" : "shared"),
        histW_, histH_, bandW_, bandH_,
        cutMode ? cutMode : "reset-only"));
    return true;
}

void BorderGuard::createViews(ID3D12Device* device, DescriptorStager& stager,
                              ID3D12Resource* baseFlow, ID3D12Resource* confTex,
                              ID3D12Resource* const (&real)[2], ID3D12Resource* const* generated,
                              ID3D12Resource* const (&disableFlags)[2]) {
    baseFlow_ = baseFlow;
    confTex_ = confTex;
    if (baseFlow_) {
        const auto fd = baseFlow_->GetDesc();
        flowW_ = std::max(1u, uint32_t(fd.Width));
        flowH_ = std::max(1u, uint32_t(fd.Height));
    } else {
        flowW_ = histW_;
        flowH_ = histH_;
    }
    if (confTex_) {
        const auto cd = confTex_->GetDesc();
        confW_ = std::max(1u, uint32_t(cd.Width));
        confH_ = std::max(1u, uint32_t(cd.Height));
    }
    real_[0] = real[0];
    real_[1] = real[1];

    const auto srv = [&](const ComputePass& pass, unsigned slot, ID3D12Resource* tex) {
        stager.stageSrv(tex, nullptr, pass.heap.Get(), slot);
    };
    const auto rawBufSrv = [&](const ComputePass& pass, unsigned slot, ID3D12Resource* buf) {
        D3D12_SHADER_RESOURCE_VIEW_DESC vd{};
        vd.Format = DXGI_FORMAT_R32_TYPELESS;
        vd.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        vd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        vd.Buffer.FirstElement = 0;
        vd.Buffer.NumElements = 1;
        vd.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
        stager.stageSrv(buf ? buf : zeroFlag_.Get(), &vd, pass.heap.Get(), slot);
    };
    const auto uav = [&](const ComputePass& pass, unsigned slot, ID3D12Resource* tex) {
        makeUav(device, tex, tex->GetDesc().Format, cpuHandleOf(pass, slot));
    };

    // CPU-only UAV descriptors for ClearUnorderedAccessViewUint.
    {
        auto cpuBase = cpuClearHeap_->GetCPUDescriptorHandleForHeapStart();
        makeUav(device, splat_.Get(), DXGI_FORMAT_R32_UINT, cpuBase);
        cpuBase.ptr += cpuClearStride_;
        makeUav(device, diagCounters_.Get(), DXGI_FORMAT_R32_UINT, cpuBase);
    }

    if (ownFastFlow_) {
        // Fast luma pass: tables 0,1 = real[p] -> fastLuma[p]; tables 2,3 = fastLuma[p] -> coarseLuma[p]
        for (unsigned p = 0; p < 2; ++p) {
            const unsigned base0 = p * kFastLumaStride;
            srv(fastLumaPass_, base0 + 0, real[p]);
            uav(fastLumaPass_, base0 + 1, fastLuma_[p].Get());

            const unsigned base1 = (2u + p) * kFastLumaStride;
            srv(fastLumaPass_, base1 + 0, fastLuma_[p].Get());
            uav(fastLumaPass_, base1 + 1, coarseLuma_[p].Get());
        }
        // Fast flow pass (8 tables = 4 modes x 2 parities):
        //   0,1: mode 0 coarseFwd (coarseLuma[p] -> coarseLuma[1-p]) -> coarseFwd_
        //   2,3: mode 1 coarseBwd (coarseLuma[1-p] -> coarseLuma[p]) -> coarseBwd_
        //   4,5: mode 2 fine + FB (fastLuma[p] -> fastLuma[1-p], auxA=coarseFwd_, auxB=coarseBwd_) -> borderFlowRaw_
        //   6,7: mode 3 median3x3 (auxA=borderFlowRaw_) -> borderFlow_[p]
        for (unsigned p = 0; p < 2; ++p) {
            const unsigned cFwd = (0u + p) * kFastFlowStride;
            srv(fastFlowPass_, cFwd + 0, coarseLuma_[p].Get());
            srv(fastFlowPass_, cFwd + 1, coarseLuma_[1u - p].Get());
            srv(fastFlowPass_, cFwd + 2, borderFlow_[1u - p].Get()); // unused placeholder
            srv(fastFlowPass_, cFwd + 3, borderFlow_[1u - p].Get()); // unused placeholder
            uav(fastFlowPass_, cFwd + 4, coarseFwd_.Get());

            const unsigned cBwd = (2u + p) * kFastFlowStride;
            srv(fastFlowPass_, cBwd + 0, coarseLuma_[1u - p].Get());
            srv(fastFlowPass_, cBwd + 1, coarseLuma_[p].Get());
            srv(fastFlowPass_, cBwd + 2, borderFlow_[1u - p].Get()); // unused placeholder
            srv(fastFlowPass_, cBwd + 3, borderFlow_[1u - p].Get()); // unused placeholder
            uav(fastFlowPass_, cBwd + 4, coarseBwd_.Get());

            const unsigned fine = (4u + p) * kFastFlowStride;
            srv(fastFlowPass_, fine + 0, fastLuma_[p].Get());
            srv(fastFlowPass_, fine + 1, fastLuma_[1u - p].Get());
            srv(fastFlowPass_, fine + 2, coarseFwd_.Get());
            srv(fastFlowPass_, fine + 3, coarseBwd_.Get());
            uav(fastFlowPass_, fine + 4, borderFlowRaw_.Get());

            const unsigned med = (6u + p) * kFastFlowStride;
            srv(fastFlowPass_, med + 0, fastLuma_[p].Get());
            srv(fastFlowPass_, med + 1, fastLuma_[1u - p].Get());
            srv(fastFlowPass_, med + 2, borderFlowRaw_.Get());
            srv(fastFlowPass_, med + 3, coarseBwd_.Get());
            uav(fastFlowPass_, med + 4, borderFlow_[p].Get());
        }
    } else {
        // History pass (2 tables: parity 0 & 1)
        for (unsigned p = 0; p < 2; ++p) {
            const unsigned base = p * kHistoryStride;
            srv(historyPass_, base + 0, baseFlow_);
            srv(historyPass_, base + 1, confTex_);
            uav(historyPass_, base + 2, borderFlow_[p].Get());
        }
    }

    // EdgeVel pass (tables 0,1 = mode 0 per parity; table 2 = mode 1 propagate)
    for (unsigned p = 0; p < 2; ++p) {
        const unsigned base = p * kEdgeVelStride;
        srv(edgeVelPass_, base + 0, borderFlow_[p].Get());
        uav(edgeVelPass_, base + 1, edgeVelRaw_.Get());
    }
    srv(edgeVelPass_, 2 * kEdgeVelStride + 0, edgeVelRaw_.Get());
    uav(edgeVelPass_, 2 * kEdgeVelStride + 1, edgeVel_.Get());

    // Splat pass (2 tables: parity 0 & 1)
    for (unsigned p = 0; p < 2; ++p) {
        const unsigned base = p * kSplatStride;
        srv(splatPass_, base + 0, borderFlow_[p].Get());
        srv(splatPass_, base + 1, borderFlow_[1 - p].Get());
        srv(splatPass_, base + 2, edgeVel_.Get());
        rawBufSrv(splatPass_, base + 3, disableFlags[p]);
        uav(splatPass_, base + 4, splat_.Get());
    }

    // Resolve pass (generatedCount tables, in-place UAV RMW directly on generated[slot])
    for (unsigned slot = 0; slot < generatedCount_; ++slot) {
        const unsigned p = slot % 2;
        const unsigned base = slot * kResolveStride;
        srv(resolvePass_, base + 0, real[1 - p]);
        srv(resolvePass_, base + 1, real[p]);
        srv(resolvePass_, base + 2, borderFlow_[p].Get());
        srv(resolvePass_, base + 3, splat_.Get());
        rawBufSrv(resolvePass_, base + 4, disableFlags[p]);
        uav(resolvePass_, base + 5, generated[slot]);
        uav(resolvePass_, base + 6, diagCounters_.Get());
    }
}

void BorderGuard::recordFlow(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                             unsigned parity, bool haveFlow, bool reset) {
    parity &= 1u;
    if (reset) {
        flowValid_[0] = false;
        flowValid_[1] = false;
    }
    if (!haveFlow || reset || !baseFlow_ || !confTex_) {
        flowValid_[parity] = false;
        return;
    }

    const auto prevConfState = tracker.get(confTex_);
    tracker.queueTransition(list, baseFlow_, kReadState);
    tracker.queueTransition(list, confTex_, kReadState);
    tracker.queueTransition(list, borderFlow_[parity].Get(), kWriteState);
    tracker.flushBarriers(list);

    const float hc[8] = {
        bits(histW_), bits(histH_), bits(flowW_), bits(flowH_),
        bits(confW_), bits(confH_), bits(workW_), bits(workH_)
    };
    const unsigned hBase = parity * kHistoryStride;
    historyPass_.bind(list, hc, gpuHandleOf(historyPass_, hBase).ptr, gpuHandleOf(historyPass_, hBase + 2).ptr);
    list->Dispatch((histW_ + 15u) / 16u, (histH_ + 15u) / 16u, 1u);

    // Transition from UAV -> SRV already implies full UAV synchronization.
    tracker.queueTransition(list, borderFlow_[parity].Get(), kReadState);
    tracker.queueTransition(list, confTex_, prevConfState);
    tracker.queueTransition(list, edgeVelRaw_.Get(), kWriteState);
    tracker.flushBarriers(list);

    // Extrapolated edge velocity: mode 0 (inner 64px strip average over flow-extent borderFlow)
    const float ec0[8] = {bits(workW_), bits(workH_), bits(bandW_), bits(bandH_), bits(maxDim_), bits(0u), bits(histW_), bits(histH_)};
    const unsigned eBase = parity * kEdgeVelStride;
    edgeVelPass_.bind(list, ec0, gpuHandleOf(edgeVelPass_, eBase).ptr, gpuHandleOf(edgeVelPass_, eBase + 1).ptr);
    list->Dispatch((maxDim_ + 63u) / 64u, 4u, 1u);

    tracker.queueTransition(list, edgeVelRaw_.Get(), kReadState);
    tracker.queueTransition(list, edgeVel_.Get(), kWriteState);
    tracker.flushBarriers(list);

    // Mode 1 (propagate to empty rows/cols up to 32 neighbors)
    const float ec1[8] = {bits(workW_), bits(workH_), bits(bandW_), bits(bandH_), bits(maxDim_), bits(1u), bits(histW_), bits(histH_)};
    edgeVelPass_.bind(list, ec1, gpuHandleOf(edgeVelPass_, 2 * kEdgeVelStride).ptr,
                      gpuHandleOf(edgeVelPass_, 2 * kEdgeVelStride + 1).ptr);
    list->Dispatch((maxDim_ + 63u) / 64u, 4u, 1u);

    tracker.queueTransition(list, edgeVel_.Get(), kReadState);
    tracker.flushBarriers(list);

    flowValid_[parity] = true;
}

void BorderGuard::recordFastFlow(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                                 unsigned parity, bool reset) {
    if (!ownFastFlow_) return;
    parity &= 1u;
    if (reset) {
        lumaValid_[0] = false;
        lumaValid_[1] = false;
        flowValid_[0] = false;
        flowValid_[1] = false;
    }

    // 1. Downsample real_[parity] -> fastLuma_[parity] -> coarseLuma_[parity] (preserves real_[parity]'s state).
    const auto prevRealState = tracker.get(real_[parity]);
    tracker.queueTransition(list, real_[parity], kReadState);
    tracker.queueTransition(list, fastLuma_[parity].Get(), kWriteState);
    tracker.flushBarriers(list);

    const float lc0[8] = {
        bits(workW_), bits(workH_), bits(histW_), bits(histH_),
        bits(outputMode_), bits(0u), bits(0u), bits(0u)
    };
    const unsigned lBase0 = parity * kFastLumaStride;
    fastLumaPass_.bind(list, lc0, gpuHandleOf(fastLumaPass_, lBase0).ptr, gpuHandleOf(fastLumaPass_, lBase0 + 1).ptr);
    list->Dispatch((histW_ + 15u) / 16u, (histH_ + 15u) / 16u, 1u);

    tracker.queueTransition(list, real_[parity], prevRealState);
    tracker.queueTransition(list, fastLuma_[parity].Get(), kReadState);
    tracker.queueTransition(list, coarseLuma_[parity].Get(), kWriteState);
    tracker.flushBarriers(list);

    const float lc1[8] = {
        bits(histW_), bits(histH_), bits(coarseW_), bits(coarseH_),
        bits(outputMode_), bits(1u), bits(0u), bits(0u)
    };
    const unsigned lBase1 = (2u + parity) * kFastLumaStride;
    fastLumaPass_.bind(list, lc1, gpuHandleOf(fastLumaPass_, lBase1).ptr, gpuHandleOf(fastLumaPass_, lBase1 + 1).ptr);
    list->Dispatch((coarseW_ + 15u) / 16u, (coarseH_ + 15u) / 16u, 1u);

    tracker.queueTransition(list, coarseLuma_[parity].Get(), kReadState);

    const bool havePrev = !reset && lumaValid_[1u - parity];
    lumaValid_[parity] = true;
    if (!havePrev) {
        tracker.flushBarriers(list);
        flowValid_[parity] = false;
        return;
    }

    // 2. Coarse B->A (mode 0) and Coarse A->B (mode 1) over active border strips.
    tracker.queueTransition(list, fastLuma_[1u - parity].Get(), kReadState);
    tracker.queueTransition(list, coarseLuma_[1u - parity].Get(), kReadState);
    tracker.queueTransition(list, borderFlow_[1u - parity].Get(), kReadState);
    tracker.queueTransition(list, coarseFwd_.Get(), kWriteState);
    tracker.queueTransition(list, coarseBwd_.Get(), kWriteState);
    tracker.flushBarriers(list);

    const float fc0[12] = {
        bits(workW_), bits(workH_), bits(coarseW_), bits(coarseH_),
        bits(bandW_), bits(bandH_), bits(0u), bits(coarseW_), bits(coarseH_),
        bits(0u), bits(0u), bits(0u)
    };
    const unsigned cFwdBase = (0u + parity) * kFastFlowStride;
    fastFlowPass_.bind(list, fc0, gpuHandleOf(fastFlowPass_, cFwdBase).ptr, gpuHandleOf(fastFlowPass_, cFwdBase + 4).ptr);
    list->Dispatch((coarseW_ + 15u) / 16u, (coarseH_ + 15u) / 16u, 1u);

    const float fc1[12] = {
        bits(workW_), bits(workH_), bits(coarseW_), bits(coarseH_),
        bits(bandW_), bits(bandH_), bits(1u), bits(coarseW_), bits(coarseH_),
        bits(0u), bits(0u), bits(0u)
    };
    const unsigned cBwdBase = (2u + parity) * kFastFlowStride;
    fastFlowPass_.bind(list, fc1, gpuHandleOf(fastFlowPass_, cBwdBase).ptr, gpuHandleOf(fastFlowPass_, cBwdBase + 4).ptr);
    list->Dispatch((coarseW_ + 15u) / 16u, (coarseH_ + 15u) / 16u, 1u);

    // 3. Fine B->A refinement + Forward-Backward consistency rejection (mode 2) -> borderFlowRaw_.
    tracker.queueTransition(list, coarseFwd_.Get(), kReadState);
    tracker.queueTransition(list, coarseBwd_.Get(), kReadState);
    tracker.queueTransition(list, borderFlowRaw_.Get(), kWriteState);
    tracker.flushBarriers(list);

    const float fc2[12] = {
        bits(workW_), bits(workH_), bits(histW_), bits(histH_),
        bits(bandW_), bits(bandH_), bits(2u), bits(coarseW_), bits(coarseH_),
        bits(0u), bits(0u), bits(0u)
    };
    const unsigned fineBase = (4u + parity) * kFastFlowStride;
    fastFlowPass_.bind(list, fc2, gpuHandleOf(fastFlowPass_, fineBase).ptr, gpuHandleOf(fastFlowPass_, fineBase + 4).ptr);
    list->Dispatch((histW_ + 15u) / 16u, (histH_ + 15u) / 16u, 1u);

    // 4. 3x3 confidence-weighted median filter (mode 3) -> borderFlow_[parity].
    tracker.queueTransition(list, borderFlowRaw_.Get(), kReadState);
    tracker.queueTransition(list, borderFlow_[parity].Get(), kWriteState);
    tracker.flushBarriers(list);

    const float fc3[12] = {
        bits(workW_), bits(workH_), bits(histW_), bits(histH_),
        bits(bandW_), bits(bandH_), bits(3u), bits(coarseW_), bits(coarseH_),
        bits(0u), bits(0u), bits(0u)
    };
    const unsigned medBase = (6u + parity) * kFastFlowStride;
    fastFlowPass_.bind(list, fc3, gpuHandleOf(fastFlowPass_, medBase).ptr, gpuHandleOf(fastFlowPass_, medBase + 4).ptr);
    list->Dispatch((histW_ + 15u) / 16u, (histH_ + 15u) / 16u, 1u);

    // 4. Extrapolated edge velocity along the 4 inner 64px strips (same as NVOF path).
    tracker.queueTransition(list, borderFlow_[parity].Get(), kReadState);
    tracker.queueTransition(list, edgeVelRaw_.Get(), kWriteState);
    tracker.flushBarriers(list);

    const float ec0[8] = {bits(workW_), bits(workH_), bits(bandW_), bits(bandH_), bits(maxDim_), bits(0u), bits(histW_), bits(histH_)};
    const unsigned eBase = parity * kEdgeVelStride;
    edgeVelPass_.bind(list, ec0, gpuHandleOf(edgeVelPass_, eBase).ptr, gpuHandleOf(edgeVelPass_, eBase + 1).ptr);
    list->Dispatch((maxDim_ + 63u) / 64u, 4u, 1u);

    tracker.queueTransition(list, edgeVelRaw_.Get(), kReadState);
    tracker.queueTransition(list, edgeVel_.Get(), kWriteState);
    tracker.flushBarriers(list);

    const float ec1[8] = {bits(workW_), bits(workH_), bits(bandW_), bits(bandH_), bits(maxDim_), bits(1u), bits(histW_), bits(histH_)};
    edgeVelPass_.bind(list, ec1, gpuHandleOf(edgeVelPass_, 2 * kEdgeVelStride).ptr,
                      gpuHandleOf(edgeVelPass_, 2 * kEdgeVelStride + 1).ptr);
    list->Dispatch((maxDim_ + 63u) / 64u, 4u, 1u);

    tracker.queueTransition(list, edgeVel_.Get(), kReadState);
    tracker.flushBarriers(list);

    flowValid_[parity] = true;
}

void BorderGuard::compose(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                          unsigned slot, ID3D12Resource* generated, unsigned parity,
                          float interpT, ID3D12Resource* predicationBuffer, UINT64 predicationOffset,
                          ID3D12Resource* disableFlag, ID3D12Fence* fence) {
    parity &= 1u;
    collect(fence);
    ++period_.generated;
    sampleRecorded_ = false;

    if (!flowValid_[parity]) {
        ++period_.skippedNoFlow;
        maybeLogSummary();
        return;
    }

    const bool prevValid = flowValid_[1u - parity];
    if (!prevValid) ++period_.exitDisabledNoHistory;
    ++period_.applied;

    const auto prevDisableState = disableFlag ? tracker.get(disableFlag) : kCommonState;

    // 0. Clear splat_ (4 band rects only) and diagCounters_.
    tracker.queueUavAccess(list, splat_.Get());
    tracker.queueUavAccess(list, diagCounters_.Get());
    if (disableFlag) tracker.queueTransition(list, disableFlag, kReadState);
    tracker.flushBarriers(list);

    const UINT clearZero[4] = {0u, 0u, 0u, 0u};
    const D3D12_RECT clearRects[4] = {
        {0, 0, LONG(bandW_), LONG(workH_)},
        {LONG(workW_ - bandW_), 0, LONG(workW_), LONG(workH_)},
        {0, 0, LONG(workW_), LONG(bandH_)},
        {0, LONG(workH_ - bandH_), LONG(workW_), LONG(workH_)},
    };
    {
        ID3D12DescriptorHeap* heaps[1] = {splatPass_.heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->ClearUnorderedAccessViewUint(gpuHandleOf(splatPass_, 4),
            cpuClearHeap_->GetCPUDescriptorHandleForHeapStart(), splat_.Get(), clearZero, 4, clearRects);
    }
    {
        ID3D12DescriptorHeap* heaps[1] = {resolvePass_.heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        auto cpuDiag = cpuClearHeap_->GetCPUDescriptorHandleForHeapStart();
        cpuDiag.ptr += cpuClearStride_;
        list->ClearUnorderedAccessViewUint(gpuHandleOf(resolvePass_, 6),
            cpuDiag, diagCounters_.Get(), clearZero, 0, nullptr);
    }

    tracker.queueUavBarrier(list, splat_.Get());
    tracker.queueUavBarrier(list, diagCounters_.Get());
    tracker.flushBarriers(list);

    if (predicationBuffer) {
        list->SetPredication(predicationBuffer, predicationOffset, D3D12_PREDICATION_OP_NOT_EQUAL_ZERO);
    }

    // 1. Splat along the 4 border source strips (bind heap/PSO/tables once, update constants per band).
    const uint32_t sFlags = (prevValid ? 1u : 0u) | (disableFlag ? 2u : 0u);
    const unsigned sBase = parity * kSplatStride;
    const uint32_t splatW = std::min({workW_ / 2u, 255u, bandW_ * 2u});
    const uint32_t splatH = std::min({workH_ / 2u, 255u, bandH_ * 2u});
    struct BandRect { uint32_t ox, oy, w, h, id; };
    const BandRect splatBands[4] = {
        {0u, 0u, splatW, workH_, 0u},
        {workW_ - splatW, 0u, splatW, workH_, 1u},
        {0u, 0u, workW_, splatH, 2u},
        {0u, workH_ - splatH, workW_, splatH, 3u},
    };
    splatPass_.bindPipelineAndTables(list, gpuHandleOf(splatPass_, sBase).ptr, gpuHandleOf(splatPass_, sBase + 4).ptr);
    for (const auto& b : splatBands) {
        if (!b.w || !b.h) continue;
        const float sc[16] = {
            bits(workW_), bits(workH_), bits(b.ox), bits(b.oy),
            bits(b.w), bits(b.h), bits(b.id), bits(bandW_), bits(bandH_),
            bits(sFlags), interpT, bits(histW_), bits(histH_), 0.0f, 0.0f, 0.0f
        };
        splatPass_.setConstants(list, sc);
        list->Dispatch((b.w + 15u) / 16u, (b.h + 15u) / 16u, 1u);
    }

    // 2. Resolve in-place directly onto `generated` (disjoint 4 bands; center pixels never touched!).
    const auto prevRealAState = tracker.get(real_[1u - parity]);
    const auto prevRealBState = tracker.get(real_[parity]);
    tracker.queueTransition(list, splat_.Get(), kReadState);
    tracker.queueUavAccess(list, generated);
    tracker.queueTransition(list, real_[1u - parity], kReadState);
    tracker.queueTransition(list, real_[parity], kReadState);
    tracker.flushBarriers(list);

    const uint32_t midW = (workW_ > 2u * bandW_) ? (workW_ - 2u * bandW_) : 0u;
    const BandRect resolveBands[4] = {
        {0u, 0u, bandW_, workH_, 0u},
        {workW_ - bandW_, 0u, bandW_, workH_, 1u},
        {bandW_, 0u, midW, bandH_, 2u},
        {bandW_, workH_ - bandH_, midW, bandH_, 3u},
    };
    const uint32_t rFlags = disableFlag ? 2u : 0u;
    const unsigned rBase = slot * kResolveStride;
    resolvePass_.bindPipelineAndTables(list, gpuHandleOf(resolvePass_, rBase).ptr, gpuHandleOf(resolvePass_, rBase + 5).ptr);
    for (const auto& b : resolveBands) {
        if (!b.w || !b.h) continue;
        const float rc[16] = {
            bits(workW_), bits(workH_), bits(b.ox), bits(b.oy),
            bits(b.w), bits(b.h), bits(b.id), bits(bandW_), bits(bandH_),
            bits(outputMode_), bits(rFlags), bits(histW_), bits(histH_), interpT, 0.0f, 0.0f
        };
        resolvePass_.setConstants(list, rc);
        list->Dispatch((b.w + 15u) / 16u, (b.h + 15u) / 16u, 1u);
    }

    if (predicationBuffer) {
        list->SetPredication(nullptr, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
    }

    // 3. Async non-blocking diagnostic counter copy (bounded ring) + state restore.
    if (diagnostics_ && sampleCount_ < kDiagnosticSlots) {
        tracker.queueTransition(list, diagCounters_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE);
        tracker.queueTransition(list, real_[1u - parity], prevRealAState);
        tracker.queueTransition(list, real_[parity], prevRealBState);
        if (disableFlag) tracker.queueTransition(list, disableFlag, prevDisableState);
        tracker.flushBarriers(list);
        D3D12_TEXTURE_COPY_LOCATION rbDst{};
        rbDst.pResource = diagnostics_.Get();
        rbDst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        rbDst.PlacedFootprint.Offset = UINT64(sampleWrite_) * kSampleStride;
        rbDst.PlacedFootprint.Footprint = {DXGI_FORMAT_R32_UINT, kCounterCount, 1, 1, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT};
        const auto diagSrc = subresourceLoc(diagCounters_.Get());
        list->CopyTextureRegion(&rbDst, 0, 0, 0, &diagSrc, nullptr);
        sampleRecorded_ = true;
    } else {
        tracker.queueTransition(list, real_[1u - parity], prevRealAState);
        tracker.queueTransition(list, real_[parity], prevRealBState);
        if (disableFlag) tracker.queueTransition(list, disableFlag, prevDisableState);
        tracker.flushBarriers(list);
    }
}

void BorderGuard::submitted(uint64_t fence) {
    if (!sampleRecorded_) return;
    samples_[sampleWrite_] = {fence, true};
    sampleWrite_ = (sampleWrite_ + 1u) % kDiagnosticSlots;
    ++sampleCount_;
    sampleRecorded_ = false;
}

void BorderGuard::recordGpuMs(double ms) {
    if (std::isfinite(ms) && ms >= 0.0) period_.gpuMs.push_back(ms);
}

void BorderGuard::collect(ID3D12Fence* fence) {
    if (!diagnosticsMapped_ || !fence) return;
    const uint64_t completed = fence->GetCompletedValue();
    while (sampleCount_ && samples_[sampleRead_].fence <= completed) {
        const size_t from = size_t(sampleRead_) * kSampleStride;
        Counters c{};
        std::memcpy(c.data(), diagnosticsMapped_ + from, sizeof(c));
        if (c[8] > 0) {
            ++period_.skippedCut;
        } else {
            const uint64_t changed = uint64_t(c[0]) + c[1] + c[2] + c[3];
            const double total = double(uint64_t(workW_) * workH_);
            const double pct = total > 0.0 ? (100.0 * double(changed) / total) : 0.0;
            period_.changedPcts.push_back(pct);
            period_.leftMax = std::max(period_.leftMax, c[4]);
            period_.rightMax = std::max(period_.rightMax, c[5]);
            period_.topMax = std::max(period_.topMax, c[6]);
            period_.bottomMax = std::max(period_.bottomMax, c[7]);
        }
        sampleRead_ = (sampleRead_ + 1u) % kDiagnosticSlots;
        --sampleCount_;
    }
    maybeLogSummary();
}

void BorderGuard::maybeLogSummary() {
    const auto now = Clock::now();
    if (now - summaryAt_ < std::chrono::seconds(1)) return;
    summaryAt_ = now;
    if (period_.generated == 0) return;

    auto pctAt = [](std::vector<double>& v, double q) -> double {
        if (v.empty()) return 0.0;
        std::sort(v.begin(), v.end());
        const size_t idx = std::min(v.size() - 1, size_t(std::floor(q * double(v.size() - 1))));
        return v[idx];
    };
    const double changedP50 = pctAt(period_.changedPcts, 0.50);
    const double changedMax = period_.changedPcts.empty() ? 0.0 : period_.changedPcts.back();
    const double gpuP95 = pctAt(period_.gpuMs, 0.95);

    log::info("fg-border", std::format(
        "generated={} applied={} skippedCut={} skippedNoFlow={} exitDisabledNoHistory={} "
        "changedPctP50={:.2f} changedPctMax={:.2f} leftPxMax={} rightPxMax={} topPxMax={} bottomPxMax={} gpuMsP95={:.3f}",
        period_.generated, period_.applied, period_.skippedCut, period_.skippedNoFlow,
        period_.exitDisabledNoHistory, changedP50, changedMax,
        period_.leftMax, period_.rightMax, period_.topMax, period_.bottomMax, gpuP95));
    period_ = {};
}

} // namespace veyra::pipeline
