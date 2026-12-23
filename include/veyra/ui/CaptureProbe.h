#pragma once
#include "veyra/source/CaptureCardSource.h"
#include <QString>

namespace veyra::ui {

// Only values cross the driver process boundary. No COM objects, caller pointers
// or capture frames are shared with the settings dialog.
struct CaptureProbeResult {
    std::vector<source::CaptureDevice> video, audio;
    std::vector<source::CaptureFormat> formats;
    source::CaptureFormatQueryInfo info;
    bool virtualAudioInstalled = false;
    unsigned surroundMask = 0;
    int exitCode = 0;
};
constexpr int probeEmbeddedAudio = 6, probeSeparateAudio = 7;
bool writeCaptureProbeFile(const QString& path, const CaptureProbeResult& result);
int captureProbeMain(int argc, char** argv);
CaptureProbeResult runCaptureProbe(const QString& executable, int kind, const std::wstring& device,
                                    const std::wstring& preferred = {}, const std::wstring& requested = {});

} // namespace veyra::ui
