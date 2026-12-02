#pragma once
#include "veyra/beauty/FaceTracker.h"
#include "veyra/pipeline/GpuPassUtils.h"

#include <d3d12.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace veyra::gfx { class CommandSlotRing; }

namespace veyra::beauty {

// Locates hyperswap_1b_256.onnx (or 1a/1c) and arcface_w600k_r50.onnx in
// runtime/models, runtime_local/models, or executable-adjacent models/.
std::filesystem::path locateFaceSwapModel();
std::filesystem::path locateSwapEmbedModel();

// Zero-copy D3D12 + ONNX Runtime DirectML targeted real-time Face Swap pass.
// Only faces matching targetWeight > 0.001 (or detected faces when !targetOnly)
// run HyperSwap inference and inverse-warp blending; untouched pixels remain bit-identical.
class FaceSwapPass {
public:
    static constexpr uint32_t kCropSize = 256;
    static constexpr uint32_t kEmbedDim = 512;

    using SubmitFn = std::function<bool(uint32_t slot)>;

    FaceSwapPass();
    ~FaceSwapPass();
    FaceSwapPass(const FaceSwapPass&) = delete;
    FaceSwapPass& operator=(const FaceSwapPass&) = delete;

    bool initialize(ID3D12Device* device, ID3D12CommandQueue* queue, uint32_t ringSlots,
                    const std::filesystem::path& explicitSwapModel,
                    const std::filesystem::path& explicitEmbedModel,
                    const std::filesystem::path& explicitYunetModel,
                    std::string& error);
    void shutdown();

    bool ready() const;
    bool hasSourceEmbedding() const;
    const std::string& modelDescription() const;
    const std::filesystem::path& sourceImagePath() const;
    const std::string& sourceError() const;

    // Extracts and caches the 512-D ArcFace source embedding when path/mtime changes.
    bool syncSourceImage(const std::filesystem::path& path, std::string& error);

    struct ExecuteRequest {
        ID3D12Resource* input = nullptr;     // source picture (NON_PIXEL_SHADER_RESOURCE)
        ID3D12Resource* output = nullptr;    // destination texture (populated cleanly by pass)
        ID3D12Resource* scratch = nullptr;   // optional scratch for multi-face chaining
        ID3D12Resource* faces = nullptr;     // FaceTracker::faces()
        ID3D12Resource* shapes = nullptr;    // FaceTracker::shapes()
        uint32_t width = 0, height = 0;
        bool hdrWorking = false;
        float swapStrength = 0.85f;
        float colorMatch = 0.80f;
        float minConfidence = 0.60f;
        bool targetOnly = false;
        std::array<float, 8> targetWeights{};
        std::array<BeautyFaceData, 9> latestFaces{};
        bool hasLatestFaces = false;
    };

    // Executes GPU crop -> ORT-DML RunWithBinding -> color stats -> inverse-warp blend.
    // Updates `list` and `slot` when ORT-DML inference splits the command list.
    // Returns false only on hard GPU/DML failure; sets `outSwapped` when any face was swapped.
    bool execute(ID3D12GraphicsCommandList*& list, pipeline::StateTracker& tracker,
                 gfx::CommandSlotRing& ring, const SubmitFn& submit, uint32_t& slot,
                 const ExecuteRequest& req, bool& outSwapped);

    std::wstring statusNotice(bool swapActive) const;
    double lastInferenceMs() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace veyra::beauty
