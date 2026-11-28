// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/pipeline/AmdFlowPyramid.h"
#include "veyra/Log.h"
#include <bit>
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
                                ID3D12Resource* inputA, ID3D12Resource* inputB, ID3D12Resource* amdRaw)
{
    device_ = device; W_ = fullW; H_ = fullH; gw_ = gridW; gh_ = gridH;
    if (W_ % 8 || H_ % 8 || W_ < 1024 || H_ < 1024 || !inputA || !inputB || !amdRaw) {
        log::error("amd-pyr", std::format("unsupported size {}x{}", W_, H_));
        return false;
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

    const uint32_t ws = envU(L"VEYRA_AMD_PYR_STEP", 8);
    cstep_ = envU(L"VEYRA_AMD_PYR_CSTEP", 4);
    cstep32_ = envU(L"VEYRA_AMD_PYR_CSTEP32", 4);
    trad_ = envU(L"VEYRA_AMD_PYR_TRAD", 2);
    farT_ = envU(L"VEYRA_AMD_PYR_FAR_T", 800);
    farA_ = envU(L"VEYRA_AMD_PYR_FAR_A", 300);
    const uint32_t L[5][4] = {
        {1024, 2, 4, envU(L"VEYRA_AMD_PYR_STEP0", 16)},
        {512, 4, 4, ws},
        {256, 2, 4, ws},
        {128, 2, 3, ws},
        {64, 2, 2, envU(L"VEYRA_AMD_PYR_STEP64", 4)}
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
    if (!search_.loadShader("AmdWinSearch.dxil", cs) || !search_.create(device, cs, 20, 3, 1, 16)) return false;
    if (!final_.loadShader("AmdFlowFinal.dxil", cs) || !final_.create(device, cs, 14, 5, 2, 16)) return false;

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

bool AmdFlowPyramid::enablePlane(uint32_t workW, uint32_t workH)
{
    if (!ready_ || !workW || !workH) return false;
    workW_ = workW; workH_ = workH;
    {
        wchar_t v[16]{};
        if (GetEnvironmentVariableW(L"VEYRA_AMD_PLANE_TR", v, 16) > 0) planeTr_ = float(_wtof(v));
    }
    const DXGI_FORMAT RG = DXGI_FORMAT_R32G32_FLOAT, R = DXGI_FORMAT_R16_FLOAT;
    plane_ = makeTexture(device_, gw_, gh_, RG, true);
    motion_ = makeTexture(device_, workW_, workH_, DXGI_FORMAT_R16G16_FLOAT, true);
    if (!plane_ || !motion_) return false;
    state_[plane_.Get()] = D3D12_RESOURCE_STATE_COMMON;
    state_[motion_.Get()] = D3D12_RESOURCE_STATE_COMMON;
    std::vector<uint8_t> cs;
    if (!planeFit_.loadShader("AmdPlaneFit.dxil", cs) || !planeFit_.create(device_, cs, 10, 4, 1, 12)) return false;
    if (!planeExpand_.loadShader("AmdPlaneExpand.dxil", cs) || !planeExpand_.create(device_, cs, 2, 1, 1, 8)) return false;
    for (int q = 0; q < 2; ++q) {
        const UINT b = q * 5;
        srv(planeFit_, b, half_[1].Get(), R); srv(planeFit_, b + 1, half_[0].Get(), R);
        srv(planeFit_, b + 2, temporal_[q].Get(), RG); srv(planeFit_, b + 3, levels_[4].field.Get(), RG);
        uav(planeFit_, b + 4, plane_.Get(), RG);
    }
    srv(planeExpand_, 0, plane_.Get(), RG);
    uav(planeExpand_, 1, motion_.Get(), DXGI_FORMAT_R16G16_FLOAT);
    log::info("amd-pyr", std::format("plane models on: tiles 16x16 blocks, residual threshold {}, motion {}x{}",
        planeTr_, workW_, workH_));
    return true;
}

void AmdFlowPyramid::dispatch(ID3D12GraphicsCommandList* list, bool temporalValid, bool swapInputs)
{
    if (!ready_) return;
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
        const float c[16] = { ub(W_ / lv.scale), ub(H_ / lv.scale), ub(lv.scale), ub(lv.win), ub(W_), ub(H_), ub(lv.nx), ub(lv.ny),
                              ub(pw), ub(pnx), ub(pny), ub(lv.radius), ub(lv.step), 0, 0, 0 };
        search_.bind(list, c, gpuHandleOf(search_, l * 4).ptr, gpuHandleOf(search_, l * 4 + 3).ptr);
        list->Dispatch(lv.nx, lv.ny, 1);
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
        batch({ {plane_.Get(), NPSR}, {motion_.Get(), U} });
        const float ec[8] = { ub(gw_), ub(gh_), ub(W_), ub(H_), ub(workW_), ub(workH_), 0, 0 };
        planeExpand_.bind(list, ec, gpuHandleOf(planeExpand_, 0).ptr, gpuHandleOf(planeExpand_, 1).ptr);
        list->Dispatch((workW_ + 15) / 16, (workH_ + 15) / 16, 1);
        to(list, motion_.Get(), D3D12_RESOURCE_STATE_COMMON);
        stamp(list);
    }
    if (qheap_) list->ResolveQueryData(qheap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, qn_, qread_.Get(), 0);
    parity_ ^= 1;
}
} // namespace veyra::pipeline
