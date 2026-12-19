// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors (https://github.com/DosukaSOL/PushFPS).
// Ported into Veyra on 2026-11-19 from PushFPS include/veyra/pipeline/PushHudLock.h (commit 3be641ca) and adapted: renamed and wired
// into Veyra's settings, engine and interface.
#pragma once
//
// Live HUD Lock (EnhancementSettings::hudLock): the HUD found pixel by
// pixel on every real frame and kept out of frame generation.
//
// Frame generation interpolates every pixel between two real frames. Over a
// moving picture it pulls a still, sharp overlay (text, crosshair, buttons,
// semi-transparent dividers, minimap frame) along with the motion around it,
// so the overlay smears or wobbles in the generated frames. HUD Lock prevents
// both optical-flow contamination and post-FG shimmer:
//   1. update (per real frame, before FG capture):
//      - HudLockUpdate: tracks RGB stillness, live two-frame edge contrast,
//        two-sided translucent signed-bar stillness, and motion-witnessed proof.
//      - HudLockMask: classifies confirmed HUD edges, enclosed button/stroke
//        interiors, and anchored translucent bars (1.0 core + 0.5 fill skirt).
//      - HudLockInpaint (when prepareFgInput is active): fills masked HUD
//        pixels in input_[parity] before FG sees the frame so optical flow
//        interpolates clean moving scenery underneath.
//      - HudLockDynamic / HudLockFill (when dynamicProtection is active):
//        tracks changing HUD meters inside static rails/anchors.
//   2. compose (per generated frame, in-place UAV RMW):
//      - Restores static opaque HUD razor-sharp and applies translucent-aware
//        regression lerp(A, B, t) + m * (G - lerp(fA, fB, t)) on semi-transparent
//        bars and fringes so moving scenery glides cleanly behind them.
//      - Releases immediately when a HUD disappears or a paused scene starts moving.
#include "veyra/pipeline/GpuPassUtils.h"
#include <algorithm>
#include <array>
#include <string>

namespace veyra::pipeline {

class HudLock {
public:
    static constexpr UINT kConstants = 8;
    static constexpr UINT kMaxGenerated = 32;
    // outputMode: how the frames are encoded, as EffectExclusion (0 sRGB, 1 scRGB, 2 PQ).
    // sharedInput: optional pre-FG input textures owned by an upstream pass (e.g. HudProtect).
    // VFG uses the intact pair for motion inference and only corrects confirmed HUD on generated frames.
    enum class StaticMode { ComposeOnly, Inpaint, VfgPair, VfgHigh2x };
    bool initialize(ID3D12Device* device, uint32_t width, uint32_t height, DXGI_FORMAT format,
                    unsigned outputMode, bool staticLock = true, bool dynamicProtection = false,
                    bool composeGenerated = true, ID3D12Resource* const sharedInput[2] = nullptr,
                    StaticMode mode = StaticMode::ComposeOnly);
    ID3D12Resource* stillState() const { return state_.Get(); }
    ID3D12Resource* dynamicMask() const { return protectionMask_.Get(); }
    // Pair-local panel bounds for the high VFG warp. The graph tracks transitions.
    ID3D12Resource* vfgLayout() const { return panelMotion_ ? layout_.Get() : nullptr; }
    ID3D12Resource* input(unsigned parity) const { return (prepareFgInput_ && parity < 2) ? input_[parity].Get() : nullptr; }
    unsigned dynamicCell() const { return dynamicActive() ? cellSize_ : 0; }
    bool dynamicActive() const { return bool(protectionMask_); }
    // real[0..1]: the graph's two real-frame textures by parity (color source for inpaint & compose);
    // generated: generated-frame textures in slot order;
    // detection: optional pre-enhancement detection frames (defaults to real).
    void createViews(ID3D12Device* device, DescriptorStager& stager, ID3D12Resource* const real[2],
                     ID3D12Resource* const* generated, unsigned generatedCount,
                     ID3D12Resource* const detection[2] = nullptr);
    // Before FG capture of real frame `parity`: learn from detection[1-parity] -> detection[parity]
    // and (when prepareFgInput is active) clean masked HUD pixels out of input(parity).
    // reset: no valid previous frame (start, seek, settings change): start over.
    bool update(ID3D12GraphicsCommandList* list, StateTracker& tracker, unsigned parity, bool reset);
    // Composes locked HUD into generated[slot] in place.
    // heldParity: parity of the older real frame A (or latest real frame on resetFg / standalone tests).
    // t: interpolation phase in [0..1] from older real frame A toward newer real frame B.
    bool compose(ID3D12GraphicsCommandList* list, StateTracker& tracker, unsigned slot, unsigned heldParity,
                 bool useNewerHud = false, float t = 0.5f, bool guardedWarp = false);
    std::string describe() const;

private:
    uint32_t width_ = 0, height_ = 0;
    uint32_t cellSize_ = 0, maskWidth_ = 0, maskHeight_ = 0;
    unsigned outputMode_ = 0, generatedCount_ = 0;
    unsigned lastUpdatedParity_ = 0;
    bool staticLock_ = true;
    bool panelMotion_ = false;
    bool prepareFgInput_ = false;
    bool sharesInput_ = false;
    bool primed_ = false;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
    ComputePass update_, dynamic_, fill_, mask_, inpaint_, compose_;
    ComPtr<ID3D12Resource> state_, coreMask_, lockMask_[2], input_[2], dynamicMask_, protectionMask_, layout_;
    ID3D12Resource* real_[2]{};
    ID3D12Resource* detection_[2]{};
    ID3D12Resource* generated_[kMaxGenerated]{};
};
}
