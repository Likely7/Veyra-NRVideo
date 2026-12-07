// SPDX-License-Identifier: GPL-3.0-only
// Read-only FGXEMA32 weight reader and in-memory FP16 ONNX builder for
// AMD VFG DirectML (AMD-only 0x1002; never used on NVIDIA GPUs).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace veyra::pipeline::amd_vfg_detail {

struct FgxTensor {
    std::vector<int64_t> dims;
    std::vector<uint16_t> fp16; // IEEE-754 half precision
};

struct FgxFlowGeometry {
    uint32_t srcW = 0, srcH = 0;
    uint32_t flowW = 0, flowH = 0;
    uint32_t padW = 0, padH = 0;
    uint32_t padL = 0, padR = 0, padT = 0, padB = 0;
};

FgxFlowGeometry computeFgxFlowGeometry(uint32_t srcW, uint32_t srcH, uint32_t targetShort);

// Reads the FGXEMA32 FP16 weight table in read-only mode directly from an
// untouched nvVFXVideoFrameGeneration.dll (never modifies the DLL on disk or
// in memory), skipping pre-packed CUTLASS duplicates (.__fgx_*) and unused
// unet.* tensors.
bool loadFgxEma32Weights(const std::wstring& dllOrContainerPath,
                         std::unordered_map<std::string, FgxTensor>& outWeights,
                         std::string& error);

// Pure-FP16 split flow head (no GridSample / no FP32 Cast) for 100% fused
// DirectML execution on AMD GPUs, paired with HLSL VfgAmdFlowMidWarp.hlsl.
bool buildFgxEma32FlowB0Onnx(const std::unordered_map<std::string, FgxTensor>& weights,
                             uint32_t padH, uint32_t padW,
                             std::vector<uint8_t>& outBytes,
                             std::string& error);

bool buildFgxEma32FlowB1Onnx(const std::unordered_map<std::string, FgxTensor>& weights,
                             uint32_t padH, uint32_t padW,
                             std::vector<uint8_t>& outBytes,
                             std::string& error);

// Hybrid backbone split into 9 pure-FP16 DirectML segments separated at the
// 8 7x7 window cross-attentions (executed by Flash-LDS HLSL VfgAmdWindowCrossAttn).
struct FgxWindowLayout {
    bool imageOrder = false;
    int64_t outputTokens = 0;
    int64_t qkvTokens = 0;
    std::vector<int64_t> qkvShape;
};

enum class FgxHighBlockMode { WindowOrder, ImageOrder, FusedDepthwise };

struct FgxDepthwisePlan {
    std::vector<uint8_t> prefixOnnx;
    // Nine spatial taps and the bias, contiguous in the channel dimension.
    std::vector<uint16_t> coefficients;
};

struct FgxHybridBackbonePlan {
    FgxWindowLayout b4Layout, b5Layout;
    std::array<FgxDepthwisePlan, 8> depthwise;
    std::vector<uint8_t> singleFrameStem;
    std::array<std::vector<uint8_t>, 9> segOnnx;
    uint32_t b4NW = 0, b5NW = 0;
    std::array<std::vector<uint32_t>, 2> b4MaskBits; // [0]=shift0, [1]=shift3; nW * 49 * 2 uint32
    std::array<std::vector<uint32_t>, 2> b5MaskBits;
    std::array<std::vector<uint16_t>, 4> b4CorFp16;  // [bi=0..3]; nW * 49 * 64 FP16
    std::array<std::vector<uint16_t>, 4> b5CorFp16;  // [bi=0..3]; nW * 49 * 128 FP16
};

bool buildFgxEma32HybridBackbone(const std::unordered_map<std::string, FgxTensor>& weights,
                                 uint32_t padH, uint32_t padW,
                                 FgxHybridBackbonePlan& outPlan,
                                 std::string& error, bool cacheFrameStem = false,
                                 FgxHighBlockMode blockMode = FgxHighBlockMode::WindowOrder,
                                 bool bindMotionToStage = false);

} // namespace veyra::pipeline::amd_vfg_detail
