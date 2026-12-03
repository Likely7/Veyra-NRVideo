// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/pipeline/AmdFlowPyramid.h"
#include "veyra/Log.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <format>

namespace veyra::pipeline {
namespace {
float ub(uint32_t v) { return std::bit_cast<float>(v); }
uint32_t envU(const wchar_t* name, uint32_t def) {
    wchar_t v[16]{};
    return GetEnvironmentVariableW(name, v, 16) > 0 ? uint32_t(_wtoi(v)) : def;
}
uint32_t gridCount(uint32_t size, uint32_t win) {
    return size < win ? 1 : (size - win + win / 2 - 1) / (win / 2) + 1;
}

constexpr UINT kGrowSrvCount = 5;
constexpr UINT kGrowUavCount = 33;
constexpr UINT kGrowConstantCount = 60;

bool createThinGrowPass(ID3D12Device* device, ComputePass& pass)
{
    const auto start = std::chrono::steady_clock::now();
    std::vector<uint8_t> bytecode;
    const bool ready = pass.loadShader("AmdThinGrow.dxil", bytecode) &&
        pass.create(device, bytecode, kGrowSrvCount + kGrowUavCount, kGrowSrvCount, kGrowUavCount,
                    kGrowConstantCount, 0, true);
    const auto elapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    auto message = std::format("AmdThinGrow shader {} in {:.1f} ms", ready ? "prepared" : "failed", elapsedMs);
    if (ready) log::info("amd-pyr", message);
    else log::warn("amd-pyr", message);
    return ready;
}

bool bindPreparedThinGrowPass(ID3D12Device* device, const ComputePass& prepared, ComputePass& pass)
{
    ComPtr<ID3D12Device> shaderDevice;
    if (!prepared.rootSig || !prepared.pso || prepared.constantCount != kGrowConstantCount || prepared.hasExtraSrv ||
        FAILED(prepared.pso->GetDevice(IID_PPV_ARGS(&shaderDevice))) || shaderDevice.Get() != device) {
        log::warn("amd-pyr", "prepared AmdThinGrow shader is incompatible with this graph device");
        return false;
    }
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors = kGrowSrvCount + kGrowUavCount;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pass.heap)))) {
        log::warn("amd-pyr", "could not allocate the graph's AmdThinGrow descriptor heap");
        return false;
    }
    pass.rootSig = prepared.rootSig;
    pass.pso = prepared.pso;
    pass.constantCount = prepared.constantCount;
    pass.hasExtraSrv = prepared.hasExtraSrv;
    pass.increment = device->GetDescriptorHandleIncrementSize(heap.Type);
    log::info("amd-pyr", "AmdThinGrow using prepared shader");
    return true;
}
} // namespace

void AmdFlowPyramid::to(ID3D12GraphicsCommandList* list, ID3D12Resource* r, D3D12_RESOURCE_STATES s)
{
    auto& cur = state_[r];
    if (cur == s) return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, cur, s };
    list->ResourceBarrier(1, &b);
    cur = s;
}

void AmdFlowPyramid::uavBarrier(ID3D12GraphicsCommandList* list, ID3D12Resource* r)
{
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.UAV.pResource = r;
    list->ResourceBarrier(1, &b);
}

void AmdFlowPyramid::srv(ComputePass& p, UINT slot, ID3D12Resource* r, DXGI_FORMAT f)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC d{};
    d.Format = f;
    d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    d.Texture2D.MipLevels = 1;
    stager_.stageSrv(r, &d, p.heap.Get(), slot);
}

void AmdFlowPyramid::uav(ComputePass& p, UINT slot, ID3D12Resource* r, DXGI_FORMAT f)
{
    makeUav(device_, r, f, cpuHandleOf(p, slot));
}

bool AmdFlowPyramid::initialize(ID3D12Device* device, uint32_t fullW, uint32_t fullH, uint32_t gridW, uint32_t gridH,
                                ID3D12Resource* inputA, ID3D12Resource* inputB, ID3D12Resource* amdRaw,
                                bool objectMode)
{
    device_ = device; W_ = fullW; H_ = fullH; gw_ = gridW; gh_ = gridH;
    objectMode_ = objectMode;
    historyValid_ = false;
    if (!supportsPyramidExtent(W_, H_) || !inputA || !inputB || !amdRaw) {
        const auto message = std::format("unsupported size {}x{}", W_, H_);
        if (objectMode_) log::warn("amd-pyr", message);
        else log::error("amd-pyr", message);
        return false;
    }
    if (objectMode_) {
        if (gw_ != W_ / 8 || gh_ != H_ / 8 || uint64_t(gw_) * gh_ >= (1u << 17)) {
            log::warn("amd-pyr", std::format("object mode unsupported grid {}x{}", gw_, gh_));
            return false;
        }
        // The object passes read typed UAVs in these optional D3D12 formats.
        constexpr DXGI_FORMAT formats[] = { DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R16G16_FLOAT,
            DXGI_FORMAT_R16G16_SINT, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R8_UNORM };
        for (const auto format : formats) {
            D3D12_FEATURE_DATA_FORMAT_SUPPORT support{format};
            if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
                !(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD)) {
                log::warn("amd-pyr", std::format("object mode needs typed UAV loads for DXGI format {}", int(format)));
                return false;
            }
        }
    }
    if (!stager_.initialize(device, 64)) return false;
    const DXGI_FORMAT R = DXGI_FORMAT_R16_FLOAT, RG = DXGI_FORMAT_R32G32_FLOAT;
    for (int i = 0; i < 2; ++i) {
        half_[i] = makeTexture(device, W_ / 2, H_ / 2, R, true);
        quarter_[i] = makeTexture(device, W_ / 4, H_ / 4, R, true);
        eighth_[i] = makeTexture(device, W_ / 8, H_ / 8, R, true);
        temporal_[i] = makeTexture(device, gw_, gh_, RG, true);
        if (!half_[i] || !quarter_[i] || !eighth_[i] || !temporal_[i]) return false;
    }
    n0x_ = gridCount(W_, 1024);
    n0y_ = gridCount(H_, 1024);
    const uint32_t nw = n0x_ * n0y_;
    spec_ = makeTexture(device, 128 * nw, 256, RG, true);
    cross_ = makeTexture(device, 128 * nw, 128, RG, true);
    f0_ = makeTexture(device, n0x_, n0y_, RG, true);
    out_ = makeTexture(device, gw_, gh_, DXGI_FORMAT_R16G16_SINT, true);
    if (!spec_ || !cross_ || !f0_ || !out_) return false;

    uint32_t ws = 8, step0 = 16, step64 = 4;
    if (!objectMode_) {
        ws = envU(L"VEYRA_AMD_PYR_STEP", ws);
        step0 = envU(L"VEYRA_AMD_PYR_STEP0", step0);
        step64 = envU(L"VEYRA_AMD_PYR_STEP64", step64);
        cstep_ = envU(L"VEYRA_AMD_PYR_CSTEP", 4);
        cstep32_ = envU(L"VEYRA_AMD_PYR_CSTEP32", 4);
        trad_ = envU(L"VEYRA_AMD_PYR_TRAD", 2);
        farT_ = envU(L"VEYRA_AMD_PYR_FAR_T", 800);
        farA_ = envU(L"VEYRA_AMD_PYR_FAR_A", 300);
    }
    const uint32_t L[5][4] = {
        {1024, 2, 4, step0},
        {512, 4, 4, ws},
        {256, 2, 4, ws},
        {128, 2, 3, ws},
        {64, 2, 2, step64}
    };
    for (int l = 0; l < 5; ++l) {
        auto& lv = levels_[l];
        lv.win = L[l][0]; lv.scale = L[l][1]; lv.radius = L[l][2]; lv.step = L[l][3];
        lv.nx = gridCount(W_, lv.win); lv.ny = gridCount(H_, lv.win);
        lv.field = makeTexture(device, lv.nx, lv.ny, RG, true);
        if (!lv.field) return false;
    }
    for (auto* r : { half_[0].Get(), half_[1].Get(), quarter_[0].Get(), quarter_[1].Get(), eighth_[0].Get(), eighth_[1].Get(),
                     temporal_[0].Get(), temporal_[1].Get(), spec_.Get(), cross_.Get(), f0_.Get() })
        state_[r] = D3D12_RESOURCE_STATE_COMMON;
    for (auto& lv : levels_) state_[lv.field.Get()] = D3D12_RESOURCE_STATE_COMMON;

    std::vector<uint8_t> cs;
    // Two ping-pong descriptor sets (stride 4) on luma_ so EnhanceGraph's zero-copy
    // nvofInA_/nvofInB_ alternation requires no frame copy.
    if (!luma_.loadShader("AmdPyrLuma.dxil", cs) || !luma_.create(device, cs, 8, 2, 2)) return false;
    if (!down_.loadShader("AmdPyrDown.dxil", cs) || !down_.create(device, cs, 8, 2, 2)) return false;
    if (!fft_.loadShader("AmdPhaseFft.dxil", cs) || !fft_.create(device, cs, 4, 2, 2)) return false;
    if (!crossPass_.loadShader("AmdPhaseCross.dxil", cs) || !crossPass_.create(device, cs, 2, 1, 1)) return false;
    if (!argmax_.loadShader("AmdPhaseArgmax.dxil", cs) || !argmax_.create(device, cs, 2, 1, 1)) return false;
    if (!search_.loadShader("AmdObjectWinSearch.dxil", cs) ||
        !search_.create(device, cs, 20, 3, 1, 16)) return false;
    if (!final_.loadShader("AmdObjectFlowFinal.dxil", cs) ||
        !final_.create(device, cs, 14, 5, 2, 16)) return false;

    for (UINT swap = 0; swap < 2; ++swap) {
        const UINT base = swap * 4;
        auto* prevColor = swap ? inputB : inputA;
        auto* curColor = swap ? inputA : inputB;
        srv(luma_, base + 0, prevColor, DXGI_FORMAT_B8G8R8A8_UNORM);
        srv(luma_, base + 1, curColor, DXGI_FORMAT_B8G8R8A8_UNORM);
        uav(luma_, base + 2, half_[0].Get(), R);
        uav(luma_, base + 3, half_[1].Get(), R);
    }
    srv(down_, 0, half_[0].Get(), R); srv(down_, 1, half_[1].Get(), R);
    uav(down_, 2, quarter_[0].Get(), R); uav(down_, 3, quarter_[1].Get(), R);
    srv(down_, 4, quarter_[0].Get(), R); srv(down_, 5, quarter_[1].Get(), R);
    uav(down_, 6, eighth_[0].Get(), R); uav(down_, 7, eighth_[1].Get(), R);
    srv(fft_, 0, eighth_[1].Get(), R); srv(fft_, 1, eighth_[0].Get(), R);
    uav(fft_, 2, spec_.Get(), RG); uav(fft_, 3, cross_.Get(), RG);
    srv(crossPass_, 0, spec_.Get(), RG); uav(crossPass_, 1, cross_.Get(), RG);
    srv(argmax_, 0, cross_.Get(), RG); uav(argmax_, 1, f0_.Get(), RG);
    for (int l = 0; l < 5; ++l) {
        const UINT b = l * 4;
        ID3D12Resource* c = levels_[l].scale == 4 ? quarter_[1].Get() : half_[1].Get();
        ID3D12Resource* p = levels_[l].scale == 4 ? quarter_[0].Get() : half_[0].Get();
        srv(search_, b, c, R); srv(search_, b + 1, p, R);
        srv(search_, b + 2, l == 0 ? f0_.Get() : levels_[l - 1].field.Get(), RG);
        uav(search_, b + 3, levels_[l].field.Get(), RG);
    }
    for (int q = 0; q < 2; ++q) {
        const UINT b = q * 7;
        srv(final_, b, half_[1].Get(), R); srv(final_, b + 1, half_[0].Get(), R);
        srv(final_, b + 2, levels_[4].field.Get(), RG); srv(final_, b + 3, temporal_[q ^ 1].Get(), RG);
        srv(final_, b + 4, amdRaw, DXGI_FORMAT_R16G16_SINT);
        uav(final_, b + 5, out_.Get(), DXGI_FORMAT_R16G16_SINT);
        uav(final_, b + 6, temporal_[q].Get(), RG);
    }
    ready_ = true;
    log::info("amd-pyr", std::format("flow pyramid ready {}x{} grid {}x{} level0 windows {}x{} search step {} cost step {}/{} temporal radius {}",
        W_, H_, gw_, gh_, n0x_, n0y_, ws, cstep_, cstep32_, trad_));
    return true;
}

bool AmdFlowPyramid::enableProfile(uint64_t ticksPerSecond)
{
    D3D12_QUERY_HEAP_DESC qd{}; qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP; qd.Count = 40;
    if (FAILED(device_->CreateQueryHeap(&qd, IID_PPV_ARGS(&qheap_)))) return false;
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = 40 * 8;
    rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&qread_)))) return false;
    qfreq_ = ticksPerSecond;
    return true;
}

std::vector<double> AmdFlowPyramid::stageMs() const
{
    std::vector<double> out;
    if (!qread_ || qn_ < 2) return out;
    uint64_t* t = nullptr;
    D3D12_RANGE r{ 0, 40 * 8 };
    if (FAILED(qread_->Map(0, &r, reinterpret_cast<void**>(&t)))) return out;
    for (UINT i = 1; i < qn_; ++i) out.push_back(double(t[i] - t[i - 1]) * 1000.0 / double(qfreq_));
    D3D12_RANGE none{ 0, 0 };
    qread_->Unmap(0, &none);
    return out;
}

bool AmdFlowPyramid::prepareObjectShader(ID3D12Device* device, ComputePass& prepared)
{
    ComputePass candidate;
    if (!device || !createThinGrowPass(device, candidate)) return false;
    candidate.heap.Reset();
    candidate.increment = 0;
    prepared = std::move(candidate);
    return true;
}

bool AmdFlowPyramid::enablePlane(uint32_t workW, uint32_t workH, const ComputePass* prepared)
{
    if (!ready_ || !workW || !workH) return false;
    workW_ = workW; workH_ = workH;
    if (!objectMode_) {
        wchar_t v[16]{};
        if (GetEnvironmentVariableW(L"VEYRA_AMD_PLANE_TR", v, 16) > 0) planeTr_ = float(_wtof(v));
    }
    uint32_t blurPx = 48u;
    {
        wchar_t v[16]{};
        if (GetEnvironmentVariableW(L"VEYRA_AMD_PLANE_BLUR", v, 16) > 0) {
            const int parsed = _wtoi(v);
            if (parsed <= 0) blurPx = 0u;
            else if (parsed >= 4) blurPx = uint32_t(std::clamp(parsed, 4, 128));
        }
    }
    const bool depthObjOff = []() {
        wchar_t v[8]{};
        return GetEnvironmentVariableW(L"VEYRA_AMD_XESS_DEPTH_OBJ", v, 8) > 0 && v[0] == L'0';
    }();
    blurRadius_ = blurPx > 0 ? std::max(1u, blurPx / 4u) : 0u;
    blurMaskOn_ = objectMode_ && !depthObjOff;

    const DXGI_FORMAT RG = DXGI_FORMAT_R32G32_FLOAT, R = DXGI_FORMAT_R16_FLOAT;
    plane_ = makeTexture(device_, gw_, gh_, RG, true);
    motion_ = makeTexture(device_, workW_, workH_, DXGI_FORMAT_R16G16_FLOAT, true);
    if (!plane_ || !motion_) {
        dropPlanes();
        return false;
    }
    state_[plane_.Get()] = D3D12_RESOURCE_STATE_COMMON;
    state_[motion_.Get()] = D3D12_RESOURCE_STATE_COMMON;
    std::vector<uint8_t> cs;
    if (!planeFit_.loadShader("AmdObjectPlaneFit.dxil", cs) ||
        !planeFit_.create(device_, cs, 10, 4, 1, 12) ||
        !planeExpand_.loadShader("AmdObjectPlaneExpand.dxil", cs) ||
        !planeExpand_.create(device_, cs, 2, 1, 1, 12)) {
        dropPlanes();
        return false;
    }
    for (int q = 0; q < 2; ++q) {
        const UINT b = q * 5;
        srv(planeFit_, b, half_[1].Get(), R); srv(planeFit_, b + 1, half_[0].Get(), R);
        srv(planeFit_, b + 2, temporal_[q].Get(), RG); srv(planeFit_, b + 3, levels_[4].field.Get(), RG);
        uav(planeFit_, b + 4, plane_.Get(), RG);
    }
    if (objectMode_) {
        if (!enableObjectPlanes(prepared)) {
            dropPlanes();
            return false;
        }
    } else if (blurRadius_ > 0) {
        if (!supportsTypedUavLoad(device_, RG) || !supportsTypedUavLoad(device_, DXGI_FORMAT_R16G16_FLOAT) ||
            !enableMotionBlur(false)) {
            log::warn("amd-pyr", "plain plane 48px motion blur unavailable; using unblurred affine planes");
            for (auto& texture : blurTextures_) {
                if (texture) state_.erase(texture.Get());
                texture.Reset();
            }
            motionBlur_ = {};
            blurRadius_ = 0;
        }
    }
    auto* fittedMotion = objectMode_ ? thinUavs_[kThinFieldSlot].Get() : plane_.Get();
    srv(planeExpand_, 0, fittedMotion, RG);
    uav(planeExpand_, 1, motion_.Get(), DXGI_FORMAT_R16G16_FLOAT);
    log::info("amd-pyr", std::format("plane models on: tiles 16x16 blocks, residual threshold {}, motion {}x{}, object={}, blur={}px, maskBlur={}",
        planeTr_, workW_, workH_, objectMode_, planeBlurActive() ? blurRadius_ * 4u : 0u, objectMaskBlurActive()));
    return true;
}

void AmdFlowPyramid::dropPlanes()
{
    auto release = [&](auto& texture) {
        if (texture) state_.erase(texture.Get());
        texture.Reset();
    };
    release(plane_);
    release(motion_);
    for (auto& texture : thinUavs_) release(texture);
    for (auto& texture : blurTextures_) release(texture);
    planeFit_ = {};
    planeExpand_ = {};
    thinGrow_ = {};
    motionBlur_ = {};
    objectMemoryParity_ = 0;
    blurRadius_ = 0;
    blurMaskOn_ = false;
    resetHistory();
}

bool AmdFlowPyramid::enableMotionBlur(bool masked)
{
    constexpr auto r = DXGI_FORMAT_R16_FLOAT;
    constexpr auto rg = DXGI_FORMAT_R32G32_FLOAT;
    constexpr auto rgba = DXGI_FORMAT_R32G32B32A32_FLOAT;
    constexpr auto expandedMotion = DXGI_FORMAT_R16G16_FLOAT;
    constexpr auto mask = DXGI_FORMAT_R8_UNORM;
    std::vector<uint8_t> cs;
    if (!motionBlur_.loadShader("AmdMotionBlur.dxil", cs) ||
        !motionBlur_.create(device_, cs, 11, 1, 10, 20)) {
        log::warn("amd-pyr", "could not initialize AmdMotionBlur compute pass");
        return false;
    }
    const uint32_t blurW = (workW_ + 3) / 4, blurH = (workH_ + 3) / 4;
    const UINT activeBlurSlots = masked ? UINT(blurTextures_.size()) : 2u;
    for (UINT slot = 0; slot < blurTextures_.size(); ++slot) {
        const auto format = slot < 2 ? rg : rgba;
        auto& texture = blurTextures_[slot];
        if (slot < activeBlurSlots) {
            texture = makeTexture(device_, blurW, blurH, format, true);
            if (!texture) {
                log::warn("amd-pyr", "could not allocate AmdMotionBlur scratch textures");
                return false;
            }
            state_[texture.Get()] = D3D12_RESOURCE_STATE_COMMON;
        }
        uav(motionBlur_, slot + 2, texture.Get(), format);
    }
    // Bind a valid non-null Texture2D<float> in NPSR state for unused t0 in plain mode.
    srv(motionBlur_, 0, masked ? objectMask() : half_[0].Get(), masked ? mask : r);
    uav(motionBlur_, 1, motion_.Get(), expandedMotion);
    uav(motionBlur_, 6, masked ? objectConfidence() : nullptr, rgba);
    uav(motionBlur_, 7, nullptr, expandedMotion);  // unused plain-motion texture
    uav(motionBlur_, 8, masked ? plane_.Get() : nullptr, rg);
    uav(motionBlur_, 9, nullptr, rg);  // optional edge-ramp mode is off
    uav(motionBlur_, 10, nullptr, rg);
    return true;
}

// Adapted from elefterian's #391 object-8 release (GPL-3.0-only,
// 32bd05cbbfbe2454e6bc5a488d5e147394e0d90e). The native switch uses the
// release launcher's settings, without its experimental or diagnostic knobs.
bool AmdFlowPyramid::enableObjectPlanes(const ComputePass* prepared)
{
    constexpr auto r = DXGI_FORMAT_R16_FLOAT;
    constexpr auto rg = DXGI_FORMAT_R32G32_FLOAT;
    constexpr auto rgba = DXGI_FORMAT_R32G32B32A32_FLOAT;
    constexpr auto uint1 = DXGI_FORMAT_R32_UINT;
    constexpr auto float1 = DXGI_FORMAT_R32_FLOAT;
    constexpr auto rawMotion = DXGI_FORMAT_R16G16_SINT;
    constexpr auto mask = DXGI_FORMAT_R8_UNORM;
    const bool growReady = prepared ? bindPreparedThinGrowPass(device_, *prepared, thinGrow_) :
        createThinGrowPass(device_, thinGrow_);
    if (!growReady) {
        log::warn("amd-pyr", "object mode could not initialize AmdThinGrow compute pass");
        return false;
    }

    const uint32_t cellsWide = (gw_ + 7) / 8, cellsHigh = (gh_ + 7) / 8;
    struct Binding { uint32_t width, height; DXGI_FORMAT format; };
    const std::array<Binding, kGrowUavCount> bindings{{
        {0, 0, rawMotion},                 // u0  pyramid output, owned by the base pass
        {cellsWide, cellsHigh, rgba},       // u1  background reference
        {gw_, gh_, rgba},                  // u2  candidate costs
        {gw_, gh_, uint1},                 // u3  union-find parents
        {gw_, gh_, uint1},                 // u4  component labels
        {gw_, gh_, uint1},                 // u5  component sizes
        {8, 1, uint1},                     // u6  counters and bounding box
        {4096, 1, uint1},                  // u7  object fit reductions
        {2, 1, rgba},                      // u8  fitted object model
        {gw_, gh_, rgba},                  // u9  object state ping
        {gw_, gh_, rgba},                  // u10 object state pong
        {gw_, gh_, uint1},                 // u11 nearest-object propagation ping
        {gw_, gh_, uint1},                 // u12 nearest-object propagation pong
        {gw_, gh_, rgba},                  // u13 current growth round
        {gw_, gh_, rgba},                  // u14 per-block object field
        {gw_, gh_, rg},                    // u15 base field
        {gw_, gh_, rg},                    // u16 resulting block field
        {16384, 1, uint1},                 // u17 growth candidates
        {gw_, gh_, mask},                  // u18 published object mask
        {0, 0, rg},                        // u19 optional margin (off)
        {0, 0, mask},                      // u20 optional debug tint (off)
        {gw_, gh_, float1},                // u21 memory ping
        {gw_, gh_, float1},                // u22 memory pong
        {2, 1, rgba},                      // u23 retained object model
        {gw_ * 4, gh_, uint1},             // u24 per-component location and memory sums
        {2, 1, rgba},                      // u25 camera model
        {1, 1, rgba},                      // u26 published confidence
        {gw_, gh_, float1},                // u27 closing pass ping
        {gw_, gh_, float1},                // u28 closing pass pong
        {gw_, gh_, float1},                // u29 filled mask
        {0, 0, float1},                    // u30 optional edge flood (off)
        {gw_, gh_, rgba},                  // u31 per-block object motion
        {gw_, gh_, float1},                // u32 screen-pinned blocks
    }};
    for (UINT slot = 1; slot < kGrowUavCount; ++slot) {
        const auto& binding = bindings[slot];
        auto& texture = thinUavs_[slot];
        if (binding.width) {
            texture = makeTexture(device_, binding.width, binding.height, binding.format, true);
            if (!texture) {
                log::warn("amd-pyr", std::format("object mode could not allocate scratch UAV {}", slot));
                return false;
            }
            state_[texture.Get()] = D3D12_RESOURCE_STATE_COMMON;
        }
        uav(thinGrow_, kGrowSrvCount + slot, texture.Get(), binding.format);
    }
    srv(thinGrow_, 0, half_[1].Get(), r);
    srv(thinGrow_, 1, half_[0].Get(), r);
    srv(thinGrow_, 2, quarter_[1].Get(), r);
    srv(thinGrow_, 3, quarter_[0].Get(), r);
    srv(thinGrow_, 4, plane_.Get(), rg);
    uav(thinGrow_, kGrowSrvCount, out_.Get(), rawMotion);

    if (blurRadius_ > 0 && !enableMotionBlur(true)) {
        log::warn("amd-pyr", "object mode could not initialize AmdMotionBlur");
        return false;
    }
    log::info("amd-pyr", std::format("object mode ready: temporal foreground with {}px {} blur",
        planeBlurActive() ? blurRadius_ * 4u : 0u, objectMaskBlurActive() ? "masked background" : "plain"));
    return true;
}

void AmdFlowPyramid::dispatchMotionBlur(ID3D12GraphicsCommandList* list, bool masked)
{
    if (!planeBlurActive()) return;
    constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    for (const auto& texture : blurTextures_) {
        if (texture) to(list, texture.Get(), write);
    }
    const uint32_t workGroupsX = (workW_ + 15) / 16, workGroupsY = (workH_ + 15) / 16;
    const uint32_t blurW = (workW_ + 3) / 4, blurH = (workH_ + 3) / 4;
    for (uint32_t stage = 0; stage < 4; ++stage) {
        const float blur[20] = {
            ub(workW_), ub(workH_), ub(blurW), ub(blurH), ub(stage), ub(blurRadius_), blurRadius_ / 2.0f,
            masked ? 1.0f : 0.0f,
            ub(gw_), ub(gh_), ub(W_), ub(H_), -1.0f, 0, 0, 0, 0.22f, 0.30f, 0.06f, 0,
        };
        motionBlur_.bind(list, blur, gpuHandleOf(motionBlur_, 0).ptr, gpuHandleOf(motionBlur_, 1).ptr);
        if (stage == 3) list->Dispatch(workGroupsX, workGroupsY, 1);
        else list->Dispatch((blurW + 15) / 16, (blurH + 15) / 16, 1);
        uavBarrier(list, nullptr);
    }
}

void AmdFlowPyramid::dispatchObjectPlanes(ID3D12GraphicsCommandList* list, bool temporalValid)
{
    constexpr auto common = D3D12_RESOURCE_STATE_COMMON;
    constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    constexpr auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    for (const auto& texture : thinUavs_) {
        if (texture) to(list, texture.Get(), write);
    }

    const uint32_t blocksX = (gw_ + 7) / 8, blocksY = (gh_ + 7) / 8;
    const uint32_t tilesX = (blocksX + 7) / 8, tilesY = (blocksY + 7) / 8;
    uint32_t foregroundState = 0;
    bool fusePinCheck = false;
    auto grow = [&](uint32_t stage, uint32_t arg, uint32_t groupsX, uint32_t groupsY) {
        const float constants[60] = {
            ub(gw_), ub(gh_), ub(W_ / 2), ub(H_ / 2), ub(W_ / 4), ub(H_ / 4),
            ub(stage), ub(arg), ub(blocksX), ub(blocksY),
            250.0f / 8.0f, 12.0f, 0.5f, 10.0f, 12.0f, ub(30), // growth reach, agreement, costs, min. size
            ub(workW_), ub(workH_), 0, 0,                       // extra margin disabled
            1.0f, temporalValid ? 0.75f : 0.0f, 0.3f, ub(objectMemoryParity_),
            3.0f, 2.0f, 0.25f, 0.30f,                         // seed threshold and centre ellipse
            1.0f, 1.0f, -1.0f, 1.0f,                         // camera model and measured confidence
            1.0f, 2.0f, 48.0f, 4.0f,                         // close holes and remove isolated parts
            2.0f, 4.0f, 1.0f, 1.0f,                          // seed background, vector search and pin test
            0.4f, 16.0f, 0, 0.6f,                            // screen-pinned vector bounds
            0.1f, 1.0f, 0, 0,                                // growth cost ratio
            0, 20.0f, 0, 0,                                  // optional vector choices disabled
            0, 0, fusePinCheck ? 1.0f : 0.0f, 0,
            0, 0, 0, 0,
        };
        thinGrow_.bind(list, constants, gpuHandleOf(thinGrow_, 0).ptr, gpuHandleOf(thinGrow_, 5).ptr);
        list->Dispatch(groupsX, groupsY, 1);
        uavBarrier(list, nullptr);
    };
    auto blocks = [&](uint32_t stage, uint32_t arg = 0) { grow(stage, arg, blocksX, blocksY); };
    auto labelParts = [&] {
        blocks(3);   // Union-find links
        blocks(18);  // Resolve component labels
    };

    // Fit background motion, select a central foreground component, then fit its motion.
    grow(0, 0, blocksX, blocksY);
    grow(1, 0, blocksX, blocksY);
    grow(25, 0, tilesX, tilesY);
    grow(26, 0, 1, 1);
    blocks(2);
    labelParts();
    blocks(4, 1);
    blocks(5, 1);
    blocks(6, 1);
    grow(7, 0, 300, 1);
    grow(8, 0, 1, 1);

    // Grow the component using searched vectors and two passes over its border.
    for (uint32_t round = 0; round < 3; ++round) {
        blocks(9, foregroundState);
        grow(16, 0, tilesX, tilesY);
        uint32_t tileParity = 0;
        for (const uint32_t step : {4u, 2u, 1u}) {
            grow(17, step | (tileParity << 8), tilesX, tilesY);
            tileParity ^= 1u;
        }
        blocks(11, foregroundState | (tileParity << 1));
        grow(15, 0, 128, 128);
        blocks(12, foregroundState);
        foregroundState ^= 1u;
        blocks(13, foregroundState);
        foregroundState ^= 1u;
        blocks(13, foregroundState);
        foregroundState ^= 1u;
    }

    // Refit the foreground model, blend temporal memory, and close small holes.
    blocks(14, foregroundState);
    blocks(36, foregroundState);
    grow(37, 0, 1, 1);
    grow(24, 0, 1, 1);
    fusePinCheck = true;
    blocks(23, foregroundState);
    blocks(41, foregroundState);
    blocks(28, foregroundState);
    blocks(29, foregroundState);
    blocks(30);
    labelParts();
    blocks(31, foregroundState);
    blocks(32);
    blocks(33, foregroundState);

    // Keep the best screen-pinned part and publish its mask and confidence.
    blocks(38, foregroundState);
    blocks(40, foregroundState);
    blocks(42, foregroundState);
    labelParts();
    blocks(44, foregroundState);
    blocks(32);
    blocks(43, foregroundState);
    grow(27, 0, 1, 1);
    blocks(20, foregroundState);
    objectMemoryParity_ ^= 1u;

    to(list, thinUavs_[kThinFieldSlot].Get(), read);
    to(list, motion_.Get(), write);
    const float expand[12] = {
        ub(gw_), ub(gh_), ub(W_), ub(H_), ub(workW_), ub(workH_), 0, 0,
        0.22f, 0.30f, 0.06f, 0,
    };
    const uint32_t workGroupsX = (workW_ + 15) / 16, workGroupsY = (workH_ + 15) / 16;
    planeExpand_.bind(list, expand, gpuHandleOf(planeExpand_, 0).ptr, gpuHandleOf(planeExpand_, 1).ptr);
    list->Dispatch(workGroupsX, workGroupsY, 1);
    uavBarrier(list, motion_.Get());

    // The 48-pixel Gaussian is run at quarter resolution. The last pass
    // preserves the object's own vectors and applies the confidence blend
    // when blurMaskOn_ is enabled (or plain 48px blur when VEYRA_AMD_XESS_DEPTH_OBJ=0).
    if (planeBlurActive()) {
        to(list, objectMask(), read);
        to(list, plane_.Get(), write);
        dispatchMotionBlur(list, blurMaskOn_);
        to(list, plane_.Get(), read);
    }
    to(list, motion_.Get(), common);
    to(list, objectMask(), common);
    to(list, objectConfidence(), common);
}

void AmdFlowPyramid::dispatch(ID3D12GraphicsCommandList* list, bool temporalValid, bool swapInputs)
{
    if (!ready_) return;
    temporalValid = temporalValid && historyValid_;
    qn_ = 0; stamp(list);
    const auto NPSR = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, U = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    auto batch = [&](std::initializer_list<std::pair<ID3D12Resource*, D3D12_RESOURCE_STATES>> items) {
        D3D12_RESOURCE_BARRIER b[8]{};
        UINT n = 0;
        for (const auto& [r, s] : items) {
            auto& cur = state_[r];
            if (cur == s) continue;
            b[n].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b[n++].Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, cur, s };
            cur = s;
        }
        if (n) list->ResourceBarrier(n, b);
    };

    // 1. Luma pyramid (1/2 -> 1/4 -> 1/8)
    batch({ {half_[0].Get(), U}, {half_[1].Get(), U} });
    {
        const UINT lBase = swapInputs ? 4u : 0u;
        const float c[8] = { ub(W_ / 2), ub(H_ / 2) };
        luma_.bind(list, c, gpuHandleOf(luma_, lBase).ptr, gpuHandleOf(luma_, lBase + 2).ptr);
        list->Dispatch((W_ / 2 + 15) / 16, (H_ / 2 + 15) / 16, 1);
    }
    batch({ {half_[0].Get(), NPSR}, {half_[1].Get(), NPSR}, {quarter_[0].Get(), U}, {quarter_[1].Get(), U} });
    {
        const float c[8] = { ub(W_ / 4), ub(H_ / 4) };
        down_.bind(list, c, gpuHandleOf(down_, 0).ptr, gpuHandleOf(down_, 2).ptr);
        list->Dispatch((W_ / 4 + 15) / 16, (H_ / 4 + 15) / 16, 1);
    }
    batch({ {quarter_[0].Get(), NPSR}, {quarter_[1].Get(), NPSR}, {eighth_[0].Get(), U}, {eighth_[1].Get(), U} });
    {
        const float c[8] = { ub(W_ / 8), ub(H_ / 8) };
        down_.bind(list, c, gpuHandleOf(down_, 4).ptr, gpuHandleOf(down_, 6).ptr);
        list->Dispatch((W_ / 8 + 15) / 16, (H_ / 8 + 15) / 16, 1);
    }
    batch({ {eighth_[0].Get(), NPSR}, {eighth_[1].Get(), NPSR}, {spec_.Get(), U}, {cross_.Get(), U} });
    stamp(list);

    // 2. Level 0: 1024px window phase correlation on 1/8 luma via 128x128 FFT
    const uint32_t nw = n0x_ * n0y_;
    auto fft = [&](uint32_t mode, uint32_t images) {
        const float c[8] = { ub(mode), ub(n0x_), ub(W_ / 8), ub(H_ / 8) };
        fft_.bind(list, c, gpuHandleOf(fft_, 0).ptr, gpuHandleOf(fft_, 2).ptr);
        list->Dispatch(128, nw, images);
        uavBarrier(list, mode < 2 ? spec_.Get() : cross_.Get());
    };
    fft(0, 2); fft(1, 2);
    to(list, spec_.Get(), NPSR);
    {
        const float c[8] = { ub(nw) };
        crossPass_.bind(list, c, gpuHandleOf(crossPass_, 0).ptr, gpuHandleOf(crossPass_, 1).ptr);
        list->Dispatch((128 * nw + 15) / 16, 8, 1);
        uavBarrier(list, cross_.Get());
    }
    to(list, spec_.Get(), U);
    fft(2, 1); fft(3, 1);
    batch({ {cross_.Get(), NPSR}, {f0_.Get(), U} });
    {
        const float c[8] = { ub(n0x_) };
        argmax_.bind(list, c, gpuHandleOf(argmax_, 0).ptr, gpuHandleOf(argmax_, 1).ptr);
        list->Dispatch(nw, 1, 1);
    }
    to(list, f0_.Get(), NPSR);
    stamp(list);

    // 3. Constrained coarse-to-fine window searches (1024 -> 512 -> 256 -> 128 -> 64)
    for (int l = 0; l < 5; ++l) {
        auto& lv = levels_[l];
        const uint32_t pw = l == 0 ? 1024 : levels_[l - 1].win;
        const uint32_t pnx = l == 0 ? n0x_ : levels_[l - 1].nx;
        const uint32_t pny = l == 0 ? n0y_ : levels_[l - 1].ny;
        to(list, lv.field.Get(), U);
        const auto side = 2 * lv.radius + 1;
        const uint32_t windowsPerGroup = 128 / std::bit_ceil(side * side);
        const float c[16] = { ub(W_ / lv.scale), ub(H_ / lv.scale), ub(lv.scale), ub(lv.win), ub(W_), ub(H_), ub(lv.nx), ub(lv.ny),
                              ub(pw), ub(pnx), ub(pny), ub(lv.radius), ub(lv.step), ub(windowsPerGroup), 0, 0 };
        search_.bind(list, c, gpuHandleOf(search_, l * 4).ptr, gpuHandleOf(search_, l * 4 + 3).ptr);
        list->Dispatch((lv.nx + windowsPerGroup - 1) / windowsPerGroup, lv.ny, 1);
        to(list, lv.field.Get(), NPSR);
        stamp(list);
    }

    // 4. Per-block candidate arbitration: temporal prediction, pyramid, FidelityFX raw
    const uint32_t q = parity_;
    batch({ {temporal_[q ^ 1].Get(), NPSR}, {temporal_[q].Get(), U} });
    const auto& f = levels_[4];
    const float c[16] = { ub(gw_), ub(gh_), ub(W_ / 2), ub(H_ / 2), ub(W_), ub(H_), ub(f.win), ub(f.nx), ub(f.ny),
                          ub(temporalValid ? 1u : 0u), 0.8f, 0.7f, ub(cstep_), ub(trad_), ub(cstep32_), ub(farT_ | (farA_ << 16)) };
    final_.bind(list, c, gpuHandleOf(final_, q * 7).ptr, gpuHandleOf(final_, q * 7 + 5).ptr);
    list->Dispatch((gw_ + 7) / 8, (gh_ + 7) / 8, 1);
    uavBarrier(list, out_.Get());
    to(list, temporal_[q].Get(), NPSR);
    stamp(list);

    // 5. Optional per-tile affine plane fit + per-pixel work-extent motion
    if (plane_) {
        to(list, plane_.Get(), U);
        const auto& l64 = levels_[4];
        const float pc[12] = { ub(gw_), ub(gh_), ub(W_ / 2), ub(H_ / 2), ub(W_), ub(H_), ub(l64.win), ub(l64.nx), ub(l64.ny), planeTr_, 0, 0 };
        planeFit_.bind(list, pc, gpuHandleOf(planeFit_, q * 5).ptr, gpuHandleOf(planeFit_, q * 5 + 4).ptr);
        list->Dispatch((gw_ + 15) / 16, (gh_ + 15) / 16, 1);
        if (objectMode_) {
            to(list, plane_.Get(), NPSR);
            dispatchObjectPlanes(list, temporalValid);
        } else {
            batch({ {plane_.Get(), NPSR}, {motion_.Get(), U} });
            const float ec[12] = {
                ub(gw_), ub(gh_), ub(W_), ub(H_), ub(workW_), ub(workH_), 0, 0,
                0.22f, 0.30f, 0.06f, 0,
            };
            planeExpand_.bind(list, ec, gpuHandleOf(planeExpand_, 0).ptr, gpuHandleOf(planeExpand_, 1).ptr);
            list->Dispatch((workW_ + 15) / 16, (workH_ + 15) / 16, 1);
            if (planeBlurActive()) {
                uavBarrier(list, motion_.Get());
                dispatchMotionBlur(list, false);
            }
            to(list, motion_.Get(), D3D12_RESOURCE_STATE_COMMON);
        }
        stamp(list);
    }
    if (qheap_) list->ResolveQueryData(qheap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, qn_, qread_.Get(), 0);
    historyValid_ = true;
    parity_ ^= 1;
}
} // namespace veyra::pipeline
