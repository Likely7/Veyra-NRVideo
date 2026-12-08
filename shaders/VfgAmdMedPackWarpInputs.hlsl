// SPDX-License-Identifier: GPL-3.0-only
cbuffer Shape : register(b0) { uint width, height, packFrames; }
ByteAddressBuffer images : register(t0);
ByteAddressBuffer coarse : register(t1);
RWTexture2D<float4> frameTexture : register(u0);
RWTexture2D<float4> flowTexture : register(u1);

float readHalf(ByteAddressBuffer source, uint index) {
    uint word = source.Load(4 * (index / 2));
    return f16tof32((word >> (16 * (index % 2))) & 65535);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (packFrames && id.x < width && id.y < height && id.z < 2) {
        uint area = width * height;
        uint p = 3 * id.z * area + id.y * width + id.x;
        frameTexture[uint2(id.x, id.z * height + id.y)] =
            float4(readHalf(images, p), readHalf(images, p + area), readHalf(images, p + 2 * area), 0);
    }
    uint2 size = uint2(width, height) / 4;
    if (all(id.xy < size)) {
        uint area = size.x * size.y;
        uint p = 4 * id.z * area + id.y * size.x + id.x;
        flowTexture[uint2(id.x, id.z * size.y + id.y)] =
            float4(readHalf(coarse, p), readHalf(coarse, p + area), readHalf(coarse, p + 2 * area), readHalf(coarse, p + 3 * area));
    }
}
