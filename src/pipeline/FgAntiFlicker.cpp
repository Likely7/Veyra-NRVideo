// SPDX-License-Identifier: GPL-3.0-or-later
#include "FgAntiFlicker.h"

#include "veyra/Log.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <vector>

namespace veyra::pipeline {
namespace {
constexpr unsigned kReduceRealStride = 3; // 2 SRVs (curReal, prevReal) + 1 UAV (realLow)
constexpr unsigned kUsmReduceStride = 5;  // 3 SRVs (gen, realLowCur, disableFlag) + 2 UAVs (scratch, genLow)
constexpr unsigned kConserveStride = 6;   // 5 SRVs (scratch, realLowA, realLowB, genLow, disableFlag) + 1 UAV (gen)
constexpr auto kReadState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kWriteState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr auto kCommonState = D3D12_RESOURCE_STATE_COMMON;
constexpr float kDefaultUsmStrength = 0.80f;
constexpr float kDefaultMaxGain = 1.35f;

float bits(uint32_t v) { return std::bit_cast<float>(v); }

uint64_t formatBytes(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8u;
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return 16u;
    default: return 4u;
    }
}
} // namespace

uint64_t FgAntiFlicker::estimatedVramBytes(uint32_t workW, uint32_t workH, DXGI_FORMAT format) {
    const uint64_t gw = (uint64_t(workW) + 15u) / 16u;
    const uint64_t gh = (uint64_t(workH) + 15u) / 16u;
    const uint64_t scratchBytes = uint64_t(workW) * workH * formatBytes(format);
    const uint64_t lowBytes = gw * gh * (4u * 2u + 2u); // 2x R16G16F + 1x R16F
    return scratchBytes + lowBytes;
}

bool FgAntiFlicker::initialize(ID3D12Device* device, DXGI_FORMAT format, uint32_t workW, uint32_t workH,
                               unsigned outputMode, unsigned generatedCount, const char* backendName) {
    if (!device || !workW || !workH || !generatedCount || format == DXGI_FORMAT_UNKNOWN) return false;
    workW_ = workW;
    workH_ = workH;
    gridW_ = (workW + 15u) / 16u;
    gridH_ = (workH + 15u) / 16u;
    format_ = format;
    outputMode_ = outputMode;
    generatedCount_ = generatedCount;
    realValid_[0] = false;
    realValid_[1] = false;

    for (unsigned i = 0; i < 2; ++i) {
        realLow_[i] = makeTexture(device, gridW_, gridH_, DXGI_FORMAT_R16G16_FLOAT, true);
        if (!realLow_[i]) return false;
    }
    genLow_ = makeTexture(device, gridW_, gridH_, DXGI_FORMAT_R16_FLOAT, true);
    scratch_ = makeTexture(device, workW_, workH_, format_, true);
    if (!genLow_ || !scratch_) return false;

    // 16-byte zero-initialized upload buffer used as dummy disableFlag when backend has none.
    {
        zeroFlag_ = makeUploadBuffer(device, 16);
        if (!zeroFlag_) return false;
        void* mapped = nullptr;
        if (SUCCEEDED(zeroFlag_->Map(0, nullptr, &mapped))) {
            std::memset(mapped, 0, 16);
            zeroFlag_->Unmap(0, nullptr);
        }
    }

    std::vector<uint8_t> cs;
    if (!reduceRealPass_.loadShader("FgAntiFlickerReduceReal.dxil", cs) ||
        !reduceRealPass_.create(device, cs, 2u * kReduceRealStride, 2u, 1u, 8u, 0u, false)) {
        return false;
    }
    if (!usmReducePass_.loadShader("FgAntiFlickerUsmReduce.dxil", cs) ||
        !usmReducePass_.create(device, cs, generatedCount_ * kUsmReduceStride, 3u, 2u, 8u, 0u, true)) {
        return false;
    }
    if (!conservePass_.loadShader("FgAntiFlickerConserve.dxil", cs) ||
        !conservePass_.create(device, cs, generatedCount_ * kConserveStride, 5u, 1u, 8u, 0u, true)) {
        return false;
    }

    log::info("fg-antiflicker", std::format("enabled backend={} size={}x{} grid={}x{} mode={}",
        backendName ? backendName : "unknown", workW_, workH_, gridW_, gridH_, outputMode_));
    return true;
}

void FgAntiFlicker::createViews(ID3D12Device* device, DescriptorStager& stager,
                                ID3D12Resource* const (&real)[2], ID3D12Resource* const* generated,
                                ID3D12Resource* const (&disableFlags)[2]) {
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

    // Pass 0: ReduceReal (2 tables: parity 0 & 1)
    for (unsigned p = 0; p < 2; ++p) {
        const unsigned base = p * kReduceRealStride;
        srv(reduceRealPass_, base + 0, real[p]);
        srv(reduceRealPass_, base + 1, real[1u - p]);
        uav(reduceRealPass_, base + 2, realLow_[p].Get());
    }

    // Pass 1 & Pass 2: per generated pool slot (parity = slot % 2)
    for (unsigned slot = 0; slot < generatedCount_; ++slot) {
        const unsigned p = slot & 1u;
        const unsigned uBase = slot * kUsmReduceStride;
        srv(usmReducePass_, uBase + 0, generated[slot]);
        srv(usmReducePass_, uBase + 1, realLow_[p].Get());
        rawBufSrv(usmReducePass_, uBase + 2, disableFlags[p]);
        uav(usmReducePass_, uBase + 3, scratch_.Get());
        uav(usmReducePass_, uBase + 4, genLow_.Get());

        const unsigned cBase = slot * kConserveStride;
        srv(conservePass_, cBase + 0, scratch_.Get());
        srv(conservePass_, cBase + 1, realLow_[1u - p].Get());
        srv(conservePass_, cBase + 2, realLow_[p].Get());
        srv(conservePass_, cBase + 3, genLow_.Get());
        rawBufSrv(conservePass_, cBase + 4, disableFlags[p]);
        uav(conservePass_, cBase + 5, generated[slot]);
    }
}

void FgAntiFlicker::recordReal(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                               unsigned parity, bool reset) {
    parity &= 1u;
    if (reset) {
        realValid_[0] = false;
        realValid_[1] = false;
    }
    if (!list || !real_[parity]) return;

    const bool havePrev = !reset && realValid_[1u - parity] && real_[1u - parity] != nullptr;
    const auto prevCurState = tracker.get(real_[parity]);
    const auto prevOtherState = havePrev ? tracker.get(real_[1u - parity]) : kCommonState;

    tracker.queueTransition(list, real_[parity], kReadState);
    if (havePrev) tracker.queueTransition(list, real_[1u - parity], kReadState);
    tracker.queueTransition(list, realLow_[parity].Get(), kWriteState);
    tracker.flushBarriers(list);

    const float c[8] = {
        bits(workW_), bits(workH_), bits(gridW_), bits(gridH_),
        bits(outputMode_), bits(havePrev ? 0u : 1u), 0.0f, 0.0f
    };
    const unsigned base = parity * kReduceRealStride;
    reduceRealPass_.bind(list, c, gpuHandleOf(reduceRealPass_, base).ptr, gpuHandleOf(reduceRealPass_, base + 2).ptr);
    list->Dispatch(gridW_, gridH_, 1u);

    tracker.queueTransition(list, realLow_[parity].Get(), kReadState);
    tracker.queueTransition(list, real_[parity], prevCurState);
    if (havePrev) tracker.queueTransition(list, real_[1u - parity], prevOtherState);
    tracker.flushBarriers(list);

    realValid_[parity] = true;
}

void FgAntiFlicker::compose(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                            unsigned slot, ID3D12Resource* generated, unsigned parity,
                            float interpT, ID3D12Resource* predicationBuffer,
                            UINT64 predicationOffset, ID3D12Resource* disableFlag) {
    parity &= 1u;
    if (!list || slot >= generatedCount_ || !generated) return;
    if (!realValid_[0] || !realValid_[1]) return;

    const auto prevDisableState = disableFlag ? tracker.get(disableFlag) : kCommonState;

    // Pass 1: read generated (SRV) + realLow[parity] -> write scratch_ (UAV) + genLow_ (UAV).
    tracker.queueTransition(list, generated, kReadState);
    tracker.queueTransition(list, realLow_[parity].Get(), kReadState);
    tracker.queueTransition(list, realLow_[1u - parity].Get(), kReadState);
    tracker.queueUavAccess(list, scratch_.Get());
    tracker.queueUavAccess(list, genLow_.Get());
    if (disableFlag) tracker.queueTransition(list, disableFlag, kReadState);
    tracker.flushBarriers(list);

    if (predicationBuffer) {
        list->SetPredication(predicationBuffer, predicationOffset, D3D12_PREDICATION_OP_NOT_EQUAL_ZERO);
    }

    const uint32_t flags = disableFlag ? 2u : 0u;
    const float uConst[8] = {
        bits(workW_), bits(workH_), bits(gridW_), bits(gridH_),
        bits(outputMode_), bits(flags), kDefaultUsmStrength, 0.0f
    };
    const unsigned uBase = slot * kUsmReduceStride;
    usmReducePass_.bind(list, uConst, gpuHandleOf(usmReducePass_, uBase).ptr, gpuHandleOf(usmReducePass_, uBase + 3).ptr);
    list->Dispatch(gridW_, gridH_, 1u);

    // Pass 2: read scratch_ + realLowA/B + genLow_ (SRV) -> write generated (UAV).
    tracker.queueTransition(list, scratch_.Get(), kReadState);
    tracker.queueTransition(list, genLow_.Get(), kReadState);
    tracker.queueTransition(list, generated, kWriteState);
    tracker.flushBarriers(list);

    const float cConst[8] = {
        bits(workW_), bits(workH_), bits(gridW_), bits(gridH_),
        bits(outputMode_), bits(flags), std::clamp(interpT, 0.0f, 1.0f), kDefaultMaxGain
    };
    const unsigned cBase = slot * kConserveStride;
    conservePass_.bind(list, cConst, gpuHandleOf(conservePass_, cBase).ptr, gpuHandleOf(conservePass_, cBase + 5).ptr);
    list->Dispatch(gridW_, gridH_, 1u);

    if (predicationBuffer) {
        list->SetPredication(nullptr, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
    }

    if (disableFlag) {
        tracker.queueTransition(list, disableFlag, prevDisableState);
        tracker.flushBarriers(list);
    }
}

} // namespace veyra::pipeline
