// Veyra-AMD flow pyramid, level 0: normalised cross-power spectrum of the window pair.
// The window mean is removed in the spectrum (periodic Hann has only the bins 0 and +-1:
// F -= F(0,0)/64^2 * H(v) H(u), H(0) = 64, H(+-1) = -32). cross = Fprev * conj(Fcur) / |.|,
// so the inverse transform peaks at s with current(x) ~ previous(x + s).
Texture2D<float2> spec : register(t0);
RWTexture2D<float2> crossSpec : register(u0);

cbuffer Constants : register(b0)
{
    uint windows;
    uint pad0, pad1, pad2, pad3, pad4, pad5, pad6;
};

float h1(uint k)
{
    return k == 0 ? 64.0 : (k == 1 || k == 127) ? -32.0 : 0.0;
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint w = id.x / 128, u = id.x % 128, v = id.y;
    if (w >= windows || v >= 128) return;
    const uint c0 = w * 128;
    const float hh = h1(u) * h1(v) / 4096.0;
    float2 a = spec[uint2(c0 + u, v)] - spec[uint2(c0, 0)] * hh;
    float2 b = spec[uint2(c0 + u, 128 + v)] - spec[uint2(c0, 128)] * hh;
    // b * conj(a)
    float2 c = float2(b.x * a.x + b.y * a.y, b.y * a.x - b.x * a.y);
    c /= length(c) + 1e-6;
    crossSpec[uint2(c0 + u, v)] = c;
}
