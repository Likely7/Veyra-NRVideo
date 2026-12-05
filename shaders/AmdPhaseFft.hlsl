// Veyra-AMD flow pyramid, level 0: 128-point FFT lines for the phase correlation of 128x128
// windows of the 1/8 luma pair (1024 px windows at full resolution, stride 64 = 512 px, the
// last row/column of windows aligned to the image edge).
// spec: (128 * windows) x 256 complex, rows 0..127 = current window, 128..255 = previous window.
// cross: (128 * windows) x 128 complex (AmdPhaseCross output, inverse transformed in place).
// mode 0: forward rows, loading the periodic-Hann weighted window from the images
// mode 1: forward columns of spec      mode 2: inverse rows of cross      mode 3: inverse columns of cross
// Dispatch: (128 lines, windows, mode < 2 ? 2 : 1), 64 threads per line.
Texture2D<float> currentEighth : register(t0);
Texture2D<float> previousEighth : register(t1);
RWTexture2D<float2> spec : register(u0);
RWTexture2D<float2> crossSpec : register(u1);

cbuffer Constants : register(b0)
{
    uint mode;
    uint winX;      // windows per row
    uint imgW;      // 1/8 image size
    uint imgH;
    uint pad0, pad1, pad2, pad3;
};

static const float PI = 3.14159265358979;
groupshared float2 line_[128];

uint rev7(uint i)
{
    return reversebits(i) >> 25;
}

float hann(uint n)
{
    return 0.5 - 0.5 * cos(2.0 * PI * n / 128.0);
}

[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    const uint ln = gid.x, w = gid.y, img = gid.z, t = tid.x;
    const uint wx = w % winX, wy = w / winX;
    const uint ox = min(wx * 64, imgW - 128), oy = min(wy * 64, imgH - 128);
    const uint col0 = w * 128;
    // load two elements into bit-reversed positions
    [unroll] for (uint k = 0; k < 2; ++k)
    {
        const uint i = t + k * 64;
        float2 v;
        if (mode == 0)
        {
            const float a = img == 0 ? currentEighth[uint2(ox + i, oy + ln)] : previousEighth[uint2(ox + i, oy + ln)];
            v = float2(a * hann(i) * hann(ln), 0);
        }
        else if (mode == 1) v = spec[uint2(col0 + ln, img * 128 + i)];
        else if (mode == 2) v = crossSpec[uint2(col0 + i, ln)];
        else v = crossSpec[uint2(col0 + ln, i)];
        line_[rev7(i)] = v;
    }
    GroupMemoryBarrierWithGroupSync();
    const float sgn = mode < 2 ? -1.0 : 1.0;
    [unroll] for (uint s = 1; s <= 7; ++s)
    {
        const uint half_ = 1u << (s - 1);
        const uint g = t / half_, k = t % half_;
        const uint i = g * 2 * half_ + k, j = i + half_;
        float sn, cs;
        sincos(sgn * PI * k / half_, sn, cs);
        const float2 b = line_[j];
        const float2 tw = float2(b.x * cs - b.y * sn, b.x * sn + b.y * cs);
        const float2 a = line_[i];
        GroupMemoryBarrierWithGroupSync();
        line_[i] = a + tw;
        line_[j] = a - tw;
        GroupMemoryBarrierWithGroupSync();
    }
    [unroll] for (uint k2 = 0; k2 < 2; ++k2)
    {
        const uint i = t + k2 * 64;
        const float2 v = line_[i];
        if (mode == 0) spec[uint2(col0 + i, img * 128 + ln)] = v;
        else if (mode == 1) spec[uint2(col0 + ln, img * 128 + i)] = v;
        else if (mode == 2) crossSpec[uint2(col0 + i, ln)] = v;
        else crossSpec[uint2(col0 + ln, i)] = v;
    }
}
