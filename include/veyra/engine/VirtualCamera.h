#pragma once
#include "veyra/engine/PresentCapture.h"
#include <string>

namespace veyra::engine {
struct VirtualCameraStatus {
    bool active=false,installed=false,failed=false;
    bool systemInstalled=false,installing=false;
    uint32_t width=0,height=0,fpsLimit=0;
    uint32_t consumerFps=0;
    uint32_t presentedFps=0;
    bool systemOutdated=false;
    uint32_t processingWidth=0,processingHeight=0;
    uint64_t frames=0,dropped=0;
    std::wstring error;
    std::wstring setupError;
};
// The DirectShow camera, its setup executable, and the NV12 readback are gone.
// record() records nothing into the present list.
class VirtualCamera final : public PresentCapture {
public:
    VirtualCamera() = default;
    ~VirtualCamera() override = default;
    bool start(uint32_t, std::wstring& error) { error = L"virtual camera removed"; return false; }
    void stop() {}
    bool uninstall(std::wstring&) { return false; }
    bool installForAllUsers(std::wstring&) { return false; }
    void sessionEnded() {}
    VirtualCameraStatus status() const { return {}; }
    bool record(ID3D12GraphicsCommandList*, const Frame&) override { return false; }
    void submitted(ID3D12Fence*, uint64_t) override {}
    void discarded() override {}
};
}
