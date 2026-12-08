// SPDX-License-Identifier: GPL-3.0-only
cbuffer Shape : register(b0) { uint width, height; };
ByteAddressBuffer fine : register(t0);
ByteAddressBuffer coarse : register(t1);
RWTexture2D<float4> fineOut : register(u0);
RWTexture2D<float4> coarseOut : register(u1);

float loadHalf(ByteAddressBuffer source, uint index)
{
    uint pair = source.Load((index / 2u) * 4u);
    return f16tof32((pair >> (16u * (index & 1u))) & 65535u);
}

float4 readPlanes(ByteAddressBuffer source, uint offset, uint planeSize)
{
    return float4(loadHalf(source, offset), loadHalf(source, offset + planeSize),
                  loadHalf(source, offset + 2u * planeSize), loadHalf(source, offset + 3u * planeSize));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= width || id.y >= height) return;
    uint planeSize = width * height;
    uint offset = id.y * width + id.x + id.z * 4u * planeSize;
#ifdef VEYRA_VFG_HIGH_SAMPLED_FIELDS
    // High has eight flow planes and four logits at the same model resolution.
    float4 field = id.z < 2 ? readPlanes(fine, offset, planeSize) : readPlanes(coarse, id.y * width + id.x, planeSize);
    fineOut[uint2(id.x, id.y + id.z * height)] = field;
#else
    fineOut[uint2(id.x, id.y + id.z * height)] = readPlanes(fine, offset, planeSize);

    uint cw = width / 2u, ch = height / 2u;
    if (id.x < cw && id.y < ch) {
        planeSize = cw * ch;
        offset = id.y * cw + id.x + id.z * 4u * planeSize;
        coarseOut[uint2(id.x, id.y + id.z * ch)] = readPlanes(coarse, offset, planeSize);
    }
#endif
}
