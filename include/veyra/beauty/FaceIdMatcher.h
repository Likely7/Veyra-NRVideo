#pragma once
#include "veyra/beauty/BeautyFaceIdStore.h"
#include "veyra/beauty/FaceTracker.h"
#include "veyra/pipeline/GpuPassUtils.h"

#include <d3d12.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace veyra::gfx { class CommandSlotRing; }

namespace veyra::beauty {

// Locates w600k_mbf.onnx (512-D primary) or face_recognition_sface_2021dec.onnx (128-D fallback)
// in runtime/models, runtime_local/models, or executable-adjacent models/.
std::filesystem::path locateFaceIdModel();

// GPU zero-copy Face ID matcher built on ONNX Runtime DirectML + BeautyFaceIdCrop.dxil.
// Video playback uses 1-slot asynchronous readback on CommandSlotRing with zero CPU waits
// and sticky Track ID caching (verifies only new tracks or every 8 frames, <=1 face/frame).
class FaceIdMatcher {
public:
    struct FrameSchedule {
        ID3D12Resource* source = nullptr; // linear RGBA16F / RGBA32F source picture
        uint32_t width = 0, height = 0;
        bool hdr = false;
        uint32_t slot = 0;                // ring slot of `list`
        ID3D12Resource* faces = nullptr;  // FaceTracker::faces()
        ID3D12Resource* shapes = nullptr; // FaceTracker::shapes()
        uint32_t faceSlot = 0;            // 0 .. 7
        uint32_t trackId = 0;             // BeautyFace.meta.x
    };

    struct TrackDebug {
        bool verified = false;
        bool matched = false;
        float posSim = 0.0f;
        float negSim = -1.0f;
        float weight = 0.0f;
    };

    static constexpr uint32_t kCropSize = 112;
    static constexpr uint32_t kMaxEmbedDim = 512;
    static constexpr uint32_t kReverifyIntervalFrames = 8;
    static constexpr float kFadeInMs = 35.0f;   // snappy lock-in on camera cuts
    static constexpr float kFadeOutMs = 100.0f; // smooth fade-out on unlock
    static constexpr float kFadeRampMs = kFadeOutMs;

    FaceIdMatcher();
    ~FaceIdMatcher();
    FaceIdMatcher(const FaceIdMatcher&) = delete;
    FaceIdMatcher& operator=(const FaceIdMatcher&) = delete;

    bool initialize(ID3D12Device* device, ID3D12CommandQueue* queue, uint32_t ringSlots,
                    const std::filesystem::path& explicitModel,
                    const std::filesystem::path& yunetModel,
                    std::string& error);
    void shutdown();

    bool ready() const;
    uint32_t embeddingDim() const;
    const std::string& modelDescription() const;

    // Reloads positive / exclusion folders cleanly if directories changed.
    bool syncGallery(const FaceIdReferenceConfig& config, std::string& error);
    size_t positiveCount() const;
    size_t excludeCount() const;
    const FaceIdReferenceConfig& galleryConfig() const;

    // Synchronous crop + ORT DML inference + readback for still images, enrollment, and tests.
    bool inferImmediate(const FrameSchedule& req, ID3D12GraphicsCommandList* list,
                        pipeline::StateTracker& tracker, gfx::CommandSlotRing& ring,
                        uint32_t& slot, std::vector<float>& embedding);

    // Asynchronous per-frame video helpers (zero CPU wait):
    void collect(uint32_t slot);
    int chooseSlotToVerify(const std::array<BeautyFaceData, 9>& latestFaces,
                           float minConfidence, uint32_t frameCounter);
    bool recordCrop(ID3D12GraphicsCommandList* list, pipeline::StateTracker& tracker, const FrameSchedule& req);
    bool runInference();
    bool recordReadback(ID3D12GraphicsCommandList* list, uint32_t slot, uint32_t trackId, uint32_t frameCounter);

    // Synchronous still-frame resolution: flushes and verifies all visible faces in one frame.
    // Re-acquires an open command list in `list` / `slot` when GPU submission occurred.
    bool resolveStillFrame(ID3D12GraphicsCommandList*& list, pipeline::StateTracker& tracker,
                           gfx::CommandSlotRing& ring, uint32_t& slot,
                           FaceTracker& faceTracker, ID3D12Resource* source,
                           uint32_t width, uint32_t height, bool hdr, float minConfidence);

    void resetTracks();

    // Steps target weights (0..1 per face slot) smoothly over dtMs. Non-matching tracks remain 0.
    std::array<float, 8> stepWeights(const std::array<BeautyFaceData, 9>& latestFaces,
                                     float minConfidence, float threshold, float excludeMargin,
                                     float dtMs, bool instant);

    TrackDebug inspectTrack(uint32_t trackId) const;
    std::wstring statusNotice(bool targetOnlyActive) const;

    // Utility: L2-normalized cosine similarity of two vectors.
    static float cosineSimilarity(const std::vector<float>& a, const std::vector<float>& b);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace veyra::beauty
