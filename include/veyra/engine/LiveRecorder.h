#pragma once
#include "veyra/engine/PresentCapture.h"
#include <cstdint>
#include <string>

namespace veyra::engine {

struct RecordingSettings {
    std::wstring directory;
    uint32_t bitrateMbps=0;
    bool hevc=false;
    uint32_t fpsLimit=0;
    bool cfr=false;
    bool audio=true;
    bool microphone=false;
    std::wstring microphoneId;
    bool microphoneTrack=false;
    uint32_t splitSeconds=0;
    uint64_t splitBytes=0;
    uint32_t multipass=0;
    bool psychoAq=false;
    uint32_t replaySeconds=60;
    uint64_t replayMemoryBytes=0;
};

struct RecordingStatus {
    bool active=false;
    bool failed=false;
    bool finishing=false;
    std::wstring path;
    std::wstring error;
    std::wstring encoder;
    std::wstring note;
    uint64_t frames=0;
    uint64_t dropped=0;
    double seconds=0;
    uint32_t files=0;
    bool audio=false;
    bool microphone=false;
    std::wstring microphoneError;
    std::wstring microphoneName;
    uint64_t started=0;
    uint64_t saved=0;
    double bufferedSeconds=0;
    uint64_t bufferedBytes=0;
    bool memoryLimited=false;
    bool saving=false;
};

// Recording and instant replay no longer encode. The presenter still calls
// record(); it writes no commands.
class LiveRecorder final : public PresentCapture {
public:
    explicit LiveRecorder(bool = false) {}
    ~LiveRecorder() override = default;
    LiveRecorder(const LiveRecorder&) = delete;
    LiveRecorder& operator=(const LiveRecorder&) = delete;
    bool start(const RecordingSettings&, std::wstring& error) { error = L"recording removed"; return false; }
    void stop(const std::wstring& = {}) {}
    bool saveReplay(const std::wstring&, std::wstring& error) { error = L"replay removed"; return false; }
    bool active() const { return false; }
    RecordingStatus status() const { return {}; }
    void setPresentRateHint(double) {}
    void sessionEnded(const std::wstring&) {}
    void waitIdle(uint32_t) {}
    bool record(ID3D12GraphicsCommandList*, const Frame&) override { return false; }
    void submitted(ID3D12Fence*, uint64_t) override {}
    void discarded() override {}
};

}
