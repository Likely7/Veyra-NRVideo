// SPDX-License-Identifier: GPL-3.0-only
#include "VfgMediumOnnxBuilder.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

namespace veyra::pipeline::amd_vfg_detail {
namespace {

constexpr uint32_t kMediumBlobOffset = 0x04A608u;
constexpr uint32_t kMediumBlobEnd    = 0x94BAD8u;
constexpr uint32_t kMediumBlobSize   = kMediumBlobEnd - kMediumBlobOffset; // 9,442,512 bytes

// Verified SHA-256 of untouched nvVFXVideoFrameGeneration.dll bytes [0x04A608 .. 0x94BAD8].
constexpr std::array<uint8_t, 32> kExpectedMediumBlobSha256 = {
    0x96, 0xf5, 0xa4, 0x0d, 0x70, 0xab, 0x9f, 0xda,
    0xad, 0xca, 0x45, 0x11, 0xe1, 0xd8, 0x70, 0x7f,
    0x0a, 0xe3, 0xfc, 0xdb, 0x00, 0x66, 0xf7, 0x58,
    0x57, 0x97, 0xf8, 0x35, 0x5c, 0x90, 0x8b, 0x57,
};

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

bool computeSha256(const uint8_t* data, size_t size, std::array<uint8_t, 32>& outHash) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    auto cleanup = [&]() {
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    };
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        cleanup();
        return false;
    }
    DWORD objLen = 0, cbData = 0;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbData, 0) != 0) {
        cleanup();
        return false;
    }
    std::vector<uint8_t> hashObj(objLen);
    if (BCryptCreateHash(alg, &hash, hashObj.data(), objLen, nullptr, 0, 0) != 0) {
        cleanup();
        return false;
    }
    if (BCryptHashData(hash, const_cast<PUCHAR>(data), ULONG(size), 0) != 0) {
        cleanup();
        return false;
    }
    const bool ok = (BCryptFinishHash(hash, outHash.data(), ULONG(outHash.size()), 0) == 0);
    cleanup();
    return ok;
}

// Minimal zero-dependency Protobuf wire writer (spec-exact ONNX IR v9 / opset 17)
struct PbWriter {
    std::vector<uint8_t> buf;

    void writeVarint(uint64_t v) {
        while (v >= 0x80u) {
            buf.push_back(uint8_t((v & 0x7Fu) | 0x80u));
            v >>= 7;
        }
        buf.push_back(uint8_t(v));
    }
    void writeTag(uint32_t field, uint32_t wireType) {
        writeVarint((uint64_t(field) << 3) | wireType);
    }
    void writeInt64(uint32_t field, int64_t v) {
        writeTag(field, 0);
        writeVarint(uint64_t(v));
    }
    void writeFloat(uint32_t field, float v) {
        writeTag(field, 5);
        uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof(bits));
        for (int i = 0; i < 4; ++i) buf.push_back(uint8_t((bits >> (i * 8)) & 0xFFu));
    }
    void writeBytes(uint32_t field, const void* data, size_t size) {
        writeTag(field, 2);
        writeVarint(uint64_t(size));
        const auto* p = static_cast<const uint8_t*>(data);
        buf.insert(buf.end(), p, p + size);
    }
    void writeString(uint32_t field, const std::string& s) {
        writeBytes(field, s.data(), s.size());
    }
    void writeMessage(uint32_t field, const PbWriter& sub) {
        writeBytes(field, sub.buf.data(), sub.buf.size());
    }
};

constexpr int64_t ONNX_INT32   = 6;
constexpr int64_t ONNX_INT64   = 7;
constexpr int64_t ONNX_FLOAT16 = 10;

constexpr int64_t ATTR_FLOAT  = 1;
constexpr int64_t ATTR_INT    = 2;
constexpr int64_t ATTR_STRING = 3;
constexpr int64_t ATTR_INTS   = 7;

PbWriter makeAttrInt(const std::string& name, int64_t v) {
    PbWriter w;
    w.writeString(1, name);
    w.writeInt64(3, v);
    w.writeInt64(20, ATTR_INT);
    return w;
}
PbWriter makeAttrFloat(const std::string& name, float v) {
    PbWriter w;
    w.writeString(1, name);
    w.writeFloat(2, v);
    w.writeInt64(20, ATTR_FLOAT);
    return w;
}
PbWriter makeAttrString(const std::string& name, const std::string& s) {
    PbWriter w;
    w.writeString(1, name);
    w.writeString(4, s);
    w.writeInt64(20, ATTR_STRING);
    return w;
}
PbWriter makeAttrInts(const std::string& name, const std::vector<int64_t>& vals) {
    PbWriter w;
    w.writeString(1, name);
    for (int64_t v : vals) w.writeInt64(8, v);
    w.writeInt64(20, ATTR_INTS);
    return w;
}
PbWriter makeTensorProto(const std::string& name, int64_t dtype,
                         const std::vector<int64_t>& dims,
                         const void* rawData, size_t rawBytes) {
    PbWriter w;
    for (int64_t d : dims) w.writeInt64(1, d);
    w.writeInt64(2, dtype);
    w.writeString(8, name);
    w.writeBytes(9, rawData, rawBytes);
    return w;
}
PbWriter makeValueInfo(const std::string& name, int64_t dtype, const std::vector<int64_t>& dims) {
    PbWriter shape;
    for (int64_t d : dims) {
        PbWriter dim;
        dim.writeInt64(1, d);
        shape.writeMessage(1, dim);
    }
    PbWriter tensorType;
    tensorType.writeInt64(1, dtype);
    tensorType.writeMessage(2, shape);
    PbWriter typeProto;
    typeProto.writeMessage(1, tensorType);
    PbWriter vi;
    vi.writeString(1, name);
    vi.writeMessage(2, typeProto);
    return vi;
}

struct MedOnnxBuilder {
    std::string prefix;
    uint32_t uid = 0;
    std::vector<PbWriter> nodes;
    std::vector<PbWriter> inits;
    std::unordered_map<std::string, bool> initSet;

    explicit MedOnnxBuilder(std::string p) : prefix(std::move(p)) {}

    std::string nextName(const std::string& hint = "t") {
        return prefix + hint + "_" + std::to_string(++uid);
    }

    std::string constFp16(const std::vector<uint16_t>& vals, const std::vector<int64_t>& dims, const std::string& name = "") {
        std::string n = name.empty() ? nextName("c16") : name;
        if (!initSet.count(n)) {
            initSet[n] = true;
            inits.push_back(makeTensorProto(n, ONNX_FLOAT16, dims, vals.data(), vals.size() * sizeof(uint16_t)));
        }
        return n;
    }

    std::string constScalarFp16(float v, const std::string& name = "") {
        std::vector<uint16_t> data = { f32ToF16(v) };
        return constFp16(data, {}, name);
    }

    std::string constI32(const std::vector<int32_t>& vals, const std::string& name = "") {
        std::string n = name.empty() ? nextName("ci32") : name;
        if (!initSet.count(n)) {
            initSet[n] = true;
            inits.push_back(makeTensorProto(n, ONNX_INT32, { int64_t(vals.size()) }, vals.data(), vals.size() * sizeof(int32_t)));
        }
        return n;
    }

    std::string constI64(const std::vector<int64_t>& vals, const std::string& name = "") {
        std::string n = name.empty() ? nextName("ci64") : name;
        if (!initSet.count(n)) {
            initSet[n] = true;
            inits.push_back(makeTensorProto(n, ONNX_INT64, { int64_t(vals.size()) }, vals.data(), vals.size() * sizeof(int64_t)));
        }
        return n;
    }

    std::string addNode(const std::string& opType,
                        const std::vector<std::string>& inputs,
                        const std::string& outputName = "",
                        const std::string& nodeName = "",
                        const std::vector<PbWriter>& attrs = {},
                        const std::string& domain = "") {
        std::string out = outputName.empty() ? nextName(opType) : outputName;
        std::string nm = nodeName.empty() ? nextName("n_" + opType) : nodeName;
        PbWriter node;
        for (const auto& i : inputs) node.writeString(1, i);
        node.writeString(2, out);
        node.writeString(3, nm);
        node.writeString(4, opType);
        for (const auto& a : attrs) node.writeMessage(5, a);
        if (!domain.empty()) node.writeString(7, domain);
        nodes.push_back(std::move(node));
        return out;
    }

    void addNodeMultiOut(const std::string& opType,
                         const std::vector<std::string>& inputs,
                         const std::vector<std::string>& outputs,
                         const std::string& nodeName,
                         const std::vector<PbWriter>& attrs = {},
                         const std::string& domain = "") {
        PbWriter node;
        for (const auto& i : inputs) node.writeString(1, i);
        for (const auto& o : outputs) node.writeString(2, o);
        node.writeString(3, nodeName.empty() ? nextName("n_" + opType) : nodeName);
        node.writeString(4, opType);
        for (const auto& a : attrs) node.writeMessage(5, a);
        if (!domain.empty()) node.writeString(7, domain);
        nodes.push_back(std::move(node));
    }

    const FgxTensor* reqShape(const std::unordered_map<std::string, FgxTensor>& w,
                              const std::string& key,
                              std::string& err,
                              std::initializer_list<int64_t> shape) {
        auto it = w.find(key);
        if (it == w.end()) {
            err = "Missing FGX_Medium tensor: " + key;
            return nullptr;
        }
        size_t elements = 1;
        for (int64_t d : shape) elements *= size_t(d);
        if (!std::ranges::equal(it->second.dims, shape) || it->second.fp16.size() != elements) {
            err = "Unexpected FGX_Medium tensor shape: " + key;
            return nullptr;
        }
        return &it->second;
    }

    std::string conv2d(const std::string& x, const FgxTensor& wt, const FgxTensor& bt,
                       int64_t stride, int64_t pad, int64_t dilation, const std::string& tag) {
        std::string wn = constFp16(wt.fp16, wt.dims, tag + "_w");
        std::string bn = constFp16(bt.fp16, bt.dims, tag + "_b");
        int64_t kh = wt.dims[2], kw = wt.dims[3];
        return addNode("Conv", { x, wn, bn }, "", tag, {
            makeAttrInts("kernel_shape", { kh, kw }),
            makeAttrInts("strides", { stride, stride }),
            makeAttrInts("pads", { pad, pad, pad, pad }),
            makeAttrInts("dilations", { dilation, dilation }),
            makeAttrInt("group", 1),
        });
    }

    std::string prelu(const std::string& x, const FgxTensor& slope, const std::string& tag) {
        std::string sn = constFp16(slope.fp16, { slope.dims[0], 1, 1 }, tag + "_s");
        return addNode("PRelu", { x, sn }, "", tag);
    }

    std::string convPrelu(const std::string& x, const std::unordered_map<std::string, FgxTensor>& w,
                          const std::string& layerName, int64_t coutC, int64_t cinC, int64_t stride,
                          const std::string& tag, std::string& err) {
        const auto* wt = reqShape(w, layerName + ".weight", err, { coutC, cinC, 3, 3 }); if (!wt) return {};
        const auto* bt = reqShape(w, layerName + ".bias",   err, { coutC });             if (!bt) return {};
        const auto* pt = reqShape(w, layerName + ".prelu",  err, { coutC });             if (!pt) return {};
        return prelu(conv2d(x, *wt, *bt, stride, 1, 1, tag), *pt, tag + "_prelu");
    }

    std::string reshape(const std::string& x, const std::vector<int64_t>& shape) {
        return addNode("Reshape", { x, constI64(shape) });
    }

    std::string transpose(const std::string& x, const std::vector<int64_t>& perm) {
        return addNode("Transpose", { x }, "", "", { makeAttrInts("perm", perm) });
    }

    std::string sliceAxes(const std::string& x, const std::vector<int64_t>& starts,
                          const std::vector<int64_t>& ends, const std::vector<int64_t>& axes) {
        return addNode("Slice", { x, constI64(starts), constI64(ends), constI64(axes) });
    }

    std::string ps2Ps2(const std::string& x) {
        std::string y = addNode("DepthToSpace", { x }, "", "", {
            makeAttrInt("blocksize", 2),
            makeAttrString("mode", "CRD"),
        });
        return addNode("DepthToSpace", { y }, "", "", {
            makeAttrInt("blocksize", 2),
            makeAttrString("mode", "CRD"),
        });
    }

    // Fused RMSNorm via ORT/DirectML SimplifiedLayerNormalization (FP32 internal epsilon, zero Casts)
    std::string rmsNorm(const std::string& x, const FgxTensor& wt, float eps, const std::string& tag) {
        std::string wn = constFp16(wt.fp16, wt.dims, tag + "_w");
        return addNode("SimplifiedLayerNormalization", { x, wn }, "", tag, {
            makeAttrInt("axis", -1),
            makeAttrFloat("epsilon", eps),
        });
    }

    // Exact NVIDIA FGX_Medium SASS polynomial GELU by default (required for 53.9 dB real-gameplay parity):
    //   z = clamp(h, -2, 2); act = h * (0.5 + z * (0.412109375 - 0.0810546875 * |z|))
    // Set VEYRA_TEST_MED_FAST_GELU=1 only for speed ablation (drops real gameplay to ~32 dB).
    std::string medFastGelu(const std::string& h, bool useFusedApprox, const std::string& tag) {
        if (useFusedApprox) {
            return addNode("FastGelu", { h }, "", tag, {}, "com.microsoft");
        }
        const std::string cNeg2 = constScalarFp16(-2.0f, "fg_neg2");
        const std::string cPos2 = constScalarFp16(2.0f, "fg_pos2");
        const std::string cHalf = constScalarFp16(0.5f, "fg_half");
        const std::string cA    = constScalarFp16(0.412109375f, "fg_c1");
        const std::string cB    = constScalarFp16(0.0810546875f, "fg_c2");

        std::string z    = addNode("Clip", { h, cNeg2, cPos2 }, "", tag + "_clip");
        std::string az   = addNode("Abs",  { z }, "", tag + "_abs");
        std::string t1   = addNode("Mul",  { az, cB }, "", tag + "_m1");
        std::string t2   = addNode("Sub",  { cA, t1 }, "", tag + "_sub");
        std::string t3   = addNode("Mul",  { z, t2 }, "", tag + "_m2");
        std::string t4   = addNode("Add",  { cHalf, t3 }, "", tag + "_add");
        return addNode("Mul", { h, t4 }, "", tag + "_out");
    }

    // Transposes row-major [Cout, Cin] -> [Cin, Cout] on CPU for fastest DirectML Gemm/MatMul.
    std::vector<uint16_t> transposeLinear(const FgxTensor& wt, int64_t coutC, int64_t cinC,
                                          int64_t scaleFirstRows = 0, float rowScale = 1.0f) {
        std::vector<uint16_t> out(size_t(cinC * coutC));
        for (int64_t r = 0; r < coutC; ++r) {
            const bool doScale = (r < scaleFirstRows);
            for (int64_t c = 0; c < cinC; ++c) {
                uint16_t v = wt.fp16[size_t(r * cinC + c)];
                if (doScale) v = f32ToF16(f16ToF32(v) * rowScale);
                out[size_t(c * coutC + r)] = v;
            }
        }
        return out;
    }

    std::string linear2D(const std::string& x2d, int64_t cinC, int64_t coutC,
                         const FgxTensor& wt, const FgxTensor& bt, const std::string& tag) {
        auto wT = transposeLinear(wt, coutC, cinC);
        std::string wn = constFp16(wT, { cinC, coutC }, tag + "_wT");
        std::string bn = constFp16(bt.fp16, { coutC }, tag + "_b");
        return addNode("Gemm", { x2d, wn, bn }, "", tag + "_gemm", {
            makeAttrFloat("alpha", 1.0f),
            makeAttrFloat("beta", 1.0f),
            makeAttrInt("transA", 0),
            makeAttrInt("transB", 0),
        });
    }

    std::vector<uint8_t> serializeModel(const std::string& graphName,
                                        const std::vector<PbWriter>& inputs,
                                        const std::vector<PbWriter>& outputs,
                                        int64_t opsetVer = 17,
                                        bool includeMsDomain = true) {
        PbWriter graph;
        for (const auto& n : nodes) graph.writeMessage(1, n);
        graph.writeString(2, graphName);
        for (const auto& init : inits) graph.writeMessage(5, init);
        for (const auto& in : inputs) graph.writeMessage(11, in);
        for (const auto& out : outputs) graph.writeMessage(12, out);

        PbWriter opset;
        opset.writeString(1, "");
        opset.writeInt64(2, opsetVer);

        PbWriter model;
        model.writeInt64(1, 9);
        model.writeString(2, "Veyra-VFG-Medium");
        model.writeMessage(7, graph);
        model.writeMessage(8, opset);
        if (includeMsDomain) {
            PbWriter msOp;
            msOp.writeString(1, "com.microsoft");
            msOp.writeInt64(2, 1);
            model.writeMessage(8, msOp);
        }
        return std::move(model.buf);
    }
};

// Zero-padded 8x8 shifted window Gather indices (NO cyclic roll, NO attention mask).
// Uses tight valid window count nWx = (W + shift + 7) / 8, nWy = (H + shift + 7) / 8
// which skips completely out-of-bounds trailing windows with 100% mathematical equivalence.
void makeMediumWindowGatherIndices(int64_t H, int64_t W, int64_t shift,
                                   int64_t& outNW, bool& outNeedsPad,
                                   std::vector<int32_t>& outFwdIdx,
                                   std::vector<int32_t>& outRevIdx) {
    const int64_t nWy = (H + shift + 7) / 8;
    const int64_t nWx = (W + shift + 7) / 8;
    outNW = nWy * nWx;
    const int32_t padSentinel = int32_t(H * W);
    outNeedsPad = false;

    outFwdIdx.resize(size_t(outNW * 64));
    for (int64_t wy = 0; wy < nWy; ++wy) {
        for (int64_t wx = 0; wx < nWx; ++wx) {
            const int64_t wBase = (wy * nWx + wx) * 64;
            for (int64_t ty = 0; ty < 8; ++ty) {
                const int64_t gy = wy * 8 + ty - shift;
                for (int64_t tx = 0; tx < 8; ++tx) {
                    const int64_t gx = wx * 8 + tx - shift;
                    const size_t dst = size_t(wBase + ty * 8 + tx);
                    if (gy >= 0 && gy < H && gx >= 0 && gx < W) {
                        outFwdIdx[dst] = int32_t(gy * W + gx);
                    } else {
                        outFwdIdx[dst] = padSentinel;
                        outNeedsPad = true;
                    }
                }
            }
        }
    }

    outRevIdx.resize(size_t(H * W));
    for (int64_t y = 0; y < H; ++y) {
        const int64_t py = y + shift;
        const int64_t wy = py / 8, ty = py % 8;
        for (int64_t x = 0; x < W; ++x) {
            const int64_t px = x + shift;
            const int64_t wx = px / 8, tx = px % 8;
            outRevIdx[size_t(y * W + x)] = int32_t((wy * nWx + wx) * 64 + ty * 8 + tx);
        }
    }
}

bool buildMediumAttnStage(MedOnnxBuilder& gb,
                          const std::string& x2dIn,
                          int64_t H, int64_t W,
                          const std::string& stageName,
                          int64_t C, int64_t numHeads,
                          bool useExactPolyGelu,
                          const std::unordered_map<std::string, FgxTensor>& weights,
                          std::string& outX2d,
                          std::string& err) {
    const int64_t hd = C / numHeads; // 32
    const float rmsEps = 0.0001220703125f / float(C); // 2^-13 / C: 2^-20 (attn1) / 2^-21 (attn2)
    // Exact NVIDIA FGX_Medium SASS fast-exp Softmax constants:
    //   s = Q @ K^T + (0.5 * sqrt(32)) * rpb
    //   u = clamp(s * 0.017181396484375, -0.55615234375, +0.55615234375)
    //   log_w = ln(2) * 32 * u * (0.92724609375 - u^2)
    // Split 0.017181396484375 evenly as sqrt(...) onto Q and K rows to preserve full FP16 mantissa.
    constexpr float kFastExpS = 0.017181396484375f;
    const float qkHalfScale = std::sqrt(kFastExpS); // 0.131077826f
    const float rpbScale    = kFastExpS * 0.5f * std::sqrt(float(hd)); // 0.048596328f
    constexpr float kClipU  = 0.55615234375f;
    constexpr float kLog2x32 = 22.1807097779f; // ln(2) * 32
    constexpr float kC1      = kLog2x32 * 0.92724609375f; // 20.566977f

    const std::string cNegU = gb.constScalarFp16(-kClipU, stageName + "_negu");
    const std::string cPosU = gb.constScalarFp16(+kClipU, stageName + "_posu");
    const std::string cLogC1 = gb.constScalarFp16(kC1, stageName + "_lc1");
    const std::string cLogC2 = gb.constScalarFp16(kLog2x32, stageName + "_lc2");

    int64_t nW0 = 0, nW4 = 0;
    bool pad0 = false, pad4 = false;
    std::vector<int32_t> fwd0, rev0, fwd4, rev4;
    makeMediumWindowGatherIndices(H, W, 0, nW0, pad0, fwd0, rev0);
    makeMediumWindowGatherIndices(H, W, 4, nW4, pad4, fwd4, rev4);

    const std::string fwdC0 = gb.constI32(fwd0, stageName + "_fwd0");
    const std::string revC0 = gb.constI32(rev0, stageName + "_rev0");
    const std::string fwdC4 = gb.constI32(fwd4, stageName + "_fwd4");
    const std::string revC4 = gb.constI32(rev4, stageName + "_rev4");
    const std::string zeroQkv = gb.constFp16(std::vector<uint16_t>(size_t(3 * C), 0u), { 1, 3 * C }, stageName + "_z3c");
    const std::string split3 = gb.constI64({ 1, 1, 1 }, stageName + "_sp3");

    std::string x = x2dIn;
    for (int bi = 0; bi < 4; ++bi) {
        const std::string bp = stageName + "." + std::to_string(bi);
        const std::string tag = stageName + "_" + std::to_string(bi);
        const bool shifted = (bi % 2 == 1);
        const int64_t nW = shifted ? nW4 : nW0;
        const bool needsPad = shifted ? pad4 : pad0;
        const std::string& fwdC = shifted ? fwdC4 : fwdC0;
        const std::string& revC = shifted ? revC4 : revC0;

        const auto* n1w  = gb.reqShape(weights, bp + ".norm1.weight",     err, { C });           if (!n1w)  return false;
        const auto* rpb  = gb.reqShape(weights, bp + ".attn.rel_pos_bias", err, { numHeads, 64, 64 }); if (!rpb) return false;
        const auto* qkvW = gb.reqShape(weights, bp + ".attn.qkv.weight",  err, { 3 * C, C });    if (!qkvW) return false;
        const auto* prjW = gb.reqShape(weights, bp + ".attn.proj.weight", err, { C, C });        if (!prjW) return false;
        const auto* prjB = gb.reqShape(weights, bp + ".attn.proj.bias",   err, { C });           if (!prjB) return false;
        const auto* n2w  = gb.reqShape(weights, bp + ".norm2.weight",     err, { C });           if (!n2w)  return false;
        const auto* fc1W = gb.reqShape(weights, bp + ".mlp.fc1.weight",   err, { 4 * C, C });    if (!fc1W) return false;
        const auto* fc1B = gb.reqShape(weights, bp + ".mlp.fc1.bias",     err, { 4 * C });       if (!fc1B) return false;
        const auto* fc2W = gb.reqShape(weights, bp + ".mlp.fc2.weight",   err, { C, 4 * C });    if (!fc2W) return false;
        const auto* fc2B = gb.reqShape(weights, bp + ".mlp.fc2.bias",     err, { C });           if (!fc2B) return false;

        // 1) RMSNorm1 + biasless QKV on ONLY real H*W tokens (RMSNorm(0)=0, QKV(0)=0 -> exact for padded borders).
        //    Pre-scale Q and K rows by sqrt(0.017181396484375) so Q@K^T yields exact SASS u-scale directly.
        std::string xn1 = gb.rmsNorm(x, *n1w, rmsEps, tag + "_rms1");
        auto qkvWT = gb.transposeLinear(*qkvW, 3 * C, C, 2 * C, qkHalfScale);
        std::string qkvWC = gb.constFp16(qkvWT, { C, 3 * C }, tag + "_qkv_wT");
        std::string qkvReal = gb.addNode("MatMul", { xn1, qkvWC }, "", tag + "_qkv");

        // 2) Zero-padded shifted 8x8 window partition via 1-step Gather
        std::string qkvSrc = needsPad
            ? gb.addNode("Concat", { qkvReal, zeroQkv }, "", tag + "_padcat", { makeAttrInt("axis", 0) })
            : qkvReal;
        std::string qkvGather = gb.addNode("Gather", { qkvSrc, fwdC }, "", tag + "_wfwd", { makeAttrInt("axis", 0) });

        // 3) Exact NVIDIA FGX_Medium cubic-clamped Softmax window attention (54.6 dB real-gameplay parity!)
        std::string qkv5d = gb.reshape(qkvGather, { nW, 64, 3, numHeads, hd });
        std::string qRaw = tag + "_qraw", kRaw = tag + "_kraw", vRaw = tag + "_vraw";
        gb.addNodeMultiOut("Split", { qkv5d, split3 }, { qRaw, kRaw, vRaw }, tag + "_qkv_split", { makeAttrInt("axis", 2) });
        std::string q = gb.transpose(gb.reshape(qRaw, { nW, 64, numHeads, hd }), { 0, 2, 1, 3 });
        std::string kt = gb.transpose(gb.reshape(kRaw, { nW, 64, numHeads, hd }), { 0, 2, 3, 1 });
        std::string v = gb.transpose(gb.reshape(vRaw, { nW, 64, numHeads, hd }), { 0, 2, 1, 3 });

        std::vector<uint16_t> rpbScaled(rpb->fp16.size());
        for (size_t i = 0; i < rpb->fp16.size(); ++i) {
            rpbScaled[i] = f32ToF16(f16ToF32(rpb->fp16[i]) * rpbScale);
        }
        std::string rpbC = gb.constFp16(rpbScaled, { 1, numHeads, 64, 64 }, tag + "_rpb");
        std::string uRaw = gb.addNode("Add", { gb.addNode("MatMul", { q, kt }, "", tag + "_qk"), rpbC }, "", tag + "_uadd");
        std::string u    = gb.addNode("Clip", { uRaw, cNegU, cPosU }, "", tag + "_uclip");
        std::string u2   = gb.addNode("Mul", { u, u }, "", tag + "_u2");
        std::string zEff = gb.addNode("Mul", { u, gb.addNode("Sub", { cLogC1, gb.addNode("Mul", { u2, cLogC2 }, "", tag + "_u2c") }, "", tag + "_usub") }, "", tag + "_zeff");
        std::string attn = gb.addNode("Softmax", { zEff }, "", tag + "_sm", { makeAttrInt("axis", -1) });
        std::string ctx  = gb.addNode("MatMul", { attn, v }, "", tag + "_av");
        std::string outWin = gb.reshape(gb.transpose(ctx, { 0, 2, 1, 3 }), { nW * 64, C });

        // 4) Un-window BEFORE proj so proj + MLP run only on valid H*W tokens
        std::string outReal = gb.addNode("Gather", { outWin, revC }, "", tag + "_wrev", { makeAttrInt("axis", 0) });
        std::string projOut = gb.linear2D(outReal, C, C, *prjW, *prjB, tag + "_proj");
        std::string x1      = gb.addNode("Add", { x, projOut }, "", tag + "_res1");

        // 5) RMSNorm2 -> FC1 -> Exact SASS Polynomial GELU -> FC2 + residual
        std::string xn2 = gb.rmsNorm(x1, *n2w, rmsEps, tag + "_rms2");
        std::string h1  = gb.linear2D(xn2, C, 4 * C, *fc1W, *fc1B, tag + "_fc1");
        std::string act = gb.medFastGelu(h1, !useExactPolyGelu, tag + "_gelu");
        std::string h2  = gb.linear2D(act, 4 * C, C, *fc2W, *fc2B, tag + "_fc2");
        x = gb.addNode("Add", { x1, h2 }, "", tag + "_res2");
    }

    outX2d = x;
    return true;
}

struct TensorEntrySpec {
    const char* name;
    uint32_t fileOffset;
    uint32_t byteSize;
    std::array<int64_t, 4> dims;
    uint8_t rank;
};

} // namespace

FgxFlowGeometry computeFgxMediumGeometry(uint32_t srcW, uint32_t srcH, uint32_t flowResolution) {
    FgxFlowGeometry g{};
    g.srcW = srcW;
    g.srcH = srcH;
    const uint32_t target = (flowResolution == 540u || flowResolution == 720u ||
                             flowResolution == 864u || flowResolution == 1080u)
        ? flowResolution : 540u;

    const uint32_t shortEdge = std::min(srcW, srcH);
    if (shortEdge > target) {
        const double scale = double(target) / double(shortEdge);
        const auto align4 = [](uint32_t v) { return (std::max(v, 32u) + 3u) & ~3u; };
        g.flowW = align4(uint32_t(std::lround(double(srcW) * scale)));
        g.flowH = align4(uint32_t(std::lround(double(srcH) * scale)));
    } else {
        g.flowW = std::max(srcW, 32u);
        g.flowH = std::max(srcH, 32u);
    }

    g.padW = (g.flowW + 15u) & ~15u;
    g.padH = (g.flowH + 15u) & ~15u;
    g.padL = (g.padW - g.flowW) >> 1u;
    g.padR = g.padW - g.flowW - g.padL;
    g.padT = (g.padH - g.flowH) >> 1u;
    g.padB = g.padH - g.flowH - g.padT;
    return g;
}

bool loadFgxMediumWeights(const std::wstring& dllOrDirPath,
                          std::unordered_map<std::string, FgxTensor>& outWeights,
                          std::string& error) {
    outWeights.clear();
    std::filesystem::path target(dllOrDirPath);
    std::error_code ec;
    if (std::filesystem::is_directory(target, ec)) {
        target /= L"nvVFXVideoFrameGeneration.dll";
    }
    if (!std::filesystem::is_regular_file(target, ec)) {
        error = "VFG Medium weight source file not found";
        return false;
    }

    struct ModelMapping {
        HANDLE file = INVALID_HANDLE_VALUE;
        HANDLE mapping = nullptr;
        const uint8_t* bytes = nullptr;
        ~ModelMapping() {
            if (bytes) UnmapViewOfFile(bytes);
            if (mapping) CloseHandle(mapping);
            if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        }
    } model;

    model.file = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (model.file == INVALID_HANDLE_VALUE) {
        error = "Cannot open VFG Medium weight source file (win32=" + std::to_string(GetLastError()) + ")";
        return false;
    }
    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(model.file, &fileSize) || fileSize.QuadPart < int64_t(kMediumBlobEnd)) {
        error = "VFG Medium weight source file too small";
        return false;
    }
    model.mapping = CreateFileMappingW(model.file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (model.mapping) model.bytes = static_cast<const uint8_t*>(MapViewOfFile(model.mapping, FILE_MAP_READ, 0, 0, 0));
    if (!model.bytes) {
        error = "Failed to memory-map VFG Medium weight source file";
        return false;
    }

    std::array<uint8_t, 32> actualHash{};
    if (!computeSha256(model.bytes + kMediumBlobOffset, kMediumBlobSize, actualHash)) {
        error = "Failed to hash FGX_Medium weight blob";
        return false;
    }
    if (actualHash != kExpectedMediumBlobSha256) {
        error = "FGX_Medium weight blob SHA-256 mismatch (unsupported nvVFXVideoFrameGeneration.dll version)";
        return false;
    }

    const auto addTensor = [&](const std::string& name, uint32_t fileOff, uint32_t byteSize, std::initializer_list<int64_t> dims) {
        FgxTensor t;
        t.dims.assign(dims.begin(), dims.end());
        t.fp16.resize(byteSize / sizeof(uint16_t));
        std::memcpy(t.fp16.data(), model.bytes + fileOff, byteSize);
        outWeights.emplace(name, std::move(t));
    };

    // Backbone conv stem (L0..L7) + 7-branch conv_fused (L8..L14) + conv_proj1 (L15) + conv_proj2 (L16)
    // + Stage 1/2 decoder convs (L17..L22; note L19 stage1.conv_out3.bias lives at 0x04A608!).
    static constexpr TensorEntrySpec kConvTensors[] = {
        { "conv1.weight", 0x04A620u, 1728u, {16, 6, 3, 3}, 4 },
        { "conv1.bias",   0x04ACE0u, 32u,   {16}, 1 },
        { "conv1.prelu",  0x04AD00u, 32u,   {16}, 1 },
        { "conv2.weight", 0x04AD20u, 4608u, {16, 16, 3, 3}, 4 },
        { "conv2.bias",   0x04BF20u, 32u,   {16}, 1 },
        { "conv2.prelu",  0x04BF40u, 32u,   {16}, 1 },
        { "conv3.weight", 0x04BF60u, 9216u, {32, 16, 3, 3}, 4 },
        { "conv3.bias",   0x04E360u, 64u,   {32}, 1 },
        { "conv3.prelu",  0x04E3A0u, 64u,   {32}, 1 },
        { "conv4.weight", 0x04E3E0u, 18432u,{32, 32, 3, 3}, 4 },
        { "conv4.bias",   0x052BE0u, 64u,   {32}, 1 },
        { "conv4.prelu",  0x052C20u, 64u,   {32}, 1 },
        { "conv5.weight", 0x052C60u, 18432u,{32, 32, 3, 3}, 4 },
        { "conv5.bias",   0x057460u, 64u,   {32}, 1 },
        { "conv5.prelu",  0x0574A0u, 64u,   {32}, 1 },
        { "conv6.weight", 0x0574E0u, 36864u,{64, 32, 3, 3}, 4 },
        { "conv6.bias",   0x0604E0u, 128u,  {64}, 1 },
        { "conv6.prelu",  0x060560u, 128u,  {64}, 1 },
        { "conv7.weight", 0x0605E0u, 73728u,{64, 64, 3, 3}, 4 },
        { "conv7.bias",   0x0725E0u, 128u,  {64}, 1 },
        { "conv7.prelu",  0x072660u, 128u,  {64}, 1 },
        { "conv8.weight", 0x0726E0u, 73728u,{64, 64, 3, 3}, 4 },
        { "conv8.bias",   0x0846E0u, 128u,  {64}, 1 },
        { "conv8.prelu",  0x084760u, 128u,  {64}, 1 },
        // 7-branch conv_fused
        { "conv_fused.branch0.weight", 0x08D8A0u, 18432u, {16, 64, 3, 3}, 4 }, // L14: f3 s2 d1
        { "conv_fused.branch0.bias",   0x0920A0u, 32u,    {16}, 1 },
        { "conv_fused.branch1.weight", 0x08B480u, 9216u,  {16, 32, 3, 3}, 4 }, // L12: f2 s4 d1
        { "conv_fused.branch1.bias",   0x08D880u, 32u,    {16}, 1 },
        { "conv_fused.branch2.weight", 0x089060u, 9216u,  {16, 32, 3, 3}, 4 }, // L13: f2 s4 d2
        { "conv_fused.branch2.bias",   0x08B460u, 32u,    {16}, 1 },
        { "conv_fused.branch3.weight", 0x087E40u, 4608u,  {16, 16, 3, 3}, 4 }, // L8:  f1 s8 d1
        { "conv_fused.branch3.bias",   0x089040u, 32u,    {16}, 1 },
        { "conv_fused.branch4.weight", 0x086C20u, 4608u,  {16, 16, 3, 3}, 4 }, // L9:  f1 s8 d2
        { "conv_fused.branch4.bias",   0x087E20u, 32u,    {16}, 1 },
        { "conv_fused.branch5.weight", 0x085A00u, 4608u,  {16, 16, 3, 3}, 4 }, // L10: f1 s8 d3
        { "conv_fused.branch5.bias",   0x086C00u, 32u,    {16}, 1 },
        { "conv_fused.branch6.weight", 0x0847E0u, 4608u,  {16, 16, 3, 3}, 4 }, // L11: f1 s8 d4
        { "conv_fused.branch6.bias",   0x0859E0u, 32u,    {16}, 1 },
        // Projections
        { "conv_proj1.weight", 0x0920C0u, 28672u,  {128, 112, 1, 1}, 4 },
        { "conv_proj1.bias",   0x0990C0u, 256u,    {128}, 1 },
        { "conv_proj2.weight", 0x23B1C0u, 589824u, {256, 128, 3, 3}, 4 },
        { "conv_proj2.bias",   0x2CB1C0u, 512u,    {256}, 1 },
        // Stage 1 decoder (L17..L19)
        { "stage1.conv_out1.weight", 0x90F3C0u, 26496u, {64, 23, 3, 3}, 4 },
        { "stage1.conv_out1.bias",   0x915B40u, 128u,   {64}, 1 },
        { "stage1.conv_out1.prelu",  0x915BC0u, 128u,   {64}, 1 },
        { "stage1.conv_out2.weight", 0x915C40u, 73728u, {64, 64, 3, 3}, 4 },
        { "stage1.conv_out2.bias",   0x927C40u, 128u,   {64}, 1 },
        { "stage1.conv_out2.prelu",  0x927CC0u, 128u,   {64}, 1 },
        { "stage1.conv_out3.weight", 0x927D40u, 13824u, {12, 64, 3, 3}, 4 },
        { "stage1.conv_out3.bias",   0x04A608u, 24u,    {12}, 1 }, // Start of .data blob!
        // Stage 2 decoder (L20..L22)
        { "stage2.conv_out1_b.weight", 0x92B340u, 44928u, {64, 39, 3, 3}, 4 },
        { "stage2.conv_out1_b.bias",   0x9362C0u, 128u,   {64}, 1 },
        { "stage2.conv_out1_b.prelu",  0x936340u, 128u,   {64}, 1 },
        { "stage2.conv_out2.weight",   0x9363C0u, 73728u, {64, 64, 3, 3}, 4 },
        { "stage2.conv_out2.bias",     0x9483C0u, 128u,   {64}, 1 },
        { "stage2.conv_out2.prelu",    0x948440u, 128u,   {64}, 1 },
        { "stage2.conv_out3.weight",   0x9484C0u, 13824u, {12, 64, 3, 3}, 4 },
        { "stage2.conv_out3.bias",     0x94BAC0u, 24u,    {12}, 1 },
    };

    for (const auto& s : kConvTensors) {
        FgxTensor t;
        t.dims.assign(s.dims.begin(), s.dims.begin() + s.rank);
        t.fp16.resize(s.byteSize / sizeof(uint16_t));
        std::memcpy(t.fp16.data(), model.bytes + s.fileOffset, s.byteSize);
        outWeights.emplace(s.name, std::move(t));
    }

    // 4x attn1 blocks (C=128, H=4, stride 0x68800 starting at 0x0991C0)
    for (uint32_t i = 0; i < 4u; ++i) {
        const uint32_t base = 0x0991C0u + i * 0x68800u;
        const std::string p = "attn1." + std::to_string(i);
        addTensor(p + ".norm1.weight",      base + 0x00000u, 256u,    { 128 });
        addTensor(p + ".attn.rel_pos_bias", base + 0x00100u, 32768u,  { 4, 64, 64 });
        addTensor(p + ".attn.qkv.weight",   base + 0x08100u, 98304u,  { 384, 128 });
        addTensor(p + ".attn.proj.weight",  base + 0x20100u, 32768u,  { 128, 128 });
        addTensor(p + ".attn.proj.bias",    base + 0x28100u, 256u,    { 128 });
        addTensor(p + ".norm2.weight",      base + 0x28200u, 256u,    { 128 });
        addTensor(p + ".mlp.fc1.weight",    base + 0x28300u, 131072u, { 512, 128 });
        addTensor(p + ".mlp.fc1.bias",      base + 0x48300u, 1024u,   { 512 });
        addTensor(p + ".mlp.fc2.weight",    base + 0x48700u, 131072u, { 128, 512 });
        addTensor(p + ".mlp.fc2.bias",      base + 0x68700u, 256u,    { 128 });
    }

    // 4x attn2 blocks (C=256, H=8, stride 0x191000 starting at 0x2CB3C0)
    for (uint32_t i = 0; i < 4u; ++i) {
        const uint32_t base = 0x2CB3C0u + i * 0x191000u;
        const std::string p = "attn2." + std::to_string(i);
        addTensor(p + ".norm1.weight",      base + 0x000000u, 512u,    { 256 });
        addTensor(p + ".attn.rel_pos_bias", base + 0x000200u, 65536u,  { 8, 64, 64 });
        addTensor(p + ".attn.qkv.weight",   base + 0x010200u, 393216u, { 768, 256 });
        addTensor(p + ".attn.proj.weight",  base + 0x070200u, 131072u, { 256, 256 });
        addTensor(p + ".attn.proj.bias",    base + 0x090200u, 512u,    { 256 });
        addTensor(p + ".norm2.weight",      base + 0x090400u, 512u,    { 256 });
        addTensor(p + ".mlp.fc1.weight",    base + 0x090600u, 524288u, { 1024, 256 });
        addTensor(p + ".mlp.fc1.bias",      base + 0x110600u, 2048u,   { 1024 });
        addTensor(p + ".mlp.fc2.weight",    base + 0x110E00u, 524288u, { 256, 1024 });
        addTensor(p + ".mlp.fc2.bias",      base + 0x190E00u, 512u,    { 256 });
    }

    if (outWeights.size() != 138u) {
        error = "Internal FGX_Medium tensor count mismatch";
        outWeights.clear();
        return false;
    }
    return true;
}

bool buildFgxMediumBackboneOnnx(const std::unordered_map<std::string, FgxTensor>& weights,
                                uint32_t padH, uint32_t padW,
                                std::vector<uint8_t>& outBytes,
                                std::string& error) {
    if (padH < 16u || padW < 16u || (padH % 16u) != 0u || (padW % 16u) != 0u) {
        error = "FGX_Medium requires 16-aligned padH/padW";
        return false;
    }

    // Exact NVIDIA FGX_Medium SASS polynomial GELU by default (required for 54+ dB real-gameplay parity;
    // FastGelu drops real high-motion gameplay from 54.6 dB to 32.2 dB).
    bool useExactPolyGelu = true;
    {
        wchar_t envBuf[16]{};
        if (GetEnvironmentVariableW(L"VEYRA_TEST_MED_FAST_GELU", envBuf, 16) > 0 && envBuf[0] == L'1') {
            useExactPolyGelu = false;
        }
    }

    MedOnnxBuilder gb("mbb_");
    const int64_t H = int64_t(padH), W = int64_t(padW);
    const int64_t h2 = H / 2, w2 = W / 2;
    const int64_t h4 = H / 4, w4 = W / 4;
    const int64_t h8 = H / 8, w8 = W / 8;
    const int64_t h16 = H / 16, w16 = W / 16;

    // 1) Conv stem (L0..L7, all 3x3 PReLU, no residuals)
    std::string f1 = gb.convPrelu("img_1x", weights, "conv1", 16, 6,  1, "c1", error); if (f1.empty()) return false;
    f1 = gb.convPrelu(f1, weights, "conv2", 16, 16, 1, "c2", error); if (f1.empty()) return false;

    std::string f2 = gb.convPrelu(f1, weights, "conv3", 32, 16, 2, "c3", error); if (f2.empty()) return false;
    f2 = gb.convPrelu(f2, weights, "conv4", 32, 32, 1, "c4", error); if (f2.empty()) return false;
    f2 = gb.convPrelu(f2, weights, "conv5", 32, 32, 1, "c5", error); if (f2.empty()) return false;

    std::string f3 = gb.convPrelu(f2, weights, "conv6", 64, 32, 2, "c6", error); if (f3.empty()) return false;
    f3 = gb.convPrelu(f3, weights, "conv7", 64, 64, 1, "c7", error); if (f3.empty()) return false;
    f3 = gb.convPrelu(f3, weights, "conv8", 64, 64, 1, "c8", error); if (f3.empty()) return false;

    // 2) 7-branch conv_fused (exact output order: branch0=L14(f3), branch1..2=L12..L13(f2), branch3..6=L8..L11(f1))
    struct BranchSpec { std::string src; int idx; int64_t cinC; int64_t stride; int64_t dil; };
    const BranchSpec specs[7] = {
        { f3, 0, 64, 2, 1 },
        { f2, 1, 32, 4, 1 }, { f2, 2, 32, 4, 2 },
        { f1, 3, 16, 8, 1 }, { f1, 4, 16, 8, 2 }, { f1, 5, 16, 8, 3 }, { f1, 6, 16, 8, 4 },
    };
    std::vector<std::string> branches;
    for (const auto& s : specs) {
        const std::string kp = "conv_fused.branch" + std::to_string(s.idx);
        const auto* wt = gb.reqShape(weights, kp + ".weight", error, { 16, s.cinC, 3, 3 }); if (!wt) return false;
        const auto* bt = gb.reqShape(weights, kp + ".bias",   error, { 16 });               if (!bt) return false;
        branches.push_back(gb.conv2d(s.src, *wt, *bt, s.stride, s.dil, s.dil, "cf_b" + std::to_string(s.idx)));
    }
    std::string fused = gb.addNode("Concat", branches, "", "cf_cat", { makeAttrInt("axis", 1) });

    // 3) L15 conv_proj1 (1x1, 112 -> 128, linear) + 4x attn1 (C=128, H=4, 8x8 win)
    const auto* p1w = gb.reqShape(weights, "conv_proj1.weight", error, { 128, 112, 1, 1 }); if (!p1w) return false;
    const auto* p1b = gb.reqShape(weights, "conv_proj1.bias",   error, { 128 });            if (!p1b) return false;
    std::string p1Nchw = gb.conv2d(fused, *p1w, *p1b, 1, 0, 1, "proj1");
    std::string p1Flat = gb.reshape(gb.transpose(p1Nchw, { 0, 2, 3, 1 }), { h8 * w8, 128 });

    std::string a1Flat;
    if (!buildMediumAttnStage(gb, p1Flat, h8, w8, "attn1", 128, 4, useExactPolyGelu, weights, a1Flat, error)) return false;
    std::string a1Nchw = gb.transpose(gb.reshape(a1Flat, { 1, h8, w8, 128 }), { 0, 3, 1, 2 });
    gb.addNode("Identity", { gb.ps2Ps2(a1Nchw) }, "attn1_ps");

    // 4) L16 conv_proj2 (3x3 s2, 128 -> 256, linear) + 4x attn2 (C=256, H=8, 8x8 win)
    const auto* p2w = gb.reqShape(weights, "conv_proj2.weight", error, { 256, 128, 3, 3 }); if (!p2w) return false;
    const auto* p2b = gb.reqShape(weights, "conv_proj2.bias",   error, { 256 });            if (!p2b) return false;
    std::string p2Nchw = gb.conv2d(a1Nchw, *p2w, *p2b, 2, 1, 1, "proj2");
    std::string p2Flat = gb.reshape(gb.transpose(p2Nchw, { 0, 2, 3, 1 }), { h16 * w16, 256 });

    std::string a2Flat;
    if (!buildMediumAttnStage(gb, p2Flat, h16, w16, "attn2", 256, 8, useExactPolyGelu, weights, a2Flat, error)) return false;
    std::string a2Nchw = gb.transpose(gb.reshape(a2Flat, { 1, h16, w16, 256 }), { 0, 3, 1, 2 });
    gb.addNode("Identity", { gb.ps2Ps2(a2Nchw) }, "attn2_ps");

    outBytes = gb.serializeModel(
        "vfg_medium_backbone",
        { makeValueInfo("img_1x", ONNX_FLOAT16, { 1, 6, H, W }) },
        {
            makeValueInfo("attn1_ps", ONNX_FLOAT16, { 1, 8,  h2, w2 }),
            makeValueInfo("attn2_ps", ONNX_FLOAT16, { 1, 16, h4, w4 }),
        }, 17, true);
    return true;
}

bool prepareFgxMediumAttentionBiases(const std::unordered_map<std::string, FgxTensor>& weights,
                                    FgxMediumHybridBackbonePlan& plan, std::string& error) {
    const float hostScale = 0.5f * std::sqrt(32.0f);
    auto scale = [&](const std::string& key, unsigned heads, std::vector<uint16_t>& output) {
        const auto it = weights.find(key);
        if (it == weights.end() || it->second.fp16.size() != size_t(heads) * 64 * 64) {
            error = "Missing or malformed RPB tensor: " + key;
            return false;
        }
        output.resize(it->second.fp16.size());
        for (size_t j = 0; j < output.size(); ++j)
            output[j] = f32ToF16(f16ToF32(it->second.fp16[j]) * hostScale);
        return true;
    };
    for (int i = 0; i < 4; ++i) {
        const auto tail = std::to_string(i) + ".attn.rel_pos_bias";
        if (!scale("attn1." + tail, 4, plan.a1RpbScaled[i]) || !scale("attn2." + tail, 8, plan.a2RpbScaled[i]))
            return false;
    }
    return true;
}

bool buildFgxMediumHybridBackbone(const std::unordered_map<std::string, FgxTensor>& weights,
                                  uint32_t padH, uint32_t padW,
                                  bool hlslGelu,
                                  FgxMediumHybridBackbonePlan& outPlan,
                                  std::string& error) {
    if (padH < 16u || padW < 16u || (padH % 16u) != 0u || (padW % 16u) != 0u) {
        error = "FGX_Medium hybrid backbone requires 16-aligned padH/padW";
        return false;
    }

    outPlan = {};
    outPlan.hlslGelu = hlslGelu;
    outPlan.segOnnx.clear();
    outPlan.segOnnx.reserve(hlslGelu ? 17u : 9u);

    const int64_t H = int64_t(padH), W = int64_t(padW);
    const int64_t h2 = H / 2, w2 = W / 2;
    const int64_t h4 = H / 4, w4 = W / 4;
    const int64_t h8 = H / 8, w8 = W / 8;
    const int64_t h16 = H / 16, w16 = W / 16;
    const int64_t n1 = h8 * w8;
    const int64_t n2 = h16 * w16;

    if (!prepareFgxMediumAttentionBiases(weights, outPlan, error)) return false;

    auto emitQkvTail = [&](MedOnnxBuilder& gb, const std::string& xIn, const std::string& bp,
                           int64_t C, const std::string& tag, std::string& qkvOut) -> bool {
        const float rmsEps = 0.0001220703125f / float(C);
        const auto* n1w  = gb.reqShape(weights, bp + ".norm1.weight",    error, { C });        if (!n1w) return false;
        const auto* qkvW = gb.reqShape(weights, bp + ".attn.qkv.weight", error, { 3 * C, C }); if (!qkvW) return false;
        std::string xn1 = gb.rmsNorm(xIn, *n1w, rmsEps, tag + "_rms1");
        auto qkvWT = gb.transposeLinear(*qkvW, 3 * C, C); // Unscaled Q,K,V for HLSL Flash-LDS fast_exp!
        std::string qkvWC = gb.constFp16(qkvWT, { C, 3 * C }, tag + "_qkv_wT");
        qkvOut = gb.addNode("MatMul", { xn1, qkvWC }, "", tag + "_qkv");
        return true;
    };

    // Segment 0: Conv stem (L0..L7) + 7-branch conv_fused + L15 conv_proj1 + attn1.0 (RMSNorm1 + QKV)
    {
        MedOnnxBuilder gb("mhb0_");
        std::string f1 = gb.convPrelu("img_1x", weights, "conv1", 16, 6,  1, "c1", error); if (f1.empty()) return false;
        f1 = gb.convPrelu(f1, weights, "conv2", 16, 16, 1, "c2", error); if (f1.empty()) return false;

        std::string f2 = gb.convPrelu(f1, weights, "conv3", 32, 16, 2, "c3", error); if (f2.empty()) return false;
        f2 = gb.convPrelu(f2, weights, "conv4", 32, 32, 1, "c4", error); if (f2.empty()) return false;
        f2 = gb.convPrelu(f2, weights, "conv5", 32, 32, 1, "c5", error); if (f2.empty()) return false;

        std::string f3 = gb.convPrelu(f2, weights, "conv6", 64, 32, 2, "c6", error); if (f3.empty()) return false;
        f3 = gb.convPrelu(f3, weights, "conv7", 64, 64, 1, "c7", error); if (f3.empty()) return false;
        f3 = gb.convPrelu(f3, weights, "conv8", 64, 64, 1, "c8", error); if (f3.empty()) return false;

        struct BranchSpec { std::string src; int idx; int64_t cinC; int64_t stride; int64_t dil; };
        const BranchSpec specs[7] = {
            { f3, 0, 64, 2, 1 },
            { f2, 1, 32, 4, 1 }, { f2, 2, 32, 4, 2 },
            { f1, 3, 16, 8, 1 }, { f1, 4, 16, 8, 2 }, { f1, 5, 16, 8, 3 }, { f1, 6, 16, 8, 4 },
        };
        std::vector<std::string> branches;
        for (const auto& s : specs) {
            const std::string kp = "conv_fused.branch" + std::to_string(s.idx);
            const auto* wt = gb.reqShape(weights, kp + ".weight", error, { 16, s.cinC, 3, 3 }); if (!wt) return false;
            const auto* bt = gb.reqShape(weights, kp + ".bias",   error, { 16 });               if (!bt) return false;
            branches.push_back(gb.conv2d(s.src, *wt, *bt, s.stride, s.dil, s.dil, "cf_b" + std::to_string(s.idx)));
        }
        std::string fused = gb.addNode("Concat", branches, "", "cf_cat", { makeAttrInt("axis", 1) });

        const auto* p1w = gb.reqShape(weights, "conv_proj1.weight", error, { 128, 112, 1, 1 }); if (!p1w) return false;
        const auto* p1b = gb.reqShape(weights, "conv_proj1.bias",   error, { 128 });            if (!p1b) return false;
        std::string p1Nchw = gb.conv2d(fused, *p1w, *p1b, 1, 0, 1, "proj1");
        std::string x0 = gb.reshape(gb.transpose(p1Nchw, { 0, 2, 3, 1 }), { n1, 128 });
        std::string qkv0;
        if (!emitQkvTail(gb, x0, "attn1.0", 128, "a1_0", qkv0)) return false;

        gb.addNode("Identity", { x0 },   "x_out");
        gb.addNode("Identity", { qkv0 }, "qkv_out");
        outPlan.segOnnx.push_back(gb.serializeModel(
            "vfg_med_hb_seg0",
            { makeValueInfo("img_1x", ONNX_FLOAT16, { 1, 6, H, W }) },
            {
                makeValueInfo("x_out",   ONNX_FLOAT16, { n1, 128 }),
                makeValueInfo("qkv_out", ONNX_FLOAT16, { n1, 384 }),
            }, 17, false));
    }

    // Helper to finish block `bi` (stage 0=attn1, stage 1=attn2) and transition to next block / output.
    auto emitBlockPost = [&](int stage, int bi) -> bool {
        const bool isA2 = (stage == 1);
        const int64_t C = isA2 ? 256 : 128;
        const int64_t N = isA2 ? n2 : n1;
        const float rmsEps = 0.0001220703125f / float(C);
        const std::string bp = (isA2 ? "attn2." : "attn1.") + std::to_string(bi);
        const std::string tag = (isA2 ? "a2_" : "a1_") + std::to_string(bi);
        const bool lastInStage = (bi == 3);
        const bool finalBlock  = (isA2 && lastInStage);

        auto appendTransitionOutputs = [&](MedOnnxBuilder& gb, const std::string& xNext,
                                           std::vector<PbWriter>& outInfos) -> bool {
            if (!lastInStage) {
                const std::string nextBp  = (isA2 ? "attn2." : "attn1.") + std::to_string(bi + 1);
                const std::string nextTag = (isA2 ? "a2_" : "a1_") + std::to_string(bi + 1);
                std::string qkvNext;
                if (!emitQkvTail(gb, xNext, nextBp, C, nextTag, qkvNext)) return false;
                gb.addNode("Identity", { xNext },   "x_out");
                gb.addNode("Identity", { qkvNext }, "qkv_out");
                outInfos.push_back(makeValueInfo("x_out",   ONNX_FLOAT16, { N, C }));
                outInfos.push_back(makeValueInfo("qkv_out", ONNX_FLOAT16, { N, 3 * C }));
                return true;
            }
            if (!isA2) {
                // End of attn1.3 -> attn1_ps + conv_proj2 + attn2.0 (RMSNorm1 + QKV)
                std::string a1Nchw = gb.transpose(gb.reshape(xNext, { 1, h8, w8, 128 }), { 0, 3, 1, 2 });
                gb.addNode("Identity", { gb.ps2Ps2(a1Nchw) }, "attn1_ps");
                outInfos.push_back(makeValueInfo("attn1_ps", ONNX_FLOAT16, { 1, 8, h2, w2 }));

                const auto* p2w = gb.reqShape(weights, "conv_proj2.weight", error, { 256, 128, 3, 3 }); if (!p2w) return false;
                const auto* p2b = gb.reqShape(weights, "conv_proj2.bias",   error, { 256 });            if (!p2b) return false;
                std::string p2Nchw = gb.conv2d(a1Nchw, *p2w, *p2b, 2, 1, 1, "proj2");
                std::string p2Flat = gb.reshape(gb.transpose(p2Nchw, { 0, 2, 3, 1 }), { n2, 256 });
                std::string qkv20;
                if (!emitQkvTail(gb, p2Flat, "attn2.0", 256, "a2_0", qkv20)) return false;
                gb.addNode("Identity", { p2Flat }, "x_out");
                gb.addNode("Identity", { qkv20 },  "qkv_out");
                outInfos.push_back(makeValueInfo("x_out",   ONNX_FLOAT16, { n2, 256 }));
                outInfos.push_back(makeValueInfo("qkv_out", ONNX_FLOAT16, { n2, 768 }));
                return true;
            }
            // End of attn2.3 -> attn2_ps
            std::string a2Nchw = gb.transpose(gb.reshape(xNext, { 1, h16, w16, 256 }), { 0, 3, 1, 2 });
            gb.addNode("Identity", { gb.ps2Ps2(a2Nchw) }, "attn2_ps");
            outInfos.push_back(makeValueInfo("attn2_ps", ONNX_FLOAT16, { 1, 16, h4, w4 }));
            return true;
        };

        if (!hlslGelu) {
            // Single segment for Proj + Res1 + RMSNorm2 + FC1 + ONNX ExactPolyGelu + FC2 + Res2 + next QKV
            MedOnnxBuilder gb("mhb_" + tag + "_");
            const auto* prjW = gb.reqShape(weights, bp + ".attn.proj.weight", error, { C, C });     if (!prjW) return false;
            const auto* prjB = gb.reqShape(weights, bp + ".attn.proj.bias",   error, { C });        if (!prjB) return false;
            const auto* n2w  = gb.reqShape(weights, bp + ".norm2.weight",     error, { C });        if (!n2w)  return false;
            const auto* fc1W = gb.reqShape(weights, bp + ".mlp.fc1.weight",   error, { 4 * C, C }); if (!fc1W) return false;
            const auto* fc1B = gb.reqShape(weights, bp + ".mlp.fc1.bias",     error, { 4 * C });    if (!fc1B) return false;
            const auto* fc2W = gb.reqShape(weights, bp + ".mlp.fc2.weight",   error, { C, 4 * C }); if (!fc2W) return false;
            const auto* fc2B = gb.reqShape(weights, bp + ".mlp.fc2.bias",     error, { C });        if (!fc2B) return false;

            std::string projOut = gb.linear2D("attn_in", C, C, *prjW, *prjB, tag + "_proj");
            std::string x1      = gb.addNode("Add", { "x_in", projOut }, "", tag + "_res1");
            std::string xn2     = gb.rmsNorm(x1, *n2w, rmsEps, tag + "_rms2");
            std::string h1      = gb.linear2D(xn2, C, 4 * C, *fc1W, *fc1B, tag + "_fc1");
            std::string act     = gb.medFastGelu(h1, false, tag + "_gelu");
            std::string mlpOut  = gb.linear2D(act, 4 * C, C, *fc2W, *fc2B, tag + "_fc2");
            std::string xNext   = gb.addNode("Add", { x1, mlpOut }, "", tag + "_res2");

            std::vector<PbWriter> outInfos;
            if (!appendTransitionOutputs(gb, xNext, outInfos)) return false;
            outPlan.segOnnx.push_back(gb.serializeModel(
                "vfg_med_hb_" + tag,
                {
                    makeValueInfo("x_in",    ONNX_FLOAT16, { N, C }),
                    makeValueInfo("attn_in", ONNX_FLOAT16, { N, C }),
                },
                outInfos, 17, false));
            return true;
        }

        // hlslGelu == true: split into Part A (Proj + Res1 + RMSNorm2 + FC1 -> x1_out, mlp_out)
        //                   and Part B (FC2 + Res2 + next QKV) around in-place HLSL VfgAmdMedExactGelu.
        {
            MedOnnxBuilder gb("mhba_" + tag + "_");
            const auto* prjW = gb.reqShape(weights, bp + ".attn.proj.weight", error, { C, C });     if (!prjW) return false;
            const auto* prjB = gb.reqShape(weights, bp + ".attn.proj.bias",   error, { C });        if (!prjB) return false;
            const auto* n2w  = gb.reqShape(weights, bp + ".norm2.weight",     error, { C });        if (!n2w)  return false;
            const auto* fc1W = gb.reqShape(weights, bp + ".mlp.fc1.weight",   error, { 4 * C, C }); if (!fc1W) return false;
            const auto* fc1B = gb.reqShape(weights, bp + ".mlp.fc1.bias",     error, { 4 * C });    if (!fc1B) return false;

            std::string projOut = gb.linear2D("attn_in", C, C, *prjW, *prjB, tag + "_proj");
            std::string x1      = gb.addNode("Add", { "x_in", projOut }, "", tag + "_res1");
            std::string xn2     = gb.rmsNorm(x1, *n2w, rmsEps, tag + "_rms2");
            std::string h1      = gb.linear2D(xn2, C, 4 * C, *fc1W, *fc1B, tag + "_fc1");

            gb.addNode("Identity", { x1 }, "x1_out");
            gb.addNode("Identity", { h1 }, "mlp_out");
            outPlan.segOnnx.push_back(gb.serializeModel(
                "vfg_med_hba_" + tag,
                {
                    makeValueInfo("x_in",    ONNX_FLOAT16, { N, C }),
                    makeValueInfo("attn_in", ONNX_FLOAT16, { N, C }),
                },
                {
                    makeValueInfo("x1_out",  ONNX_FLOAT16, { N, C }),
                    makeValueInfo("mlp_out", ONNX_FLOAT16, { N, 4 * C }),
                }, 17, false));
        }
        {
            MedOnnxBuilder gb("mhbb_" + tag + "_");
            const auto* fc2W = gb.reqShape(weights, bp + ".mlp.fc2.weight", error, { C, 4 * C }); if (!fc2W) return false;
            const auto* fc2B = gb.reqShape(weights, bp + ".mlp.fc2.bias",   error, { C });        if (!fc2B) return false;

            std::string mlpOut = gb.linear2D("mlp_in", 4 * C, C, *fc2W, *fc2B, tag + "_fc2");
            std::string xNext  = gb.addNode("Add", { "x1_in", mlpOut }, "", tag + "_res2");

            std::vector<PbWriter> outInfos;
            if (!appendTransitionOutputs(gb, xNext, outInfos)) return false;
            outPlan.segOnnx.push_back(gb.serializeModel(
                "vfg_med_hbb_" + tag,
                {
                    makeValueInfo("x1_in",  ONNX_FLOAT16, { N, C }),
                    makeValueInfo("mlp_in", ONNX_FLOAT16, { N, 4 * C }),
                },
                outInfos, 17, false));
        }
        (void)finalBlock;
        return true;
    };

    for (int stage = 0; stage < 2; ++stage) {
        for (int bi = 0; bi < 4; ++bi) {
            if (!emitBlockPost(stage, bi)) return false;
        }
    }
    return true;
}

bool buildFgxMediumStage1Onnx(const std::unordered_map<std::string, FgxTensor>& weights,
                              uint32_t padH, uint32_t padW,
                              std::vector<uint8_t>& outBytes,
                              std::string& error) {
    if (padH < 16u || padW < 16u || (padH % 16u) != 0u || (padW % 16u) != 0u) {
        error = "FGX_Medium Stage1 requires 16-aligned padH/padW";
        return false;
    }

    MedOnnxBuilder gb("ms1_");
    const int64_t h4 = int64_t(padH / 4), w4 = int64_t(padW / 4);

    std::string tOnesQ = gb.constFp16(std::vector<uint16_t>(size_t(h4 * w4), f32ToF16(1.0f)), { 1, 1, h4, w4 }, "t_ones_q");
    std::string tMapQ  = gb.addNode("Mul", { tOnesQ, "timestep" }, "", "t_map_q");

    // Exact 23-channel input: [attn2_ps(16), img_4x(6), t(1)]
    std::string d1In = gb.addNode("Concat", { "attn2_ps", "img_4x", tMapQ }, "", "d1_cat", { makeAttrInt("axis", 1) });
    std::string y = gb.convPrelu(d1In, weights, "stage1.conv_out1", 64, 23, 1, "s1_c1", error); if (y.empty()) return false;
    y = gb.convPrelu(y, weights, "stage1.conv_out2", 64, 64, 1, "s1_c2", error); if (y.empty()) return false;
    const auto* w3 = gb.reqShape(weights, "stage1.conv_out3.weight", error, { 12, 64, 3, 3 }); if (!w3) return false;
    const auto* b3 = gb.reqShape(weights, "stage1.conv_out3.bias",   error, { 12 });           if (!b3) return false;
    std::string s1Out = gb.conv2d(y, *w3, *b3, 1, 1, 1, "s1_c3");
    gb.addNode("Identity", { s1Out }, "stage1_out");

    outBytes = gb.serializeModel(
        "vfg_medium_stage1",
        {
            makeValueInfo("attn2_ps", ONNX_FLOAT16, { 1, 16, h4, w4 }),
            makeValueInfo("img_4x",   ONNX_FLOAT16, { 1, 6,  h4, w4 }),
            makeValueInfo("timestep", ONNX_FLOAT16, { 1, 1,  1,  1  }),
        },
        { makeValueInfo("stage1_out", ONNX_FLOAT16, { 1, 12, h4, w4 }) },
        17, false);
    return true;
}

bool buildFgxMediumStage2Onnx(const std::unordered_map<std::string, FgxTensor>& weights,
                              uint32_t padH, uint32_t padW,
                              std::vector<uint8_t>& outBytes,
                              std::string& error) {
    if (padH < 16u || padW < 16u || (padH % 16u) != 0u || (padW % 16u) != 0u) {
        error = "FGX_Medium Stage2 requires 16-aligned padH/padW";
        return false;
    }

    MedOnnxBuilder gb("ms2_");
    const int64_t h2 = int64_t(padH / 2), w2 = int64_t(padW / 2);

    std::string tOnesH = gb.constFp16(std::vector<uint16_t>(size_t(h2 * w2), f32ToF16(1.0f)), { 1, 1, h2, w2 }, "t_ones_h");
    std::string tMapH  = gb.addNode("Mul", { tOnesH, "timestep" }, "", "t_map_h");

    // Exact 39-channel input: [attn1_ps(8), img_2x(6), mid_warp(24: warped_0A/1A/0B/1B + logits + flows*2), t(1)]
    std::string d2In = gb.addNode("Concat", { "attn1_ps", "img_2x", "mid_warp", tMapH }, "", "d2_cat", { makeAttrInt("axis", 1) });
    std::string y = gb.convPrelu(d2In, weights, "stage2.conv_out1_b", 64, 39, 1, "s2_c1", error); if (y.empty()) return false;
    y = gb.convPrelu(y, weights, "stage2.conv_out2", 64, 64, 1, "s2_c2", error); if (y.empty()) return false;
    const auto* w3 = gb.reqShape(weights, "stage2.conv_out3.weight", error, { 12, 64, 3, 3 }); if (!w3) return false;
    const auto* b3 = gb.reqShape(weights, "stage2.conv_out3.bias",   error, { 12 });           if (!b3) return false;
    std::string s2Out = gb.conv2d(y, *w3, *b3, 1, 1, 1, "s2_c3");
    gb.addNode("Identity", { s2Out }, "stage2_out");

    outBytes = gb.serializeModel(
        "vfg_medium_stage2",
        {
            makeValueInfo("attn1_ps", ONNX_FLOAT16, { 1, 8,  h2, w2 }),
            makeValueInfo("img_2x",   ONNX_FLOAT16, { 1, 6,  h2, w2 }),
            makeValueInfo("mid_warp", ONNX_FLOAT16, { 1, 24, h2, w2 }),
            makeValueInfo("timestep", ONNX_FLOAT16, { 1, 1,  1,  1  }),
        },
        { makeValueInfo("stage2_out", ONNX_FLOAT16, { 1, 12, h2, w2 }) },
        17, false);
    return true;
}

} // namespace veyra::pipeline::amd_vfg_detail
