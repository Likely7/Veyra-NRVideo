#include "veyra/engine/BlackScreenProbe.h"
#include "veyra/Log.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/pipeline/CaptureUploadFrame.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include <algorithm>
#include <cstring>
#include <format>
#include <vector>
#include <wrl/client.h>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext_d3d12va.h>
}

namespace veyra::engine {
namespace {

using Microsoft::WRL::ComPtr;
constexpr uint32_t kProbeStatsUints = 4u;
constexpr uint64_t kProbeStatsBytes = kProbeStatsUints * sizeof(uint32_t);

BlackScreenSample samplePackedData(const uint8_t* data, ptrdiff_t stride,
                                   uint32_t width, uint32_t height,
                                   uint32_t packedInput, bool fullRange) {
    if (!data || width == 0 || height == 0) return {};
    switch (packedInput) {
    case 1: // Bgr24
        return sampleBlackRgb8(data, stride, width, height, 3u);
    case 2: // Rgb555
    case 3: // Rgb565
    {
        const uint32_t nx = std::min(32u, width);
        const uint32_t ny = std::min(24u, height);
        uint32_t total = 0, nonBlack = 0, maxAbove = 0;
        uint64_t sumAbove = 0;
        for (uint32_t gy = 0; gy < ny; ++gy) {
            const uint32_t y = ny == 1 ? 0u : (gy * height + height / (2u * ny)) / ny;
            const uint8_t* row = data + ptrdiff_t(std::min(y, height - 1u)) * stride;
            for (uint32_t gx = 0; gx < nx; ++gx) {
                const uint32_t x = std::min(width - 1u, nx == 1 ? 0u : (gx * width + width / (2u * nx)) / nx);
                const uint32_t w = uint32_t(row[size_t(x) * 2u]) | (uint32_t(row[size_t(x) * 2u + 1u]) << 8);
                uint32_t r = 0, g = 0, b = 0;
                if (packedInput == 2) {
                    r = (w >> 10) & 31u; g = (w >> 5) & 31u; b = w & 31u;
                    r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
                } else {
                    r = (w >> 11) & 31u; g = (w >> 5) & 63u; b = w & 31u;
                    r = (r << 3) | (r >> 2); g = (g << 2) | (g >> 4); b = (b << 3) | (b >> 2);
                }
                const uint32_t above = std::max({r, g, b});
                if (above > kBlackPointThreshold) ++nonBlack;
                maxAbove = std::max(maxAbove, above);
                sumAbove += above;
                ++total;
            }
        }
        return evaluateBlackScreenStats(total, nonBlack, maxAbove, sumAbove);
    }
    case 4: // UYVY
        return sampleBlackPacked422(data, stride, width, height, 1u, fullRange);
    case 5: // YVYU
        return sampleBlackPacked422(data, stride, width, height, 2u, fullRange);
    case 6: // V210 (six 10-bit pixels in four 32-bit LE words)
    {
        const uint32_t nx = std::min(32u, width);
        const uint32_t ny = std::min(24u, height);
        const uint32_t black = fullRange ? 0u : 16u;
        uint32_t total = 0, nonBlack = 0, maxAbove = 0;
        uint64_t sumAbove = 0;
        constexpr uint32_t wordIdx[] = {0, 1, 1, 2, 3, 3};
        constexpr uint32_t shiftBits[] = {10, 0, 20, 10, 0, 20};
        for (uint32_t gy = 0; gy < ny; ++gy) {
            const uint32_t y = ny == 1 ? 0u : (gy * height + height / (2u * ny)) / ny;
            const uint8_t* row = data + ptrdiff_t(std::min(y, height - 1u)) * stride;
            for (uint32_t gx = 0; gx < nx; ++gx) {
                const uint32_t x = std::min(width - 1u, nx == 1 ? 0u : (gx * width + width / (2u * nx)) / nx);
                uint32_t words[4]{};
                std::memcpy(words, row + size_t(x / 6u) * 16u, 16u);
                const uint32_t v = ((words[wordIdx[x % 6u]] >> shiftBits[x % 6u]) & 1023u) >> 2;
                const uint32_t above = v > black ? (v - black) : 0u;
                if (above > kBlackPointThreshold) ++nonBlack;
                maxAbove = std::max(maxAbove, above);
                sumAbove += above;
                ++total;
            }
        }
        return evaluateBlackScreenStats(total, nonBlack, maxAbove, sumAbove);
    }
    case 7: // Rgb10xLE (DeckLink R10l)
    {
        const uint32_t nx = std::min(32u, width);
        const uint32_t ny = std::min(24u, height);
        uint32_t total = 0, nonBlack = 0, maxAbove = 0;
        uint64_t sumAbove = 0;
        for (uint32_t gy = 0; gy < ny; ++gy) {
            const uint32_t y = ny == 1 ? 0u : (gy * height + height / (2u * ny)) / ny;
            const uint8_t* row = data + ptrdiff_t(std::min(y, height - 1u)) * stride;
            for (uint32_t gx = 0; gx < nx; ++gx) {
                const uint32_t x = std::min(width - 1u, nx == 1 ? 0u : (gx * width + width / (2u * nx)) / nx);
                uint32_t word = 0;
                std::memcpy(&word, row + size_t(x) * 4u, 4u);
                const uint32_t r = ((word >> 22) & 1023u) >> 2;
                const uint32_t g = ((word >> 12) & 1023u) >> 2;
                const uint32_t b = ((word >> 2) & 1023u) >> 2;
                const uint32_t above = std::max({r, g, b});
                if (above > kBlackPointThreshold) ++nonBlack;
                maxAbove = std::max(maxAbove, above);
                sumAbove += above;
                ++total;
            }
        }
        return evaluateBlackScreenStats(total, nonBlack, maxAbove, sumAbove);
    }
    case 8: // Y210 (Y0 U Y1 V in 16-bit LE words; high byte of Y is at offset +1)
    {
        const uint32_t nx = std::min(32u, width);
        const uint32_t ny = std::min(24u, height);
        const uint32_t black = fullRange ? 0u : 16u;
        uint32_t total = 0, nonBlack = 0, maxAbove = 0;
        uint64_t sumAbove = 0;
        for (uint32_t gy = 0; gy < ny; ++gy) {
            const uint32_t y = ny == 1 ? 0u : (gy * height + height / (2u * ny)) / ny;
            const uint8_t* row = data + ptrdiff_t(std::min(y, height - 1u)) * stride;
            for (uint32_t gx = 0; gx < nx; ++gx) {
                const uint32_t x = std::min(width - 1u, nx == 1 ? 0u : (gx * width + width / (2u * nx)) / nx);
                const uint32_t v = row[size_t(x) * 4u + 1u];
                const uint32_t above = v > black ? (v - black) : 0u;
                if (above > kBlackPointThreshold) ++nonBlack;
                maxAbove = std::max(maxAbove, above);
                sumAbove += above;
                ++total;
            }
        }
        return evaluateBlackScreenStats(total, nonBlack, maxAbove, sumAbove);
    }
    default:
        return {};
    }
}

} // namespace

BlackScreenSample sampleAvFrameBlack(const AVFrame* frame,
                                     const pipeline::ColorDescription& color,
                                     uint32_t packedInput) {
    if (!frame || frame->width <= 0 || frame->height <= 0) return {};
    if (frame->format == AV_PIX_FMT_D3D12 || frame->format == AV_PIX_FMT_D3D11)
        return {}; // Hardware surface: inspect via GPU BlackScreenProbe.

    const auto* upload = pipeline::captureUploadFrame(frame);
    if (upload && upload->direct) {
        // Never read back write-combined upload heap memory; inspect the
        // capture callback's cached 64x36 proxy instead.
        if (!upload->proxyValid) return {};
        const uint8_t* data = upload->proxy;
        const ptrdiff_t stride = ptrdiff_t(upload->proxyPitch());
        const uint32_t w = pipeline::CaptureUploadFrame::kProxyWidth;
        const uint32_t h = pipeline::CaptureUploadFrame::kProxyHeight;
        const bool fullRange = color.range == pipeline::ColorRange::Full ||
                               frame->format == AV_PIX_FMT_YUVJ420P;
        if (packedInput != 0u)
            return samplePackedData(data, stride, w, h, packedInput, fullRange);
        switch (frame->format) {
        case AV_PIX_FMT_NV12:
            return sampleBlackLuma8(data, stride, w, h, fullRange);
        case AV_PIX_FMT_P010:
        case AV_PIX_FMT_P016:
        case AV_PIX_FMT_P210LE:
            return sampleBlackLuma16Msb(data, stride, w, h, fullRange);
        case AV_PIX_FMT_YUYV422:
            return sampleBlackPacked422(data, stride, w, h, 0u, fullRange);
        case AV_PIX_FMT_UYVY422:
            return sampleBlackPacked422(data, stride, w, h, 1u, fullRange);
        case AV_PIX_FMT_YVYU422:
            return sampleBlackPacked422(data, stride, w, h, 2u, fullRange);
        case AV_PIX_FMT_BGRA:
        case AV_PIX_FMT_BGR0:
        case AV_PIX_FMT_RGBA:
        case AV_PIX_FMT_RGB0:
            return sampleBlackRgb8(data, stride, w, h, 4u);
        case AV_PIX_FMT_BGR24:
        case AV_PIX_FMT_RGB24:
            return sampleBlackRgb8(data, stride, w, h, 3u);
        case AV_PIX_FMT_RGB555LE:
            return samplePackedData(data, stride, w, h, 2u, true);
        case AV_PIX_FMT_RGB565LE:
            return samplePackedData(data, stride, w, h, 3u, true);
        case AV_PIX_FMT_Y210LE:
            return samplePackedData(data, stride, w, h, 8u, fullRange);
        default:
            return {};
        }
    }

    if (!frame->data[0] || frame->linesize[0] == 0) return {};
    const uint8_t* data = frame->data[0];
    const ptrdiff_t stride = ptrdiff_t(frame->linesize[0]);
    const uint32_t w = uint32_t(frame->width);
    const uint32_t h = uint32_t(frame->height);
    const bool fullRange = color.range == pipeline::ColorRange::Full ||
                           frame->format == AV_PIX_FMT_YUVJ420P ||
                           frame->color_range == AVCOL_RANGE_JPEG;

    if (packedInput != 0u)
        return samplePackedData(data, stride, w, h, packedInput, fullRange);

    switch (frame->format) {
    case AV_PIX_FMT_NV12:
    case AV_PIX_FMT_YUV420P:
    case AV_PIX_FMT_YUVJ420P:
    case AV_PIX_FMT_YUV422P:
    case AV_PIX_FMT_YUV444P:
    case AV_PIX_FMT_GRAY8:
        return sampleBlackLuma8(data, stride, w, h, fullRange);
    case AV_PIX_FMT_P010:
    case AV_PIX_FMT_P016:
    case AV_PIX_FMT_P210LE:
        return sampleBlackLuma16Msb(data, stride, w, h, fullRange);
    case AV_PIX_FMT_YUV420P10LE:
        return sampleBlackLuma10Lsb(data, stride, w, h, fullRange);
    case AV_PIX_FMT_YUYV422:
        return sampleBlackPacked422(data, stride, w, h, 0u, fullRange);
    case AV_PIX_FMT_UYVY422:
        return sampleBlackPacked422(data, stride, w, h, 1u, fullRange);
    case AV_PIX_FMT_YVYU422:
        return sampleBlackPacked422(data, stride, w, h, 2u, fullRange);
    case AV_PIX_FMT_BGRA:
    case AV_PIX_FMT_BGR0:
    case AV_PIX_FMT_RGBA:
    case AV_PIX_FMT_RGB0:
        return sampleBlackRgb8(data, stride, w, h, 4u);
    case AV_PIX_FMT_BGR24:
    case AV_PIX_FMT_RGB24:
        return sampleBlackRgb8(data, stride, w, h, 3u);
    case AV_PIX_FMT_RGB555LE:
        return samplePackedData(data, stride, w, h, 2u, true);
    case AV_PIX_FMT_RGB565LE:
        return samplePackedData(data, stride, w, h, 3u, true);
    case AV_PIX_FMT_Y210LE:
        return samplePackedData(data, stride, w, h, 8u, fullRange);
    default:
        return {};
    }
}

struct BlackScreenProbe::State {
    ComPtr<ID3D12Device> device;
    pipeline::ComputePass pass;
    pipeline::DescriptorStager stager;
    ComPtr<ID3D12Resource> statsBuf;
    ComPtr<ID3D12Resource> readbackBuf;
    ComPtr<ID3D12DescriptorHeap> cpuUavHeap;
    ComPtr<ID3D12Fence> pendingFence;
    ComPtr<ID3D12Resource> pendingTexture;
    uint64_t pendingFenceValue = 0;
    AVFrame* pendingFrame = nullptr;
    bool pending = false;
    bool failed = false;

    bool ensure(ID3D12Device* dev) {
        if (!dev) return false;
        if (device.Get() == dev && statsBuf && readbackBuf) return true;
        if (failed && device.Get() == dev) return false;
        if (pending) return false;
        device = dev;
        pass = {};
        statsBuf.Reset();
        readbackBuf.Reset();
        cpuUavHeap.Reset();
        failed = false;

        std::vector<uint8_t> cs;
        if (!pipeline::loadShaderBytes("BlackScreenProbe.dxil", cs) ||
            !pass.create(dev, cs, 2, 1, 1, 4, 0, false) ||
            !stager.initialize(dev, 1)) {
            failed = true;
            log::warn("black-standby", "GPU black-screen probe shader unavailable");
            return false;
        }
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = kProbeStatsBytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        HRESULT hr = dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                  D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                  IID_PPV_ARGS(&statsBuf));
        if (SUCCEEDED(hr)) {
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            desc.Flags = D3D12_RESOURCE_FLAG_NONE;
            hr = dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                              D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                              IID_PPV_ARGS(&readbackBuf));
        }
        if (FAILED(hr)) {
            log::warn("black-standby", std::format("GPU black-screen probe buffers failed hr=0x{:X}", unsigned(hr)));
            statsBuf.Reset();
            readbackBuf.Reset();
            failed = true;
            return false;
        }
        D3D12_DESCRIPTOR_HEAP_DESC cpuDesc{};
        cpuDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        cpuDesc.NumDescriptors = 1;
        cpuDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        hr = dev->CreateDescriptorHeap(&cpuDesc, IID_PPV_ARGS(&cpuUavHeap));
        if (FAILED(hr)) {
            statsBuf.Reset();
            readbackBuf.Reset();
            failed = true;
            return false;
        }
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = DXGI_FORMAT_R32_UINT;
        uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        uav.Buffer.NumElements = kProbeStatsUints;
        const auto cpuHandle = cpuUavHeap->GetCPUDescriptorHandleForHeapStart();
        dev->CreateUnorderedAccessView(statsBuf.Get(), nullptr, &uav, cpuHandle);
        dev->CopyDescriptorsSimple(
            1,
            {pass.heap->GetCPUDescriptorHandleForHeapStart().ptr + pass.increment},
            cpuHandle,
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        log::info("black-standby", "GPU black-screen probe initialized (32x24 grid, 16-byte async stats)");
        return true;
    }

    void releasePendingFrame() {
        if (pendingFrame) av_frame_free(&pendingFrame);
        pendingTexture.Reset();
        pendingFence.Reset();
        pendingFenceValue = 0;
        pending = false;
    }
};

BlackScreenProbe::BlackScreenProbe() : p_(std::make_unique<State>()) {}
BlackScreenProbe::~BlackScreenProbe() { shutdown(nullptr); }

bool BlackScreenProbe::pending() const { return p_->pending; }

bool BlackScreenProbe::submit(gfx::D3D12DeviceContext& ctx,
                              gfx::CommandSlotRing& ring,
                              const AVFrame* frame,
                              const pipeline::ColorDescription& color,
                              const pipeline::HardwareSurfaceInput* hwSurface) {
    auto& p = *p_;
    if (p.pending || !frame || frame->width <= 0 || frame->height <= 0) return false;

    ID3D12Resource* texture = nullptr;
    UINT slice = 0;
    ID3D12Fence* waitFence = nullptr;
    uint64_t waitValue = 0;
    uint32_t formatMode = 0; // 0=YUV luma, 1=SDR RGB, 2=scRGB FP16
    DXGI_FORMAT srvFormat = DXGI_FORMAT_UNKNOWN;

    if (frame->format == AV_PIX_FMT_D3D12) {
        auto* d3dFrame = reinterpret_cast<AVD3D12VAFrame*>(frame->data[0]);
        if (!d3dFrame || !d3dFrame->texture) return false;
        texture = d3dFrame->texture;
        slice = UINT(d3dFrame->subresource_index);
        waitFence = d3dFrame->sync_ctx.fence;
        waitValue = d3dFrame->sync_ctx.fence_value;
    } else if (hwSurface && hwSurface->present()) {
        texture = hwSurface->texture;
        slice = hwSurface->subresourceIndex;
        waitFence = hwSurface->waitFence;
        waitValue = hwSurface->waitValue;
    } else {
        return false;
    }

    const auto td = texture->GetDesc();
    if (td.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D) return false;
    if (slice >= td.DepthOrArraySize) return false;

    switch (td.Format) {
    case DXGI_FORMAT_NV12:
        formatMode = 0u;
        srvFormat = DXGI_FORMAT_R8_UNORM;
        break;
    case DXGI_FORMAT_P010:
    case DXGI_FORMAT_P016:
        formatMode = 0u;
        srvFormat = DXGI_FORMAT_R16_UNORM;
        break;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
        formatMode = 1u;
        srvFormat = td.Format;
        break;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        formatMode = 2u;
        srvFormat = td.Format;
        break;
    default:
        return false;
    }

    if (!p.ensure(ctx.device())) return false;

    AVFrame* cloned = av_frame_clone(frame);
    if (!cloned) return false;

    if (waitFence && FAILED(ring.queue()->Wait(waitFence, waitValue))) {
        av_frame_free(&cloned);
        return false;
    }

    uint32_t slot = 0;
    Status st{};
    auto* list = ring.acquireNext(slot, st);
    if (!list) {
        av_frame_free(&cloned);
        return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = srvFormat;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2DArray.MostDetailedMip = 0;
    srv.Texture2DArray.MipLevels = 1;
    srv.Texture2DArray.FirstArraySlice = slice;
    srv.Texture2DArray.ArraySize = 1;
    srv.Texture2DArray.PlaneSlice = 0;
    p.stager.stageSrv(texture, &srv, p.pass.heap.Get(), 0);

    const UINT mipLevels = std::max<UINT>(1u, td.MipLevels);
    const UINT targetSubresource = slice * mipLevels;
    const auto transitionTextureSlice = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = texture;
        b.Transition.Subresource = targetSubresource;
        b.Transition.StateBefore = before;
        b.Transition.StateAfter = after;
        list->ResourceBarrier(1, &b);
    };

    pipeline::StateTracker state;
    transitionTextureSlice(D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    state.transition(list, p.statsBuf.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    const uint32_t fullRange = (color.range == pipeline::ColorRange::Full || formatMode != 0u) ? 1u : 0u;
    const uint32_t dims[4]{
        std::min(uint32_t(frame->width), uint32_t(td.Width)),
        std::min(uint32_t(frame->height), uint32_t(td.Height)),
        formatMode,
        fullRange
    };
    const auto gpuBase = p.pass.heap->GetGPUDescriptorHandleForHeapStart().ptr;
    const auto cpuUav = p.cpuUavHeap->GetCPUDescriptorHandleForHeapStart();
    p.pass.bindPipelineAndTables(list, gpuBase, gpuBase + p.pass.increment);
    list->SetComputeRoot32BitConstants(0, 4, dims, 0);

    const UINT zero[4]{};
    list->ClearUnorderedAccessViewUint({gpuBase + p.pass.increment}, cpuUav,
                                       p.statsBuf.Get(), zero, 0, nullptr);
    state.uavBarrier(list, p.statsBuf.Get());
    list->Dispatch(4, 3, 1);

    state.transition(list, p.statsBuf.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(p.readbackBuf.Get(), 0, p.statsBuf.Get(), 0, kProbeStatsBytes);
    state.transition(list, p.statsBuf.Get(), D3D12_RESOURCE_STATE_COMMON);
    transitionTextureSlice(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);

    if (!ring.submitAndSignal(slot)) {
        av_frame_free(&cloned);
        return false;
    }

    p.pendingFrame = cloned;
    p.pendingTexture = texture;
    p.pendingFence = ring.fence();
    p.pendingFenceValue = ring.lastSignaledValue();
    p.pending = true;
    return true;
}

std::optional<BlackScreenSample> BlackScreenProbe::poll() {
    auto& p = *p_;
    if (!p.pending || !p.pendingFence) return std::nullopt;
    const uint64_t completed = p.pendingFence->GetCompletedValue();
    if (completed < p.pendingFenceValue) return std::nullopt;

    p.releasePendingFrame();
    if (completed == UINT64_MAX || !p.readbackBuf) return std::nullopt;

    void* mapped = nullptr;
    const D3D12_RANGE readRange{0, kProbeStatsBytes};
    const HRESULT hr = p.readbackBuf->Map(0, &readRange, &mapped);
    if (FAILED(hr) || !mapped) return std::nullopt;

    uint32_t stats[kProbeStatsUints]{};
    std::memcpy(stats, mapped, sizeof(stats));
    const D3D12_RANGE written{};
    p.readbackBuf->Unmap(0, &written);

    return evaluateBlackScreenStats(stats[0], stats[1], stats[2], uint64_t(stats[3]));
}

void BlackScreenProbe::shutdown(gfx::CommandSlotRing* ring) {
    if (!p_) return;
    if (p_->pending && ring && ring->initialized()) {
        ring->drainQueue();
    }
    p_->releasePendingFrame();
    p_->pass = {};
    p_->statsBuf.Reset();
    p_->readbackBuf.Reset();
    p_->cpuUavHeap.Reset();
    p_->device.Reset();
    p_->failed = false;
}

} // namespace veyra::engine
