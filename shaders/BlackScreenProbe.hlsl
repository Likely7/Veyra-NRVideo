// Lightweight sparse black-screen probe for hardware-decoded live frames
// (D3D12VA / D3D11VA NV12/P010 and WGC BGRA/RGBA16F).
// Reads a 32x24 grid within the visible frame extent and writes 4 uint32 counters
// (16 bytes total) so no pixel buffer ever leaves the GPU.

Texture2DArray<float4> sourceTex : register(t0);
RWBuffer<uint> stats : register(u0);

cbuffer Params : register(b0)
{
    // x = visible width, y = visible height
    // z = formatMode: 0 = YUV luma (R8/R16 UNORM), 1 = SDR RGB (BGRA8/RGBA8), 2 = scRGB linear (RGBA16F)
    // w = fullRange (1 = full range black=0, 0 = limited range black=16)
    uint4 dims;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= 32u || id.y >= 24u || dims.x == 0u || dims.y == 0u)
        return;

    uint sx = min(dims.x - 1u, (id.x * dims.x + dims.x / 64u) / 32u);
    uint sy = min(dims.y - 1u, (id.y * dims.y + dims.y / 48u) / 24u);

    float4 texel = sourceTex.Load(int4(sx, sy, 0, 0));
    uint above = 0u;

    if (dims.z == 0u) {
        // YUV luma plane (R8_UNORM or R16_UNORM): R is normalized [0..1].
        uint val = uint(saturate(texel.r) * 255.0 + 0.5);
        uint black = dims.w != 0u ? 0u : 16u;
        above = val > black ? (val - black) : 0u;
    } else if (dims.z == 1u) {
        // SDR RGB (BGRA8 / RGBA8): use max channel so dark saturated colors are not treated as black.
        float m = max(max(texel.r, texel.g), texel.b);
        above = uint(saturate(m) * 255.0 + 0.5);
    } else {
        // Linear scRGB (RGBA16F, 1.0 = 80 nits): perceptual gamma map to 0..255.
        float m = max(max(texel.r, texel.g), texel.b);
        m = isfinite(m) ? max(m, 0.0) : 0.0;
        above = uint(pow(saturate(m), 1.0 / 2.2) * 255.0 + 0.5);
    }

    InterlockedAdd(stats[0], 1u);
    if (above > 10u)
        InterlockedAdd(stats[1], 1u);
    InterlockedMax(stats[2], above);
    InterlockedAdd(stats[3], above);
}
