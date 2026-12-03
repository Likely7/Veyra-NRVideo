// SPDX-License-Identifier: GPL-3.0-only
// GPU test for shaders/FlowSubpixel.hlsl.
// A smooth band-limited pattern is translated by a known fractional vector; the pass
// gets the rounded integer vector (what FidelityFX's 8x8 grid delivers) and must
// recover the fraction in textured areas, keep the input in a textureless area, and
// not degrade an already exact integer vector.
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include <DirectXPackedVector.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace veyra;
using namespace veyra::pipeline;
using namespace DirectX::PackedVector;

namespace {
float uintBits(uint32_t v) { return std::bit_cast<float>(v); }
constexpr unsigned W = 128, H = 128, Pitch = 512; // 4 bytes per texel for both formats
constexpr unsigned FlatColumns = 32;              // x < 32: constant (textureless)

float pattern(float x, float y) {
    return 0.5f + 0.2f * std::sin(0.37f * x + 0.11f * y) + 0.15f * std::sin(0.13f * x - 0.29f * y) +
           0.1f * std::cos(0.21f * x + 0.23f * y);
}
uint32_t gray(float v) {
    const auto c = uint32_t(std::clamp(v, 0.f, 1.f) * 255.f + .5f);
    return c | (c << 8) | (c << 16) | 0xFF000000u;
}

struct Result { double texturedMedian = 1e9, inputMedian = 1e9; float flatMaxChange = 1e9f; bool ok = false; };

Result run(gfx::D3D12DeviceContext& ctx, gfx::CommandSlotRing& ring, ComputePass& pass, float vx, float vy) {
    Result r;
    Status status = Status::Ok;
    auto previous = makeTexture(ctx.device(), W, H, DXGI_FORMAT_B8G8R8A8_UNORM, false);
    auto current = makeTexture(ctx.device(), W, H, DXGI_FORMAT_B8G8R8A8_UNORM, false);
    auto input = makeTexture(ctx.device(), W, H, DXGI_FORMAT_R16G16_FLOAT, false);
    auto output = makeTexture(ctx.device(), W, H, DXGI_FORMAT_R16G16_FLOAT, true);
    auto upload = makeUploadBuffer(ctx.device(), uint64_t(Pitch) * H * 3);
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = uint64_t(Pitch) * H;
    bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> readback;
    if (!previous || !current || !input || !output || !upload ||
        FAILED(ctx.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback))))
        return r;

    // previous(x) = f(x); current(q) = f(q + v): previous(q + v) == current(q) (current -> previous).
    const float ix = std::round(vx), iy = std::round(vy);
    uint8_t* data = nullptr;
    if (FAILED(upload->Map(0, nullptr, reinterpret_cast<void**>(&data)))) return r;
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        const bool flat = x < FlatColumns;
        reinterpret_cast<uint32_t*>(data + y * Pitch)[x] = gray(flat ? .5f : pattern(float(x), float(y)));
        reinterpret_cast<uint32_t*>(data + Pitch * H + y * Pitch)[x] = gray(flat ? .5f : pattern(x + vx, y + vy));
        auto* f = reinterpret_cast<HALF*>(data + 2 * Pitch * H + y * Pitch) + 2 * x;
        f[0] = XMConvertFloatToHalf(ix); f[1] = XMConvertFloatToHalf(iy);
    }
    upload->Unmap(0, nullptr);

    const auto cpu = [&](UINT i) { auto h = pass.heap->GetCPUDescriptorHandleForHeapStart(); h.ptr += SIZE_T(i) * pass.increment; return h; };
    const auto gpu = [&](UINT i) { return pass.heap->GetGPUDescriptorHandleForHeapStart().ptr + uint64_t(i) * pass.increment; };
    makeSrv(ctx.device(), input.Get(), DXGI_FORMAT_R16G16_FLOAT, cpu(0));
    makeSrv(ctx.device(), previous.Get(), DXGI_FORMAT_B8G8R8A8_UNORM, cpu(1));
    makeSrv(ctx.device(), current.Get(), DXGI_FORMAT_B8G8R8A8_UNORM, cpu(2));
    makeUav(ctx.device(), output.Get(), DXGI_FORMAT_R16G16_FLOAT, cpu(3));

    unsigned slot = 0;
    auto* list = ring.acquireNext(slot, status);
    if (!list) return r;
    StateTracker states;
    ID3D12Resource* targets[3] = {previous.Get(), current.Get(), input.Get()};
    const DXGI_FORMAT formats[3] = {DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R16G16_FLOAT};
    for (unsigned i = 0; i < 3; ++i) {
        states.transition(list, targets[i], D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        dst.pResource = targets[i]; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource = upload.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = uint64_t(i) * Pitch * H;
        src.PlacedFootprint.Footprint = {formats[i], W, H, 1, Pitch};
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        states.transition(list, targets[i], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    states.transition(list, output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const float constants[8] = {uintBits(W), uintBits(H), uintBits(2u), 1.f, 2e-4f, uintBits(0u), 0, 0};
    pass.bind(list, constants, gpu(0), gpu(3));
    list->Dispatch((W + 15) / 16, (H + 15) / 16, 1);
    states.transition(list, output.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    src.pResource = output.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource = readback.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint = {DXGI_FORMAT_R16G16_FLOAT, W, H, 1, Pitch};
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    if (!ring.submitAndSignal(slot) || !ring.waitIdle()) return r;

    uint8_t* out = nullptr;
    if (FAILED(readback->Map(0, nullptr, reinterpret_cast<void**>(&out)))) return r;
    std::vector<double> textured, before;
    r.flatMaxChange = 0;
    for (unsigned y = 4; y < H - 4; ++y) for (unsigned x = 4; x < W - 4; ++x) {
        const auto* f = reinterpret_cast<const HALF*>(out + y * Pitch) + 2 * x;
        const float ox = XMConvertHalfToFloat(f[0]), oy = XMConvertHalfToFloat(f[1]);
        if (x + 4 < FlatColumns) {
            r.flatMaxChange = std::max(r.flatMaxChange, std::max(std::fabs(ox - ix), std::fabs(oy - iy)));
        } else if (x >= FlatColumns + 4) {
            textured.push_back(std::hypot(ox - vx, oy - vy));
            before.push_back(std::hypot(ix - vx, iy - vy));
        }
    }
    readback->Unmap(0, nullptr);
    std::sort(textured.begin(), textured.end());
    std::sort(before.begin(), before.end());
    r.texturedMedian = textured[textured.size() / 2];
    r.inputMedian = before[before.size() / 2];
    r.ok = true;
    return r;
}
} // namespace

int main() {
    gfx::D3D12DeviceContext ctx;
    gfx::CommandSlotRing ring;
    Status status = Status::Ok;
    gfx::DeviceContextDesc desc;
    desc.enableDebugLayer = true;
    if (!ctx.initialize(desc, status) || !ring.initialize(ctx.device(), ctx.directQueue(), ctx.fence(), ctx.fenceEvent(), 4, status)) return 2;
    std::vector<uint8_t> cs;
    ComputePass pass;
    if (!pass.loadShader("FlowSubpixel.dxil", cs) || !pass.create(ctx.device(), cs, 4, 3, 1, 8, 0, true)) {
        std::puts("FLOW_SUBPIXEL cannot load or create the pass"); return 2;
    }
    unsigned checks = 0, failures = 0;
    const auto check = [&](bool ok, const char* what) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", what); } };

    const auto fractional = run(ctx, ring, pass, 1.4f, -0.6f);
    std::printf("FLOW_SUBPIXEL fractional v=(1.4,-0.6) input=(1,-1): inputMedianErr=%.3f outputMedianErr=%.3f flatMaxChange=%.4f\n",
        fractional.inputMedian, fractional.texturedMedian, fractional.flatMaxChange);
    check(fractional.ok, "fractional run");
    check(fractional.texturedMedian < 0.15, "fractional vector recovered to < 0.15 px median");
    check(fractional.texturedMedian < fractional.inputMedian * 0.35, "error reduced by more than 65%");
    check(fractional.flatMaxChange < 1e-3f, "textureless area keeps the input vector");

    const auto exact = run(ctx, ring, pass, 2.f, -1.f);
    std::printf("FLOW_SUBPIXEL exact v=(2,-1) input=(2,-1): outputMedianErr=%.3f flatMaxChange=%.4f\n",
        exact.texturedMedian, exact.flatMaxChange);
    check(exact.ok, "exact run");
    check(exact.texturedMedian < 0.05, "an exact integer vector is not degraded");

    // NrMotionMedian.hlsl: a step edge (x < 64: static, x >= 64: (12,0)) with isolated
    // outliers sprinkled into both halves. Outliers must go, the edge must stay put.
    {
        ComputePass median;
        std::vector<uint8_t> mcs;
        check(median.loadShader("NrMotionMedian.dxil", mcs) && median.create(ctx.device(), mcs, 2, 1, 1), "median pass loads");
        auto in = makeTexture(ctx.device(), W, H, DXGI_FORMAT_R16G16_FLOAT, false);
        auto out = makeTexture(ctx.device(), W, H, DXGI_FORMAT_R16G16_FLOAT, true);
        auto up = makeUploadBuffer(ctx.device(), uint64_t(Pitch) * H);
        D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = uint64_t(Pitch) * H;
        bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> rb;
        bool ok = in && out && up && SUCCEEDED(ctx.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb)));
        const auto truth = [](unsigned x) { return x < 64 ? 0.f : 12.f; };
        const auto outlier = [](unsigned x, unsigned y) { return (x * 7 + y * 13) % 23 == 0; }; // ~4%, isolated
        uint8_t* data = nullptr;
        if (ok && SUCCEEDED(up->Map(0, nullptr, reinterpret_cast<void**>(&data)))) {
            for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
                auto* f = reinterpret_cast<HALF*>(data + y * Pitch) + 2 * x;
                f[0] = XMConvertFloatToHalf(outlier(x, y) ? -9.f : truth(x)); f[1] = XMConvertFloatToHalf(outlier(x, y) ? 7.f : 0.f);
            }
            up->Unmap(0, nullptr);
        } else ok = false;
        unsigned slot = 0; auto* list = ok ? ring.acquireNext(slot, status) : nullptr;
        if (list) {
            StateTracker states;
            const auto cpu = [&](UINT i) { auto h = median.heap->GetCPUDescriptorHandleForHeapStart(); h.ptr += SIZE_T(i) * median.increment; return h; };
            const auto gpu = [&](UINT i) { return median.heap->GetGPUDescriptorHandleForHeapStart().ptr + uint64_t(i) * median.increment; };
            makeSrv(ctx.device(), in.Get(), DXGI_FORMAT_R16G16_FLOAT, cpu(0));
            makeUav(ctx.device(), out.Get(), DXGI_FORMAT_R16G16_FLOAT, cpu(1));
            states.transition(list, in.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
            dst.pResource = in.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.pResource = up.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Footprint = {DXGI_FORMAT_R16G16_FLOAT, W, H, 1, Pitch};
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            states.transition(list, in.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            states.transition(list, out.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            const float c[8] = {uintBits(W), uintBits(H), 0, 0, 0, 0, 0, 0};
            median.bind(list, c, gpu(0), gpu(1));
            list->Dispatch((W + 15) / 16, (H + 15) / 16, 1);
            states.transition(list, out.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION rdst{}, rsrc{};
            rsrc.pResource = out.Get(); rsrc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            rdst.pResource = rb.Get(); rdst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            rdst.PlacedFootprint.Footprint = {DXGI_FORMAT_R16G16_FLOAT, W, H, 1, Pitch};
            list->CopyTextureRegion(&rdst, 0, 0, 0, &rsrc, nullptr);
            ok = ring.submitAndSignal(slot) && ring.waitIdle();
        } else ok = false;
        unsigned wrong = 0, edgeShift = 0;
        uint8_t* outData = nullptr;
        if (ok && SUCCEEDED(rb->Map(0, nullptr, reinterpret_cast<void**>(&outData)))) {
            for (unsigned y = 1; y + 1 < H; ++y) for (unsigned x = 1; x + 1 < W; ++x) {
                const auto* f = reinterpret_cast<const HALF*>(outData + y * Pitch) + 2 * x;
                const float vx = XMConvertHalfToFloat(f[0]), vy = XMConvertHalfToFloat(f[1]);
                if (std::fabs(vx - truth(x)) > 1e-3f || std::fabs(vy) > 1e-3f) { ++wrong; if (x == 63 || x == 64) ++edgeShift; }
            }
            rb->Unmap(0, nullptr);
        } else ok = false;
        std::printf("NR_MOTION_MEDIAN isolated outliers ~4%%: wrongAfter=%u edgeShift=%u\n", wrong, edgeShift);
        check(ok, "median run");
        check(ok && wrong == 0, "isolated outliers removed, both halves exact");
        check(ok && edgeShift == 0, "step edge stays at x=63/64");
    }

    std::printf("%u checks %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
