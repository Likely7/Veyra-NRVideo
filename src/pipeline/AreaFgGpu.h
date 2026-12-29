#pragma once

// Small D3D12 helpers of the area frame generation (AreaFg*.cpp): one root
// signature for all its shaders, one descriptor heap with one cached table per
// set of textures, and what fills in pictures between two: DLSS or VFG.
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "veyra/ngx/DlssFgBackend.h"
#include "veyra/pipeline/GpuPassUtils.h"

namespace veyra::ngx { class NgxCoreHost; }

namespace veyra::pipeline {

class VfgAmdDmlBackend;

// The list that is recorded.
struct AreaFgList {
    // For work that goes to the queue by itself: submits what was recorded, does it and opens another list.
    using Apart = std::function<ID3D12GraphicsCommandList*(const std::function<bool()>& work)>;
    ID3D12GraphicsCommandList* now = nullptr;
    Apart apart;
    std::function<void()> pause;                // between two parts of such work others may submit theirs
    bool run(const std::function<bool()>& work) { now = apart ? apart(work) : nullptr; return now != nullptr; }
    operator ID3D12GraphicsCommandList*() const { return now; }
    ID3D12GraphicsCommandList* operator->() const { return now; }
};

// Root signature: 16 constants (b0), one constant buffer (b1), textures (t0-t11),
// writable textures (u0-u5), point and linear clamp samplers (s0, s1).
class AreaFgGpu {
public:
    using Textures = std::initializer_list<ID3D12Resource*>;
    static constexpr UINT kSrvs = 12, kUavs = 6, kConstants = 16;

    bool create(ID3D12Device* device);
    ID3D12Device* device() const { return device_; }
    ComPtr<ID3D12PipelineState> pipeline(const char* shader);
    ComPtr<ID3D12Resource> texture(UINT w, UINT h, DXGI_FORMAT format, UINT slices = 0);   // slices 0: a plain 2D texture
    ComPtr<ID3D12Resource> buffer(uint64_t bytes, D3D12_HEAP_TYPE heap, bool uav = false);

    struct Dispatch {
        ID3D12PipelineState* pipeline = nullptr;
        Textures read, write;
        const void* constants = nullptr;
        UINT constantCount = 0;
        D3D12_GPU_VIRTUAL_ADDRESS cbv = 0;
        UINT x = 1, y = 1, z = 1;
    };
    // Barriers before (the textures it reads and writes), then the dispatch.
    bool dispatch(ID3D12GraphicsCommandList* list, const Dispatch& d, bool barriers = true);
    void begin(ID3D12GraphicsCommandList* list);   // heap + root signature, again after another library used the list
    StateTracker& states() { return states_; }

private:
    uint64_t table(const std::vector<ID3D12Resource*>& views, bool uav);
    ID3D12Device* device_ = nullptr;
    ComPtr<ID3D12RootSignature> root_;
    ComPtr<ID3D12DescriptorHeap> heap_;
    DescriptorStager stager_;
    UINT increment_ = 0, used_ = 0;
    std::map<std::vector<ID3D12Resource*>, uint64_t> srvTables_, uavTables_;
    std::set<ID3D12Resource*> arrays_;
    StateTracker states_;
};

// Fills in pictures between two that are handed to it.
class AreaFgLane {
public:
    virtual ~AreaFgLane() = default;
    // Picture number `index` of `count` evenly spaced ones between a and b; keys name the pictures.
    virtual bool between(AreaFgList& list, AreaFgGpu& gpu, ID3D12Resource* a, uint64_t keyA,
                         ID3D12Resource* b, uint64_t keyB, unsigned count, unsigned index, ID3D12Resource* out) = 0;
    uint64_t evaluations() const { return evaluations_; }
    uint64_t primings() const { return primings_; }
    // 2: on this pair, 1: goes on with it, 0: has to be switched.
    int fits(uint64_t keyA, uint64_t keyB) const { return first_ == keyA && last_ == keyB ? 2 : last_ == keyA ? 1 : 0; }
    uint64_t last() const { return last_; }

protected:
    uint64_t first_ = 0, last_ = 0, evaluations_ = 0, primings_ = 0;
};

// One DLSS frame generation instance. It only needs preparing when the first picture is not the one it
// saw last. At most five pictures between two.
class AreaFgDlss : public AreaFgLane {
public:
    struct Shared {
        ngx::NgxCoreHost* core = nullptr;
        ID3D12Resource* depth = nullptr;        // constant
        ID3D12Resource* motion = nullptr;       // zero: the runtime finds the motion itself
        ID3D12Resource* scratch = nullptr;      // priming result, never read
        UINT width = 0, height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        bool hdr = false;
    };
    ~AreaFgDlss() override;
    bool create(ID3D12GraphicsCommandList* list, const Shared& shared);
    bool between(AreaFgList& list, AreaFgGpu& gpu, ID3D12Resource* a, uint64_t keyA,
                 ID3D12Resource* b, uint64_t keyB, unsigned count, unsigned index, ID3D12Resource* out) override;

private:
    bool evaluate(ID3D12GraphicsCommandList* list, AreaFgGpu& gpu, ID3D12Resource* picture, bool reset,
                  unsigned count, unsigned index, ID3D12Resource* out);
    Shared shared_;
    ngx::DlssFgBackend fg_;
    NVSDK_NGX_Parameter* params_ = nullptr;
    uint64_t frame_ = 0;
    unsigned open_ = 0;                                         // places of a pair whose last one was not made yet
};

// NVIDIA VFG (the DirectML engine). Any time between two pictures; most of the work is done once for a pair.
class AreaFgVfg : public AreaFgLane {
public:
    explicit AreaFgVfg(VfgAmdDmlBackend& vfg) : vfg_(vfg) {}
    bool between(AreaFgList& list, AreaFgGpu& gpu, ID3D12Resource* a, uint64_t keyA,
                 ID3D12Resource* b, uint64_t keyB, unsigned count, unsigned index, ID3D12Resource* out) override;

private:
    VfgAmdDmlBackend& vfg_;
    unsigned parity_ = 0;                                       // its input that holds the second picture
};

} // namespace veyra::pipeline
