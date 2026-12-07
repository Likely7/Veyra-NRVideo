// SPDX-License-Identifier: GPL-3.0-only
// One wave sums one residual row and normalizes its 128 or 256 channels.
cbuffer Shape : register(b0) { uint channels, rows; };
ByteAddressBuffer residual : register(t0);
ByteAddressBuffer scale : register(t1);
RWByteAddressBuffer value : register(u0);
RWByteAddressBuffer normalized : register(u1);

float4 unpack4(uint2 p) {
    return f16tof32(uint4(p.x & 65535, p.x >> 16, p.y & 65535, p.y >> 16));
}
uint2 pack4(float4 v) {
    uint4 p = f32tof16(v);
    return uint2(p.x | (p.y << 16), p.z | (p.w << 16));
}
float4 addResidual(uint offset) {
    uint2 sum = pack4(unpack4(value.Load2(offset)) + unpack4(residual.Load2(offset)));
    value.Store2(offset, sum);
    return unpack4(sum);
}
[WaveSize(32)] [numthreads(128, 1, 1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint row = tid.x / 32, col = (tid.x % 32) * 4;
    if (row >= rows) return;
    uint offset = (row * channels + col) * 2;
    float4 a = addResidual(offset), b = 0;
    if (channels == 256) b = addResidual(offset + 256);
    float sum = WaveActiveSum(dot(a, a) + dot(b, b));
    float invRms = rsqrt((sum + 0.0001220703125) / channels);
    normalized.Store2(offset, pack4(a * invRms * unpack4(scale.Load2(col * 2))));
    if (channels == 256)
        normalized.Store2(offset + 256, pack4(b * invRms * unpack4(scale.Load2(col * 2 + 256))));
}
