#include "RecordingHudRenderer.h"
#include "veyra/engine/RecordingHud.h"
#include "veyra/Log.h"

#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QSizeF>
#include <QTimer>
#include <rhi/qrhi.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <utility>

namespace veyra::ui {
namespace {
constexpr int kMaxRecoverableGraphicsFailures = 3;
} // namespace

struct RecordingHudRenderer::Impl {
    enum class InitResult { Ok, LoadFailed, GraphicsFailed };

    Impl(RecordingHudRenderer* ownerPtr,
         engine::GpuOverlayMailbox* overlayTarget,
         std::shared_ptr<engine::RecordingHud> recordingTarget,
         QUrl entry,
         bool display)
        : owner(ownerPtr),
          overlayMailbox(overlayTarget),
          recordingMailbox(std::move(recordingTarget)),
          source(std::move(entry)),
          displayMode(display) {}

    RecordingHudRenderer* owner = nullptr;
    engine::GpuOverlayMailbox* overlayMailbox = nullptr;
    std::shared_ptr<engine::RecordingHud> recordingMailbox;
    QUrl source;
    bool displayMode = false;
    QVariantMap state, appliedState;
    QTimer coalesceTimer;
    QTimer extentWatchdog;
    bool active = false;
    bool changed = true;
    bool visible = false;
    bool publishedToOverlay = false;
    uint64_t lastOverlaySerial = 0;
    bool permanentlyFailed = false;
    bool loadFailureReported = false;
    bool graphicsNeedsReinit = false;
    int consecutiveRenderFailures = 0;
    QSize currentPhysSize;
    QSizeF currentLogicalSize;
    double currentDpr = 1.0;
    QRhiReadbackResult readback;
    QImage painting;
    std::unique_ptr<QQmlEngine> engine;
    std::unique_ptr<QQuickRenderControl> control;
    std::unique_ptr<QQuickWindow> window;
    std::unique_ptr<QQuickItem> item;
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiRenderBuffer> depthStencil;
    std::unique_ptr<QRhiRenderPassDescriptor> renderPass;
    std::unique_ptr<QRhiTextureRenderTarget> target;

    const char* logChannel() const {
        return displayMode ? "gamesub-hud" : "record-hud";
    }

    void publishEmpty() {
        if (overlayMailbox) overlayMailbox->publish({});
        if (recordingMailbox) recordingMailbox->publish({});
        publishedToOverlay = false;
        lastOverlaySerial = 0;
    }

    void scheduleRender() {
        if (!active || permanentlyFailed) return;
        if (!coalesceTimer.isActive()) coalesceTimer.start();
    }

    void clearTarget() {
        if (window) window->setRenderTarget(QQuickRenderTarget());
        target.reset();
        renderPass.reset();
        depthStencil.reset();
        texture.reset();
        painting = QImage();
    }

    void teardownScene() {
        if (control) control->disconnect();
        if (window) window->disconnect();
        clearTarget();
        if (control && window) control->invalidate();
        item.reset();
        window.reset();
        control.reset();
        engine.reset();
        currentPhysSize = {};
        currentLogicalSize = {};
        currentDpr = 1.0;
        appliedState.clear();
    }

    ~Impl() {
        // Stop callbacks before destroying the scene or its render device.
        coalesceTimer.stop();
        extentWatchdog.stop();
        publishEmpty();
        teardownScene();
    }

    InitResult init() {
        teardownScene();
        if (source.isEmpty()) {
            veyra::log::error(logChannel(), "GameSub HUD source URL is empty");
            return InitResult::LoadFailed;
        }
        engine = std::make_unique<QQmlEngine>();
        control = std::make_unique<QQuickRenderControl>();
        window = std::make_unique<QQuickWindow>(control.get());
        window->setColor(Qt::transparent);
        QQmlComponent component(engine.get(), source, QQmlComponent::PreferSynchronous);
        std::unique_ptr<QObject> object(component.create());
        auto* root = qobject_cast<QQuickItem*>(object.get());
        if (!root || root->property("hudApiVersion").toInt() != 1
            || !root->property("hasContent").isValid() || !root->property("hudState").isValid()) {
            const std::string detail = component.isError()
                ? component.errorString().toStdString()
                : (!root ? "root object is not a QQuickItem"
                         : "GameSub HUD API version or required properties mismatch");
            veyra::log::error(logChannel(),
                std::format("HUD load failed source={} detail={}", source.toString().toStdString(), detail));
            teardownScene();
            return InitResult::LoadFailed;
        }
        item.reset(static_cast<QQuickItem*>(object.release()));
        item->setParentItem(window->contentItem());
        QObject::connect(control.get(), &QQuickRenderControl::sceneChanged, control.get(), [this] {
            changed = true;
            if (active && !permanentlyFailed) scheduleRender();
        });
        QObject::connect(control.get(), &QQuickRenderControl::renderRequested, control.get(), [this] {
            changed = true;
            if (active && !permanentlyFailed) scheduleRender();
        });
        QObject::connect(window.get(), &QQuickWindow::sceneGraphInvalidated, window.get(), [this] {
            veyra::log::warn(logChannel(), "offscreen HUD scene graph invalidated; scheduling recovery");
            clearTarget();
            currentPhysSize = {};
            currentLogicalSize = {};
            graphicsNeedsReinit = true;
            consecutiveRenderFailures = 0;
            changed = true;
            if (active && !permanentlyFailed) scheduleRender();
        });
        const bool software = window->rendererInterface()->graphicsApi() == QSGRendererInterface::Software;
        if (!software && !control->initialize()) {
            veyra::log::warn(logChannel(), "QQuickRenderControl::initialize failed; will retry on next render");
            teardownScene();
            return InitResult::GraphicsFailed;
        }
        graphicsNeedsReinit = false;
        return InitResult::Ok;
    }

    bool resize(QSize physSize, QSizeF logicalSize, double dpr) {
        clearTarget();
        const QSize windowSize(std::max(1, int(std::lround(logicalSize.width()))),
                               std::max(1, int(std::lround(logicalSize.height()))));
        window->setGeometry(QRect(QPoint(), windowSize));
        item->setSize(logicalSize);
        if (auto* rhi = control->rhi()) {
            if (rhi->isDeviceLost()) return false;
            texture.reset(rhi->newTexture(QRhiTexture::RGBA8, physSize, 1,
                QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
            if (!texture || !texture->create()) return false;
            depthStencil.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, physSize));
            if (!depthStencil || !depthStencil->create()) return false;
            target.reset(rhi->newTextureRenderTarget(
                QRhiTextureRenderTargetDescription(QRhiColorAttachment(texture.get()), depthStencil.get())));
            renderPass.reset(target->newCompatibleRenderPassDescriptor());
            target->setRenderPassDescriptor(renderPass.get());
            if (!target->create()) return false;
            auto rt = QQuickRenderTarget::fromRhiRenderTarget(target.get());
            rt.setDevicePixelRatio(dpr);
            window->setRenderTarget(rt);
        } else {
            painting = QImage(physSize, QImage::Format_RGBA8888_Premultiplied);
            if (painting.isNull()) return false;
            painting.setDevicePixelRatio(dpr);
            painting.fill(Qt::transparent);
            auto rt = QQuickRenderTarget::fromPaintDevice(&painting);
            rt.setDevicePixelRatio(dpr);
            window->setRenderTarget(rt);
        }
        currentPhysSize = physSize;
        currentLogicalSize = logicalSize;
        currentDpr = dpr;
        return true;
    }

    void publish(uint64_t frameExtent, const void* rgba, int width, int height, size_t stride, bool flip) {
        if (!rgba || width < 1 || height < 1) return;
        if (overlayMailbox) {
            const uint64_t expected = overlayMailbox->extent.load();
            if (displayMode || (frameExtent != 0 && expected == frameExtent)) {
                auto cropped = engine::GpuOverlayMailbox::cropPremultiplied(
                    rgba, width, height, stride,
                    engine::OverlayPixelFormat::Rgba8Premultiplied, flip,
                    displayMode ? state.value(QStringLiteral("hdrWhiteNits")).toFloat()
                                : engine::kDefaultOverlayHdrWhiteNits);
                lastOverlaySerial = (cropped && cropped->valid()) ? cropped->serial : 0;
                overlayMailbox->publish(std::move(cropped));
                publishedToOverlay = true;
            } else {
                publishedToOverlay = false;
                lastOverlaySerial = 0;
            }
        }
        if (recordingMailbox && frameExtent != 0 && recordingMailbox->extent.load() == frameExtent) {
            auto image = std::make_shared<engine::RecordingHudImage>();
            image->extent = frameExtent;
            const size_t row = size_t(width) * 4u;
            image->rgba.resize(row * size_t(height));
            const auto* src = static_cast<const uint8_t*>(rgba);
            for (int y = 0; y < height; ++y)
                std::memcpy(image->rgba.data() + size_t(y) * row,
                            src + size_t(flip ? height - 1 - y : y) * stride, row);
            recordingMailbox->publish(std::move(image));
        }
    }

    bool render(uint64_t frameExtent, QSize physSize) {
        auto* rhi = control->rhi();
        changed = false;
        control->polishItems();
        if (!rhi) {
            // Software Qt Quick updates the existing paint device by region.
            control->sync();
            control->render();
            publish(frameExtent, painting.constBits(), physSize.width(), physSize.height(),
                    size_t(painting.bytesPerLine()), false);
            return true;
        }
        if (rhi->isDeviceLost()) return false;
        control->beginFrame();
        if (!rhi->isRecordingFrame() || !control->commandBuffer()) return false;
        control->sync();
        control->render();
        // QRhi finishes the readback as part of the offscreen submission.
        // This is on the UI thread, also when the window is minimized. The
        // presenter/recorder never waits for Qt or reads back any of the video.
        readback.data.clear();
        auto* updates = rhi->nextResourceUpdateBatch();
        updates->readBackTexture(QRhiReadbackDescription(texture.get()), &readback);
        control->commandBuffer()->resourceUpdate(updates);
        control->endFrame();
        if (readback.pixelSize != physSize
            || readback.data.size() != qsizetype(physSize.width()) * physSize.height() * 4)
            return false;
        publish(frameExtent, readback.data.constData(), physSize.width(), physSize.height(),
                size_t(physSize.width()) * 4u, rhi->isYUpInFramebuffer());
        return true;
    }

    QVariantMap effectiveStateForScene() const {
        if (displayMode) return state;
        // Capture mode always renders at crisp 1.0 video pixels regardless of desktop DPI.
        QVariantMap adjusted = state;
        adjusted[QStringLiteral("pixelRatio")] = 1.0;
        return adjusted;
    }
};

RecordingHudRenderer::RecordingHudRenderer(std::shared_ptr<engine::RecordingHud> recordingMailbox, QUrl source)
    : d_(std::make_unique<Impl>(this, nullptr, std::move(recordingMailbox), std::move(source), false)) {
    d_->coalesceTimer.setSingleShot(true);
    d_->coalesceTimer.setTimerType(Qt::PreciseTimer);
    d_->coalesceTimer.setInterval(16);
    connect(&d_->coalesceTimer, &QTimer::timeout, this, [this] { tick(); });

    d_->extentWatchdog.setSingleShot(true);
    d_->extentWatchdog.setInterval(200);
    connect(&d_->extentWatchdog, &QTimer::timeout, this, [this] { tick(); });
}

RecordingHudRenderer::RecordingHudRenderer(engine::GpuOverlayMailbox* overlayMailbox, QUrl source, bool displayMode)
    : d_(std::make_unique<Impl>(this, overlayMailbox, nullptr, std::move(source), displayMode)) {
    d_->coalesceTimer.setSingleShot(true);
    d_->coalesceTimer.setTimerType(Qt::PreciseTimer);
    d_->coalesceTimer.setInterval(16);
    connect(&d_->coalesceTimer, &QTimer::timeout, this, [this] { tick(); });

    d_->extentWatchdog.setSingleShot(true);
    d_->extentWatchdog.setInterval(200);
    connect(&d_->extentWatchdog, &QTimer::timeout, this, [this] { tick(); });
}

RecordingHudRenderer::~RecordingHudRenderer() = default;

void RecordingHudRenderer::setSource(QUrl source) {
    auto& d = *d_;
    if (d.source == source) return;
    d.source = std::move(source);
    d.coalesceTimer.stop();
    d.extentWatchdog.stop();
    d.teardownScene();
    d.publishEmpty();
    d.visible = false;
    d.permanentlyFailed = false;
    d.loadFailureReported = false;
    d.graphicsNeedsReinit = false;
    d.consecutiveRenderFailures = 0;
    d.changed = true;
    if (d.overlayMailbox) d.overlayMailbox->failed.store(false);
    if (d.recordingMailbox) d.recordingMailbox->failed.store(false);
    if (d.active) d.scheduleRender();
}

void RecordingHudRenderer::setRecordingMailbox(std::shared_ptr<engine::RecordingHud> recordingMailbox) {
    auto& d = *d_;
    if (d.recordingMailbox == recordingMailbox) return;
    if (d.recordingMailbox) d.recordingMailbox->publish({});
    d.recordingMailbox = std::move(recordingMailbox);
    if (d.active && !d.permanentlyFailed && d.recordingMailbox) {
        d.changed = true;
        d.scheduleRender();
    }
}

bool RecordingHudRenderer::usesSeparateGpuDevice() const {
    return d_->control && d_->control->rhi() != nullptr;
}

void RecordingHudRenderer::syncOverlayExtent() {
    auto& d = *d_;
    if (!d.active || d.permanentlyFailed || !d.overlayMailbox) return;
    const uint64_t overlayExtent = d.overlayMailbox->extent.load();
    if (!overlayExtent) return;
    const uint64_t currentExtent = (d.currentPhysSize.width() > 0 && d.currentPhysSize.height() > 0)
        ? engine::GpuOverlayMailbox::pack(uint32_t(d.currentPhysSize.width()), uint32_t(d.currentPhysSize.height()))
        : 0;
    const bool needsInitialOverlay = d.visible &&
        (!d.publishedToOverlay || (d.lastOverlaySerial != 0 && d.overlayMailbox->serial() != d.lastOverlaySerial));
    const bool extentChanged = currentExtent != 0 && overlayExtent != currentExtent;
    if (needsInitialOverlay || extentChanged) {
        d.changed = true;
        d.scheduleRender();
    }
}

void RecordingHudRenderer::setState(const QVariantMap& state) {
    auto& d = *d_;
    const bool nextActive = state.value(QStringLiteral("active")).toBool();
    d.state = state;
    if (!nextActive) {
        d.active = false;
        d.coalesceTimer.stop();
        d.extentWatchdog.stop();
        d.publishEmpty();
        d.visible = false;
        d.permanentlyFailed = false;
        d.loadFailureReported = false;
        d.consecutiveRenderFailures = 0;
        if (d.overlayMailbox) d.overlayMailbox->failed.store(false);
        if (d.recordingMailbox) d.recordingMailbox->failed.store(false);
        // Reset the scene's own animations and pagination as well.
        const auto adjusted = d.effectiveStateForScene();
        if (d.item && d.appliedState != adjusted) {
            d.item->setProperty("hudState", adjusted);
            d.appliedState = adjusted;
        }
        return;
    }
    const bool activating = !d.active;
    d.active = true;
    if (activating) {
        d.permanentlyFailed = false;
        d.loadFailureReported = false;
        d.consecutiveRenderFailures = 0;
        if (d.overlayMailbox) d.overlayMailbox->failed.store(false);
        if (d.recordingMailbox) d.recordingMailbox->failed.store(false);
    }
    if (d.permanentlyFailed) return;
    const auto adjusted = d.effectiveStateForScene();
    const bool overlayNeedsInitialPublish = d.visible && d.overlayMailbox && d.overlayMailbox->extent.load() != 0 &&
        (!d.publishedToOverlay || (d.lastOverlaySerial != 0 && d.overlayMailbox->serial() != d.lastOverlaySerial));
    if (activating || d.appliedState != adjusted || d.changed || overlayNeedsInitialPublish) {
        d.changed = true;
        d.scheduleRender();
    }
}

void RecordingHudRenderer::tick() {
    auto& d = *d_;
    if (!d.active || d.permanentlyFailed) return;

    const auto failPermanentLoad = [&] {
        d.coalesceTimer.stop();
        d.extentWatchdog.stop();
        d.publishEmpty();
        d.visible = false;
        d.permanentlyFailed = true;
        if (d.overlayMailbox) d.overlayMailbox->failed.store(true);
        if (d.recordingMailbox) d.recordingMailbox->failed.store(true);
        if (!d.loadFailureReported) {
            d.loadFailureReported = true;
            emit loadFailed(tr("游戏字幕 HUD 界面未能加载，已关闭游戏字幕。"));
        }
    };

    const auto handleGraphicsFailure = [&] {
        d.clearTarget();
        d.currentPhysSize = {};
        d.currentLogicalSize = {};
        d.graphicsNeedsReinit = true;
        d.changed = true;
        ++d.consecutiveRenderFailures;
        if (d.consecutiveRenderFailures < kMaxRecoverableGraphicsFailures) {
            veyra::log::warn(d.logChannel(),
                std::format("offscreen HUD graphics error (attempt {}/{}); scheduling recovery",
                            d.consecutiveRenderFailures, kMaxRecoverableGraphicsFailures));
            if (!d.extentWatchdog.isActive()) d.extentWatchdog.start();
            return;
        }
        veyra::log::error(d.logChannel(), "offscreen HUD graphics recovery failed repeatedly; pausing until next state/device event");
        d.coalesceTimer.stop();
        d.extentWatchdog.stop();
        d.publishEmpty();
        d.visible = false;
        if (d.overlayMailbox) d.overlayMailbox->failed.store(true);
        if (d.recordingMailbox) d.recordingMailbox->failed.store(true);
    };

    // Report missing HUD source immediately without waiting for the first video frame.
    if (!d.item && d.source.isEmpty()) {
        veyra::log::error(d.logChannel(), "GameSub HUD source URL is empty");
        failPermanentLoad();
        return;
    }

    // Resolve physical/logical size and DPR.
    uint64_t frameExtent = 0;
    QSize physSize;
    QSizeF logicalSize;
    double dpr = 1.0;
    bool waitingForMailboxExtent = false;

    if (d.displayMode) {
        dpr = d.state.value(QStringLiteral("pixelRatio"), 1.0).toDouble();
        if (!std::isfinite(dpr) || dpr < 1.0) dpr = 1.0;
        const uint64_t overlayExtent = d.overlayMailbox ? d.overlayMailbox->extent.load() : 0;
        const double vpW = d.state.value(QStringLiteral("viewportWidth")).toDouble();
        const double vpH = d.state.value(QStringLiteral("viewportHeight")).toDouble();
        const bool hasViewport = std::isfinite(vpW) && std::isfinite(vpH) && vpW >= 1.0 && vpH >= 1.0;
        int physW = 0, physH = 0;
        if (overlayExtent != 0) {
            frameExtent = overlayExtent;
            physW = int(overlayExtent >> 32);
            physH = int(uint32_t(overlayExtent));
        } else {
            waitingForMailboxExtent = true;
            if (hasViewport) {
                physW = std::max(1, int(std::lround(vpW * dpr)));
                physH = std::max(1, int(std::lround(vpH * dpr)));
                frameExtent = engine::GpuOverlayMailbox::pack(uint32_t(physW), uint32_t(physH));
            }
        }
        if (physW < 1 || physH < 1) {
            if (!d.extentWatchdog.isActive()) d.extentWatchdog.start();
            return;
        }
        physSize = QSize(physW, physH);
        logicalSize = hasViewport ? QSizeF(vpW, vpH) : QSizeF(double(physW) / dpr, double(physH) / dpr);
    } else {
        dpr = 1.0;
        const uint64_t recExtent = d.recordingMailbox ? d.recordingMailbox->extent.load() : 0;
        const uint64_t overlayExtent = d.overlayMailbox ? d.overlayMailbox->extent.load() : 0;
        frameExtent = recExtent ? recExtent : overlayExtent;
        if (!frameExtent) {
            if (!d.extentWatchdog.isActive()) d.extentWatchdog.start();
            return;
        }
        physSize = QSize(int(frameExtent >> 32), int(uint32_t(frameExtent)));
        if (physSize.width() < 1 || physSize.height() < 1) {
            if (!d.extentWatchdog.isActive()) d.extentWatchdog.start();
            return;
        }
        logicalSize = QSizeF(physSize);
    }

    if (waitingForMailboxExtent) {
        if (!d.extentWatchdog.isActive()) d.extentWatchdog.start();
    } else {
        d.extentWatchdog.stop();
    }

    if (d.graphicsNeedsReinit || (d.control && d.control->rhi() && d.control->rhi()->isDeviceLost())) {
        d.teardownScene();
        d.graphicsNeedsReinit = false;
    }

    if (!d.item) {
        const auto initResult = d.init();
        if (initResult == Impl::InitResult::LoadFailed) {
            failPermanentLoad();
            return;
        }
        if (initResult == Impl::InitResult::GraphicsFailed) {
            handleGraphicsFailure();
            return;
        }
    }

    const bool sizeChanged = physSize != d.currentPhysSize
        || std::abs(logicalSize.width() - d.currentLogicalSize.width()) > 0.25
        || std::abs(logicalSize.height() - d.currentLogicalSize.height()) > 0.25
        || std::abs(dpr - d.currentDpr) > 1e-4;
    if (sizeChanged) {
        if (!d.resize(physSize, logicalSize, dpr)) {
            handleGraphicsFailure();
            return;
        }
        d.changed = true;
    }

    // Each preview/recording scene owns a separate QML engine.
    const auto uiLocale = d.state.value(QStringLiteral("uiLocale")).toString();
    if (!uiLocale.isEmpty() && d.engine->uiLanguage() != uiLocale) {
        d.engine->setUiLanguage(uiLocale);
        d.engine->retranslate();
        d.changed = true;
    }
    const auto adjustedState = d.effectiveStateForScene();
    if (d.appliedState != adjustedState) {
        d.item->setProperty("hudState", adjustedState);
        d.appliedState = adjustedState;
        d.changed = true;
    }

    if (!d.item->property("hasContent").toBool()) {
        if (d.visible || (d.overlayMailbox && d.overlayMailbox->serial() != 0))
            d.publishEmpty();
        d.visible = false;
        d.consecutiveRenderFailures = 0;
        return;
    }

    if (d.changed || !d.visible) {
        if (!d.render(frameExtent, physSize)) {
            handleGraphicsFailure();
            return;
        }
        d.consecutiveRenderFailures = 0;
        if (d.overlayMailbox) d.overlayMailbox->failed.store(false);
        if (d.recordingMailbox) d.recordingMailbox->failed.store(false);
    }
    d.visible = true;
}

} // namespace veyra::ui
