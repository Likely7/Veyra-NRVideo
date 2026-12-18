// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors (https://github.com/DosukaSOL/PushFPS).
// Ported into Veyra on 2026-11-19 from PushFPS src/pipeline/PushHudLock.cpp (commit 3be641ca) and adapted: renamed and wired
// into Veyra's settings, engine and interface.
#include "veyra/pipeline/HudLock.h"
#include <bit>
#include <format>

namespace veyra::pipeline {
namespace {
// x: RGB stillness [0..1], y: live edge contrast, z: signed translucent bar stillness [-1..1], w: motion-witnessed HUD proof [0..1]
constexpr DXGI_FORMAT kStateFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DXGI_FORMAT kMaskFormat = DXGI_FORMAT_R8_UNORM;
constexpr DXGI_FORMAT kLayoutFormat = DXGI_FORMAT_R32_UINT;
constexpr UINT kPanelColumns = 20, kPanelRows = 12;
constexpr UINT kPanelHeader = 6;
// Descriptor layouts:
//   update:  per parity { t0 current, t1 previous, u0 state }
//   dynamic: per parity { t0 current, t1 state, t2 previous, u0 dynamicMask }
//   mask:    3 sets: 0=core { t0 state, t1 null, u0 coreMask },
//                    1=dilate0 { t0 state, t1 coreMask, u0 lockMask[0] },
//                    2=dilate1 { t0 state, t1 coreMask, u0 lockMask[1] }
//   inpaint: per parity { t0 real, t1 lockMask, u0 input }
//   compose: per (slot, held parity) { t0 heldReal, t1 newerReal, t2 maskHeld, t3 maskNewer,
//                                      t4 fillHeld, t5 fillNewer, t6 dynamicMask, u0 generated }
constexpr UINT kUpdateStride = 3, kDynamicStride = 4, kMaskStride = 3, kInpaintStride = 3, kComposeStride = 8;
constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr D3D12_RESOURCE_STATES kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr D3D12_RESOURCE_STATES kCommon = D3D12_RESOURCE_STATE_COMMON;
}

std::string HudLock::describe() const {
    return std::format("HUD lock {}x{} mode={} static={} dynamic={} preFgInpaint={} shared={} generated={} vfgPair={} panelMotion={}",
                       width_, height_, outputMode_, staticLock_, dynamicActive(), prepareFgInput_, sharesInput_ ? 1 : 0, generatedCount_, layout_ != nullptr, panelMotion_);
}

bool HudLock::initialize(ID3D12Device* device, uint32_t width, uint32_t height, DXGI_FORMAT format,
                         unsigned outputMode, bool staticLock, bool dynamicProtection, bool composeGenerated,
                         ID3D12Resource* const sharedInput[2], StaticMode mode) {
    if (!device || !width || !height || format == DXGI_FORMAT_UNKNOWN) return false;
    width_ = width; height_ = height; format_ = format; outputMode_ = outputMode;
    staticLock_ = staticLock;
    prepareFgInput_ = false;
    sharesInput_ = false;
    primed_ = false;
    lastUpdatedParity_ = 0;

    D3D12_FEATURE_DATA_FORMAT_SUPPORT maskCaps{kMaskFormat};
    const bool r8UavStore = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &maskCaps, sizeof maskCaps)) &&
                            (maskCaps.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE);
    std::vector<uint8_t> cs;
    if (dynamicProtection) {
        cellSize_ = std::clamp((height_ + 269u) / 270u, 2u, 8u);
        maskWidth_ = (width_ + cellSize_ - 1) / cellSize_;
        maskHeight_ = (height_ + cellSize_ - 1) / cellSize_;
        if (r8UavStore &&
            dynamic_.loadShader("HudLockDynamic.dxil", cs) &&
            dynamic_.create(device, cs, 2 * kDynamicStride, 3, 1, kConstants) &&
            fill_.loadShader("HudLockFill.dxil", cs) && fill_.create(device, cs, 2, 1, 1, 4)) {
            dynamicMask_ = makeTexture(device, maskWidth_, maskHeight_, kMaskFormat, true);
            if (dynamicMask_) protectionMask_ = makeTexture(device, maskWidth_, maskHeight_, kMaskFormat, true);
        }
        if (!dynamicActive()) {
            dynamicMask_.Reset();
            veyra::log::warn("hud-lock", "dynamic HUD mask unavailable");
        }
    }
    if (!staticLock_ && !dynamicActive()) return false;
    state_ = makeTexture(device, width_, height_, kStateFormat, true);
    if (!state_) return false;
    if (!update_.loadShader("HudLockUpdate.dxil", cs) || !update_.create(device, cs, 2 * kUpdateStride, 2, 1, kConstants)) return false;

    layout_.Reset();
    panelMotion_ = staticLock_ && mode == StaticMode::VfgHigh2x && composeGenerated;
    if (panelMotion_ || (staticLock_ && mode == StaticMode::VfgPair && composeGenerated)) {
        // One compact bounds + motion table per corner, never a full-frame mask.
        const UINT entries = kPanelHeader + (panelMotion_ ? kPanelColumns * kPanelRows : 0u);
        layout_ = makeTexture(device, 4, entries, kLayoutFormat, true);
        if (!layout_ || !mask_.loadShader("HudLockVfgLayout.dxil", cs) ||
            !mask_.create(device, cs, 2 * kMaskStride, 2, 1, kConstants)) return false;
    } else if (staticLock_) {
        if (!r8UavStore) return false;
        coreMask_ = makeTexture(device, width_, height_, kMaskFormat, true);
        lockMask_[0] = makeTexture(device, width_, height_, kMaskFormat, true);
        lockMask_[1] = makeTexture(device, width_, height_, kMaskFormat, true);
        if (!coreMask_ || !lockMask_[0] || !lockMask_[1]) return false;
        if (!mask_.loadShader("HudLockMask.dxil", cs) || !mask_.create(device, cs, 3 * kMaskStride, 2, 1, kConstants)) return false;
        if (mode == StaticMode::Inpaint) {
            if (inpaint_.loadShader("HudLockInpaint.dxil", cs) &&
                inpaint_.create(device, cs, 2 * kInpaintStride, 2, 1, kConstants)) {
                if (sharedInput && sharedInput[0] && sharedInput[1]) {
                    input_[0] = sharedInput[0];
                    input_[1] = sharedInput[1];
                    sharesInput_ = true;
                    prepareFgInput_ = true;
                } else {
                    input_[0] = makeTexture(device, width_, height_, format_, true);
                    input_[1] = makeTexture(device, width_, height_, format_, true);
                    if (input_[0] && input_[1]) prepareFgInput_ = true;
                    else { input_[0].Reset(); input_[1].Reset(); }
                }
            }
            if (!prepareFgInput_) veyra::log::warn("hud-lock", "pre-FG HUD inpaint unavailable; running compose-only");
        }
    }

    if (composeGenerated) {
        if (!supportsTypedUavLoad(device, format_) ||
            !compose_.loadShader(layout_ ? "HudLockVfgCompose.dxil" : "HudLockCompose.dxil", cs) ||
            !compose_.create(device, cs, kMaxGenerated * 2 * kComposeStride, layout_ ? 5 : 7, 1, kConstants)) return false;
    }
    veyra::log::info("hud-lock", std::format("created {} inPlace=1", describe()));
    return true;
}

void HudLock::createViews(ID3D12Device* device, DescriptorStager& stager, ID3D12Resource* const real[2],
                          ID3D12Resource* const* generated, unsigned generatedCount,
                          ID3D12Resource* const detection[2]) {
    real_[0] = real[0]; real_[1] = real[1];
    detection_[0] = (detection && detection[0]) ? detection[0] : real[0];
    detection_[1] = (detection && detection[1]) ? detection[1] : real[1];
    generatedCount_ = compose_.heap ? std::min<unsigned>(generatedCount, kMaxGenerated) : 0u;
    for (unsigned i = 0; i < generatedCount_; ++i) generated_[i] = generated[i];

    D3D12_SHADER_RESOURCE_VIEW_DESC maskSrv{};
    maskSrv.Format = kMaskFormat;
    maskSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    maskSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    maskSrv.Texture2D.MipLevels = 1;

    if (dynamicActive()) {
        stager.stageSrv(dynamicMask_.Get(), &maskSrv, fill_.heap.Get(), 0);
        makeUav(device, protectionMask_.Get(), kMaskFormat, cpuHandleOf(fill_, 1));
    }
    if (layout_) {
        for (unsigned parity = 0; parity < 2; ++parity) {
            const UINT base = parity * kMaskStride;
            stager.stageSrv(detection_[parity], nullptr, mask_.heap.Get(), base);
            stager.stageSrv(detection_[1 - parity], nullptr, mask_.heap.Get(), base + 1);
            makeUav(device, layout_.Get(), kLayoutFormat, cpuHandleOf(mask_, base + 2));
        }
    } else if (staticLock_) {
        // Set 0: stage 0 (core). t1 is unused by stage 0; bind null SRV so coreMask_ is never both SRV and UAV.
        stager.stageSrv(state_.Get(), nullptr, mask_.heap.Get(), 0);
        stager.stageSrv(nullptr, &maskSrv, mask_.heap.Get(), 1);
        makeUav(device, coreMask_.Get(), kMaskFormat, cpuHandleOf(mask_, 2));
        for (unsigned parity = 0; parity < 2; ++parity) {
            const UINT mBase = (1u + parity) * kMaskStride;
            stager.stageSrv(state_.Get(), nullptr, mask_.heap.Get(), mBase);
            stager.stageSrv(coreMask_.Get(), &maskSrv, mask_.heap.Get(), mBase + 1);
            makeUav(device, lockMask_[parity].Get(), kMaskFormat, cpuHandleOf(mask_, mBase + 2));
        }
    }
    for (unsigned parity = 0; parity < 2; ++parity) {
        const UINT base = parity * kUpdateStride;
        stager.stageSrv(detection_[parity], nullptr, update_.heap.Get(), base);
        stager.stageSrv(detection_[1 - parity], nullptr, update_.heap.Get(), base + 1);
        makeUav(device, state_.Get(), kStateFormat, cpuHandleOf(update_, base + 2));
        if (dynamicActive()) {
            const UINT maskBase = parity * kDynamicStride;
            stager.stageSrv(detection_[parity], nullptr, dynamic_.heap.Get(), maskBase);
            stager.stageSrv(state_.Get(), nullptr, dynamic_.heap.Get(), maskBase + 1);
            stager.stageSrv(detection_[1 - parity], nullptr, dynamic_.heap.Get(), maskBase + 2);
            makeUav(device, dynamicMask_.Get(), kMaskFormat, cpuHandleOf(dynamic_, maskBase + 3));
        }
        if (prepareFgInput_) {
            const UINT iBase = parity * kInpaintStride;
            stager.stageSrv(real_[parity], nullptr, inpaint_.heap.Get(), iBase);
            stager.stageSrv(lockMask_[parity].Get(), &maskSrv, inpaint_.heap.Get(), iBase + 1);
            makeUav(device, input_[parity].Get(), format_, cpuHandleOf(inpaint_, iBase + 2));
        }
    }
    for (unsigned slot = 0; slot < generatedCount_; ++slot)
        for (unsigned held = 0; held < 2; ++held) {
            const UINT base = (slot * 2 + held) * kComposeStride;
            stager.stageSrv(real_[held], nullptr, compose_.heap.Get(), base + 0);
            stager.stageSrv(real_[1 - held], nullptr, compose_.heap.Get(), base + 1);
            makeUav(device, generated_[slot], format_, cpuHandleOf(compose_, base + 7));
            if (layout_) {
                stager.stageSrv(state_.Get(), nullptr, compose_.heap.Get(), base + 2);
                stager.stageSrv(layout_.Get(), nullptr, compose_.heap.Get(), base + 3);
                stager.stageSrv(dynamicActive() ? protectionMask_.Get() : nullptr, &maskSrv, compose_.heap.Get(), base + 4);
                continue;
            }
            stager.stageSrv(staticLock_ ? lockMask_[held].Get() : nullptr, &maskSrv, compose_.heap.Get(), base + 2);
            stager.stageSrv(staticLock_ ? lockMask_[1 - held].Get() : nullptr, &maskSrv, compose_.heap.Get(), base + 3);
            stager.stageSrv(prepareFgInput_ ? input_[held].Get() : real_[held], nullptr, compose_.heap.Get(), base + 4);
            stager.stageSrv(prepareFgInput_ ? input_[1 - held].Get() : real_[1 - held], nullptr, compose_.heap.Get(), base + 5);
            stager.stageSrv(dynamicActive() ? protectionMask_.Get() : nullptr, &maskSrv, compose_.heap.Get(), base + 6);
        }
}

bool HudLock::update(ID3D12GraphicsCommandList* list, StateTracker& tracker, unsigned parity, bool reset) {
    if (!list || parity > 1 || !real_[0] || !real_[1] || !detection_[0] || !detection_[1]) return false;
    if (!primed_) { reset = true; primed_ = true; }
    lastUpdatedParity_ = parity;

    if (prepareFgInput_ && !sharesInput_) {
        tracker.queueTransition(list, real_[parity], D3D12_RESOURCE_STATE_COPY_SOURCE);
        tracker.queueTransition(list, input_[parity].Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        tracker.flushBarriers(list);
        list->CopyResource(input_[parity].Get(), real_[parity]);
    }

    const UINT gx = (width_ + 15) / 16, gy = (height_ + 15) / 16;
    float c[kConstants]{};
    c[0] = std::bit_cast<float>(width_); c[1] = std::bit_cast<float>(height_);
    c[2] = std::bit_cast<float>(uint32_t(reset ? 1 : 0)); c[3] = std::bit_cast<float>(uint32_t(outputMode_));
    c[4] = std::bit_cast<float>(uint32_t(dynamicActive() ? 1 : 0));
    tracker.queueTransition(list, detection_[parity], kRead);
    tracker.queueTransition(list, detection_[1 - parity], kRead);
    tracker.queueUavAccess(list, state_.Get());
    tracker.flushBarriers(list);
    const UINT base = parity * kUpdateStride;
    update_.bind(list, c, gpuHandleOf(update_, base).ptr, gpuHandleOf(update_, base + 2).ptr);
    list->Dispatch(gx, gy, 1);

    tracker.queueTransition(list, state_.Get(), kRead);
    if (layout_) {
        const UINT mBase = parity * kMaskStride;
        c[7] = std::bit_cast<float>(panelMotion_ ? kPanelHeader : 0u);
        tracker.queueUavAccess(list, layout_.Get());
        tracker.flushBarriers(list);
        mask_.bind(list, c, gpuHandleOf(mask_, mBase).ptr, gpuHandleOf(mask_, mBase + 2).ptr);
        list->Dispatch(4, 1, 1);
        if (panelMotion_ && !reset) {
            tracker.queueUavAccess(list, layout_.Get());
            tracker.flushBarriers(list);
            c[5] = std::bit_cast<float>(kPanelColumns);
            c[6] = std::bit_cast<float>(kPanelRows);
            mask_.bind(list, c, gpuHandleOf(mask_, mBase).ptr, gpuHandleOf(mask_, mBase + 2).ptr);
            list->Dispatch(4, kPanelColumns, kPanelRows);
        }
        tracker.queueTransition(list, layout_.Get(), kCommon);
    } else if (staticLock_) {
        float mc[kConstants]{};
        mc[0] = std::bit_cast<float>(width_);
        mc[1] = std::bit_cast<float>(height_);
        mc[3] = std::bit_cast<float>(uint32_t(outputMode_));
        mc[4] = std::bit_cast<float>(uint32_t(reset ? 1 : 0));
        mc[5] = std::bit_cast<float>(uint32_t(1u)); // requireMotionProof=1: never lock/inpaint paused maps or scenes
        if (reset) {
            mc[2] = std::bit_cast<float>(uint32_t(1u)); // stage 1 clear both parities
            tracker.queueTransition(list, coreMask_.Get(), kRead);
            tracker.queueUavAccess(list, lockMask_[0].Get());
            tracker.queueUavAccess(list, lockMask_[1].Get());
            tracker.flushBarriers(list);
            for (unsigned p = 0; p < 2; ++p) {
                const UINT mBase = (1u + p) * kMaskStride;
                mask_.bind(list, mc, gpuHandleOf(mask_, mBase).ptr, gpuHandleOf(mask_, mBase + 2).ptr);
                list->Dispatch(gx, gy, 1);
            }
            tracker.queueTransition(list, coreMask_.Get(), kCommon);
            tracker.queueTransition(list, lockMask_[0].Get(), kCommon);
            tracker.queueTransition(list, lockMask_[1].Get(), kCommon);
        } else {
            // Stage 0: confirmed HUD core into coreMask_.
            mc[2] = std::bit_cast<float>(uint32_t(0u));
            tracker.queueUavAccess(list, coreMask_.Get());
            tracker.flushBarriers(list);
            mask_.bind(list, mc, gpuHandleOf(mask_, 0).ptr, gpuHandleOf(mask_, 2).ptr);
            list->Dispatch(gx, gy, 1);
            // Stage 1: dilate coreMask_ into lockMask_[parity] (1.0 core, 0.5 skirt).
            mc[2] = std::bit_cast<float>(uint32_t(1u));
            tracker.queueTransition(list, coreMask_.Get(), kRead);
            tracker.queueUavAccess(list, lockMask_[parity].Get());
            tracker.flushBarriers(list);
            const UINT mBase = (1u + parity) * kMaskStride;
            mask_.bind(list, mc, gpuHandleOf(mask_, mBase).ptr, gpuHandleOf(mask_, mBase + 2).ptr);
            list->Dispatch(gx, gy, 1);

            if (prepareFgInput_) {
                const uint32_t scale = (height_ >= 1800u) ? 2u : 1u;
                float ic[kConstants]{};
                ic[0] = std::bit_cast<float>(width_);
                ic[1] = std::bit_cast<float>(height_);
                ic[2] = std::bit_cast<float>(uint32_t(20u * scale)); // primary reach: 40 px @ 4K (fallback up to 104 px)
                tracker.queueTransition(list, real_[parity], kRead);
                tracker.queueTransition(list, lockMask_[parity].Get(), kRead);
                tracker.queueUavAccess(list, input_[parity].Get());
                tracker.flushBarriers(list);
                const UINT iBase = parity * kInpaintStride;
                inpaint_.bind(list, ic, gpuHandleOf(inpaint_, iBase).ptr, gpuHandleOf(inpaint_, iBase + 2).ptr);
                list->Dispatch(gx, gy, 1);
            }
            tracker.queueTransition(list, coreMask_.Get(), kCommon);
            tracker.queueTransition(list, lockMask_[parity].Get(), kCommon);
        }
    }

    if (dynamicActive()) {
        c[4] = std::bit_cast<float>(cellSize_);
        c[5] = std::bit_cast<float>(maskWidth_);
        c[6] = std::bit_cast<float>(maskHeight_);
        tracker.queueUavAccess(list, dynamicMask_.Get());
        tracker.flushBarriers(list);
        const UINT maskBase = parity * kDynamicStride;
        dynamic_.bind(list, c, gpuHandleOf(dynamic_, maskBase).ptr, gpuHandleOf(dynamic_, maskBase + 3).ptr);
        list->Dispatch((maskWidth_ + 7) / 8, (maskHeight_ + 7) / 8, 1);
        tracker.queueTransition(list, dynamicMask_.Get(), kRead);
        tracker.queueUavAccess(list, protectionMask_.Get());
        tracker.flushBarriers(list);
        const float fillConstants[] = {std::bit_cast<float>(maskWidth_), std::bit_cast<float>(maskHeight_), c[2], 0};
        fill_.bind(list, fillConstants, gpuHandleOf(fill_, 0).ptr, gpuHandleOf(fill_, 1).ptr);
        list->Dispatch((maskWidth_ + 7) / 8, (maskHeight_ + 7) / 8, 1);
        tracker.queueTransition(list, dynamicMask_.Get(), kCommon);
        tracker.queueTransition(list, protectionMask_.Get(), kCommon);
    }

    if (prepareFgInput_) tracker.queueTransition(list, input_[parity].Get(), kCommon);
    tracker.queueTransition(list, state_.Get(), kCommon);
    tracker.queueTransition(list, detection_[parity], kCommon);
    tracker.queueTransition(list, detection_[1 - parity], kCommon);
    tracker.queueTransition(list, real_[parity], kCommon);
    tracker.flushBarriers(list);
    return true;
}

bool HudLock::compose(ID3D12GraphicsCommandList* list, StateTracker& tracker, unsigned slot, unsigned heldParity,
                      bool useNewerHud, float t, bool guardedWarp) {
    if (!list || slot >= generatedCount_ || heldParity > 1 || !generated_[slot] || !real_[0] || !real_[1]) return false;
    auto* generated = generated_[slot];
    const bool useNewer = dynamicActive() && useNewerHud;
    const bool heldIsLatest = (heldParity == lastUpdatedParity_);
    const uint32_t flags = (prepareFgInput_ ? 1u : 0u) | (heldIsLatest ? 2u : 0u) | 4u | (guardedWarp ? 8u : 0u);

    float c[kConstants]{};
    c[0] = std::bit_cast<float>(width_); c[1] = std::bit_cast<float>(height_);
    c[2] = std::bit_cast<float>(uint32_t(outputMode_));
    constexpr uint32_t grid = kPanelColumns | (kPanelRows << 8) | (kPanelHeader << 16);
    c[3] = std::bit_cast<float>(panelMotion_ ? grid : uint32_t(staticLock_ && !layout_));
    c[4] = std::bit_cast<float>(dynamicActive() ? cellSize_ : 0u);
    c[5] = std::bit_cast<float>(uint32_t(useNewer));
    c[6] = std::bit_cast<float>(flags);
    c[7] = std::clamp(t, 0.0f, 1.0f);

    tracker.queueUavAccess(list, generated);
    tracker.queueTransition(list, real_[0], kRead);
    tracker.queueTransition(list, real_[1], kRead);
    if (layout_) {
        tracker.queueTransition(list, state_.Get(), kRead);
        tracker.queueTransition(list, layout_.Get(), kRead);
    } else if (staticLock_) {
        tracker.queueTransition(list, lockMask_[0].Get(), kRead);
        tracker.queueTransition(list, lockMask_[1].Get(), kRead);
    }
    if (prepareFgInput_) {
        tracker.queueTransition(list, input_[0].Get(), kRead);
        tracker.queueTransition(list, input_[1].Get(), kRead);
    }
    if (dynamicActive()) tracker.queueTransition(list, protectionMask_.Get(), kRead);
    tracker.flushBarriers(list);

    const UINT base = (slot * 2 + heldParity) * kComposeStride;
    compose_.bind(list, c, gpuHandleOf(compose_, base).ptr, gpuHandleOf(compose_, base + 7).ptr);
    list->Dispatch((width_ + 15) / 16, (height_ + 15) / 16, 1);

    // Keep generated in UAV for any chained post-FG pass; callers transition to COMMON once at the end.
    tracker.queueTransition(list, real_[0], kCommon);
    tracker.queueTransition(list, real_[1], kCommon);
    if (layout_) {
        tracker.queueTransition(list, state_.Get(), kCommon);
        tracker.queueTransition(list, layout_.Get(), kCommon);
    } else if (staticLock_) {
        tracker.queueTransition(list, lockMask_[0].Get(), kCommon);
        tracker.queueTransition(list, lockMask_[1].Get(), kCommon);
    }
    if (prepareFgInput_) {
        tracker.queueTransition(list, input_[0].Get(), kCommon);
        tracker.queueTransition(list, input_[1].Get(), kCommon);
    }
    if (dynamicActive()) tracker.queueTransition(list, protectionMask_.Get(), kCommon);
    tracker.flushBarriers(list);
    return true;
}
}
