// SPDX-License-Identifier: GPL-3.0-only
// Host adapter for lmxxf's MIT C ABI; third_party/lmxxf/ records the pinned source.
#pragma once
#include <d3d12.h>
#include <wrl/client.h>
#include <filesystem>
#include <cstdint>
#include <memory>
#include <string>
#include "../../../third_party/lmxxf/LmxxfNrApi.h"
#include "veyra/pipeline/AmdNrBackend.h"

namespace veyra::pipeline {
class LmxxfNrBackend : public AmdNrBackend {
public:
    ~LmxxfNrBackend() { close(); }
    LmxxfNrBackend() = default;
    LmxxfNrBackend(const LmxxfNrBackend&) = delete;
    LmxxfNrBackend& operator=(const LmxxfNrBackend&) = delete;
    bool open(const std::filesystem::path& directory, ID3D12Device*, ID3D12CommandQueue*, uint32_t vendor, bool performance = true);
    void close() noexcept;
    bool ready() const { return context_ != nullptr; }
    // No unretired job: the session can be parked or destroyed cleanly.
    // A session whose runtime reported FAILED/UNAVAILABLE (it poisons itself on any
    // internal exception) or whose job could not be cancelled is never parked again.
    bool idle() const { return ready() && job_.handle == nullptr && !faulted_; }
    bool faulted() const { return faulted_; }
    bool admits(uint32_t width, uint32_t height) const;
    void setMotion(ID3D12Resource* motion, uint32_t width, uint32_t height) override;
    bool recordInputs(ID3D12GraphicsCommandList*, ID3D12Resource* color, uint64_t frame, bool reset, float intensity = 1);
    bool enqueue(); // immediately after the producer submission, on the session queue
    bool recordOutputs(ID3D12GraphicsCommandList*, ID3D12Resource* destination);
    bool retireSubmitted(); // after the list containing RecordOutputs was submitted
    const std::string& error() const { return error_; }

    // one idle session survives graph rebuilds. Opening lmxxf costs ~0.45 s
    // (module + Create) and its first frame ~1.7 s (HIP bridge + warm-up) on an RX 9070 XT,
    // which blacked out capture for ~2.2 s on every settings change that rebuilt the graph.
    // Render-thread code only; the slot is mutex-guarded because graph preparation can run
    // on a worker. The parked session keeps the device and queue referenced, so callers
    // must releaseParked() before the device is shut down.
    struct ParkKey {
        ID3D12Device* device = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        std::filesystem::path directory;
        bool performance = true;
        bool operator==(const ParkKey&) const = default;
    };
    ParkKey parkKey() const { return {device_.Get(), queue_, directory_, performance_}; }
    // Takes ownership when idle (a leftover job from a failed frame is abandoned first);
    // anything else is closed normally. Returns true if parked.
    static bool park(std::unique_ptr<LmxxfNrBackend> backend);
    // The parked session for exactly this key, else null (a mismatching one is closed).
    static std::unique_ptr<LmxxfNrBackend> takeParked(const ParkKey& key);
    static void releaseParked(const char* reason);
private:
    bool result(int32_t code, const char* operation);
    // drops a job a failed frame left behind (prepared, inputs recorded,
    // enqueued or outputs recorded but never retired). Drains the session queue first,
    // because the producer list or the HIP work may already be on the GPU, then cancels
    // it and forces a history reset on the next frame. Returns false when the runtime
    // could not confirm either step; the session is then unusable.
    bool abandonJob(const char* why) noexcept;
    bool historyDirty_ = false;
    bool faulted_ = false;
    HMODULE module_ = nullptr;
    LmxxfNrApi api_{};
    LmxxfNrCapabilities caps_{};
    LmxxfNrJob job_{};
    void* context_ = nullptr;
    ID3D12CommandQueue* queue_ = nullptr; // graph owns it and outlives the adapter
    uint64_t session_ = 0;
    bool enqueued_ = false, outputsRecorded_ = false, diagnosticsLogged_ = false;
    // Fast History (DLSS5_TEMPORAL_MODE=1) and its optional motion.
    int temporalMode_ = 0;
    ID3D12Resource* motion_ = nullptr;
    float motionScaleX_ = 0, motionScaleY_ = 0;
    bool motionAbi_ = true;      // false once the runtime rejected the motion fields
    int motionLogState_ = -1, motionLogCount_ = 0; // log each static/host-flow change, bounded
    // Park key and lifetime pins. The runtime remembers the last colour and motion
    // texture by raw pointer and only rebinds when the pointer changes; holding them
    // keeps a recycled allocation from ever reaching it under an old address.
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queueRef_;
    Microsoft::WRL::ComPtr<ID3D12Resource> lastColor_, lastMotion_;
    std::filesystem::path directory_;
    bool performance_ = true;
    std::string error_;
};
}
