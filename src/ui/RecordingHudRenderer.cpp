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
#include <QTimer>
#include <rhi/qrhi.h>
#include <cstring>
#include <utility>

namespace veyra::ui {
struct RecordingHudRenderer::Impl {
    Impl(std::shared_ptr<engine::RecordingHud> target, QUrl entry)
        : mailbox(std::move(target)), source(std::move(entry)) {}

    std::shared_ptr<engine::RecordingHud> mailbox;
    QUrl source;
    QVariantMap state,appliedState;
    QTimer timer;
    bool changed=true;
    bool visible=false;
    uint64_t extent=0;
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

    void clearTarget() {
        if (window) window->setRenderTarget(QQuickRenderTarget());
        target.reset();
        renderPass.reset();
        depthStencil.reset();
        texture.reset();
        painting=QImage();
    }
    ~Impl() {
        // Stop callbacks before destroying the scene or its render device.
        timer.stop();
        mailbox->publish({});
        clearTarget();
        if (control && window) control->invalidate();
    }

    bool init() {
        engine=std::make_unique<QQmlEngine>();
        control=std::make_unique<QQuickRenderControl>();
        window=std::make_unique<QQuickWindow>(control.get());
        window->setColor(Qt::transparent);
        QQmlComponent component(engine.get(),source,QQmlComponent::PreferSynchronous);
        std::unique_ptr<QObject> object(component.create());
        auto* root=qobject_cast<QQuickItem*>(object.get());
        if (!root || root->property("hudApiVersion").toInt()!=1
            || !root->property("hasContent").isValid() || !root->property("hudState").isValid()) {
            veyra::log::error("record-hud",component.errorString().toStdString());
            return false;
        }
        item.reset(static_cast<QQuickItem*>(object.release()));
        item->setParentItem(window->contentItem());
        QObject::connect(control.get(),&QQuickRenderControl::sceneChanged,control.get(),[this]{changed=true;});
        QObject::connect(control.get(),&QQuickRenderControl::renderRequested,control.get(),[this]{changed=true;});
        return window->rendererInterface()->graphicsApi()==QSGRendererInterface::Software || control->initialize();
    }

    bool resize(QSize size) {
        clearTarget();
        window->setGeometry(QRect(QPoint(),size));
        item->setSize(size);
        if (auto* rhi=control->rhi()) {
            texture.reset(rhi->newTexture(QRhiTexture::RGBA8,size,1,QRhiTexture::RenderTarget|QRhiTexture::UsedAsTransferSource));
            if (!texture->create()) return false;
            depthStencil.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil,size));
            if (!depthStencil->create()) return false;
            target.reset(rhi->newTextureRenderTarget(QRhiTextureRenderTargetDescription(QRhiColorAttachment(texture.get()),depthStencil.get())));
            renderPass.reset(target->newCompatibleRenderPassDescriptor());
            target->setRenderPassDescriptor(renderPass.get());
            if (!target->create()) return false;
            window->setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(target.get()));
        } else {
            painting=QImage(size,QImage::Format_RGBA8888_Premultiplied);
            if (painting.isNull()) return false;
            painting.fill(Qt::transparent);
            window->setRenderTarget(QQuickRenderTarget::fromPaintDevice(&painting));
        }
        return true;
    }

    void publish(uint64_t frameExtent, const void* rgba, int width, int height, qsizetype stride, bool flip) {
        if (!rgba || mailbox->extent.load()!=frameExtent) return;
        auto image=std::make_shared<engine::RecordingHudImage>();
        image->extent=frameExtent;
        const size_t row=size_t(width)*4;
        image->rgba.resize(row*height);
        const auto* src=static_cast<const uint8_t*>(rgba);
        for (int y=0;y<height;++y)
            std::memcpy(image->rgba.data()+size_t(y)*row,src+qsizetype(flip?height-1-y:y)*stride,row);
        mailbox->publish(std::move(image));
    }

    bool render(uint64_t frameExtent, QSize size) {
        auto* rhi=control->rhi();
        changed=false;
        control->polishItems();
        if (!rhi) {
            // Software Qt Quick updates the existing paint device by region.
            control->sync();
            control->render();
            publish(frameExtent,painting.constBits(),size.width(),size.height(),painting.bytesPerLine(),false);
            return true;
        }
        control->beginFrame();
        if (!rhi->isRecordingFrame() || !control->commandBuffer()) return false;
        control->sync();
        control->render();
        // QRhi finishes the readback as part of the offscreen submission.
        // This is on the UI thread, also when the window is minimized. The
        // recorder never waits for Qt or reads back any of the video.
        readback.data.clear();
        auto* updates=rhi->nextResourceUpdateBatch();
        updates->readBackTexture(QRhiReadbackDescription(texture.get()),&readback);
        control->commandBuffer()->resourceUpdate(updates);
        control->endFrame();
        if (readback.pixelSize!=size || readback.data.size()!=qsizetype(size.width())*size.height()*4) return false;
        publish(frameExtent,readback.data.constData(),size.width(),size.height(),qsizetype(size.width())*4,rhi->isYUpInFramebuffer());
        return true;
    }
};

RecordingHudRenderer::RecordingHudRenderer(std::shared_ptr<engine::RecordingHud> mailbox, QUrl source)
    : d_(std::make_unique<Impl>(std::move(mailbox),std::move(source))) {
    // The offscreen HUD has its own cadence. A 33 ms timer drops half the
    // animation frames in a 60 fps recording even when the preview is smooth.
    d_->timer.setTimerType(Qt::PreciseTimer);
    d_->timer.setInterval(16);
    connect(&d_->timer,&QTimer::timeout,this,[this]{tick();});
}

RecordingHudRenderer::~RecordingHudRenderer() = default;

void RecordingHudRenderer::setState(const QVariantMap& state) {
    auto& d=*d_;
    if (!state.value("active").toBool()) {
        d.timer.stop();
        d.mailbox->publish({});
        d.visible=false;
        // Reset the scene's own animations and pagination as well.
        if (d.item && d.appliedState!=state) {
            d.item->setProperty("hudState",state);
            d.appliedState=state;
        }
    } else if (!d.timer.isActive() && !d.mailbox->failed.load()) {
        d.timer.start();
    }
    d.state=state;
}

void RecordingHudRenderer::tick() {
    auto& d=*d_;
    const auto extent=d.mailbox->extent.load();
    if (!extent) return;
    const QSize size(int(extent>>32),int(uint32_t(extent)));
    const auto fail=[&]{
        veyra::log::error("record-hud","could not render the GameSub recording layer");
        d.timer.stop();
        d.mailbox->publish({});
        d.mailbox->failed.store(true);
    };
    if (!d.item && !d.init()) return fail();
    if (extent!=d.extent) {
        if (!d.resize(size)) return fail();
        d.extent=extent;
        d.changed=true;
    }
    if (d.appliedState!=d.state) {
        d.item->setProperty("hudState",d.state);
        d.appliedState=d.state;
        d.changed=true;
    }
    if (!d.item->property("hasContent").toBool()) {
        if (d.visible) d.mailbox->publish({});
        d.visible=false;
        return;
    }
    if ((d.changed || !d.visible) && !d.render(extent,size)) return fail();
    d.visible=true;
}

} // namespace veyra::ui
