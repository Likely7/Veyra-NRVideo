// SPDX-License-Identifier: GPL-3.0-only
#ifdef VEYRA_HAS_VFG_AMD_DML

#ifndef DML_TARGET_VERSION
#define DML_TARGET_VERSION 0x6300
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <DirectML.h>
#include <wrl/client.h>

#include "VfgDmlGraphBuilder.h"
#include <span>
#include "../../third_party/directmlx/DirectMLX.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <exception>
#include <format>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace veyra::pipeline::amd_vfg_detail {
namespace {

constexpr DML_TENSOR_DATA_TYPE kFp16 = DML_TENSOR_DATA_TYPE_FLOAT16;

uint16_t f32ToF16(float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    const uint32_t sign = (bits >> 16) & 0x8000u;
    const int32_t exp = int32_t((bits >> 23) & 0xFFu) - 127 + 15;
    uint32_t mant = bits & 0x007FFFFFu;
    if (exp <= 0) {
        if (exp < -10) return uint16_t(sign);
        mant = (mant | 0x00800000u) >> (1 - exp);
        if (mant & 0x00001000u) mant += 0x00002000u;
        return uint16_t(sign | (mant >> 13));
    }
    if (exp >= 31) return uint16_t(sign | 0x7C00u);
    if (mant & 0x00001000u) {
        mant += 0x00002000u;
        if (mant & 0x00800000u) {
            mant = 0;
            if (exp + 1 >= 31) return uint16_t(sign | 0x7C00u);
            return uint16_t(sign | uint32_t(exp + 1) << 10);
        }
    }
    return uint16_t(sign | (uint32_t(exp) << 10) | (mant >> 13));
}

float f16ToF32(uint16_t h) {
    const uint32_t sign = uint32_t(h & 0x8000u) << 16;
    const uint32_t exp = (h >> 10) & 0x1Fu;
    const uint32_t mant = h & 0x03FFu;
    uint32_t bits = 0;
    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else {
            uint32_t m = mant;
            int32_t e = -14;
            while ((m & 0x0400u) == 0) { m <<= 1; --e; }
            m &= 0x03FFu;
            bits = sign | (uint32_t(e + 127) << 23) | (m << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float out = 0.0f;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

const FgxTensor& requireTensor(const std::unordered_map<std::string, FgxTensor>& weights,
                               const std::string& key,
                               std::initializer_list<int64_t> expectedDims = {}) {
    auto it = weights.find(key);
    if (it == weights.end()) {
        throw std::runtime_error("Missing VFG weight tensor: " + key);
    }
    if (expectedDims.size() > 0) {
        size_t expectedElems = 1;
        for (int64_t d : expectedDims) expectedElems *= size_t(d);
        if (!std::ranges::equal(it->second.dims, expectedDims) || it->second.fp16.size() != expectedElems) {
            throw std::runtime_error("Unexpected VFG weight tensor shape: " + key);
        }
    }
    return it->second;
}

class NativeGraphBuilder {
public:
    NativeGraphBuilder(IDMLDevice* device,
                       const std::unordered_map<std::string, FgxTensor>& weights,
                       uint32_t dynamicInputCount)
        : graph(device), weights_(weights), dynamicCount_(dynamicInputCount), nextStaticIdx_(dynamicInputCount) {
        graph.SetTensorPolicy(dml::TensorPolicy::Default());
    }

    dml::Expression dynamicInput(uint32_t idx, dml::TensorDimensions dims, bool interleaved = false) {
        if (idx >= dynamicCount_) throw std::logic_error("dynamicInput index out of range");
        auto policy = interleaved ? dml::TensorPolicy::InterleavedChannel() : dml::TensorPolicy::Default();
        return dml::InputTensor(graph, idx, dml::TensorDesc(kFp16, DML_TENSOR_FLAG_NONE, std::move(dims), policy));
    }

    dml::Expression staticFp16(const std::vector<uint16_t>& data,
                               dml::TensorDimensions dims,
                               bool ownedByDml) {
        size_t elems = 1;
        for (uint32_t d : dims) elems *= size_t(d);
        if (data.size() != elems) {
            throw std::runtime_error("staticFp16 size mismatch");
        }
        const uint32_t idx = nextStaticIdx_++;
        DmlStaticInput s;
        s.inputIndex = idx;
        s.ownedByDml = ownedByDml;
        s.bytes.resize(data.size() * sizeof(uint16_t));
        std::memcpy(s.bytes.data(), data.data(), s.bytes.size());
        statics_.push_back(std::move(s));

        const DML_TENSOR_FLAGS flags = ownedByDml ? DML_TENSOR_FLAG_OWNED_BY_DML : DML_TENSOR_FLAG_NONE;
        return dml::InputTensor(graph, idx, dml::TensorDesc(kFp16, flags, std::move(dims), dml::TensorPolicy::Default()));
    }

    dml::Expression paramFp16(const std::string& key, dml::TensorDimensions dims, bool ownedByDml) {
        const auto& t = requireTensor(weights_, key);
        return staticFp16(t.fp16, std::move(dims), ownedByDml);
    }

    dml::Expression conv2d(dml::Expression x,
                           const std::string& weightKey,
                           const std::string& biasKey,
                           uint32_t stride,
                           uint32_t pad,
                           uint32_t dilation,
                           uint32_t groups = 1,
                           dml::FusedActivation act = dml::FusedActivation::None()) {
        const auto& wt = requireTensor(weights_, weightKey);
        if (wt.dims.size() != 4) throw std::runtime_error("Conv weight not 4D: " + weightKey);
        const uint32_t coutC = uint32_t(wt.dims[0]);
        const uint32_t cinPerGrp = uint32_t(wt.dims[1]);
        const uint32_t kh = uint32_t(wt.dims[2]);
        const uint32_t kw = uint32_t(wt.dims[3]);

        auto filter = staticFp16(wt.fp16, { coutC, cinPerGrp, kh, kw }, true);
        dml::Optional<dml::Expression> bias = dml::NullOpt;
        if (!biasKey.empty()) {
            bias = paramFp16(biasKey, { 1, coutC, 1, 1 }, true);
        }
        const uint32_t st[]  = { stride, stride };
        const uint32_t dil[] = { dilation, dilation };
        const uint32_t pd[]  = { pad, pad };
        return dml::Convolution(x, filter, bias,
                                DML_CONVOLUTION_MODE_CROSS_CORRELATION,
                                DML_CONVOLUTION_DIRECTION_FORWARD,
                                st, dil, pd, pd, {}, groups, act);
    }

    dml::Expression prelu(dml::Expression x, const std::string& slopeKey) {
        const auto& outSizes = x.GetOutputDesc().sizes;
        const uint32_t coutC = outSizes[1];
        auto slope = paramFp16(slopeKey, { 1, coutC, 1, 1 }, false);
        auto slopeBcast = dml::Reinterpret(slope, outSizes, dml::TensorStrides{ 0, 1, 0, 0 });
        return dml::ActivationParameterizedRelu(x, slopeBcast);
    }

    dml::Expression convPrelu(dml::Expression x,
                              const std::string& weightKey,
                              const std::string& biasKey,
                              const std::string& slopeKey,
                              uint32_t stride) {
        return prelu(conv2d(x, weightKey, biasKey, stride, 1, 1, 1), slopeKey);
    }

    dml::Expression rmsNormLastAxis(dml::Expression x, const std::string& weightKey, float eps) {
        const auto& sizes = x.GetOutputDesc().sizes;
        const uint32_t C = sizes[3];
        auto scale = paramFp16(weightKey, { 1, 1, 1, C }, false);
        auto scaleBcast = dml::Reinterpret(scale, sizes, dml::TensorStrides{ 0, 0, 0, 1 });
        const uint32_t axes[] = { 3 };
        return dml::MeanVarianceNormalization(x, scaleBcast, dml::NullOpt, axes, true, false, eps);
    }

    dml::Expression layerNormLastAxis(dml::Expression x,
                                      const std::string& weightKey,
                                      const std::string& biasKey,
                                      float eps = 1e-5f) {
        const auto& sizes = x.GetOutputDesc().sizes;
        const uint32_t C = sizes[3];
        auto scale = paramFp16(weightKey, { 1, 1, 1, C }, false);
        auto bias  = paramFp16(biasKey,   { 1, 1, 1, C }, false);
        auto scaleBcast = dml::Reinterpret(scale, sizes, dml::TensorStrides{ 0, 0, 0, 1 });
        auto biasBcast  = dml::Reinterpret(bias,  sizes, dml::TensorStrides{ 0, 0, 0, 1 });
        const uint32_t axes[] = { 3 };
        return dml::MeanVarianceNormalization(x, scaleBcast, biasBcast, axes, true, true, eps);
    }

    dml::Expression gemm2D(dml::Expression x2d,
                           uint32_t M, uint32_t K, uint32_t N,
                           const std::vector<uint16_t>& wData,
                           bool transB,
                           const std::vector<uint16_t>* bData = nullptr) {
        const dml::TensorDimensions wDims = transB
            ? dml::TensorDimensions{ 1, 1, N, K }
            : dml::TensorDimensions{ 1, 1, K, N };
        auto wExpr = staticFp16(wData, wDims, true);
        dml::Optional<dml::Expression> cExpr = dml::NullOpt;
        if (bData) {
            auto bRaw = staticFp16(*bData, { 1, 1, 1, N }, false);
            cExpr = dml::Reinterpret(bRaw, { 1, 1, M, N }, dml::TensorStrides{ 0, 0, 0, 1 });
        }
        return dml::Gemm(x2d, wExpr, cExpr,
                         DML_MATRIX_TRANSFORM_NONE,
                         transB ? DML_MATRIX_TRANSFORM_TRANSPOSE : DML_MATRIX_TRANSFORM_NONE,
                         1.0f, 1.0f);
    }

    dml::Expression ps2Ps2ToNchw(dml::Expression xNhwc) {
        constexpr auto kCrd = DML_DEPTH_SPACE_ORDER_COLUMN_ROW_DEPTH;
        graph.SetTensorPolicy(dml::TensorPolicy::Default());
        auto y = dml::DepthToSpace(xNhwc, 2, kCrd);
        return dml::DepthToSpace(y, 2, kCrd);
    }

    dml::Expression sliceBatch(dml::Expression x, uint32_t batchIdx) {
        const auto& s = x.GetOutputDesc().sizes;
        const uint32_t off[] = { batchIdx, 0, 0, 0 };
        const uint32_t sz[]  = { 1, s[1], s[2], s[3] };
        const int32_t  st[]  = { 1, 1, 1, 1 };
        return dml::Slice(x, off, sz, st);
    }

    DmlCompiledGraph compile(std::initializer_list<dml::Expression> outputs) {
        DmlCompiledGraph out;
        out.dynamicInputs = dynamicCount_;
        out.totalInputs = nextStaticIdx_;
        out.outputs = uint32_t(outputs.size());
        out.staticInputs = std::move(statics_);
        out.op = graph.Compile(DML_EXECUTION_FLAG_ALLOW_HALF_PRECISION_COMPUTATION,
                               dml::Span<const dml::Expression>(outputs.begin(), outputs.size()),
                               out.totalInputs);
        return out;
    }

    dml::Graph graph;

private:
    const std::unordered_map<std::string, FgxTensor>& weights_;
    uint32_t dynamicCount_ = 0;
    uint32_t nextStaticIdx_ = 0;
    std::vector<DmlStaticInput> statics_;
};

// ============================================================================
// High (FGXEMA32) bitmask, coordinate embedding, qkvPadConst, and DW weight packers
// ============================================================================
std::vector<uint32_t> makeHighSwinMaskBitset(uint32_t H, uint32_t W,
                                             uint32_t padL, uint32_t padR, uint32_t padT, uint32_t padB,
                                             uint32_t shift, uint32_t ws = 7) {
    const uint32_t Hp = H + padT + padB;
    const uint32_t Wp = W + padL + padR;
    std::set<uint32_t> hc = { 0, padT, Hp - padB, Hp };
    std::set<uint32_t> wc = { 0, padL, Wp - padR, Wp };
    if (shift > 0) {
        hc.insert(Hp - ws); hc.insert(Hp - shift);
        wc.insert(Wp - ws); wc.insert(Wp - shift);
    }
    std::vector<uint32_t> hCuts(hc.begin(), hc.end());
    std::vector<uint32_t> wCuts(wc.begin(), wc.end());
    std::vector<int32_t> imgMask(size_t(Hp) * Wp, 0);
    int32_t cnt = 0;
    for (size_t i = 0; i + 1 < hCuts.size(); ++i) {
        for (size_t j = 0; j + 1 < wCuts.size(); ++j) {
            for (uint32_t y = hCuts[i]; y < hCuts[i + 1]; ++y) {
                for (uint32_t x = wCuts[j]; x < wCuts[j + 1]; ++x) {
                    imgMask[size_t(y) * Wp + x] = cnt;
                }
            }
            ++cnt;
        }
    }
    const uint32_t nWh = Hp / ws, nWw = Wp / ws, nW = nWh * nWw, N = ws * ws;
    std::vector<uint32_t> bits(size_t(nW) * N * 2u, 0u);
    for (uint32_t wy = 0; wy < nWh; ++wy) {
        for (uint32_t wx = 0; wx < nWw; ++wx) {
            const uint32_t wIdx = wy * nWw + wx;
            int32_t vals[49];
            for (uint32_t ty = 0; ty < ws; ++ty) {
                for (uint32_t tx = 0; tx < ws; ++tx) {
                    vals[ty * ws + tx] = imgMask[size_t(wy * ws + ty) * Wp + (wx * ws + tx)];
                }
            }
            for (uint32_t a = 0; a < N; ++a) {
                uint32_t lo = 0u, hi = 0u;
                for (uint32_t b = 0; b < N; ++b) {
                    if (vals[a] != vals[b]) {
                        if (b < 32u) lo |= (1u << b);
                        else         hi |= (1u << (b - 32u));
                    }
                }
                const size_t idx = size_t(wIdx * N + a) * 2u;
                bits[idx + 0] = lo;
                bits[idx + 1] = hi;
            }
        }
    }
    return bits;
}

void makeHighCorEmbedFp16(uint32_t H, uint32_t W,
                          uint32_t padL, uint32_t padR, uint32_t padT, uint32_t padB,
                          uint32_t shift, uint32_t numHeads,
                          const FgxTensor& cew, const FgxTensor& ceb,
                          std::vector<uint16_t>& outCorWinSingle,
                          uint32_t ws = 7) {
    const uint32_t Hp = H + padT + padB;
    const uint32_t Wp = W + padL + padR;
    const uint32_t md = numHeads * 8u;
    if (cew.dims != std::vector<int64_t>{ 2, int64_t(md) } || cew.fp16.size() != size_t(2u * md) ||
        ceb.dims != std::vector<int64_t>{ int64_t(md) } || ceb.fp16.size() != size_t(md)) {
        throw std::runtime_error("Unexpected High cor_embed shape");
    }
    const uint32_t nWh = Hp / ws, nWw = Wp / ws, nW = nWh * nWw, N = ws * ws;

    std::vector<float> coords(size_t(Hp) * Wp * 2u, 0.0f);
    for (uint32_t y = 0; y < H; ++y) {
        const float yn = (H > 1u) ? (-1.0f + 2.0f * float(y) / float(H - 1u)) : 0.0f;
        for (uint32_t x = 0; x < W; ++x) {
            const float xn = (W > 1u) ? (-1.0f + 2.0f * float(x) / float(W - 1u)) : 0.0f;
            const size_t idx = (size_t(y + padT) * Wp + (x + padL)) * 2u;
            coords[idx + 0] = xn;
            coords[idx + 1] = yn;
        }
    }
    std::vector<float> rolled(coords.size(), 0.0f);
    for (uint32_t y = 0; y < Hp; ++y) {
        const uint32_t sy = (y + shift) % Hp;
        for (uint32_t x = 0; x < Wp; ++x) {
            const uint32_t sx = (x + shift) % Wp;
            const size_t dst = (size_t(y) * Wp + x) * 2u;
            const size_t src = (size_t(sy) * Wp + sx) * 2u;
            rolled[dst + 0] = coords[src + 0];
            rolled[dst + 1] = coords[src + 1];
        }
    }

    std::vector<float> w0(md), w1(md), b(md);
    for (uint32_t c = 0; c < md; ++c) {
        w0[c] = f16ToF32(cew.fp16[c]);
        w1[c] = f16ToF32(cew.fp16[size_t(md) + c]);
        b[c]  = f16ToF32(ceb.fp16[c]);
    }

    outCorWinSingle.resize(size_t(nW) * N * md);
    for (uint32_t wy = 0; wy < nWh; ++wy) {
        for (uint32_t wx = 0; wx < nWw; ++wx) {
            const uint32_t wIdx = wy * nWw + wx;
            for (uint32_t ty = 0; ty < ws; ++ty) {
                for (uint32_t tx = 0; tx < ws; ++tx) {
                    const uint32_t tok = ty * ws + tx;
                    const size_t cIdx = (size_t(wy * ws + ty) * Wp + (wx * ws + tx)) * 2u;
                    const float cx = rolled[cIdx + 0];
                    const float cy = rolled[cIdx + 1];
                    for (uint32_t c = 0; c < md; ++c) {
                        outCorWinSingle[size_t(wIdx * N + tok) * md + c] =
                            f32ToF16(cx * w0[c] + cy * w1[c] + b[c]);
                    }
                }
            }
        }
    }
}

void buildScaledHighQkvWeights(const std::unordered_map<std::string, FgxTensor>& weights,
                               const std::string& bp,
                               uint32_t C, uint32_t numHeads,
                               std::vector<uint16_t>& outQkvW,
                               std::vector<uint16_t>& outQkvB,
                               std::vector<uint16_t>* outQkvPadConst = nullptr) {
    const auto& qw  = requireTensor(weights, bp + ".attn.q.weight",  { int64_t(C), int64_t(C) });
    const auto& qb  = requireTensor(weights, bp + ".attn.q.bias",    { int64_t(C) });
    const auto& kvw = requireTensor(weights, bp + ".attn.kv.weight", { int64_t(C), int64_t(2u * C) });
    const auto& kvb = requireTensor(weights, bp + ".attn.kv.bias",   { int64_t(2u * C) });
    const float qScale = 1.0f / std::sqrt(float(C / numHeads));

    outQkvW.resize(size_t(C) * 3u * C);
    for (uint32_t r = 0; r < C; ++r) {
        for (uint32_t c = 0; c < C; ++c) {
            outQkvW[size_t(r) * 3u * C + c] = f32ToF16(f16ToF32(qw.fp16[size_t(r) * C + c]) * qScale);
        }
        std::memcpy(&outQkvW[size_t(r) * 3u * C + C],
                    &kvw.fp16[size_t(r) * 2u * C],
                    size_t(2u * C) * sizeof(uint16_t));
    }
    outQkvB.resize(size_t(3u * C));
    for (uint32_t c = 0; c < C; ++c) {
        outQkvB[c] = f32ToF16(f16ToF32(qb.fp16[c]) * qScale);
    }
    std::memcpy(&outQkvB[C], kvb.fp16.data(), size_t(2u * C) * sizeof(uint16_t));

    if (outQkvPadConst) {
        const auto& n1b = requireTensor(weights, bp + ".norm1.bias", { int64_t(C) });
        outQkvPadConst->resize(size_t(3u * C));
        for (uint32_t n = 0; n < 3u * C; ++n) {
            float acc = f16ToF32(outQkvB[n]);
            for (uint32_t k = 0; k < C; ++k) {
                acc += f16ToF32(n1b.fp16[k]) * f16ToF32(outQkvW[size_t(k) * 3u * C + n]);
            }
            (*outQkvPadConst)[n] = f32ToF16(acc);
        }
    }
}

std::vector<uint16_t> packHighDwWeightBias(const std::unordered_map<std::string, FgxTensor>& weights,
                                           const std::string& bp,
                                           uint32_t C4) {
    const auto& dww = requireTensor(weights, bp + ".mlp.dwconv.dwconv.weight", { int64_t(C4), 1, 3, 3 });
    const auto& dwb = requireTensor(weights, bp + ".mlp.dwconv.dwconv.bias",   { int64_t(C4) });
    std::vector<uint16_t> packed(size_t(10u) * C4);
    for (uint32_t tap = 0; tap < 9u; ++tap) {
        for (uint32_t c = 0; c < C4; ++c) {
            packed[size_t(tap) * C4 + c] = dww.fp16[size_t(c) * 9u + tap];
        }
    }
    std::memcpy(packed.data() + size_t(9u) * C4, dwb.fp16.data(), size_t(C4) * sizeof(uint16_t));
    return packed;
}

// Compact zero-padding High pre-attention: runs LN1 + QKV strictly on REAL [B, H*W, C] tokens!
void emitHighPreAttnCompactDml(NativeGraphBuilder& gb,
                               const std::unordered_map<std::string, FgxTensor>& weights,
                               dml::Expression xFlat, // [B, 1, H*W, C]
                               uint32_t B, uint32_t H, uint32_t W,
                               const std::string& bp,
                               uint32_t C, uint32_t numHeads,
                               dml::Expression& outXn1,
                               dml::Expression& outQkv) {
    gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
    outXn1 = gb.layerNormLastAxis(xFlat, bp + ".norm1.weight", bp + ".norm1.bias", 1e-5f);
    auto xn1_2D = dml::Reinterpret(outXn1, { 1, 1, B * H * W, C }, dml::NullOpt);

    std::vector<uint16_t> qkvW, qkvB;
    buildScaledHighQkvWeights(weights, bp, C, numHeads, qkvW, qkvB, nullptr);
    outQkv = gb.gemm2D(xn1_2D, B * H * W, C, 3u * C, qkvW, false, &qkvB);
}

} // namespace

bool supportsNativeDmlFeatureLevel63(IDMLDevice* dmlDevice) {
    if (!dmlDevice) return false;
    DML_FEATURE_LEVEL requested[] = { DML_FEATURE_LEVEL_6_3 };
    DML_FEATURE_QUERY_FEATURE_LEVELS query{ 1u, requested };
    DML_FEATURE_DATA_FEATURE_LEVELS data{};
    return SUCCEEDED(dmlDevice->CheckFeatureSupport(
               DML_FEATURE_FEATURE_LEVELS, sizeof(query), &query, sizeof(data), &data)) &&
           data.MaxSupportedFeatureLevel >= DML_FEATURE_LEVEL_6_3;
}

bool buildFgxMediumNativeDml(IDMLDevice* dmlDevice,
                             const std::unordered_map<std::string, FgxTensor>& weights,
                             uint32_t padH, uint32_t padW,
                             MediumNativeDmlPlan& outPlan,
                             std::string& error) {
    if (!dmlDevice || padH < 16u || padW < 16u || (padH % 16u) != 0u || (padW % 16u) != 0u) {
        error = "FGX_Medium native DML requires valid device and 16-aligned padH/padW";
        return false;
    }

    try {
        outPlan = {};
        const uint32_t H = padH, W = padW;
        const uint32_t h2 = H / 2u, w2 = W / 2u;
        const uint32_t h4 = H / 4u, w4 = W / 4u;
        const uint32_t h8 = H / 8u, w8 = W / 8u;
        const uint32_t h16 = H / 16u, w16 = W / 16u;
        const uint32_t n1 = h8 * w8;
        const uint32_t n2 = h16 * w16;

        const float rpbHostScale = 0.5f * std::sqrt(32.0f);
        for (uint32_t bi = 0; bi < 4u; ++bi) {
            auto scaleRpb = [&](const std::string& key, uint32_t numHeads, std::vector<uint16_t>& dst) {
                const auto& t = requireTensor(weights, key, { int64_t(numHeads), 64, 64 });
                dst.resize(t.fp16.size());
                for (size_t i = 0; i < dst.size(); ++i) {
                    dst[i] = f32ToF16(f16ToF32(t.fp16[i]) * rpbHostScale);
                }
            };
            scaleRpb("attn1." + std::to_string(bi) + ".attn.rel_pos_bias", 4u, outPlan.a1RpbScaled[bi]);
            scaleRpb("attn2." + std::to_string(bi) + ".attn.rel_pos_bias", 8u, outPlan.a2RpbScaled[bi]);
        }

        auto emitMedQkv = [&](NativeGraphBuilder& gb, dml::Expression x2d,
                              const std::string& bp, uint32_t N, uint32_t C) -> dml::Expression {
            gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
            const float eps = 0.0001220703125f / float(C);
            auto xn1 = gb.rmsNormLastAxis(x2d, bp + ".norm1.weight", eps);
            const auto& qkvW = requireTensor(weights, bp + ".attn.qkv.weight", { int64_t(3u * C), int64_t(C) });
            return gb.gemm2D(xn1, N, C, 3u * C, qkvW.fp16, true, nullptr);
        };

        // 1) Stem: L0..L7 + 7-branch conv_fused + conv_proj1 + attn1.0 (RMSNorm1 + QKV)
        {
            NativeGraphBuilder gb(dmlDevice, weights, 1u);
            auto img1x = gb.dynamicInput(0, { 1, 6, H, W }, false);
            gb.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());

            auto f1 = gb.convPrelu(img1x, "conv1.weight", "conv1.bias", "conv1.prelu", 1u);
            f1      = gb.convPrelu(f1,    "conv2.weight", "conv2.bias", "conv2.prelu", 1u);

            auto f2 = gb.convPrelu(f1,    "conv3.weight", "conv3.bias", "conv3.prelu", 2u);
            f2      = gb.convPrelu(f2,    "conv4.weight", "conv4.bias", "conv4.prelu", 1u);
            f2      = gb.convPrelu(f2,    "conv5.weight", "conv5.bias", "conv5.prelu", 1u);

            auto f3 = gb.convPrelu(f2,    "conv6.weight", "conv6.bias", "conv6.prelu", 2u);
            f3      = gb.convPrelu(f3,    "conv7.weight", "conv7.bias", "conv7.prelu", 1u);
            f3      = gb.convPrelu(f3,    "conv8.weight", "conv8.bias", "conv8.prelu", 1u);

            struct BranchSpec { dml::Expression src; uint32_t idx; uint32_t stride; uint32_t dil; };
            const BranchSpec specs[7] = {
                { f3, 0, 2, 1 },
                { f2, 1, 4, 1 }, { f2, 2, 4, 2 },
                { f1, 3, 8, 1 }, { f1, 4, 8, 2 }, { f1, 5, 8, 3 }, { f1, 6, 8, 4 },
            };
            std::vector<dml::Expression> branches;
            branches.reserve(7);
            for (const auto& s : specs) {
                const std::string kp = "conv_fused.branch" + std::to_string(s.idx);
                branches.push_back(gb.conv2d(s.src, kp + ".weight", kp + ".bias", s.stride, s.dil, s.dil));
            }
            auto fused  = dml::Join(branches, 1);
            gb.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
            auto p1Nhwc = gb.conv2d(fused, "conv_proj1.weight", "conv_proj1.bias", 1u, 0u, 1u);
            auto x0Flat = dml::Reinterpret(p1Nhwc, { 1, 1, n1, 128 }, dml::NullOpt);
            auto qkv0   = emitMedQkv(gb, x0Flat, "attn1.0", n1, 128u);

            outPlan.stem = gb.compile({ p1Nhwc, qkv0 });
        }

        // 2) 8 Transformer blocks (each split into Part A + HLSL ExactGelu + Part B)
        for (uint32_t b = 0; b < 8u; ++b) {
            const bool isA2 = (b >= 4u);
            const uint32_t bi = b & 3u;
            const uint32_t C = isA2 ? 256u : 128u;
            const uint32_t N = isA2 ? n2 : n1;
            const float eps = 0.0001220703125f / float(C);
            const std::string bp = (isA2 ? "attn2." : "attn1.") + std::to_string(bi);

            {
                NativeGraphBuilder gb(dmlDevice, weights, 2u);
                auto xIn    = gb.dynamicInput(0, { 1, 1, N, C }, false);
                auto attnIn = gb.dynamicInput(1, { 1, 1, N, C }, false);

                const auto& prjW = requireTensor(weights, bp + ".attn.proj.weight", { int64_t(C), int64_t(C) });
                const auto& prjB = requireTensor(weights, bp + ".attn.proj.bias",   { int64_t(C) });
                const auto& fc1W = requireTensor(weights, bp + ".mlp.fc1.weight",   { int64_t(4u * C), int64_t(C) });
                const auto& fc1B = requireTensor(weights, bp + ".mlp.fc1.bias",     { int64_t(4u * C) });

                auto projOut = gb.gemm2D(attnIn, N, C, C, prjW.fp16, true, &prjB.fp16);
                auto x1      = dml::Add(xIn, projOut);
                auto xn2     = gb.rmsNormLastAxis(x1, bp + ".norm2.weight", eps);
                auto h1      = gb.gemm2D(xn2, N, C, 4u * C, fc1W.fp16, true, &fc1B.fp16);

                outPlan.blockA[b] = gb.compile({ x1, h1 });
            }

            {
                NativeGraphBuilder gb(dmlDevice, weights, 2u);
                auto x1In  = gb.dynamicInput(0, { 1, 1, N, C }, false);
                auto mlpIn = gb.dynamicInput(1, { 1, 1, N, 4u * C }, false);

                const auto& fc2W = requireTensor(weights, bp + ".mlp.fc2.weight", { int64_t(C), int64_t(4u * C) });
                const auto& fc2B = requireTensor(weights, bp + ".mlp.fc2.bias",   { int64_t(C) });

                auto mlpOut = gb.gemm2D(mlpIn, N, 4u * C, C, fc2W.fp16, true, &fc2B.fp16);
                auto xNext  = dml::Add(x1In, mlpOut);

                if (bi < 3u) {
                    const std::string nextBp = (isA2 ? "attn2." : "attn1.") + std::to_string(bi + 1u);
                    auto qkvNext = emitMedQkv(gb, xNext, nextBp, N, C);
                    outPlan.blockB[b] = gb.compile({ xNext, qkvNext });
                } else if (!isA2) {
                    auto a1Nhwc = dml::Reinterpret(xNext, { 1, 128, h8, w8 },
                                                   dml::TensorStrides{ h8 * w8 * 128u, 1u, w8 * 128u, 128u });
                    // DirectML 1.15.4 stride-2 Conv2D (128->256) hits a slow fallback on NHWC; materialize NCHW once
                    // and reuse for both DepthToSpace and conv_proj2.
                    gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
                    auto a1Nchw  = dml::Identity(a1Nhwc);
                    auto attn1Ps = gb.ps2Ps2ToNchw(a1Nchw);
                    auto p2Nchw  = gb.conv2d(a1Nchw, "conv_proj2.weight", "conv_proj2.bias", 2u, 1u, 1u);
                    gb.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
                    auto p2Nhwc  = dml::Identity(p2Nchw);
                    auto p2Flat  = dml::Reinterpret(p2Nhwc, { 1, 1, n2, 256 }, dml::NullOpt);
                    auto qkv20  = emitMedQkv(gb, p2Flat, "attn2.0", n2, 256u);

                    outPlan.blockB[b] = gb.compile({ attn1Ps, p2Nhwc, qkv20 });
                } else {
                    auto a2Nhwc = dml::Reinterpret(xNext, { 1, 256, h16, w16 },
                                                   dml::TensorStrides{ h16 * w16 * 256u, 1u, w16 * 256u, 256u });
                    auto attn2Ps = gb.ps2Ps2ToNchw(a2Nhwc);
                    outPlan.blockB[b] = gb.compile({ attn2Ps });
                }
            }
        }

        // 3) Stage 1 decoder
        {
            NativeGraphBuilder gb(dmlDevice, weights, 3u);
            auto attn2Ps = gb.dynamicInput(0, { 1, 16, h4, w4 }, false);
            auto img4x   = gb.dynamicInput(1, { 1, 6,  h4, w4 }, false);
            auto tIn     = gb.dynamicInput(2, { 1, 1,  1,  1  }, false);

            gb.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
            auto tMap = dml::Identity(dml::Reinterpret(tIn, { 1, 1, h4, w4 }, dml::TensorStrides{ 0, 0, 0, 0 }));
            const dml::Expression d1Parts[] = { attn2Ps, img4x, tMap };
            auto d1In = dml::Join(d1Parts, 1);

            auto y = gb.convPrelu(d1In, "stage1.conv_out1.weight", "stage1.conv_out1.bias", "stage1.conv_out1.prelu", 1u);
            y      = gb.convPrelu(y,    "stage1.conv_out2.weight", "stage1.conv_out2.bias", "stage1.conv_out2.prelu", 1u);
            gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
            auto s1Out = gb.conv2d(y, "stage1.conv_out3.weight", "stage1.conv_out3.bias", 1u, 1u, 1u);
            outPlan.stage1 = gb.compile({ s1Out });
        }

        // 4) Stage 2 decoder
        {
            NativeGraphBuilder gb(dmlDevice, weights, 4u);
            auto attn1Ps = gb.dynamicInput(0, { 1, 8,  h2, w2 }, false);
            auto img2x   = gb.dynamicInput(1, { 1, 6,  h2, w2 }, false);
            auto midWarp = gb.dynamicInput(2, { 1, 24, h2, w2 }, false);
            auto tIn     = gb.dynamicInput(3, { 1, 1,  1,  1  }, false);

            gb.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
            auto tMap = dml::Identity(dml::Reinterpret(tIn, { 1, 1, h2, w2 }, dml::TensorStrides{ 0, 0, 0, 0 }));
            const dml::Expression d2Parts[] = { attn1Ps, img2x, midWarp, tMap };
            auto d2In = dml::Join(d2Parts, 1);

            auto y = gb.convPrelu(d2In, "stage2.conv_out1_b.weight", "stage2.conv_out1_b.bias", "stage2.conv_out1_b.prelu", 1u);
            y      = gb.convPrelu(y,    "stage2.conv_out2.weight",   "stage2.conv_out2.bias",   "stage2.conv_out2.prelu",   1u);
            gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
            auto s2Out = gb.conv2d(y, "stage2.conv_out3.weight", "stage2.conv_out3.bias", 1u, 1u, 1u);
            outPlan.stage2 = gb.compile({ s2Out });
        }

        return true;
    } catch (const std::exception& ex) {
        error = std::string("buildFgxMediumNativeDml failed: ") + ex.what();
        return false;
    }
}

bool buildFgxHighNativeDml(IDMLDevice* dmlDevice,
                           const std::unordered_map<std::string, FgxTensor>& weights,
                           uint32_t padH, uint32_t padW,
                           HighNativeDmlPlan& outPlan,
                           std::string& error) {
    if (!dmlDevice || padH < 32u || padW < 32u || (padH % 32u) != 0u || (padW % 32u) != 0u) {
        error = "FGXEMA32 High native DML requires valid device and 32-aligned padH/padW";
        return false;
    }

    try {
        outPlan = {};
        const uint32_t H = padH, W = padW;
        const uint32_t h2 = H / 2u, w2 = W / 2u;
        const uint32_t h4 = H / 4u, w4 = W / 4u;
        const uint32_t H4 = H / 8u, W4 = W / 8u;
        const uint32_t H5 = H / 16u, W5 = W / 16u;
        constexpr uint32_t ws = 7u;

        const uint32_t Hp4 = ((H4 + ws - 1u) / ws) * ws, Wp4 = ((W4 + ws - 1u) / ws) * ws;
        const uint32_t pT4 = (Hp4 - H4) / 2u, pB4 = Hp4 - H4 - pT4;
        const uint32_t pL4 = (Wp4 - W4) / 2u, pR4 = Wp4 - W4 - pL4;
        const uint32_t nWx4 = Wp4 / ws, nW4 = (Hp4 / ws) * nWx4;

        const uint32_t Hp5 = ((H5 + ws - 1u) / ws) * ws, Wp5 = ((W5 + ws - 1u) / ws) * ws;
        const uint32_t pT5 = (Hp5 - H5) / 2u, pB5 = Hp5 - H5 - pT5;
        const uint32_t pL5 = (Wp5 - W5) / 2u, pR5 = Wp5 - W5 - pL5;
        const uint32_t nWx5 = Wp5 / ws, nW5 = (Hp5 / ws) * nWx5;

        outPlan.b4NW = nW4; outPlan.b4Hp = Hp4; outPlan.b4Wp = Wp4;
        outPlan.b4PadL = pL4; outPlan.b4PadT = pT4; outPlan.b4NWx = nWx4;
        outPlan.b5NW = nW5; outPlan.b5Hp = Hp5; outPlan.b5Wp = Wp5;
        outPlan.b5PadL = pL5; outPlan.b5PadT = pT5; outPlan.b5NWx = nWx5;

        outPlan.b4MaskBits[0] = makeHighSwinMaskBitset(H4, W4, pL4, pR4, pT4, pB4, 0u, ws);
        outPlan.b4MaskBits[1] = makeHighSwinMaskBitset(H4, W4, pL4, pR4, pT4, pB4, 3u, ws);
        outPlan.b5MaskBits[0] = makeHighSwinMaskBitset(H5, W5, pL5, pR5, pT5, pB5, 0u, ws);
        outPlan.b5MaskBits[1] = makeHighSwinMaskBitset(H5, W5, pL5, pR5, pT5, pB5, 3u, ws);

        for (uint32_t bi = 0; bi < 4u; ++bi) {
            const uint32_t shift = (bi & 1u) ? 3u : 0u;
            const std::string p4 = "feature_bone.block4." + std::to_string(bi);
            makeHighCorEmbedFp16(H4, W4, pL4, pR4, pT4, pB4, shift, 8u,
                                 requireTensor(weights, p4 + ".attn.cor_embed.weight"),
                                 requireTensor(weights, p4 + ".attn.cor_embed.bias"),
                                 outPlan.b4CorFp16[bi], ws);
            {
                std::vector<uint16_t> tmpW, tmpB;
                buildScaledHighQkvWeights(weights, p4, 256u, 8u, tmpW, tmpB, &outPlan.b4QkvPadFp16[bi]);
            }
            outPlan.b4DwWbFp16[bi] = packHighDwWeightBias(weights, p4, 1024u);

            const std::string p5 = "feature_bone.block5." + std::to_string(bi);
            makeHighCorEmbedFp16(H5, W5, pL5, pR5, pT5, pB5, shift, 16u,
                                 requireTensor(weights, p5 + ".attn.cor_embed.weight"),
                                 requireTensor(weights, p5 + ".attn.cor_embed.bias"),
                                 outPlan.b5CorFp16[bi], ws);
            {
                std::vector<uint16_t> tmpW, tmpB;
                buildScaledHighQkvWeights(weights, p5, 512u, 16u, tmpW, tmpB, &outPlan.b5QkvPadFp16[bi]);
            }
            outPlan.b5DwWbFp16[bi] = packHighDwWeightBias(weights, p5, 2048u);
        }

        // 1) Batch=1 Cached Endpoint Stem: img_single [1, 3, H, W] -> (xn1_0 [1,1,H4*W4,256], qkv_0 [1,1,H4*W4,768])
        {
            NativeGraphBuilder gb(dmlDevice, weights, 1u);
            auto imgSingle = gb.dynamicInput(0, { 1, 3, H, W }, false);
            gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());

            auto f1 = gb.convPrelu(imgSingle, "feature_bone.block1.conv.0.weight", "feature_bone.block1.conv.0.bias", "feature_bone.block1.conv.1.weight", 1u);
            f1      = gb.convPrelu(f1,        "feature_bone.block1.conv.2.weight", "feature_bone.block1.conv.2.bias", "feature_bone.block1.conv.3.weight", 1u);
            auto f2 = gb.convPrelu(f1,        "feature_bone.patch_embed2.0.weight","feature_bone.patch_embed2.0.bias","feature_bone.patch_embed2.1.weight", 2u);
            f2      = gb.convPrelu(f2,        "feature_bone.block2.conv.0.weight", "feature_bone.block2.conv.0.bias", "feature_bone.block2.conv.1.weight", 1u);
            f2      = gb.convPrelu(f2,        "feature_bone.block2.conv.2.weight", "feature_bone.block2.conv.2.bias", "feature_bone.block2.conv.3.weight", 1u);
            auto f3 = gb.convPrelu(f2,        "feature_bone.patch_embed3.0.weight","feature_bone.patch_embed3.0.bias","feature_bone.patch_embed3.1.weight", 2u);
            f3      = gb.convPrelu(f3,        "feature_bone.block3.conv.0.weight", "feature_bone.block3.conv.0.bias", "feature_bone.block3.conv.1.weight", 1u);
            f3      = gb.convPrelu(f3,        "feature_bone.block3.conv.2.weight", "feature_bone.block3.conv.2.bias", "feature_bone.block3.conv.3.weight", 1u);

            struct BranchSpec { dml::Expression src; uint32_t idx; uint32_t stride; uint32_t dil; };
            const BranchSpec specs[7] = {
                { f3, 0, 2, 1 },
                { f2, 1, 4, 1 }, { f2, 2, 4, 2 },
                { f1, 3, 8, 1 }, { f1, 4, 8, 2 }, { f1, 5, 8, 3 }, { f1, 6, 8, 4 },
            };
            std::vector<dml::Expression> branches;
            branches.reserve(7);
            for (const auto& s : specs) {
                const std::string kp = "feature_bone.patch_embed4.layers." + std::to_string(s.idx);
                branches.push_back(gb.conv2d(s.src, kp + ".weight", kp + ".bias", s.stride, s.dil, s.dil));
            }
            auto p4Cat      = dml::Join(branches, 1);
            gb.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
            auto p4ProjNhwc = gb.conv2d(p4Cat, "feature_bone.patch_embed4.proj.weight", "feature_bone.patch_embed4.proj.bias", 1u, 0u, 1u);

            gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
            auto p4Flat = dml::Reinterpret(p4ProjNhwc, { 1, 1, H4 * W4, 256 }, dml::NullOpt);
            auto p4Norm = gb.layerNormLastAxis(p4Flat, "feature_bone.patch_embed4.norm.weight", "feature_bone.patch_embed4.norm.bias", 1e-5f);

            dml::Expression xn1, qkv;
            emitHighPreAttnCompactDml(gb, weights, p4Norm, 1u, H4, W4, "feature_bone.block4.0", 256u, 8u, xn1, qkv);
            outPlan.endpointStem = gb.compile({ xn1, qkv });
        }

        // 2) 8 Transformer blocks split around HLSL NHWC DWConv3x3+FastGELU (ZERO Gather/Concat, ZERO Transposes!)
        for (uint32_t b = 0; b < 8u; ++b) {
            const bool isS5 = (b >= 4u);
            const uint32_t bi = b & 3u;
            const uint32_t Hs = isS5 ? H5 : H4;
            const uint32_t Ws = isS5 ? W5 : W4;
            const uint32_t C  = isS5 ? 512u : 256u;
            const uint32_t nH = isS5 ? 16u : 8u;
            const uint32_t md = isS5 ? 128u : 64u;
            const uint32_t hwTokens = 2u * Hs * Ws;
            const std::string bp = (isS5 ? "feature_bone.block5." : "feature_bone.block4.") + std::to_string(bi);

            // Part A: (xn1_in, app_real, mot_real) -> (mot_out, xmid_out, mlp_in)
            {
                NativeGraphBuilder gb(dmlDevice, weights, 3u);
                auto xn1In   = gb.dynamicInput(0, { 2, 1, Hs * Ws, C  }, false);
                auto appReal = gb.dynamicInput(1, { 2, 1, Hs * Ws, C  }, false);
                auto motReal = gb.dynamicInput(2, { 2, 1, Hs * Ws, md }, false);

                const auto& mpw  = requireTensor(weights, bp + ".attn.motion_proj.weight", { int64_t(md), int64_t(md) });
                const auto& mpb  = requireTensor(weights, bp + ".attn.motion_proj.bias",   { int64_t(md) });
                const auto& pw   = requireTensor(weights, bp + ".attn.proj.weight",        { int64_t(C), int64_t(C) });
                const auto& pb   = requireTensor(weights, bp + ".attn.proj.bias",          { int64_t(C) });
                const auto& fc1w = requireTensor(weights, bp + ".mlp.fc1.weight",          { int64_t(C), int64_t(4u * C) });
                const auto& fc1b = requireTensor(weights, bp + ".mlp.fc1.bias",            { int64_t(4u * C) });

                auto motIn2D = dml::Reinterpret(motReal, { 1, 1, hwTokens, md }, dml::NullOpt);
                auto motOut  = gb.gemm2D(motIn2D, hwTokens, md, md, mpw.fp16, false, &mpb.fp16);

                auto appIn2D = dml::Reinterpret(appReal, { 1, 1, hwTokens, C }, dml::NullOpt);
                auto appProj = gb.gemm2D(appIn2D, hwTokens, C, C, pw.fp16, false, &pb.fp16);
                auto app3D   = dml::Reinterpret(appProj, { 2, 1, Hs * Ws, C }, dml::NullOpt);
                auto xMid    = dml::Add(xn1In, app3D);

                auto xn2     = gb.layerNormLastAxis(xMid, bp + ".norm2.weight", bp + ".norm2.bias", 1e-5f);
                auto xn2_2D  = dml::Reinterpret(xn2, { 1, 1, hwTokens, C }, dml::NullOpt);
                auto fc1_2D  = gb.gemm2D(xn2_2D, hwTokens, C, 4u * C, fc1w.fp16, false, &fc1b.fp16);

                outPlan.blockA[b] = gb.compile({ motOut, xMid, fc1_2D });
            }

            // Part B: (xmid_in, mlp_out [, mot0..3 on bi==3]) -> next outputs
            {
                const uint32_t dynIns = (bi == 3u) ? 6u : 2u;
                NativeGraphBuilder gb(dmlDevice, weights, dynIns);
                auto xMid   = gb.dynamicInput(0, { 2, 1, Hs * Ws, C }, false);
                auto mlpOut = gb.dynamicInput(1, { 1, 1, hwTokens, 4u * C }, false);

                const auto& fc2w = requireTensor(weights, bp + ".mlp.fc2.weight", { int64_t(4u * C), int64_t(C) });
                const auto& fc2b = requireTensor(weights, bp + ".mlp.fc2.bias",   { int64_t(C) });

                auto fc2_2D = gb.gemm2D(mlpOut, hwTokens, 4u * C, C, fc2w.fp16, false, &fc2b.fp16);
                auto fc2_3D = dml::Reinterpret(fc2_2D, { 2, 1, Hs * Ws, C }, dml::NullOpt);
                auto xNext  = dml::Add(xMid, fc2_3D);

                if (bi < 3u) {
                    const std::string nextBp = (isS5 ? "feature_bone.block5." : "feature_bone.block4.") + std::to_string(bi + 1u);
                    dml::Expression xn1Out, qkvOut;
                    emitHighPreAttnCompactDml(gb, weights, xNext, 2u, Hs, Ws, nextBp, C, nH, xn1Out, qkvOut);
                    outPlan.blockB[b] = gb.compile({ xn1Out, qkvOut });
                } else if (!isS5) {
                    auto mot0 = gb.dynamicInput(2, { 2, 1, H4 * W4, 64 }, false);
                    auto mot1 = gb.dynamicInput(3, { 2, 1, H4 * W4, 64 }, false);
                    auto mot2 = gb.dynamicInput(4, { 2, 1, H4 * W4, 64 }, false);
                    auto mot3 = gb.dynamicInput(5, { 2, 1, H4 * W4, 64 }, false);

                    const dml::Expression mots[] = { mot0, mot1, mot2, mot3 };
                    auto motCat = dml::Join(mots, 3);
                    auto b4MotNhwc = dml::Reinterpret(motCat, { 2, 256, H4, W4 },
                                                      dml::TensorStrides{ H4 * W4 * 256u, 1u, W4 * 256u, 256u });
                    auto b4MotPs = gb.ps2Ps2ToNchw(b4MotNhwc);

                    auto x4Norm = gb.layerNormLastAxis(xNext, "feature_bone.norm4.weight", "feature_bone.norm4.bias", 1e-5f);
                    auto b4AppNhwc = dml::Reinterpret(x4Norm, { 2, 256, H4, W4 },
                                                      dml::TensorStrides{ H4 * W4 * 256u, 1u, W4 * 256u, 256u });
                    // DirectML 1.15.4 stride-2 Conv2D (256->512) falls back to a slow kernel on NHWC (2.18ms -> 0.99ms on NCHW).
                    gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
                    auto b4AppNchw = dml::Identity(b4AppNhwc);
                    auto b4AppPs   = gb.ps2Ps2ToNchw(b4AppNchw);
                    auto pe5Nchw   = gb.conv2d(b4AppNchw, "feature_bone.patch_embed5.proj.weight", "feature_bone.patch_embed5.proj.bias", 2u, 1u, 1u);
                    gb.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
                    auto pe5Nhwc   = dml::Identity(pe5Nchw);

                    gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
                    auto pe5Flat = dml::Reinterpret(pe5Nhwc, { 2, 1, H5 * W5, 512 }, dml::NullOpt);
                    auto pe5Norm = gb.layerNormLastAxis(pe5Flat, "feature_bone.patch_embed5.norm.weight", "feature_bone.patch_embed5.norm.bias", 1e-5f);

                    dml::Expression xn1Out, qkvOut;
                    emitHighPreAttnCompactDml(gb, weights, pe5Norm, 2u, H5, W5, "feature_bone.block5.0", 512u, 16u, xn1Out, qkvOut);
                    outPlan.blockB[b] = gb.compile({ b4MotPs, b4AppPs, xn1Out, qkvOut });
                } else {
                    auto mot0 = gb.dynamicInput(2, { 2, 1, H5 * W5, 128 }, false);
                    auto mot1 = gb.dynamicInput(3, { 2, 1, H5 * W5, 128 }, false);
                    auto mot2 = gb.dynamicInput(4, { 2, 1, H5 * W5, 128 }, false);
                    auto mot3 = gb.dynamicInput(5, { 2, 1, H5 * W5, 128 }, false);

                    const dml::Expression mots[] = { mot0, mot1, mot2, mot3 };
                    auto motCat = dml::Join(mots, 3);
                    auto b5MotNhwc = dml::Reinterpret(motCat, { 2, 512, H5, W5 },
                                                      dml::TensorStrides{ H5 * W5 * 512u, 1u, W5 * 512u, 512u });
                    auto b5MotPs = gb.ps2Ps2ToNchw(b5MotNhwc);

                    auto x5Norm = gb.layerNormLastAxis(xNext, "feature_bone.norm5.weight", "feature_bone.norm5.bias", 1e-5f);
                    auto b5AppNhwc = dml::Reinterpret(x5Norm, { 2, 512, H5, W5 },
                                                      dml::TensorStrides{ H5 * W5 * 512u, 1u, W5 * 512u, 512u });
                    auto b5AppPs = gb.ps2Ps2ToNchw(b5AppNhwc);
                    outPlan.blockB[b] = gb.compile({ b5MotPs, b5AppPs });
                }
            }
        }

        // 3) flowB0: (img0, img1, b5_mot_ps, b5_app_ps, timestep) -> b0_out [1, 12, h4, w4]
        {
            NativeGraphBuilder gb(dmlDevice, weights, 5u);
            auto img0    = gb.dynamicInput(0, { 1, 3,  H,  W  }, false);
            auto img1    = gb.dynamicInput(1, { 1, 3,  H,  W  }, false);
            auto b5MotPs = gb.dynamicInput(2, { 2, 32, h4, w4 }, false);
            auto b5AppPs = gb.dynamicInput(3, { 2, 32, h4, w4 }, false);
            auto tIn     = gb.dynamicInput(4, { 1, 1,  1,  1  }, false);

            auto oneMinusT = dml::Identity(tIn, DML_SCALE_BIAS{ -1.0f, 1.0f });
            auto t32   = dml::Reinterpret(tIn,       { 1, 32, h4, w4 }, dml::TensorStrides{ 0, 0, 0, 0 });
            auto omt32 = dml::Reinterpret(oneMinusT, { 1, 32, h4, w4 }, dml::TensorStrides{ 0, 0, 0, 0 });

            gb.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
            auto b5M0  = dml::Multiply(gb.sliceBatch(b5MotPs, 0), t32);
            auto b5M1  = dml::Multiply(gb.sliceBatch(b5MotPs, 1), omt32);
            auto b5A0  = gb.sliceBatch(b5AppPs, 0);
            auto b5A1  = gb.sliceBatch(b5AppPs, 1);
            auto prevQ = dml::Resample(img0, { 1, 3, h4, w4 }, DML_INTERPOLATION_MODE_LINEAR);
            auto currQ = dml::Resample(img1, { 1, 3, h4, w4 }, DML_INTERPOLATION_MODE_LINEAR);
            auto tMapQ = dml::Identity(dml::Reinterpret(tIn, { 1, 1, h4, w4 }, dml::TensorStrides{ 0, 0, 0, 0 }));

            const dml::Expression b0Parts[] = { b5M0, b5M1, b5A0, b5A1, prevQ, currQ, tMapQ };
            auto b0In = dml::Join(b0Parts, 1);

            auto b0 = gb.convPrelu(b0In, "block.0.conv.0.0.weight", "block.0.conv.0.0.bias", "block.0.conv.0.1.weight", 1u);
            b0      = gb.convPrelu(b0,   "block.0.conv.1.0.weight", "block.0.conv.1.0.bias", "block.0.conv.1.1.weight", 1u);
            gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
            auto b0Out = gb.conv2d(b0, "block.0.conv.2.0.weight", "block.0.conv.2.0.bias", 1u, 1u, 1u);

            outPlan.flowB0 = gb.compile({ b0Out });
        }

        // 4) flowB1: (b4_mot_ps, b4_app_ps, b1_extra, timestep) -> b1_out [1, 12, h2, w2] directly!
        //    VfgAmdFinalMergeDirect.hlsl samples b1_out (h2) and b0_out (h4) directly at full output res.
        {
            NativeGraphBuilder gb(dmlDevice, weights, 4u);
            auto b4MotPs = gb.dynamicInput(0, { 2, 16, h2, w2 }, false);
            auto b4AppPs = gb.dynamicInput(1, { 2, 16, h2, w2 }, false);
            auto b1Extra = gb.dynamicInput(2, { 1, 30, h2, w2 }, false);
            auto tIn     = gb.dynamicInput(3, { 1, 1,  1,  1  }, false);

            auto oneMinusT = dml::Identity(tIn, DML_SCALE_BIAS{ -1.0f, 1.0f });
            auto t16   = dml::Reinterpret(tIn,       { 1, 16, h2, w2 }, dml::TensorStrides{ 0, 0, 0, 0 });
            auto omt16 = dml::Reinterpret(oneMinusT, { 1, 16, h2, w2 }, dml::TensorStrides{ 0, 0, 0, 0 });

            gb.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
            auto b4M0  = dml::Multiply(gb.sliceBatch(b4MotPs, 0), t16);
            auto b4M1  = dml::Multiply(gb.sliceBatch(b4MotPs, 1), omt16);
            auto b4A0  = gb.sliceBatch(b4AppPs, 0);
            auto b4A1  = gb.sliceBatch(b4AppPs, 1);
            auto tMapH = dml::Identity(dml::Reinterpret(tIn, { 1, 1, h2, w2 }, dml::TensorStrides{ 0, 0, 0, 0 }));

            const dml::Expression b1Parts[] = { b4M0, b4M1, b4A0, b4A1, b1Extra, tMapH };
            auto b1In = dml::Join(b1Parts, 1);

            auto b1 = gb.convPrelu(b1In, "block.1.conv.0.0.weight", "block.1.conv.0.0.bias", "block.1.conv.0.1.weight", 1u);
            b1      = gb.convPrelu(b1,   "block.1.conv.1.0.weight", "block.1.conv.1.0.bias", "block.1.conv.1.1.weight", 1u);
            gb.graph.SetTensorPolicy(dml::TensorPolicy::Default());
            auto b1Out = gb.conv2d(b1, "block.1.conv.2.0.weight", "block.1.conv.2.0.bias", 1u, 1u, 1u);

            outPlan.flowB1 = gb.compile({ b1Out });
        }

        return true;
    } catch (const std::exception& ex) {
        error = std::string("buildFgxHighNativeDml failed: ") + ex.what();
        return false;
    }
}

} // namespace veyra::pipeline::amd_vfg_detail

#endif // VEYRA_HAS_VFG_AMD_DML
