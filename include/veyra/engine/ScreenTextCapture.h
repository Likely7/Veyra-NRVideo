#pragma once
#include "veyra/engine/PresentCapture.h"
#include <cstdint>
#include <string>

namespace veyra::engine {

struct ScreenTextOptions {
    float x=0.08f,y=0.70f,w=0.84f,h=0.27f;
    bool centeredOnly=true;
    std::wstring language=L"en";
    uint32_t intervalMs=250;
    bool operator==(const ScreenTextOptions&) const=default;
};

struct ScreenTextStatus {
    bool active=false;
    bool ready=false;
    bool failed=false;
    std::wstring text;
    uint64_t sequence=0;
    uint64_t reads=0;
    double readMs=0;
    std::wstring language;
    std::wstring error;
    std::wstring reading;
    uint32_t words=0;
};

// OCR readback is removed. record() writes no commands.
class ScreenTextCapture final : public PresentCapture {
public:
    ScreenTextCapture() = default;
    ~ScreenTextCapture() override = default;
    ScreenTextCapture(const ScreenTextCapture&)=delete;
    ScreenTextCapture& operator=(const ScreenTextCapture&)=delete;
    void start(const ScreenTextOptions&) {}
    void stop() {}
    void sessionEnded() {}
    ScreenTextStatus status() const { return {}; }
    bool record(ID3D12GraphicsCommandList*, const Frame&) override { return false; }
    void submitted(ID3D12Fence*, uint64_t) override {}
    void discarded() override {}
};

}
