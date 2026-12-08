// SPDX-License-Identifier: GPL-3.0-only
// Read-only FGX_Medium weight reader and in-memory FP16 ONNX builder for
// unified VFG DirectML + HLSL ("性能优化版").
// Never modifies nvVFXVideoFrameGeneration.dll on disk or in memory; verifies
// the FGX_Medium weight blob SHA-256 before loading any tensor.
#pragma once

#include "VfgEma32OnnxBuilder.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace veyra::pipeline::amd_vfg_detail {

// Computes FGX_Medium flow and padded geometry matching NVIDIA's Medium model:
// align4 flow dimensions (landscape short-edge or portrait short-edge scaled to
// flowResolution in {540, 720, 864, 1080}) and align16 padded dimensions.
FgxFlowGeometry computeFgxMediumGeometry(uint32_t srcW, uint32_t srcH, uint32_t flowResolution);

// Reads all 138 FGX_Medium FP16 tensors in read-only mode directly from an
// untouched nvVFXVideoFrameGeneration.dll after verifying the weight blob's
// SHA-256 digest.
bool loadFgxMediumWeights(const std::wstring& dllOrDirPath,
                          std::unordered_map<std::string, FgxTensor>& outWeights,
                          std::string& error);

// Hybrid DirectML + HLSL Flash-LDS backbone plan for FGX_Medium (97.38% of params).
// Offloads the 8 shifted 8x8 window self-attention passes (and optionally the 8 exact
// SASS polynomial GELU activations) to dedicated Flash-LDS HLSL compute shaders.
struct FgxMediumHybridBackbonePlan {
    bool hlslGelu = false;
    // 9 ONNX segments when hlslGelu == false (split at the 8 WindowAttn passes),
    // or 17 ONNX segments when hlslGelu == true (also split at the 8 in-place GELU passes).
    std::vector<std::vector<uint8_t>> segOnnx;
    // Relative position biases pre-scaled by 0.5 * sqrt(32) for VfgAmdMedWindowAttn.hlsl.
    std::array<std::vector<uint16_t>, 4> a1RpbScaled; // [4, 64, 64] FP16 each
    std::array<std::vector<uint16_t>, 4> a2RpbScaled; // [8, 64, 64] FP16 each
};

// Prepare the same window biases for the native DirectML and hybrid ORT graphs.
bool prepareFgxMediumAttentionBiases(const std::unordered_map<std::string, FgxTensor>& weights,
                                    FgxMediumHybridBackbonePlan& plan, std::string& error);

// Builds the hybrid DirectML + HLSL Flash-LDS backbone segments for FGX_Medium.
bool buildFgxMediumHybridBackbone(const std::unordered_map<std::string, FgxTensor>& weights,
                                  uint32_t padH, uint32_t padW,
                                  bool hlslGelu,
                                  FgxMediumHybridBackbonePlan& outPlan,
                                  std::string& error);

// Builds the single t-independent pure-FP16 DirectML backbone graph (97.38% of
// FGX_Medium parameters: L0..L16 + 4x attn1 + 4x attn2 + PS2xPS2 outputs).
// Inputs:  img_1x   [1, 6, padH, padW] FP16
// Outputs: attn1_ps [1, 8, padH/2, padW/2] FP16
//          attn2_ps [1, 16, padH/4, padW/4] FP16
bool buildFgxMediumBackboneOnnx(const std::unordered_map<std::string, FgxTensor>& weights,
                                uint32_t padH, uint32_t padW,
                                std::vector<uint8_t>& outBytes,
                                std::string& error);

// Builds the t-dependent Stage 1 decoder graph (L17..L19 @ 1/4 res).
// Inputs:  attn2_ps [1, 16, padH/4, padW/4] FP16
//          img_4x   [1, 6,  padH/4, padW/4] FP16
//          timestep [1, 1,  1,      1]      FP16
// Outputs: stage1_out [1, 12, padH/4, padW/4] FP16
bool buildFgxMediumStage1Onnx(const std::unordered_map<std::string, FgxTensor>& weights,
                              uint32_t padH, uint32_t padW,
                              std::vector<uint8_t>& outBytes,
                              std::string& error);

// Builds the t-dependent Stage 2 decoder graph (L20..L22 @ 1/2 res).
// Inputs:  attn1_ps [1, 8,  padH/2, padW/2] FP16
//          img_2x   [1, 6,  padH/2, padW/2] FP16
//          mid_warp [1, 24, padH/2, padW/2] FP16 (from VfgAmdMedMidWarp.hlsl)
//          timestep [1, 1,  1,      1]      FP16
// Outputs: stage2_out [1, 12, padH/2, padW/2] FP16
bool buildFgxMediumStage2Onnx(const std::unordered_map<std::string, FgxTensor>& weights,
                              uint32_t padH, uint32_t padW,
                              std::vector<uint8_t>& outBytes,
                              std::string& error);

} // namespace veyra::pipeline::amd_vfg_detail
