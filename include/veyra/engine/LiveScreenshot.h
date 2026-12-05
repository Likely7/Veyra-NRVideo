#pragma once
#include "veyra/engine/PresentCapture.h"
#include <optional>
#include <string>

namespace veyra::sink {
enum class HdrScreenshotMode {
    AutoSdr = 0,
    Both = 1,
    HdrOnly = 2,
};
}

namespace veyra::engine {

// Screenshot readback is gone. request() keeps the call site compiling and
// poll() never returns a saved file.
class LiveScreenshot final : public PresentCapture {
public:
    struct Result {
        std::wstring path;
        std::wstring secondaryPath;
        bool hdr = false;
        bool convertedToSdr = false;
        bool saved = false;
    };
    void request(std::wstring, veyra::sink::HdrScreenshotMode = veyra::sink::HdrScreenshotMode::AutoSdr, float = 1000.0f) {}
    bool active() const { return false; }
    bool needsFrame() const override { return false; }
    bool record(ID3D12GraphicsCommandList*, const Frame&) override { return false; }
    void submitted(ID3D12Fence*, uint64_t) override {}
    void discarded() override {}
    std::optional<Result> poll() { return std::nullopt; }
    std::optional<Result> finish() { return std::nullopt; }
};

}
