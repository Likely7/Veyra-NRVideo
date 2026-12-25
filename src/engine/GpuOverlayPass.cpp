#include "veyra/engine/GpuOverlayPass.h"
#include "veyra/Log.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace veyra::engine {
namespace {

using Microsoft::WRL::ComPtr;

struct OverlayRootConstants {
    float dstRect[4];
    float rtSize[2];
    float bgOrigin[2];
    uint32_t mode;
    float hdrOverlayNits;
    uint32_t reserved[2];
};
static_assert(sizeof(OverlayRootConstants) == 12 * sizeof(uint32_t));

DXGI_FORMAT overlayDxgiFormat(OverlayPixelFormat fmt) noexcept {
    return fmt == OverlayPixelFormat::Bgra8Premultiplied
        ? DXGI_FORMAT_B8G8R8A8_UNORM
        : DXGI_FORMAT_R8G8B8A8_UNORM;
}

D3D12_SHADER_RESOURCE_VIEW_DESC makeTexture2DSrvDesc(DXGI_FORMAT fmt) noexcept {
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format = fmt;
    desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.Texture2D.MostDetailedMip = 0;
    desc.Texture2D.MipLevels = 1;
    desc.Texture2D.PlaneSlice = 0;
    desc.Texture2D.ResourceMinLODClamp = 0.0f;
    return desc;
}

D3D12_RESOURCE_BARRIER makeTransition(ID3D12Resource* resource,
                                      D3D12_RESOURCE_STATES before,
                                      D3D12_RESOURCE_STATES after) noexcept {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = resource;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    return b;
}

} // namespace

GpuOverlayCompositor::FrameOverlays GpuOverlayCompositor::capture(const OverlayStack* stack) {
    FrameOverlays out;
    if (!stack) return out;
    if (auto sub = stack->subtitles.snapshot(); sub && sub->valid()) {
        out.subtitles = std::move(sub);
    }
    if (auto hud = stack->gameSubHud.snapshot(); hud && hud->valid()) {
        out.gameSubHud = std::move(hud);
    }
    if (auto dm = stack->danmakuChat.snapshot(); dm && dm->valid()) {
        out.danmakuChat = std::move(dm);
    }
    const float nits = stack->hdrOverlayNits.load(std::memory_order_relaxed);
    out.hdrOverlayNits = (std::isfinite(nits) && nits >= 100.0f && nits <= 500.0f) ? nits : 203.0f;
    return out;
}

void GpuOverlayCompositor::reset() {
    device_ = nullptr;
    outputFormat_ = DXGI_FORMAT_UNKNOWN;
    failed_ = false;
    rootSig_.Reset();
    blendPso_.Reset();
    pqOpaquePso_.Reset();
    visibleHeap_.Reset();
    descriptorIncrement_ = 0;
    stager_ = {};
    for (auto& layer : layers_) {
        layer = {};
    }
    hdrBgScratch_.Reset();
    hdrBgScratchW_ = 0;
    hdrBgScratchH_ = 0;
    slotStates_.clear();
    activeCommandSlot_ = 0;
    hasActiveSlot_ = false;
}

bool GpuOverlayCompositor::ensurePipeline(ID3D12Device* device, DXGI_FORMAT outputFormat) {
    if (!device || outputFormat == DXGI_FORMAT_UNKNOWN) return false;
    if (device_ == nullptr) {
        device_ = device;
        outputFormat_ = outputFormat;
    } else if (device_ != device || outputFormat_ != outputFormat) {
        return false;
    }
    if (blendPso_) return true;
    if (failed_) return false;

    std::vector<uint8_t> vs, ps;
    if (!pipeline::loadShaderBytes("OverlayComposite_vs.dxil", vs) ||
        !pipeline::loadShaderBytes("OverlayComposite_ps.dxil", ps)) {
        failed_ = true;
        log::warn("gpu-overlay", "OverlayComposite shader bytecode unavailable");
        return false;
    }

    D3D12_DESCRIPTOR_RANGE1 srvRange{};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = 2;
    srvRange.BaseShaderRegister = 0;
    srvRange.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;

    D3D12_ROOT_PARAMETER1 params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[0].Constants.ShaderRegister = 0;
    params[0].Constants.Num32BitValues = 12;

    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &srvRange;

    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderRegister = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_VERSIONED_ROOT_SIGNATURE_DESC rsDesc{};
    rsDesc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    rsDesc.Desc_1_1.NumParameters = 2;
    rsDesc.Desc_1_1.pParameters = params;
    rsDesc.Desc_1_1.NumStaticSamplers = 1;
    rsDesc.Desc_1_1.pStaticSamplers = &sampler;

    ComPtr<ID3DBlob> sigBlob, errBlob;
    HRESULT hr = D3D12SerializeVersionedRootSignature(&rsDesc, &sigBlob, &errBlob);
    if (FAILED(hr)) {
        log::error("gpu-overlay", std::format("root signature serialize failed hr=0x{:08X}", unsigned(hr)));
        failed_ = true;
        return false;
    }
    hr = device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
                                     IID_PPV_ARGS(&rootSig_));
    if (FAILED(hr)) {
        log::error("gpu-overlay", std::format("CreateRootSignature failed hr=0x{:08X}", unsigned(hr)));
        failed_ = true;
        return false;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = rootSig_.Get();
    psoDesc.VS = { vs.data(), vs.size() };
    psoDesc.PS = { ps.data(), ps.size() };
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = outputFormat;
    psoDesc.SampleDesc.Count = 1;

    auto& rt = psoDesc.BlendState.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D12_BLEND_ONE;
    rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = D3D12_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D12_BLEND_ONE;
    rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&blendPso_));
    if (FAILED(hr)) {
        log::error("gpu-overlay", std::format("blend PSO creation failed fmt={} hr=0x{:08X}",
                                              unsigned(outputFormat), unsigned(hr)));
        rootSig_.Reset();
        failed_ = true;
        return false;
    }

    if (outputFormat == DXGI_FORMAT_R10G10B10A2_UNORM) {
        rt.BlendEnable = FALSE;
        hr = device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pqOpaquePso_));
        if (FAILED(hr)) {
            log::error("gpu-overlay", std::format("PQ opaque PSO creation failed hr=0x{:08X}", unsigned(hr)));
            blendPso_.Reset();
            rootSig_.Reset();
            failed_ = true;
            return false;
        }
    }

    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.NumDescriptors = kDescriptorRingSlots * kDescriptorsPerSlot;
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    hr = device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&visibleHeap_));
    if (FAILED(hr) || !stager_.initialize(device, 24)) {
        log::error("gpu-overlay", std::format("descriptor heap/stager init failed hr=0x{:08X}", unsigned(hr)));
        pqOpaquePso_.Reset();
        blendPso_.Reset();
        rootSig_.Reset();
        visibleHeap_.Reset();
        stager_ = {};
        failed_ = true;
        return false;
    }
    descriptorIncrement_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return true;
}

bool GpuOverlayCompositor::prepareAndUpload(ID3D12Device* device, ID3D12GraphicsCommandList* list,
                                            uint32_t commandSlot, DXGI_FORMAT outputFormat,
                                            const FrameOverlays& overlays) {
    if (!device || !list) return false;
    if ((device_ != nullptr && device_ != device) ||
        (outputFormat_ != DXGI_FORMAT_UNKNOWN && outputFormat_ != outputFormat)) {
        reset();
    }
    if (slotStates_.size() <= commandSlot) {
        slotStates_.resize(size_t(commandSlot) + 1u);
    }
    // Re-acquiring a previously submitted commandSlot guarantees its GPU fence has
    // completed (and every older submission on the same queue), so retired resources
    // from that slot are now safe to release.
    if (slotStates_[commandSlot].submitted) {
        slotStates_[commandSlot].retired.clear();
        slotStates_[commandSlot].submitted = false;
    }
    activeCommandSlot_ = commandSlot;
    hasActiveSlot_ = true;

    for (auto& layer : layers_) {
        layer.pendingSerial = 0;
    }
    if (overlays.empty()) return true;
    if (!ensurePipeline(device, outputFormat)) return false;

    const std::array<const GpuOverlayImage*, kLayerCount> inputs{
        overlays.subtitles.get(),
        overlays.gameSubHud.get(),
        overlays.danmakuChat.get(),
    };
    const UINT uiBaseOffset = kLayerCount * 2u;
    const UINT slotBase = (commandSlot % kDescriptorRingSlots) * kDescriptorsPerSlot;
    const auto nullBgSrv = makeTexture2DSrvDesc(
        outputFormat == DXGI_FORMAT_R10G10B10A2_UNORM
            ? DXGI_FORMAT_R10G10B10A2_UNORM
            : DXGI_FORMAT_R8G8B8A8_UNORM);
    const auto nullOverlaySrv = makeTexture2DSrvDesc(DXGI_FORMAT_R8G8B8A8_UNORM);

    for (UINT i = 0; i < kLayerCount; ++i) {
        auto& layer = layers_[i];
        const GpuOverlayImage* img = inputs[i];
        if (!img || !img->valid()) {
            stager_.stageSrv(nullptr, &nullOverlaySrv, visibleHeap_.Get(), slotBase + i * 2u);
            stager_.stageSrv(nullptr, &nullBgSrv, visibleHeap_.Get(), slotBase + i * 2u + 1u);
            stager_.stageSrv(nullptr, &nullOverlaySrv, visibleHeap_.Get(), slotBase + uiBaseOffset + i * 2u);
            stager_.stageSrv(nullptr, &nullBgSrv, visibleHeap_.Get(), slotBase + uiBaseOffset + i * 2u + 1u);
            continue;
        }

        const DXGI_FORMAT texFmt = overlayDxgiFormat(img->format);
        if (!layer.texture || layer.width != img->rectW || layer.height != img->rectH || layer.format != texFmt) {
            if (layer.texture) {
                slotStates_[commandSlot].retired.push_back(std::move(layer.texture));
            }
            layer.texture = pipeline::makeTexture(device, img->rectW, img->rectH, texFmt, false);
            if (!layer.texture) {
                layer.width = 0;
                layer.height = 0;
                layer.format = DXGI_FORMAT_UNKNOWN;
                layer.uploadedSerial = 0;
                return false;
            }
            layer.width = img->rectW;
            layer.height = img->rectH;
            layer.format = texFmt;
            layer.uploadedSerial = 0;
        }

        if (layer.uploadedSerial != img->serial) {
            const size_t rowBytes = size_t(img->rectW) * 4u;
            const UINT pitch = (UINT(rowBytes) + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u) &
                               ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
            const uint64_t requiredBytes = uint64_t(pitch) * uint64_t(img->rectH);

            if (layer.uploadSlots.size() <= commandSlot) {
                layer.uploadSlots.resize(size_t(commandSlot) + 1u);
            }
            auto& upload = layer.uploadSlots[commandSlot];
            if (!upload || upload->GetDesc().Width < requiredBytes) {
                if (upload) {
                    slotStates_[commandSlot].retired.push_back(std::move(upload));
                }
                const uint64_t allocBytes = (requiredBytes + 65535ull) & ~65535ull;
                upload = pipeline::makeUploadBuffer(device, std::max<uint64_t>(allocBytes, 65536ull));
                if (!upload) return false;
            }

            void* mapped = nullptr;
            const D3D12_RANGE noRead{ 0, 0 };
            if (FAILED(upload->Map(0, &noRead, &mapped)) || !mapped) {
                return false;
            }
            auto* dst = static_cast<uint8_t*>(mapped);
            const uint8_t* src = img->pixels.data();
            for (uint32_t y = 0; y < img->rectH; ++y) {
                std::memcpy(dst + size_t(pitch) * y, src + rowBytes * y, rowBytes);
            }
            const D3D12_RANGE written{ 0, size_t(requiredBytes) };
            upload->Unmap(0, &written);

            D3D12_TEXTURE_COPY_LOCATION srcLoc{};
            srcLoc.pResource = upload.Get();
            srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            srcLoc.PlacedFootprint.Footprint = { texFmt, img->rectW, img->rectH, 1, pitch };

            D3D12_TEXTURE_COPY_LOCATION dstLoc{};
            dstLoc.pResource = layer.texture.Get();
            dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;

            const auto toCopy = makeTransition(layer.texture.Get(),
                                               D3D12_RESOURCE_STATE_COMMON,
                                               D3D12_RESOURCE_STATE_COPY_DEST);
            list->ResourceBarrier(1, &toCopy);
            list->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);
            const auto toCommon = makeTransition(layer.texture.Get(),
                                                 D3D12_RESOURCE_STATE_COPY_DEST,
                                                 D3D12_RESOURCE_STATE_COMMON);
            list->ResourceBarrier(1, &toCommon);
            layer.pendingSerial = img->serial;
        }

        const auto srvDesc = makeTexture2DSrvDesc(texFmt);
        stager_.stageSrv(layer.texture.Get(), &srvDesc, visibleHeap_.Get(), slotBase + i * 2u);
        stager_.stageSrv(nullptr, &nullBgSrv, visibleHeap_.Get(), slotBase + i * 2u + 1u);
        stager_.stageSrv(layer.texture.Get(), &srvDesc, visibleHeap_.Get(), slotBase + uiBaseOffset + i * 2u);
        stager_.stageSrv(nullptr, &nullBgSrv, visibleHeap_.Get(), slotBase + uiBaseOffset + i * 2u + 1u);
    }

    return true;
}

void GpuOverlayCompositor::draw(ID3D12GraphicsCommandList* list, ID3D12Resource* targetResource,
                                D3D12_CPU_DESCRIPTOR_HANDLE rtv, unsigned bufferWidth, unsigned bufferHeight,
                                DXGI_FORMAT outputFormat, const FrameOverlays& overlays,
                                bool uiTarget) {
    if (!list || !blendPso_ || !visibleHeap_ || overlays.empty() ||
        bufferWidth == 0 || bufferHeight == 0 || !hasActiveSlot_ ||
        outputFormat != outputFormat_) {
        return;
    }

    struct LayerDraw {
        bool active = false;
        float left = 0.0f;
        float top = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        LONG scLeft = 0;
        LONG scTop = 0;
        LONG scRight = 0;
        LONG scBottom = 0;
    };

    const std::array<const GpuOverlayImage*, kLayerCount> inputs{
        overlays.subtitles.get(),
        overlays.gameSubHud.get(),
        overlays.danmakuChat.get(),
    };
    std::array<LayerDraw, kLayerCount> draws{};
    uint32_t maxBgW = 0;
    uint32_t maxBgH = 0;
    LONG maxScRight = 0;
    LONG maxScBottom = 0;
    bool anyActive = false;

    for (UINT i = 0; i < kLayerCount; ++i) {
        const GpuOverlayImage* img = inputs[i];
        if (!img || !img->valid() || !layers_[i].texture) continue;

        const float scaleX = float(bufferWidth) / float(img->canvasWidth);
        const float scaleY = float(bufferHeight) / float(img->canvasHeight);
        const float left = std::clamp(float(img->rectX) * scaleX, 0.0f, float(bufferWidth));
        const float top = std::clamp(float(img->rectY) * scaleY, 0.0f, float(bufferHeight));
        const float right = std::clamp(float(img->rectX + img->rectW) * scaleX, left, float(bufferWidth));
        const float bottom = std::clamp(float(img->rectY + img->rectH) * scaleY, top, float(bufferHeight));
        const float w = right - left;
        const float h = bottom - top;
        if (w <= 0.0f || h <= 0.0f) continue;

        const LONG scLeft = std::clamp<LONG>(LONG(std::floor(left)), 0, LONG(bufferWidth));
        const LONG scTop = std::clamp<LONG>(LONG(std::floor(top)), 0, LONG(bufferHeight));
        const LONG scRight = std::clamp<LONG>(LONG(std::ceil(right)), scLeft, LONG(bufferWidth));
        const LONG scBottom = std::clamp<LONG>(LONG(std::ceil(bottom)), scTop, LONG(bufferHeight));
        if (scRight <= scLeft || scBottom <= scTop) continue;

        draws[i] = { true, left, top, w, h, scLeft, scTop, scRight, scBottom };
        maxBgW = std::max<uint32_t>(maxBgW, uint32_t(scRight - scLeft));
        maxBgH = std::max<uint32_t>(maxBgH, uint32_t(scBottom - scTop));
        maxScRight = std::max(maxScRight, scRight);
        maxScBottom = std::max(maxScBottom, scBottom);
        anyActive = true;
    }
    if (!anyActive) return;

    bool pqBgMode = (outputFormat == DXGI_FORMAT_R10G10B10A2_UNORM) &&
                    !uiTarget && (targetResource != nullptr) && (pqOpaquePso_ != nullptr);
    if (pqBgMode) {
        const auto targetDesc = targetResource->GetDesc();
        if (targetDesc.Format != DXGI_FORMAT_R10G10B10A2_UNORM ||
            targetDesc.Width < UINT64(maxScRight) ||
            targetDesc.Height < UINT(maxScBottom)) {
            pqBgMode = false;
        }
    }

    const UINT slotBase = (activeCommandSlot_ % kDescriptorRingSlots) * kDescriptorsPerSlot;
    if (pqBgMode) {
        if (!hdrBgScratch_ || hdrBgScratchW_ < maxBgW || hdrBgScratchH_ < maxBgH) {
            const uint32_t newW = std::max(maxBgW, hdrBgScratchW_);
            const uint32_t newH = std::max(maxBgH, hdrBgScratchH_);
            if (hdrBgScratch_) {
                slotStates_[activeCommandSlot_].retired.push_back(std::move(hdrBgScratch_));
            }
            hdrBgScratch_ = pipeline::makeTexture(device_, newW, newH, DXGI_FORMAT_R10G10B10A2_UNORM, false);
            if (!hdrBgScratch_) {
                hdrBgScratchW_ = 0;
                hdrBgScratchH_ = 0;
                return;
            }
            hdrBgScratchW_ = newW;
            hdrBgScratchH_ = newH;
        }
        const auto bgSrvDesc = makeTexture2DSrvDesc(DXGI_FORMAT_R10G10B10A2_UNORM);
        for (UINT i = 0; i < kLayerCount; ++i) {
            if (draws[i].active) {
                stager_.stageSrv(hdrBgScratch_.Get(), &bgSrvDesc, visibleHeap_.Get(), slotBase + i * 2u + 1u);
            }
        }
    }

    uint32_t mode = 0u;
    if (outputFormat == DXGI_FORMAT_R16G16B16A16_FLOAT) {
        mode = 1u;
    } else if (outputFormat == DXGI_FORMAT_R10G10B10A2_UNORM) {
        mode = pqBgMode ? 2u : 3u;
    }

    const D3D12_VIEWPORT viewport{ 0.0f, 0.0f, float(bufferWidth), float(bufferHeight), 0.0f, 1.0f };
    ID3D12DescriptorHeap* heaps[] = { visibleHeap_.Get() };

    for (UINT i = 0; i < kLayerCount; ++i) {
        const auto& d = draws[i];
        if (!d.active) continue;
        ID3D12Resource* overlayTex = layers_[i].texture.Get();

        if (pqBgMode) {
            const D3D12_RESOURCE_BARRIER preCopy[3]{
                makeTransition(overlayTex, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
                makeTransition(targetResource, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE),
                makeTransition(hdrBgScratch_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST),
            };
            list->ResourceBarrier(3, preCopy);

            D3D12_TEXTURE_COPY_LOCATION srcLoc{};
            srcLoc.pResource = targetResource;
            srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;

            D3D12_TEXTURE_COPY_LOCATION dstLoc{};
            dstLoc.pResource = hdrBgScratch_.Get();
            dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;

            const D3D12_BOX srcBox{
                UINT(d.scLeft), UINT(d.scTop), 0u,
                UINT(d.scRight), UINT(d.scBottom), 1u,
            };
            list->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, &srcBox);

            const D3D12_RESOURCE_BARRIER postCopy[2]{
                makeTransition(targetResource, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
                makeTransition(hdrBgScratch_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
            };
            list->ResourceBarrier(2, postCopy);
        } else {
            const auto toPsr = makeTransition(overlayTex, D3D12_RESOURCE_STATE_COMMON,
                                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &toPsr);
        }

        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->RSSetViewports(1, &viewport);
        const D3D12_RECT scissor{ d.scLeft, d.scTop, d.scRight, d.scBottom };
        list->RSSetScissorRects(1, &scissor);
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(rootSig_.Get());
        list->SetPipelineState(pqBgMode ? pqOpaquePso_.Get() : blendPso_.Get());

        OverlayRootConstants constants{};
        constants.dstRect[0] = d.left;
        constants.dstRect[1] = d.top;
        constants.dstRect[2] = d.width;
        constants.dstRect[3] = d.height;
        constants.rtSize[0] = float(bufferWidth);
        constants.rtSize[1] = float(bufferHeight);
        constants.bgOrigin[0] = float(d.scLeft);
        constants.bgOrigin[1] = float(d.scTop);
        constants.mode = mode;
        constants.hdrOverlayNits = (std::isfinite(overlays.hdrOverlayNits) &&
                                    overlays.hdrOverlayNits >= 100.0f &&
                                    overlays.hdrOverlayNits <= 500.0f)
            ? overlays.hdrOverlayNits
            : 203.0f;
        list->SetGraphicsRoot32BitConstants(0, 12, &constants, 0);

        const UINT tableSlot = slotBase + (uiTarget ? (kLayerCount * 2u) : 0u) + i * 2u;
        const D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle{
            visibleHeap_->GetGPUDescriptorHandleForHeapStart().ptr + size_t(tableSlot) * descriptorIncrement_
        };
        list->SetGraphicsRootDescriptorTable(1, gpuHandle);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(6, 1, 0, 0);

        if (pqBgMode) {
            const D3D12_RESOURCE_BARRIER postDraw[2]{
                makeTransition(overlayTex, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON),
                makeTransition(hdrBgScratch_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON),
            };
            list->ResourceBarrier(2, postDraw);
        } else {
            const auto toCommon = makeTransition(overlayTex, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                                 D3D12_RESOURCE_STATE_COMMON);
            list->ResourceBarrier(1, &toCommon);
        }
    }
}

void GpuOverlayCompositor::commitUploads() {
    for (auto& layer : layers_) {
        if (layer.pendingSerial != 0) {
            layer.uploadedSerial = layer.pendingSerial;
            layer.pendingSerial = 0;
        }
    }
    if (hasActiveSlot_ && activeCommandSlot_ < slotStates_.size()) {
        slotStates_[activeCommandSlot_].submitted = true;
    }
    hasActiveSlot_ = false;
}

void GpuOverlayCompositor::discardUploads() {
    for (auto& layer : layers_) {
        layer.pendingSerial = 0;
    }
    hasActiveSlot_ = false;
}

} // namespace veyra::engine
