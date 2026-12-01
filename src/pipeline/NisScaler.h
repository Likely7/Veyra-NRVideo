// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/pipeline/ResolutionPlan.h"
#include <array>
#include <vector>

namespace veyra::gfx { class CommandSlotRing; }

namespace veyra::pipeline {

class NisScaler {
public:
    static Extent inputExtent(Extent input, Extent output);

    bool initialize(ID3D12Device* device, gfx::CommandSlotRing& ring, Extent source, Extent output, bool hdr, float sharpness = 0.25f);
    bool setSharpness(float sharpness);
    void dispatch(ID3D12GraphicsCommandList* list, uint32_t slot, StateTracker& tracker,
                  ID3D12Resource* input, ID3D12Resource* output);

private:
    bool uploadCoefficients(gfx::CommandSlotRing& ring);

    ID3D12Device* device_ = nullptr;
    Extent source_, input_, output_;
    bool hdr_ = false;
    float sharpness_ = 0.25f;
    std::array<float, 28> constants_{};
    ComputePass scaler_, prepare_;
    DescriptorStager descriptors_;
    std::array<ComPtr<ID3D12Resource>, 2> coefficients_;
    ComPtr<ID3D12Resource> upload_, prepared_;
    struct SlotBindings {
        ID3D12Resource* prepareInput = nullptr;
        ID3D12Resource* scalerInput = nullptr;
        ID3D12Resource* scalerOutput = nullptr;
    };
    std::vector<SlotBindings> slotBindings_;
};

} // namespace veyra::pipeline
