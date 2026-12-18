#pragma once
#include "veyra/engine/BlackScreenStandby.h"
#include "veyra/pipeline/FramePacket.h"
#include <memory>
#include <optional>

struct AVFrame;

namespace veyra::gfx {
class D3D12DeviceContext;
class CommandSlotRing;
}

namespace veyra::engine {

// Inspects a CPU-accessible AVFrame (or CaptureUploadFrame's cached 64x36 proxy,
// never touching write-combined upload memory). Returns {known=false} for
// hardware-decoded surfaces so the caller can use BlackScreenProbe on the GPU.
BlackScreenSample sampleAvFrameBlack(const AVFrame* frame,
                                     const pipeline::ColorDescription& color,
                                     uint32_t packedInput = 0);

// Asynchronous, non-blocking 16-byte GPU stats probe for hardware surfaces
// (D3D12VA, D3D11VA, WGC screen capture). Lazily allocated only when enabled
// and a hardware frame is sampled; zero cost when disabled.
class BlackScreenProbe {
public:
    BlackScreenProbe();
    ~BlackScreenProbe();
    BlackScreenProbe(const BlackScreenProbe&) = delete;
    BlackScreenProbe& operator=(const BlackScreenProbe&) = delete;

    bool pending() const;
    bool submit(gfx::D3D12DeviceContext& ctx,
                gfx::CommandSlotRing& ring,
                const AVFrame* frame,
                const pipeline::ColorDescription& color,
                const pipeline::HardwareSurfaceInput* hwSurface);
    std::optional<BlackScreenSample> poll();
    void shutdown(gfx::CommandSlotRing* ring = nullptr);

private:
    struct State;
    std::unique_ptr<State> p_;
};

} // namespace veyra::engine
