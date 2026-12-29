// Area frame generation: the small pictures everything is judged on, exact area averages of
// the full picture. Mode 0: 960x540 brightness (video range, as the network was trained);
// mode 1: 480x270 brightness + colour (video range) and full range brightness; mode 2: 240x135 RGB.
cbuffer Params : register(b0) { uint outW, outH, srcW, srcH, mode, hdr; };
Texture2D<float4> Source : register(t0);
RWTexture2D<unorm float4> Out : register(u0);
RWTexture2D<unorm float> Gray : register(u1);

float3 pqToGamma(float3 v) {          // judged as an ordinary picture with paper white at 203 nits
    const float3 p = pow(max(v, 0), 1 / 78.84375);
    const float3 nits = 10000 * pow(max(p - .8359375, 0) / (18.8515625 - 18.6875 * p), 1 / .1593017578125);
    return pow(saturate(nits / 203), 1 / 2.2);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= outW || id.y >= outH) return;
    const float2 scale = float2(srcW, srcH) / float2(outW, outH);
    const float2 a = id.xy * scale, b = min((id.xy + 1) * scale, float2(srcW, srcH));
    float3 sum = 0; float weight = 0;
    for (int y = int(a.y); y < int(ceil(b.y - 1e-4)); ++y)
        for (int x = int(a.x); x < int(ceil(b.x - 1e-4)); ++x) {
            const float w = (min(b.x, x + 1) - max(a.x, x)) * (min(b.y, y + 1) - max(a.y, y));
            float3 c = Source.Load(int3(x, y, 0)).rgb;
            if (hdr) c = pqToGamma(c);
            sum += w * c; weight += w;
        }
    const float3 rgb = saturate(sum / max(weight, 1e-6));
    const float luma = dot(rgb, float3(.2126, .7152, .0722));
    const float3 yuv = float3(16 + 219 * luma, 128 + 224 * (rgb.b - luma) / 1.8556, 128 + 224 * (rgb.r - luma) / 1.5748) / 255;
    if (mode == 0) Out[id.xy] = yuv.xxxx;
    else if (mode == 1) { Out[id.xy] = float4(yuv, 1); Gray[id.xy] = luma; }
    else Out[id.xy] = float4(rgb, 1);
}
