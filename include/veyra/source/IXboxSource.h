// SPDX-License-Identifier: GPL-3.0-only
// Interface of the Xbox transport engine: V1 native libdatachannel
// (XboxSessionSource) and V2 Chromium/WebView2 (XboxWebSource) both implement
// this contract. The engine, UI and enhancement chain only see this interface
// so the transport cannot affect super resolution / frame generation.
#pragma once
#include <cstdint>
#include <memory>
#include <utility>

#include "veyra/remoteplay/Types.h"
#include "veyra/sink/CaptureAudioSession.h"
#include "veyra/source/IFrameSource.h"
#include "veyra/source/XboxStats.h"
#include "veyra/xbox/Protocol.h"

namespace veyra::remoteplay { class MappedController; }

namespace veyra::source {

class IXboxSource : public IFrameSource {
public:
    virtual bool connect(XboxConnectDesc desc) = 0;
    // Async start for engines that can launch without blocking (V1); the default
    // keeps the blocking connect() contract (V2 waits for its player to initialise).
    virtual void start(XboxConnectDesc desc) { (void)connect(std::move(desc)); }
    virtual void cancel() = 0;
    virtual XboxStats stats() const = 0;
    virtual void* frameEvent() const = 0;
    virtual uint64_t skipped() const = 0;
    virtual uint64_t unitsReceived() const = 0;
    virtual bool inputReady() const = 0;
    virtual sink::CaptureAudioState audioState() const = 0;
    virtual void setAudioGain(float value) = 0;
    virtual void setAudioSync(unsigned mode, int offset) = 0;
    virtual void videoPresented(double ptsMs, int64_t host100ns, bool sourceFrame = true) = 0;
    virtual void videoReset(bool resetAudio = true) = 0;
    virtual void controller(const remoteplay::ControllerState& state) = 0;
    virtual void setMappedController(std::weak_ptr<remoteplay::MappedController>, bool native) = 0;
    virtual void resyncGamepad() {}
    virtual void nativeKey(xbox::KeyboardFrame) = 0;
    virtual void nativeMouse(xbox::MouseFrame) = 0;
    virtual remoteplay::ControllerFeedback takeFeedback() = 0;
};

} // namespace veyra::source
