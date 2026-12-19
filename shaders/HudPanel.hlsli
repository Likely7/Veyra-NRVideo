// SPDX-License-Identifier: GPL-3.0-only
static const uint kEnter = 0x100u;
static const uint kLeave = 0x200u;
static const uint kTransitionMask = kEnter | kLeave;

// Pixel-center coordinates, shared between the high-quality VFG resampler
// and the final HUD pass. Negative distances are inside the rounded panel.
float panelDistance(float2 p, float4 box) {
    float2 halfSize = (box.zw - box.xy) * 0.5;
    float radius = min(halfSize.x,halfSize.y) * 0.18;
    float2 d = abs(p - (box.xy + halfSize)) - halfSize + radius;
    return length(max(d,0.0)) + min(max(d.x,d.y),0.0) - radius;
}

float2 markerCenter(uint packed) {
    return float2(packed & 65535u,packed >> 16) * 0.5;
}
