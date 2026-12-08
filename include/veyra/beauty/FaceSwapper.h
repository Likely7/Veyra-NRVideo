#pragma once
#include <d3d12.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace veyra::beauty {

// The shipped GAN swapper model (InsightFace inswapper_128; the fp32 file is
// preferred - the fp16 conversion was observed to produce corrupted output
// with the shipped runtime). Identity conditioned on a buffalo_l embedding
// projected through the model's embedded embedding map. Optional and never
// part of the source tree: searched in runtime/models, runtime_local/models
// and models/ next to the executable. Empty when absent (the warp path
// stays active).
std::filesystem::path locateFaceSwapperModel();

// FaceSwapper: inswapper inference over the shipped onnxruntime.dll (loaded
// dynamically like the identity scorer; DirectML EP preferred, CPU EP as
// fallback). Runs on its own worker thread: submit() queues one 128x128
// template-aligned RGB crop plus the source identity embedding without
// blocking; poll() returns the newest completed RGBA result.
class FaceSwapper {
public:
    FaceSwapper();
    ~FaceSwapper();
    FaceSwapper(const FaceSwapper&) = delete;
    FaceSwapper& operator=(const FaceSwapper&) = delete;

    // Loads the DLL and the model; `device` creates the DirectML device when
    // available. Thread starts on the first submit() after a successful ensure.
    bool ensure(ID3D12Device* device);
    bool ready() const;
    bool usingDml() const;
    const std::string& error() const;
    void shutdown();

    // Non-blocking: false when busy (a job is still running) or not ready.
    bool submit(const std::array<uint8_t, 128 * 128 * 3>& rgb, const std::array<float, 512>& embedding, uint64_t seq);
    // Newest completed result since the last poll; false when none.
    bool poll(std::array<uint8_t, 128 * 128 * 4>& rgba, uint64_t& seq);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace veyra::beauty
