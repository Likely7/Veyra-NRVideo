#pragma once
#include "veyra/engine/BeautySettings.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include <filesystem>
#include <string>
namespace veyra::beauty {
inline std::filesystem::path locateFaceModel() { return {}; }
class FaceTracker {
public:
    struct Frame {
        ID3D12Resource* source = nullptr;
        uint32_t width = 0, height = 0;
        bool hdr = false;
        uint32_t slot = 0;
        uint64_t frameId = 0;
        double ptsMs = 0.0;
        bool reset = false;
        bool still = false;
    };
    bool initialize(ID3D12Device*, const std::filesystem::path&, uint32_t, std::string& error) { error = "beauty removed"; return false; }
    void shutdown() {}
    bool ready() const { return false; }
    void configure(const engine::BeautyDetection&, float) {}
    bool record(ID3D12GraphicsCommandList*, pipeline::StateTracker&, const Frame&) { return false; }
    ID3D12Resource* faces() const { return nullptr; }
    ID3D12Resource* shapes() const { return nullptr; }
    bool meshReady() const { return false; }
    const std::string& meshDescription() const { static const std::string empty; return empty; }
    void collect(uint32_t) {}
    uint32_t faceCount() const { return 0; }
    uint32_t rawCandidates() const { return 0; }
    uint64_t detections() const { return 0; }
    bool detectedThisFrame() const { return false; }
    const std::string& description() const { static const std::string empty; return empty; }
    static constexpr uint32_t kFaceEntries = 9;
    static constexpr uint64_t kShapeBytes = 8192;
};
}
