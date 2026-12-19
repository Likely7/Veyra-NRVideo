// SPDX-License-Identifier: GPL-3.0-only
// Native DirectML (IDMLCompiledOperator / DirectMLX) pure-FP16 graph builders
// for FGX_Medium (quality==1) and FGXEMA32 High (quality==2).
// Zero ORT session overhead, zero FP8/INT8 quantization, zero vendor-private hacks.
#pragma once

#include "VfgEma32OnnxBuilder.h"

#ifdef VEYRA_HAS_VFG_AMD_DML

#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct IDMLDevice;
struct IDMLCompiledOperator;

namespace veyra::pipeline::amd_vfg_detail {

struct DmlStaticInput {
    uint32_t inputIndex = 0;
    bool ownedByDml = false;      // Bound at InitializeOperator (DML_TENSOR_FLAG_OWNED_BY_DML); NONE at execute
    std::vector<uint8_t> bytes;   // Raw tensor bytes (FP16 or UINT32); released after GPU upload/init
};

struct DmlCompiledGraph {
    Microsoft::WRL::ComPtr<IDMLCompiledOperator> op;
    uint32_t totalInputs = 0;
    uint32_t dynamicInputs = 0;
    uint32_t outputs = 0;
    std::vector<DmlStaticInput> staticInputs;
};

struct MediumNativeDmlPlan {
    DmlCompiledGraph stem;                     // img_1x -> (a1_x0, a1_qkv)
    std::array<DmlCompiledGraph, 8> blockA;    // (x_in, attn_in) -> (x1_out, mlp_out)
    std::array<DmlCompiledGraph, 8> blockB;    // (x1_in, mlp_in) -> next (x_out, qkv_out) / ps outputs
    DmlCompiledGraph stage1;                   // (attn2_ps, img_4x, t) -> stage1_out
    DmlCompiledGraph stage2;                   // (attn1_ps, img_2x, mid_warp, t) -> stage2_out
    std::array<std::vector<uint16_t>, 4> a1RpbScaled;
    std::array<std::vector<uint16_t>, 4> a2RpbScaled;
};

struct HighNativeDmlPlan {
    // Batch=1 endpoint stem on REAL H4*W4 tokens (zero padTok/Gather):
    //   img_single [1,3,H,W] -> (xn1_0 [1,1,H4*W4,256], qkv_0 [1,1,H4*W4,768]).
    DmlCompiledGraph endpointStem;
    // 8 transformer blocks split around HLSL NHWC DWConv3x3+FastGELU (VfgAmdHighDwGelu):
    //   blockA[b]: (xn1_in, app_real, mot_real) -> (mot_out, xmid_out, mlp_in)
    //   blockB[b]: (xmid_in, mlp_out [, mot0..3 on bi==3]) -> next (xn1_out, qkv_out) / ps outputs
    std::array<DmlCompiledGraph, 8> blockA;
    std::array<DmlCompiledGraph, 8> blockB;
    // Flow heads (direct multi-scale output without full-res DML Resample+Add):
    //   flowB0: (img0 [1,3,H,W], img1 [1,3,H,W], b5_mot_ps, b5_app_ps, t) -> b0_out [1,12,h4,w4]
    //   flowB1: (b4_mot_ps, b4_app_ps, b1_extra, t) -> b1_out [1,12,h2,w2]
    DmlCompiledGraph flowB0;
    DmlCompiledGraph flowB1;

    // Geometry metadata for compact zero-pad WindowCrossAttn
    uint32_t b4NW = 0, b4Hp = 0, b4Wp = 0, b4PadL = 0, b4PadT = 0, b4NWx = 0;
    uint32_t b5NW = 0, b5Hp = 0, b5Wp = 0, b5PadL = 0, b5PadT = 0, b5NWx = 0;

    std::array<std::vector<uint32_t>, 2> b4MaskBits;
    std::array<std::vector<uint32_t>, 2> b5MaskBits;
    std::array<std::vector<uint16_t>, 4> b4CorFp16;
    std::array<std::vector<uint16_t>, 4> b5CorFp16;
    std::array<std::vector<uint16_t>, 4> b4QkvPadFp16; // [768] precomputed QKV(LN1.bias)
    std::array<std::vector<uint16_t>, 4> b5QkvPadFp16; // [1536]
    std::array<std::vector<uint16_t>, 4> b4DwWbFp16;   // [10 * 1024] packed [9,C4] weights + [C4] bias
    std::array<std::vector<uint16_t>, 4> b5DwWbFp16;   // [10 * 2048]
};

bool supportsNativeDmlFeatureLevel63(IDMLDevice* dmlDevice);

bool buildFgxMediumNativeDml(IDMLDevice* dmlDevice,
                             const std::unordered_map<std::string, FgxTensor>& weights,
                             uint32_t padH, uint32_t padW,
                             MediumNativeDmlPlan& outPlan,
                             std::string& error);

bool buildFgxHighNativeDml(IDMLDevice* dmlDevice,
                           const std::unordered_map<std::string, FgxTensor>& weights,
                           uint32_t padH, uint32_t padW,
                           HighNativeDmlPlan& outPlan,
                           std::string& error);

} // namespace veyra::pipeline::amd_vfg_detail

#endif // VEYRA_HAS_VFG_AMD_DML
