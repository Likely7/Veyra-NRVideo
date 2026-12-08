#pragma once
#include <d3d12.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace veyra::beauty {

// The shipped GAN swapper models (InsightFace inswapper_128, fp32 preferred -
// the fp16 conversion was observed to produce corrupted output with the
// shipped runtime; and UniFace uniface_256, conditioned on the source image
// instead of an embedding). Optional and never part of the source tree:
// searched in runtime/models, runtime_local/models and models/ next to the
// executable. Empty when absent (the warp path stays active).
std::filesystem::path locateFaceSwapperModel();

// Which conditioning the located model uses.
enum class FaceSwapperKind { Inswapper, Uniface };

// FaceSwapper: GAN swap inference over the shipped onnxruntime.dll (loaded
// dynamically like the identity scorer; DirectML EP preferred, CPU EP as
// fallback). Runs on its own worker thread: submit() queues one
// template-aligned RGB crop (128 for inswapper, 256 for UniFace) plus the
// conditioning (source embedding, or the aligned source frame for UniFace)
// without blocking; poll() returns the newest completed RGBA result.
class FaceSwapper {
public:
    static constexpr uint32_t kMaxCrop = 256;
    FaceSwapper();
    ~FaceSwapper();
    FaceSwapper(const FaceSwapper&) = delete;
    FaceSwapper& operator=(const FaceSwapper&) = delete;

    // Loads the DLL and the model; `device` creates the DirectML device when
    // available. Thread starts on the first submit() after a successful ensure.
    bool ensure(ID3D12Device* device);
    bool ready() const;
    bool usingDml() const;
    FaceSwapperKind kind() const;
    uint32_t cropSize() const;
    const std::string& error() const;
    void shutdown();

    // Non-blocking: false when busy (a job is still running) or not ready.
    // `rgb`/`sourceFrame` are packed RGB at cropSize() (only the leading
    // cropSize^2 pixels are read); `embedding` is used by inswapper,
    // `sourceFrame` by UniFace.
    bool submit(const std::array<uint8_t, kMaxCrop * kMaxCrop * 3>& rgb, const std::array<float, 512>& embedding,
                const std::array<uint8_t, kMaxCrop * kMaxCrop * 3>& sourceFrame, bool hasSourceFrame,
                const std::array<float, 3>& liveMean, const std::array<float, 3>& liveStd, bool hasLiveStats, uint64_t seq);
    // Newest completed result since the last poll; false when none.
    bool poll(std::array<uint8_t, kMaxCrop * kMaxCrop * 4>& rgba, uint64_t& seq);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace veyra::beauty
