// Verifies RecordHudNv12.dxil composites BOTH Layer-0 (subtitles) and Layer-1 (GameSub HUD)
// post-enhancement in SDR and HDR10 PQ on real D3D12 hardware with debug layer enabled.
#include "veyra/engine/GpuOverlay.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/pipeline/GpuPassUtils.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <d3d12sdklayers.h>
#include <stdexcept>
#include <vector>

using namespace veyra;
using Microsoft::WRL::ComPtr;

namespace {
int checks = 0;
void require(bool ok, const char* msg) {
    ++checks;
    if (!ok) throw std::runtime_error(msg);
}

ComPtr<ID3D12Resource> uploadTex(ID3D12Device* dev, ID3D12GraphicsCommandList* list,
                                 UINT w, UINT h, DXGI_FORMAT fmt, UINT bpp,
                                 const void* data, ComPtr<ID3D12Resource>& stagingOut) {
    auto tex = pipeline::makeTexture(dev, w, h, fmt, false);
    require(bool(tex), "makeTexture");
    const UINT rowBytes = w * bpp;
    const UINT pitch = (rowBytes + 255u) & ~255u;
    stagingOut = pipeline::makeUploadBuffer(dev, uint64_t(pitch) * h);
    require(bool(stagingOut), "makeUploadBuffer");
    void* mapped = nullptr;
    require(SUCCEEDED(stagingOut->Map(0, nullptr, &mapped)), "Map upload");
    for (UINT y = 0; y < h; ++y)
        std::memcpy(static_cast<uint8_t*>(mapped) + size_t(pitch) * y,
                    static_cast<const uint8_t*>(data) + size_t(rowBytes) * y, rowBytes);
    stagingOut->Unmap(0, nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {tex.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST};
    list->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = stagingOut.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint.Footprint = {fmt, w, h, 1, pitch};
    to.pResource = tex.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    list->ResourceBarrier(1, &b);
    return tex;
}

void runMode(gfx::D3D12DeviceContext& ctx, gfx::CommandSlotRing& ring, uint32_t hdrMode) {
    constexpr UINT W = 128, H = 64;
    pipeline::ComputePass pass;
    std::vector<uint8_t> shader;
    require(pass.loadShader("RecordHudNv12.dxil", shader), "load RecordHudNv12.dxil");
    require(pass.create(ctx.device(), shader, 5, 3, 2, 16, 0, true), "create RecordHudNv12 compute pass");

    // Dark gray background: 0.1 in SDR or linear 0.05 in scRGB
    std::vector<float> bg(size_t(W) * H * 4, 0.0f);
    for (size_t i = 0; i < size_t(W) * H; ++i) {
        bg[i * 4 + 0] = hdrMode ? 0.05f : 0.10f;
        bg[i * 4 + 1] = hdrMode ? 0.05f : 0.10f;
        bg[i * 4 + 2] = hdrMode ? 0.05f : 0.10f;
        bg[i * 4 + 3] = 1.0f;
    }
    // Layer 0 (subtitles): solid white 32x16 placed at bottom-left [0..0.25, 0.75..1.0]
    std::vector<uint8_t> subPx(32 * 16 * 4, 255);
    // Layer 1 (GameSub HUD): solid green (RGBA premul 0,255,0,255) 32x16 at top-right [0.75..1.0, 0..0.25]
    std::vector<uint8_t> hudPx(32 * 16 * 4, 0);
    for (size_t i = 0; i < 32 * 16; ++i) {
        hudPx[i * 4 + 1] = 255;
        hudPx[i * 4 + 3] = 255;
    }

    const DXGI_FORMAT yFmt = hdrMode ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM;
    const DXGI_FORMAT uvFmt = hdrMode ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM;
    auto yTex = pipeline::makeTexture(ctx.device(), W, H, yFmt, true);
    auto uvTex = pipeline::makeTexture(ctx.device(), W / 2, H / 2, uvFmt, true);
    require(bool(yTex) && bool(uvTex), "make y/uv textures");

    const UINT yBpp = hdrMode ? 2u : 1u;
    const UINT yPitch = (W * yBpp + 255u) & ~255u;
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = uint64_t(yPitch) * H;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> yRead;
    require(SUCCEEDED(ctx.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                            D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                            IID_PPV_ARGS(&yRead))),
            "create readback");

    Status st{};
    unsigned slot = 0;
    auto* list = ring.acquireNext(slot, st);
    require(list != nullptr, "acquireNext");

    ComPtr<ID3D12Resource> bgUp, subUp, hudUp;
    auto bgTex = uploadTex(ctx.device(), list, W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, bg.data(), bgUp);
    auto subTex = uploadTex(ctx.device(), list, 32, 16, DXGI_FORMAT_B8G8R8A8_UNORM, 4, subPx.data(), subUp);
    auto hudTex = uploadTex(ctx.device(), list, 32, 16, DXGI_FORMAT_R8G8B8A8_UNORM, 4, hudPx.data(), hudUp);

    pipeline::makeSrv(ctx.device(), bgTex.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, pipeline::cpuHandleOf(pass, 0));
    pipeline::makeSrv(ctx.device(), subTex.Get(), DXGI_FORMAT_B8G8R8A8_UNORM, pipeline::cpuHandleOf(pass, 1));
    pipeline::makeSrv(ctx.device(), hudTex.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, pipeline::cpuHandleOf(pass, 2));
    pipeline::makeUav(ctx.device(), yTex.Get(), yFmt, pipeline::cpuHandleOf(pass, 3));
    pipeline::makeUav(ctx.device(), uvTex.Get(), uvFmt, pipeline::cpuHandleOf(pass, 4));

    D3D12_RESOURCE_BARRIER uavIn[2]{};
    uavIn[0].Type = uavIn[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    uavIn[0].Transition = {yTex.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                           D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
    uavIn[1].Transition = {uvTex.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                           D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
    list->ResourceBarrier(2, uavIn);

    const float constants[16] = {
        std::bit_cast<float>(W), std::bit_cast<float>(H), std::bit_cast<float>(hdrMode), 0.0f,
        std::bit_cast<float>(W), std::bit_cast<float>(H), 0.0f, 0.0f,
        0.0f, 0.75f, 0.25f, 0.25f, // Layer 0 subtitles (bottom-left)
        0.75f, 0.0f, 0.25f, 0.25f  // Layer 1 GameSub HUD (top-right)
    };
    pass.bind(list, constants, pipeline::gpuHandleOf(pass, 0).ptr, pipeline::gpuHandleOf(pass, 3).ptr);
    list->Dispatch((W + 15) / 16, (H + 15) / 16, 1);

    D3D12_RESOURCE_BARRIER toCopy{};
    toCopy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    toCopy.Transition = {yTex.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                         D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1, &toCopy);
    D3D12_TEXTURE_COPY_LOCATION srcLoc{}, dstLoc{};
    srcLoc.pResource = yTex.Get();
    srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dstLoc.pResource = yRead.Get();
    dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dstLoc.PlacedFootprint.Footprint = {yFmt, W, H, 1, yPitch};
    list->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

    require(ring.submitAndSignal(slot), "submitAndSignal");
    require(ring.drainQueue(), "drainQueue");

    void* mapped = nullptr;
    require(SUCCEEDED(yRead->Map(0, nullptr, &mapped)), "Map readback");
    auto sampleY = [&](UINT x, UINT y) -> double {
        const auto* row = static_cast<const uint8_t*>(mapped) + size_t(yPitch) * y;
        if (hdrMode) {
            uint16_t v = 0;
            std::memcpy(&v, row + x * 2, 2);
            return double(v) / 65535.0;
        }
        return double(row[x]) / 255.0;
    };
    const double bgY = sampleY(64, 32);  // untouched center
    const double subY = sampleY(16, 56); // Layer 0 white subtitle
    const double hudY = sampleY(112, 8); // Layer 1 green HUD
    yRead->Unmap(0, nullptr);

    std::printf("mode=%u bgY=%.3f subY=%.3f hudY=%.3f\n", hdrMode, bgY, subY, hudY);
    if (hdrMode == 0) {
        require(bgY > 0.12 && bgY < 0.20, "SDR center background untouched");
        require(subY > 0.90, "SDR Layer-0 subtitle composited bright white");
        require(hudY > 0.60 && hudY < 0.78, "SDR Layer-1 HUD green composited");
    } else {
        require(bgY > 0.15 && bgY < 0.35, "HDR center background untouched");
        require(subY > 0.50, "HDR Layer-0 subtitle composited at 203-nit white");
        require(hudY > 0.40 && hudY < subY, "HDR Layer-1 HUD green composited");
    }
}
} // namespace

int main() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    try {
        gfx::D3D12DeviceContext ctx;
        Status st{};
        gfx::DeviceContextDesc desc;
        desc.enableDebugLayer = true;
        require(ctx.initialize(desc, st), "D3D12DeviceContext init");
        gfx::CommandSlotRing ring;
        require(ring.initialize(ctx.device(), ctx.directQueue(), ctx.fence(), ctx.fenceEvent(), 4, st), "ring init");
        ComPtr<ID3D12InfoQueue> iq;
        ctx.device()->QueryInterface(IID_PPV_ARGS(&iq));
        if (iq) iq->ClearStoredMessages();

        runMode(ctx, ring, 0); // SDR
        runMode(ctx, ring, 1); // HDR scRGB -> PQ P010

        UINT64 debugErrors = 0;
        if (iq) {
            const UINT64 n = iq->GetNumStoredMessagesAllowedByRetrievalFilter();
            for (UINT64 i = 0; i < n; ++i) {
                SIZE_T len = 0;
                iq->GetMessage(i, nullptr, &len);
                std::vector<uint8_t> buf(len);
                auto* m = reinterpret_cast<D3D12_MESSAGE*>(buf.data());
                if (SUCCEEDED(iq->GetMessage(i, m, &len)) &&
                    (m->Severity == D3D12_MESSAGE_SEVERITY_ERROR || m->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION)) {
                    ++debugErrors;
                    std::fprintf(stderr, "D3D12 ERROR: %s\n", m->pDescription);
                }
            }
        }
        require(debugErrors == 0, "zero D3D12 debug layer errors");
        ring.shutdown();
        ctx.shutdown();
        std::printf("RecordOverlayGpuTests: PASSED (%d checks, 0 D3D12 errors)\n", checks);
        CoUninitialize();
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "RecordOverlayGpuTests FAILED: %s\n", e.what());
        CoUninitialize();
        return 1;
    }
}
