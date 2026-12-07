#pragma once

#include "veyra/engine/GpuOverlay.h"

#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <memory>

namespace veyra::engine { struct RecordingHud; }

namespace veyra::ui {

// Offscreen Qt Quick HUD renderer for GameSub. Serves both display-space
// in-swapchain overlays (tight-cropped premultiplied RGBA8, High-DPI aware)
// and capture-space video overlays (VirtualCamera tight-cropped + optional
// LiveRecorder full-frame RecordingHudImage from one shared QML scene).
class RecordingHudRenderer final : public QObject {
    Q_OBJECT
public:
    // Legacy constructor (keeps LiveRecorder callers working)
    RecordingHudRenderer(std::shared_ptr<engine::RecordingHud> recordingMailbox, QUrl source);
    // Unified constructor: overlayMailbox is non-owning (lives on EngineController, outlives renderer);
    // recordingMailbox is optional and can be attached/detached live via setRecordingMailbox().
    RecordingHudRenderer(engine::GpuOverlayMailbox* overlayMailbox, QUrl source, bool displayMode = false);
    ~RecordingHudRenderer() override;

    void setSource(QUrl source);
    void setRecordingMailbox(std::shared_ptr<engine::RecordingHud> recordingMailbox);
    void setState(const QVariantMap& state);
    void syncOverlayExtent();
    bool usesSeparateGpuDevice() const; // true when QQuickRenderControl initialized a QRhi GPU device

signals:
    void loadFailed(const QString& message);

private:
    void tick();
    struct Impl;
    std::unique_ptr<Impl> d_;
};

} // namespace veyra::ui
