// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#ifdef VEYRA_HAS_VFG_AMD_DML
#include "VfgEma32OnnxBuilder.h"
#include <DirectML.h>
#include <wrl/client.h>

namespace veyra::pipeline::amd_vfg_detail {
enum class MediumGraph {
    Stem, FirstTransition, FirstTransitionFromResidual, LastTransition, CoarseHead, FineHead,
    HighEndpointStem
};
struct MediumCompiledGraph {
    Microsoft::WRL::ComPtr<IDMLCompiledOperator> op;
    // Runtime activations precede these immutable parameters in the binding table.
    // The caller uploads each parameter while the source weight map is alive.
    std::vector<const std::vector<uint16_t>*> parameters;
};
bool supportsMediumGraphOperators(IDMLDevice* device);
MediumCompiledGraph compileMediumGraph(IDMLDevice* device, MediumGraph kind, uint32_t paddedHeight, uint32_t paddedWidth,
                                      const std::unordered_map<std::string, FgxTensor>& weights, bool emitQkv = true);
}
#endif
