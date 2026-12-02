// Output stabiliser (anti-flicker), stage 5 of
// docs/NR_FG_OPTIMIZATION_PLAN_2026-09-29.md.
//
// Independent implementation of the behaviour publicly described by
// DLSS5-Feeder 1.17/1.18's "Output stabiliser": hold the previous output where
// the source has not visibly changed. No code was taken from that project; only
// the described behaviour. See THIRD_PARTY_NOTICES.md.
//
// Deliberate differences from that description, and why:
//   * No reprojection. The plan explicitly excludes it: a wrong motion vector
//     would drag the previous output into a region that did move, which is the
//     ghosting this pass exists to avoid. Regions that moved simply stop
//     holding.
//   * The change test compares the *source* (the image going into NR) against
//     the previous source, not against our own output. Comparing the output
//     with itself would feed the hold back into its own decision and let a held
//     region stay held forever, which is a smear.
Texture2D<float4> Current : register(t0);        // this frame's NR result
Texture2D<float4> PreviousOutput : register(t1); // what we emitted last frame
Texture2D<float4> Base : register(t2);           // this frame's NR input
Texture2D<float> PreviousBase : register(t3);    // that input's linear luma one frame ago
RWTexture2D<float4> Output : register(u0);
RWTexture2D<float> NextBase : register(u1);
cbuffer Settings : register(b0) {
    uint2 Size;      // NR output extent (the dispatch grid)
    uint2 BaseSize;  // source extent; may differ under the realtime NR policy
    float HoldStrength;   // 0 is refused by the host, which skips the dispatch
    float Tolerance;      // relative box-luma delta that still counts as unchanged
    uint UseHistory;      // 0 on reset: publish current, seed history, hold nothing
};
// Linear luminance (the relative test with DarkFloor below makes the tolerance
// comparable across brightness). The stored value is always linear, never mapped.
float Luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
int2 ClampBase(int2 p) { return clamp(p, int2(0, 0), int2(BaseSize) - int2(1, 1)); }
int2 ClampOut(int2 p) { return clamp(p, int2(0, 0), int2(Size) - int2(1, 1)); }
// Mean luminance of the 3x3 neighbourhood, clamped at the frame edge.
float BoxLumaBase(int2 p, float2 scale) {
    const int2 c = int2(float2(p) * scale);
    float sum = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            sum += Luma(Base[ClampBase(c + int2(x, y))].rgb);
    return sum / 9.0;
}
float BoxLumaPreviousBase(int2 p, float2 scale) {
    const int2 c = int2(float2(p) * scale);
    float sum = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            sum += PreviousBase[ClampOut(c + int2(x, y))];
    return sum / 9.0;
}

groupshared float sCurLuma[18][18];
groupshared float sPrevLuma[18][18];

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 gtid : SV_GroupThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const bool sameSize = BaseSize.x == Size.x && BaseSize.y == Size.y;
    const bool useTile = sameSize && UseHistory != 0;
    if (useTile) {
        const int2 groupOrigin = int2(gid.xy) * 16 - 1;
        const int2 limit = int2(Size) - int2(1, 1);
        for (uint i = lane; i < 324u; i += 256u) {
            const uint ly = i / 18u;
            const uint lx = i - ly * 18u;
            const int2 sp = clamp(groupOrigin + int2(int(lx), int(ly)), int2(0, 0), limit);
            sCurLuma[ly][lx] = Luma(Base[sp].rgb);
            sPrevLuma[ly][lx] = PreviousBase[sp];
        }
    }
    GroupMemoryBarrierWithGroupSync();

    const int2 p = int2(id.xy);
    if (any(p >= int2(Size))) return;
    const float4 current = Current.Load(int3(p, 0));
    // Publish this frame's source luma unconditionally as the next anchor.
    const float2 scale = float2(BaseSize) / float2(Size);
    if (useTile) {
        NextBase[p] = sCurLuma[gtid.y + 1u][gtid.x + 1u];
    } else {
        const int2 baseTexel = ClampBase(int2((float2(p) + .5) * scale));
        NextBase[p] = Luma(Base.Load(int3(baseTexel, 0)).rgb);
    }
    // A non-finite sample must not be held: publish it and let the next frame
    // decide, rather than freezing corruption in place.
    if (!all(isfinite(current))) { Output[p] = current; return; }
    if (UseHistory == 0) { Output[p] = current; return; }
    const float4 previous = PreviousOutput.Load(int3(p, 0));
    if (!all(isfinite(previous)) || previous.a < .999) { Output[p] = current; return; }
    float currentLuma, previousLuma;
    if (useTile) {
        float cSum = 0, pSum = 0;
        [unroll] for (uint dy = 0; dy < 3; ++dy)
            [unroll] for (uint dx = 0; dx < 3; ++dx) {
                cSum += sCurLuma[gtid.y + dy][gtid.x + dx];
                pSum += sPrevLuma[gtid.y + dy][gtid.x + dx];
            }
        currentLuma = cSum / 9.0;
        previousLuma = pSum / 9.0;
    } else {
        currentLuma = BoxLumaBase(p, scale);
        previousLuma = BoxLumaPreviousBase(p, scale);
    }
    // Relative difference above a dark floor, absolute below it (#416). The luma is
    // linear, so near black one or two 8-bit code values of capture-card noise
    // are a 5-10% relative change; with a bare epsilon the hold never engaged
    // in exactly the shadows where NR flickers. Below DarkFloor (linear 0.05,
    // about sRGB code 63) the tolerance is an absolute 0.05 * Tolerance
    // (0.001 at the 0.02 default: about 1-2 codes in deep shadow), while a dark
    // object that really moves still changes by several codes and is not held.
    static const float DarkFloor = 0.05;
    const float delta = abs(currentLuma - previousLuma) / max(max(currentLuma, previousLuma), DarkFloor);
    // Moved (or visibly changed) beyond tolerance: publish the new value and
    // hold nothing. This is what keeps motion from smearing.
    if (delta > Tolerance) { Output[p] = current; return; }
    // Unchanged: blend toward the previous output, fading the hold out over
    // the upper half of the tolerance instead of switching at it. Capture noise that
    // sits near the tolerance toggled pixels between "held" and "current" each frame,
    // which mottled exactly the shadows the stabiliser is meant to calm. Above the
    // tolerance nothing is held, as before, so motion still cannot smear.
    const float hold = HoldStrength * (1.0 - smoothstep(0.5 * Tolerance, Tolerance, delta));
    Output[p] = float4(lerp(current.rgb, previous.rgb, hold), current.a);
}
