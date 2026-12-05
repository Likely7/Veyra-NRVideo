// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Phase-correlation multi-scale optical flow pyramid + per-tile affine motion planes
// for AMD FidelityFX optical flow (Issue #391). Suppresses period-jumping artifacts on
// repetitive architectural textures (glass facades, fences, balconies) when enabled.
#include "veyra/pipeline/GpuPassUtils.h"
#include <array>
#include <unordered_map>
#include <vector>

namespace veyra::pipeline {
class AmdFlowPyramid {
public:
    // prevColor/curColor: the B8G8R8A8 optical-flow ping-pong input pair (fullW x fullH);
    // amdRaw: FidelityFX raw block vectors (R16G16_SINT, gridW x gridH, 8x8 blocks).
    bool initialize(ID3D12Device* device, uint32_t fullW, uint32_t fullH, uint32_t gridW, uint32_t gridH,
                    ID3D12Resource* inputA, ID3D12Resource* inputB, ID3D12Resource* amdRaw,
                    bool objectMode = false);
    // Inputs must be in NON_PIXEL_SHADER_RESOURCE, output() in UNORDERED_ACCESS.
    // swapInputs=false: inputA=prev, inputB=cur; swapInputs=true: inputB=prev, inputA=cur.
    void dispatch(ID3D12GraphicsCommandList* list, bool temporalValid, bool swapInputs = false);
    ID3D12Resource* output() const { return out_.Get(); }
    // Optional per-tile affine plane fit + per-pixel work-extent motion for XeSS FG.
    // Motion, mask and confidence are left in COMMON after dispatch. A caller
    // that transitions them must restore COMMON before the next dispatch.
    // Compile the object shader on the device before building the graph. The
    // recipe may be shared after preparation. Every graph gets its own heap.
    static bool prepareObjectShader(ID3D12Device* device, ComputePass& prepared);
    static constexpr bool supportsPyramidExtent(uint32_t width, uint32_t height) {
        return width >= 1024 && height >= 1024 && width % 8 == 0 && height % 8 == 0;
    }
    static constexpr bool supportsObjectExtent(uint32_t width, uint32_t height) {
        return supportsPyramidExtent(width, height) &&
            uint64_t(width / 8) * (height / 8) < (1u << 17);
    }
    bool enablePlane(uint32_t workW, uint32_t workH, const ComputePass* prepared = nullptr);
    ID3D12Resource* motion() const { return motion_.Get(); }
    ID3D12Resource* planeField() const { return plane_.Get(); }
    // Object-mode products: one R8_UNORM texel per 8x8 flow block (1 = object,
    // 0.75 = adjacent), and a 1x1 RGBA32_FLOAT texture with confidence in .x.
    ID3D12Resource* objectMask() const { return thinUavs_[kObjectMaskSlot].Get(); }
    ID3D12Resource* objectConfidence() const { return thinUavs_[kConfidenceSlot].Get(); }
    bool objectMode() const { return objectMode_; }
    bool planeBlurActive() const { return motionBlur_.pso != nullptr && blurRadius_ > 0; }
    bool objectMaskBlurActive() const { return planeBlurActive() && objectMode_ && blurMaskOn_; }
    uint32_t flowWidth() const { return W_; }
    uint32_t flowHeight() const { return H_; }
    void resetHistory() { historyValid_ = false; }
    bool ready() const { return ready_; }
    bool enableProfile(uint64_t ticksPerSecond);
    std::vector<double> stageMs() const;

private:
    struct Level { uint32_t win, scale, radius, step, nx, ny; ComPtr<ID3D12Resource> field; };
    // UAV register indices in AmdThinGrow.hlsl.
    static constexpr UINT kThinFieldSlot = 16;
    static constexpr UINT kObjectMaskSlot = 18;
    static constexpr UINT kConfidenceSlot = 26;
    bool enableObjectPlanes(const ComputePass* prepared);
    bool enableMotionBlur(bool masked);
    void dispatchObjectPlanes(ID3D12GraphicsCommandList* list, bool temporalValid);
    void dispatchMotionBlur(ID3D12GraphicsCommandList* list, bool masked);
    void dropPlanes();
    void to(ID3D12GraphicsCommandList* list, ID3D12Resource* r, D3D12_RESOURCE_STATES s);
    void uavBarrier(ID3D12GraphicsCommandList* list, ID3D12Resource* r);
    void srv(ComputePass& p, UINT slot, ID3D12Resource* r, DXGI_FORMAT f);
    void uav(ComputePass& p, UINT slot, ID3D12Resource* r, DXGI_FORMAT f);

    ID3D12Device* device_ = nullptr;
    DescriptorStager stager_;
    uint32_t W_ = 0, H_ = 0, gw_ = 0, gh_ = 0, n0x_ = 0, n0y_ = 0;
    ComPtr<ID3D12Resource> half_[2], quarter_[2], eighth_[2];   // [0] previous, [1] current
    ComPtr<ID3D12Resource> spec_, cross_, f0_, out_, temporal_[2];
    Level levels_[5]{};   // refine of level 0 (1024, half res), 512, 256, 128, 64
    ComputePass luma_, down_, fft_, crossPass_, argmax_, search_, final_, planeFit_, planeExpand_;
    ComPtr<ID3D12Resource> plane_, motion_;
    ComputePass thinGrow_, motionBlur_;
    std::array<ComPtr<ID3D12Resource>, 33> thinUavs_;
    std::array<ComPtr<ID3D12Resource>, 4> blurTextures_;
    uint32_t objectMemoryParity_ = 0;
    uint32_t blurRadius_ = 0;
    bool objectMode_ = false, historyValid_ = false, blurMaskOn_ = false;
    uint32_t workW_ = 0, workH_ = 0;
    float planeTr_ = 0.35f;
    std::unordered_map<ID3D12Resource*, D3D12_RESOURCE_STATES> state_;
    uint32_t parity_ = 0, cstep_ = 4, trad_ = 2, cstep32_ = 4, farT_ = 800, farA_ = 300;
    bool ready_ = false;
    ComPtr<ID3D12QueryHeap> qheap_;
    ComPtr<ID3D12Resource> qread_;
    uint64_t qfreq_ = 0;
    UINT qn_ = 0;
    void stamp(ID3D12GraphicsCommandList* list) {
        if (qheap_) list->EndQuery(qheap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, qn_++);
    }
};
} // namespace veyra::pipeline
