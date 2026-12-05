#include "veyra/engine/MicrophoneCapture.h"
#include "veyra/Log.h"
namespace veyra::engine {
std::vector<MicrophoneDevice> microphoneDevices() { return {}; }
void attachMicrophone(std::shared_ptr<MicrophoneSink>, const std::wstring&) {
    log::info("microphone", "audio removed from this fork; microphone capture is not started");
}
void detachMicrophone(const MicrophoneSink*) {}
MicrophoneStatus microphoneStatus() { return {}; }
}
