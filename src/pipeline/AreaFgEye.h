#pragma once

// What the area frame generation measures of every picture on the graphics card:
// small pictures, the network's answer (which rhythm every point is drawn on) and
// how well changes are explained by movement. The results are read back a picture
// or more later; nothing waits for the graphics card.
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "AreaFgGpu.h"

namespace veyra::pipeline {

struct AreaFgMeasured {
    int64_t picture = -1;                 // number n since the last reset
    std::vector<uint8_t> gray;            // 480x270, picture n
    std::vector<uint8_t> rgb;             // 240x135x4, picture n
    std::vector<uint8_t> search;          // 480x270x4, change n-1 -> n: left over % (brightness, all), change x 4 (same)
    std::array<std::vector<float>, 3> gone;    // 240x135x2, change n-g -> n (g = 1, 2, 3): left over, change
    std::vector<uint8_t> answer;          // 960x540, interval n-3 -> n-2
    std::array<std::array<float, 4>, 40> moves{};   // the same interval, 8x5 regions: down, right, share left, points
};

class AreaFgEye {
public:
    static constexpr unsigned kW = 960, kH = 540, kAhead = 3;     // the network looks 3 pictures ahead
    bool create(AreaFgGpu& gpu, const std::filesystem::path& weights);
    // Records everything for the next picture. `first` starts over. Needs begin() of the gpu helper before.
    bool measure(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, unsigned w, unsigned h, bool hdr, bool first);
    void submitted(uint64_t fenceValue);
    // The oldest measurement not taken yet, once the graphics card is done with it.
    uint64_t pendingFence() const { return taken_ < next_ ? fences_[size_t(taken_ % kReadbacks)] : 0; }
    bool take(AreaFgMeasured& out);
    int64_t pictures() const { return next_; }
    // Picture n (one of the last kRing) at 480x270: brightness and colour, video range.
    ID3D12Resource* colour(int64_t n) const { return colour_[size_t((n < 0 ? 0 : n) % kRing)].Get(); }

    // The network alone: kLayers convolutions, see shaders/AreaFgConv.hlsli.
    ID3D12Resource* answer() const { return answer_.Get(); }
    static constexpr unsigned kReadbacks = 6;

private:
    struct Layer { uint32_t kind, a, b, out, relu, floats; uint64_t at; };
    bool loadWeights(const std::filesystem::path& path);
    bool network(ID3D12GraphicsCommandList* list, int64_t centre, bool first);
    ID3D12Resource* luma(int64_t n) const { return luma_[size_t((n < 0 ? 0 : n) % kRing)].Get(); }
    ID3D12Resource* tiny(int64_t n) const { return tiny_[size_t((n < 0 ? 0 : n) % kRing)].Get(); }

    static constexpr unsigned kRing = 12, kLevels = 6;
    AreaFgGpu* gpu_ = nullptr;
    std::vector<Layer> layers_;
    ComPtr<ID3D12Resource> weights_, upload_;
    bool uploaded_ = false;
    std::array<ComPtr<ID3D12Resource>, kRing> luma_, colour_, tiny_;
    ComPtr<ID3D12Resource> gray_, input_, answer_, mask_, moveErrors_, moves_, search_;
    std::array<ComPtr<ID3D12Resource>, 3> far_;
    std::array<ComPtr<ID3D12Resource>, kLevels> down_, up_, work_;     // tensors per size
    std::array<ComPtr<ID3D12Resource>, 2> shares_;                     // answers of this and the last picture
    ComPtr<ID3D12Resource> values_, average_, averageBefore_, swap_;
    std::array<ComPtr<ID3D12Resource>, kReadbacks> readback_;
    std::array<uint64_t, kReadbacks> fences_{};
    ComPtr<ID3D12PipelineState> shrink_, netInput_, conv_[3], answers_[4], searchNear_, searchFar_, moveMask_, moveSearch_, movePick_;
    std::atomic<int64_t> next_ = 0, taken_ = 0;                        // recorded, read back (another thread)
    int recorded_ = -1;
};

} // namespace veyra::pipeline
