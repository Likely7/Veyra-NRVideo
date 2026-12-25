// QML bridge: View responsibilities.
#include "../QmlPlayerBridge_p.h"
#include "veyra/media/M3uPlaylist.h"
#include "veyra/ui/MaskGeometry.h"
#include "veyra/ui/NetworkHistory.h"
#include "veyra/ui/RemotePlayResume.h"

namespace veyra::ui {
// --- NR protection regions drawn on the picture (#8) ------------------------
namespace {
// Outline of the region being drawn, on a layered child of the video window
// (the swapchain is never read or touched), as 1.4.4's ProtectionOverlay.
void drawProtectionOutline(HWND overlay, HWND video, RECT box, bool ellipse) {
    RECT r{}; GetClientRect(video, &r);
    if (r.right < 1 || r.bottom < 1) return;
    SetWindowPos(overlay, HWND_TOP, 0, 0, r.right, r.bottom, SWP_NOACTIVATE);
    BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = r.right;
    info.bmiHeader.biHeight = -r.bottom; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
    HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen); void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !bits) { if (bitmap) DeleteObject(bitmap); DeleteDC(memory); ReleaseDC(nullptr, screen); return; }
    auto previous = SelectObject(memory, bitmap);
    memset(bits, 0, size_t(r.right) * size_t(r.bottom) * 4);
    {
        Gdiplus::Bitmap canvas(r.right, r.bottom, r.right * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
        Gdiplus::Graphics g(&canvas); g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen pen(Gdiplus::Color(255, 255, 138, 61), 2.0f);
        Gdiplus::SolidBrush fill(Gdiplus::Color(40, 255, 138, 61));
        const Gdiplus::Rect rect(box.left, box.top, std::max(1L, box.right - box.left), std::max(1L, box.bottom - box.top));
        if (ellipse) { g.FillEllipse(&fill, rect); g.DrawEllipse(&pen, rect); }
        else { g.FillRectangle(&fill, rect); g.DrawRectangle(&pen, rect); }
    }
    SIZE size{r.right, r.bottom}; POINT origin{}; BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    if (UpdateLayeredWindow(overlay, screen, nullptr, &size, memory, &origin, 0, &blend, ULW_ALPHA))
        ShowWindow(overlay, SW_SHOWNOACTIVATE);
    SelectObject(memory, previous); DeleteObject(bitmap); DeleteDC(memory); ReleaseDC(nullptr, screen);
}
engine::EffectType maskNodeType(bool hud) {
    return hud?engine::EffectType::FrameGeneration:engine::EffectType::Protection;
}
}

QVariantMap QmlPlayerBridge::maskState(bool hud) const {
    const auto* node=impl_->chain.firstOf(maskNodeType(hud));
    const auto value=node?node->protection:engine::ProtectionSettings{};
    QVariantList regions;
    for(int index=0;index<int(value.regions.size());++index){
        const auto& q=value.regions[size_t(index)];
        if(!q.empty())regions<<QVariantMap{{"index",index},{"left",q.left},{"top",q.top},
            {"right",q.right},{"bottom",q.bottom},{"ellipse",q.ellipse}};
    }
    const auto& first=value.regions[0];
    return {{"overlayVisible",hud&&exclusionOverlayVisible()},{"selected",hud?impl_->exclusionSelected:-1},{"enabled",node&&node->enabled},{"feather",value.featherPixels},{"regions",regions},
        {"left",first.left},{"top",first.top},{"right",first.right},{"bottom",first.bottom},
        {"drawShape",impl_->protHud==hud?impl_->protDraw:QString{}}};
}
QVariantMap QmlPlayerBridge::exclusionState() const {return maskState(true);}
QVariantList QmlPlayerBridge::protectionRegions() const {return maskState(false).value("regions").toList();}
QString QmlPlayerBridge::protectionDrawShape() const { return impl_->protDraw; }

bool QmlPlayerBridge::editProtection(const std::function<bool(engine::ChainNode&)>& edit,bool hud) {
    const auto type=maskNodeType(hud);
    for (uint32_t i = 0; i < impl_->chain.nodeCount; ++i) {
        auto& node = impl_->chain.nodes[i];
        if (node.type != type) continue;
        const auto before = node; const bool wasValid = chainValid();
        if (!edit(node)) return false;
        if (node == before) return true;
        const bool accepted = impl_->revalidate(true);
        if (!accepted) { const auto error = impl_->validation.message; node = before; impl_->revalidate(); emit notice(uiText(error), true); }
        emit settingsChanged();
        if(before.enabled!=node.enabled)emitChainChanged();
        else emitParameterChanged(&QmlPlayerBridge::protectionChanged,wasValid);
        return accepted;
    }
    if(!hud)emit notice(tr("处理链中没有 NR 保护节点，未更改设置"), true);
    return false;
}

bool QmlPlayerBridge::beginProtectionDraw(const QString& shape) {return beginMaskDraw(false,shape);}
bool QmlPlayerBridge::beginMaskDraw(bool hud,const QString& shape) {
    auto& i = *impl_;
    if (shape.isEmpty()) {
        i.maskOverlayGeometry.clear();
        if (i.protOverlay) ShowWindow(i.protOverlay, SW_HIDE);
        if (!i.protDraw.isEmpty()) { i.protDraw.clear(); emit protectionDrawChanged();emit protectionChanged(); }
        return true;
    }
    if (shape != QLatin1String("rect") && shape != QLatin1String("ellipse")) return false;
    if (!i.snapshot.running || !i.videoWindow) { emit notice(tr("请先打开视频，再在画面上绘制保护区域"), true); return false; }
    bool space = false;
    const auto* node=i.chain.firstOf(maskNodeType(hud));
    if(hud&&(!node||hudProtect()!=int(engine::HudProtectMode::Regions)))return false;
    const auto parameters=node?node->protection:engine::ProtectionSettings{};
    for(const auto& q:parameters.regions)space|=q.empty();
    if (!space) { emit notice(tr("最多 4 个保护区域，请先删除一个"), true); return false; }
    endExclusionMove(false);
    if(hud)setExclusionOverlayVisible(true);
    i.protDraw = shape;i.protHud=hud;
    emit protectionDrawChanged();emit protectionChanged();
    return true;
}

void QmlPlayerBridge::updateProtectionDraw(double x0, double y0, double x1, double y1) {
    auto& i = *impl_;
    if (i.protDraw.isEmpty() || !i.videoWindow) return;
    if (!i.protOverlay) { ensureGdiplus(); i.protOverlay = createSubtitleOverlay(i.videoWindow); }
    if (!i.protOverlay) return;
    RECT client{}; GetClientRect(i.videoWindow, &client);
    const auto px = [&](double f, LONG extent) { return LONG(std::lround(std::clamp(f, 0.0, 1.0) * extent)); };
    const RECT box{px(std::min(x0, x1), client.right), px(std::min(y0, y1), client.bottom),
                   px(std::max(x0, x1), client.right), px(std::max(y0, y1), client.bottom)};
    drawProtectionOutline(i.protOverlay, i.videoWindow, box, i.protDraw == QLatin1String("ellipse"));
}

bool QmlPlayerBridge::commitProtectionDraw(double x0, double y0, double x1, double y1) {
    auto& i = *impl_;
    const bool hud=i.protHud;
    const bool ellipse = i.protDraw == QLatin1String("ellipse");
    const bool armed = !i.protDraw.isEmpty();
    beginProtectionDraw(QString());
    if (!armed || !i.videoWindow) return false;
    RECT client{}; GetClientRect(i.videoWindow, &client);
    if (client.right < 1 || client.bottom < 1) return false;
    const double w = client.right, h = client.bottom;
    // Too small to be intended (1.4.4: at least 3 px each way).
    if (std::abs(x1 - x0) * w < 3 || std::abs(y1 - y0) * h < 3) return false;
    // Host pixels -> source-normalized, through the current zoom/pan (1.4.4).
    const auto e = i.snapshot.metrics.resolution.output;
    const auto view = i.engine.previewView();
    const auto a = view.sourcePoint(float(x0 * w), float(y0 * h), float(w), float(h), float(e.width), float(e.height));
    const auto b = view.sourcePoint(float(x1 * w), float(y1 * h), float(w), float(h), float(e.width), float(e.height));
    engine::ProtectionRect q{std::clamp(std::min(a.first, b.first), 0.0f, 1.0f), std::clamp(std::min(a.second, b.second), 0.0f, 1.0f),
                             std::clamp(std::max(a.first, b.first), 0.0f, 1.0f), std::clamp(std::max(a.second, b.second), 0.0f, 1.0f), ellipse};
    if (q.empty()) return false;
    const bool ok = editProtection([&](engine::ChainNode& node) {
        for (auto& slot : node.protection.regions)
            if (slot.empty()) {
                slot = q;
                if (!hud) node.enabled = node.protection.enabled = true;
                return true;
            }
        emit notice(tr("最多 4 个保护区域，请先删除一个"), true);
        return false;
    },hud);
    veyra::log::info("ui-protection", std::format("{} accepted={} bounds={:.3f},{:.3f},{:.3f},{:.3f} hud={} source-normalized",
                                                  ellipse ? "ellipse" : "rectangle", ok, q.left, q.top, q.right, q.bottom,hud));
    if(ok&&hud){
        const auto* node=i.chain.firstOf(engine::EffectType::FrameGeneration);
        if(node)for(int k=0;k<int(node->protection.regions.size());++k)
            if(node->protection.regions[size_t(k)]==q)i.exclusionSelected=k;
        emit protectionChanged();
    }
    updateMaskOverlay();
    return ok;
}

bool QmlPlayerBridge::setMaskFeather(bool hud,double pixels) {
    if(!std::isfinite(pixels)||pixels<0||pixels>64)return false;
    return editProtection([&](engine::ChainNode& node){node.protection.featherPixels=float(pixels);return true;},hud);
}

bool QmlPlayerBridge::clearMaskRegions(bool hud) {
    if(hud){endExclusionMove(false);impl_->exclusionSelected=-1;}
    return editProtection([](engine::ChainNode& node){node.protection.regions={};return true;},hud);
}
bool QmlPlayerBridge::removeMaskRegion(bool hud,int index) {
    if(hud){endExclusionMove(false);impl_->exclusionSelected=-1;}
    if(index<0||index>=int(engine::ProtectionSettings{}.regions.size()))return false;
    return editProtection([&](engine::ChainNode& node){
        auto& regions=node.protection.regions;
        for(size_t i=size_t(index);i+1<regions.size();++i)regions[i]=regions[i+1];
        regions.back()={};return true;
    },hud);
}

bool QmlPlayerBridge::removeProtectionRegion(int index) {
    if (index < 0 || index >= int(engine::ProtectionSettings{}.regions.size())) return false;
    return editProtection([&](engine::ChainNode& node) {
        // Keep the remaining regions packed in order.
        auto& regions = node.protection.regions;
        for (int k = index; k + 1 < int(regions.size()); ++k) regions[size_t(k)] = regions[size_t(k + 1)];
        regions.back() = {};
        return true;
    });
}
bool QmlPlayerBridge::clearProtectionRegions() {
    return editProtection([](engine::ChainNode& node) { node.protection.regions = {}; return true; });
}
bool QmlPlayerBridge::setProtectionFeather(double pixels) {
    if (!std::isfinite(pixels) || pixels < 0 || pixels > 64) return false;
    return editProtection([&](engine::ChainNode& node) { node.protection.featherPixels = float(pixels); return true; });
}


// Persistent editor overlay: deliberately outside the processing/presentation textures.
bool QmlPlayerBridge::exclusionOverlayVisible() const {
    return hudProtect()==int(engine::HudProtectMode::Regions)&&impl_->prefBool("exclusionOverlay",false)
        &&impl_->chain.firstOf(engine::EffectType::FrameGeneration);
}
void QmlPlayerBridge::setExclusionOverlayVisible(bool visible) {
    if(visible==exclusionOverlayVisible())return;
    if(!visible){endExclusionMove(false);impl_->exclusionSelected=-1;}
    setPreference(QStringLiteral("exclusionOverlay"),visible);
    impl_->maskOverlayGeometry.clear();emit protectionChanged();updateMaskOverlay();
}
void QmlPlayerBridge::selectExclusionRegion(int index) {
    endExclusionMove(false);
    const auto* node=impl_->chain.firstOf(engine::EffectType::FrameGeneration);
    if(!node||index<0||index>=int(node->protection.regions.size())||node->protection.regions[size_t(index)].empty())index=-1;
    impl_->exclusionSelected=index;
    if(index>=0)setExclusionOverlayVisible(true);
    emit protectionChanged();updateMaskOverlay();
}
bool QmlPlayerBridge::beginExclusionMove(double x,double y) {
    auto& i=*impl_;
    if(!exclusionOverlayVisible()||!i.videoWindow||!i.protDraw.isEmpty()||!std::isfinite(x)||!std::isfinite(y))return false;
    const auto* node=i.chain.firstOf(engine::EffectType::FrameGeneration);
    if(!node)return false;
    RECT c{};GetClientRect(i.videoWindow,&c);const auto e=i.snapshot.metrics.resolution.output;
    const auto uv=i.engine.previewView().sourcePoint(float(x*c.right),float(y*c.bottom),float(c.right),float(c.bottom),float(e.width),float(e.height));
    int hit=-1;
    // Selected overlapping region stays on top for editing; otherwise last drawn wins.
    if(i.exclusionSelected>=0&&mask::contains(node->protection.regions[size_t(i.exclusionSelected)],uv.first,uv.second))hit=i.exclusionSelected;
    else for(int k=int(node->protection.regions.size())-1;k>=0;--k)
        if(mask::contains(node->protection.regions[size_t(k)],uv.first,uv.second)){hit=k;break;}
    selectExclusionRegion(hit);
    if(hit<0)return false;
    i.exclusionOriginal=i.exclusionPreview=node->protection.regions[size_t(hit)];
    i.exclusionDragStart=uv;i.exclusionDragging=true;return true;
}
void QmlPlayerBridge::updateExclusionMove(double x,double y) {
    auto& i=*impl_;if(!i.exclusionDragging||!i.videoWindow||!std::isfinite(x)||!std::isfinite(y))return;
    RECT c{};GetClientRect(i.videoWindow,&c);const auto e=i.snapshot.metrics.resolution.output;
    const auto uv=i.engine.previewView().sourcePoint(float(x*c.right),float(y*c.bottom),float(c.right),float(c.bottom),float(e.width),float(e.height));
    i.exclusionPreview=mask::moved(i.exclusionOriginal,uv.first-i.exclusionDragStart.first,uv.second-i.exclusionDragStart.second);
    updateMaskOverlay();
}
bool QmlPlayerBridge::endExclusionMove(bool commit) {
    auto& i=*impl_;if(!i.exclusionDragging)return false;i.exclusionDragging=false;
    const auto q=i.exclusionPreview,original=i.exclusionOriginal;const int index=i.exclusionSelected;
    bool ok=false;
    if(commit&&q!=original&&index>=0)ok=editProtection([&](engine::ChainNode& node){
        if(index>=int(node.protection.regions.size())||node.protection.regions[size_t(index)]!=original)return false;
        node.protection.regions[size_t(index)]=q;return true;
    },true);
    i.maskOverlayGeometry.clear();updateMaskOverlay();return ok;
}
void QmlPlayerBridge::updateMaskOverlay() {
    auto& i=*impl_;
    if(!i.protDraw.isEmpty())return;
    const auto* node=i.chain.firstOf(engine::EffectType::FrameGeneration);
    if(!exclusionOverlayVisible()||!node||!hasSource()||!i.videoWindow||!IsWindowVisible(i.videoWindow)){
        if(i.protOverlay)ShowWindow(i.protOverlay,SW_HIDE);
        i.maskOverlayGeometry.clear();return;
    }
    RECT c{};GetClientRect(i.videoWindow,&c);if(c.right<1||c.bottom<1)return;
    const auto e=i.snapshot.metrics.resolution.output;const auto view=i.engine.previewView();
    if(!e.width||!e.height)return;
    const float adaptiveRatio=view.adaptiveWidthRatio(float(c.right),float(c.bottom),float(e.width),float(e.height));
    QVariantList geometry{int(c.right),int(c.bottom),i.exclusionSelected};
    for(int k=0;k<int(node->protection.regions.size());++k){
        const auto q=i.exclusionDragging&&k==i.exclusionSelected?i.exclusionPreview:node->protection.regions[size_t(k)];
        if(q.empty())continue;
        const auto b=mask::hostBounds(q,view,float(c.right),float(c.bottom),float(e.width),float(e.height));
        QVariantList bounds{k,b[0],b[1],b[2],b[3],q.ellipse};
        if(q.ellipse&&adaptiveRatio!=1.0f)bounds<<adaptiveRatio;
        geometry<<QVariant(std::move(bounds));
    }
    if(geometry.size()==3){if(i.protOverlay)ShowWindow(i.protOverlay,SW_HIDE);i.maskOverlayGeometry.clear();return;}
    if(geometry==i.maskOverlayGeometry&&i.protOverlay&&IsWindowVisible(i.protOverlay))return;
    if(!i.protOverlay){ensureGdiplus();i.protOverlay=createSubtitleOverlay(i.videoWindow);}
    if(!i.protOverlay)return;
    SetWindowPos(i.protOverlay,HWND_TOP,0,0,c.right,c.bottom,SWP_NOACTIVATE);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=c.right;
    info.bmiHeader.biHeight=-c.bottom;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    HDC screen=GetDC(nullptr),memory=CreateCompatibleDC(screen);void* bits=nullptr;
    HBITMAP bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap||!bits){if(bitmap)DeleteObject(bitmap);DeleteDC(memory);ReleaseDC(nullptr,screen);return;}
    const auto previous=SelectObject(memory,bitmap);memset(bits,0,size_t(c.right)*size_t(c.bottom)*4);
    {
        Gdiplus::Bitmap canvas(c.right,c.bottom,c.right*4,PixelFormat32bppPARGB,static_cast<BYTE*>(bits));
        Gdiplus::Graphics g(&canvas);g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        for(int k=3;k<geometry.size();++k){const auto b=geometry[k].toList();const bool selected=b[0].toInt()==i.exclusionSelected;
            Gdiplus::Pen pen(Gdiplus::Color(255,255,48,48),selected?3.0f:2.0f);
            Gdiplus::SolidBrush fill(Gdiplus::Color(selected?36:12,255,32,32));
            Gdiplus::RectF box(b[1].toFloat(),b[2].toFloat(),std::max(1.0f,b[3].toFloat()-b[1].toFloat()),std::max(1.0f,b[4].toFloat()-b[2].toFloat()));
            if(b[5].toBool()&&adaptiveRatio!=1.0f){
                // The visible edge must follow the same nonlinear transform as the mask hit test.
                const int index=b[0].toInt();
                const auto q=i.exclusionDragging&&selected?i.exclusionPreview:node->protection.regions[size_t(index)];
                std::array<Gdiplus::PointF,96> outline;
                constexpr float turn=6.283185307179586f;
                const float centerX=(q.left+q.right)*.5f,centerY=(q.top+q.bottom)*.5f;
                const float radiusX=(q.right-q.left)*.5f,radiusY=(q.bottom-q.top)*.5f;
                for(size_t point=0;point<outline.size();++point){
                    const float angle=float(point)*turn/float(outline.size());
                    const auto mapped=view.displayPoint(centerX+std::cos(angle)*radiusX,centerY+std::sin(angle)*radiusY,
                        float(c.right),float(c.bottom),float(e.width),float(e.height));
                    outline[point]=Gdiplus::PointF(mapped.first,mapped.second);
                }
                g.FillPolygon(&fill,outline.data(),int(outline.size()));
                g.DrawPolygon(&pen,outline.data(),int(outline.size()));
            }else if(b[5].toBool()){g.FillEllipse(&fill,box);g.DrawEllipse(&pen,box);}
            else{g.FillRectangle(&fill,box);g.DrawRectangle(&pen,box);}
            if(selected){Gdiplus::SolidBrush handle(Gdiplus::Color(255,255,64,64));g.FillRectangle(&handle,box.X-4,box.Y-4,8.0f,8.0f);}
        }
    }
    SIZE size{c.right,c.bottom};POINT origin{};BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    if(UpdateLayeredWindow(i.protOverlay,screen,nullptr,&size,memory,&origin,0,&blend,ULW_ALPHA)){
        ShowWindow(i.protOverlay,SW_SHOWNOACTIVATE);i.maskOverlayGeometry=geometry;
    }
    SelectObject(memory,previous);DeleteObject(bitmap);DeleteDC(memory);ReleaseDC(nullptr,screen);
}

// --- design gap B8-B11: compare and aspect ------------------------------------
int QmlPlayerBridge::compareMode() const { return impl_->compareMode; }
void QmlPlayerBridge::setCompareMode(int value) {
    if (value < 0 || value > 2 || impl_->compareMode == value) return;
    impl_->compareMode = value;
    if (value != 0) impl_->lastCompareMode = value;
    if (!impl_->holdKeyDown) impl_->engine.comparison(value, impl_->compareBase, float(impl_->compareSplit));
    veyra::log::info("ui-compare", std::format("mode={} base={} split={:.3f}", value, impl_->compareBase, impl_->compareSplit));
    // Comparison shows real frames only (a generated frame has no original to set beside
    // it), so frame generation pauses while it is on. A field user left split compare on
    // for 24 minutes and reported "补帧无效" (logs9, 2026-10-01): say so.
    if (value != 0 && impl_->snapshot.running && impl_->snapshot.applied.multiplier > 1)
        emit notice(tr("对比模式下补帧暂停（对比只能用真实帧），关闭对比后自动恢复"), false);
    emit compareChanged();
}
bool QmlPlayerBridge::compareBase() const { return impl_->compareBase; }
void QmlPlayerBridge::setCompareBase(bool value) {
    if (impl_->compareBase == value) return;
    impl_->compareBase = value;
    if (!impl_->holdKeyDown) impl_->engine.comparison(impl_->compareMode, value, float(impl_->compareSplit));
    emit compareChanged();
}
double QmlPlayerBridge::compareSplit() const { return impl_->compareSplit; }
void QmlPlayerBridge::setCompareSplitAt(double fx) {
    // 1.4.4 AppShell: the split is a fraction of the displayed picture, which is
    // letterboxed and may be zoomed/panned inside the host.
    auto& i = *impl_;
    if (!i.videoWindow || !std::isfinite(fx)) return;
    RECT r{}; GetClientRect(i.videoWindow, &r);
    if (r.right < 1 || r.bottom < 1) return;
    const auto e = i.snapshot.metrics.resolution.output;
    const auto view = i.engine.previewView();
    float contentWidth = float(r.right);
    if (e.width && e.height) contentWidth = view.renderedSize(float(r.right),float(r.bottom),float(e.width),float(e.height)).first;
    const float left = r.right * .5f - contentWidth * view.centerX;
    i.compareSplit = std::clamp((float(fx) * r.right - left) / std::max(1.0f, contentWidth), 0.0f, 1.0f);
    if (!i.holdKeyDown) i.engine.comparison(i.compareMode, i.compareBase, float(i.compareSplit));
    emit compareChanged();
}
int QmlPlayerBridge::aspectMode() const { return impl_->screenFillActive ? 2 : impl_->aspectMode; }
void QmlPlayerBridge::setAspectMode(int value) {
    if (value < 0 || value > engine::PreviewView::kAdaptiveWideMode || (impl_->aspectMode == value && !impl_->screenFillActive)) return;
    impl_->aspectMode = value;
    impl_->screenFillActive = false;
    impl_->prefs[QStringLiteral("aspect")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "aspect mode not saved");
    applyAspect(true);
    emit compareChanged();
}
double QmlPlayerBridge::viewZoom() const { return double(impl_->engine.previewView().zoom); }
void QmlPlayerBridge::setViewZoom(double value) {
    if (!std::isfinite(value)) return;
    auto view = impl_->engine.previewView();
    const float next = float(std::clamp(value, 0.5, 4.0));
    if (std::abs(view.zoom - next) < 1e-4f) return;
    view.zoom = next;
    impl_->engine.previewView(view);
    updateMaskOverlay();
    emit compareChanged();
}
double QmlPlayerBridge::viewPanX() const { return double(impl_->engine.previewView().centerX); }
void QmlPlayerBridge::setViewPanX(double value) {
    if (!std::isfinite(value)) return;
    auto view = impl_->engine.previewView();
    const float next = float(std::clamp(value, 0.0, 1.0));
    if (std::abs(view.centerX - next) < 1e-4f) return;
    view.centerX = next;
    impl_->engine.previewView(view);
    updateMaskOverlay();
    emit compareChanged();
}
double QmlPlayerBridge::viewPanY() const { return double(impl_->engine.previewView().centerY); }
void QmlPlayerBridge::setViewPanY(double value) {
    if (!std::isfinite(value)) return;
    auto view = impl_->engine.previewView();
    const float next = float(std::clamp(value, 0.0, 1.0));
    if (std::abs(view.centerY - next) < 1e-4f) return;
    view.centerY = next;
    impl_->engine.previewView(view);
    updateMaskOverlay();
    emit compareChanged();
}
void QmlPlayerBridge::resetPreviewView() {
    auto view = impl_->engine.previewView();
    view.zoom = 1.0f;
    view.centerX = 0.5f;
    view.centerY = 0.5f;
    impl_->engine.previewView(view);
    updateMaskOverlay();
    emit compareChanged();
}
void QmlPlayerBridge::applyQuickCropPreset(const QString& id) {
    if (id == QLatin1String("reset")) {
        setAspectMode(0);
        resetPreviewView();
        return;
    }
    if (id == QLatin1String("overscan2")) {
        setAspectMode(0);
        auto view = impl_->engine.previewView();
        view.zoom = 1.04f; view.centerX = 0.5f; view.centerY = 0.5f;
        impl_->engine.previewView(view);
        updateMaskOverlay();
        emit compareChanged();
        return;
    }
    if (id == QLatin1String("overscan5")) {
        setAspectMode(0);
        auto view = impl_->engine.previewView();
        view.zoom = 1.10f; view.centerX = 0.5f; view.centerY = 0.5f;
        impl_->engine.previewView(view);
        updateMaskOverlay();
        emit compareChanged();
        return;
    }
    if (id == QLatin1String("fill16x9")) {
        setAspectMode(2);
        resetPreviewView();
        return;
    }
    if (id == QLatin1String("fill21x9")) {
        setAspectMode(6);
        resetPreviewView();
        return;
    }
    if (id == QLatin1String("fit4x3")) {
        setAspectMode(5);
        resetPreviewView();
        return;
    }
}
int QmlPlayerBridge::adaptivePreservation() const { return impl_->adaptivePreservation; }
void QmlPlayerBridge::setAdaptivePreservation(int value) {
    auto& i = *impl_;
    value = std::clamp(value, 0, 100);
    if (i.adaptivePreservation == value) return;
    i.adaptivePreservation = value;
    i.prefs[QStringLiteral("adaptivePreservation")] = value;
    if (auto view = i.engine.previewView(); view.mode == engine::PreviewView::kAdaptiveWideMode) {
        view.adaptivePreservation = value;
        i.engine.previewView(view);
    }
    i.prefsSaveTimer->start();
    emit compareChanged();
}
int QmlPlayerBridge::adaptiveZoom() const { return impl_->adaptiveZoom; }
void QmlPlayerBridge::setAdaptiveZoom(int value) {
    auto& i = *impl_;
    value = std::clamp(value, 0, 15);
    if (i.adaptiveZoom == value) return;
    i.adaptiveZoom = value;
    i.prefs[QStringLiteral("adaptiveZoom")] = value;
    if (auto view = i.engine.previewView(); view.mode == engine::PreviewView::kAdaptiveWideMode) {
        view.adaptiveZoom = value;
        i.engine.previewView(view);
    }
    i.prefsSaveTimer->start();
    emit compareChanged();
}
void QmlPlayerBridge::applyAspect(bool force) {
    auto& i = *impl_;
    const int mode = i.screenCropPreview ? 0 : i.screenFillActive ? 2 : i.aspectMode;
    if (!i.videoWindow) return;
    RECT r{}; GetClientRect(i.videoWindow, &r);
    const auto e = i.snapshot.metrics.resolution.output;
    const QSize client(r.right, r.bottom), image(int(e.width), int(e.height));
    const double dar=sourceAspect();
    if (!force && mode == i.aspectApplied && client == i.screenFitClient && image == i.screenFitImage && dar == i.screenFitAspect) return;
    i.screenFitClient = client; i.screenFitImage = image; i.aspectApplied = mode; i.screenFitAspect = dar;
    auto view=force||i.screenCropPreview?engine::PreviewView{}:i.engine.previewView();
    view.mode=mode;
    if(mode==engine::PreviewView::kAdaptiveWideMode){
        view.adaptivePreservation=i.adaptivePreservation;
        view.adaptiveZoom=i.adaptiveZoom;
    }
    view.displayAspect=dar>0&&image.height()>0&&std::abs(dar-double(image.width())/image.height())>.001?dar:0;
    i.engine.previewView(view);
    veyra::log::info("ui-aspect", std::format("mode={} zoom={:.3f} dar={:.4f} client={}x{} image={}x{}",mode,view.zoom,dar,
        client.width(),client.height(),image.width(),image.height()));
}

// --- design gap D18 / C15 / E20 / F21 / F24 ------------------------------------
double QmlPlayerBridge::audioSkewMs() const {
    const auto& skew = impl_->snapshot.captureAudio.skewMs;
    return audioSkewKnown() ? *skew : 0.0;
}
bool QmlPlayerBridge::audioSkewKnown() const {
    const auto& skew = impl_->snapshot.captureAudio.skewMs;
    return audioSyncLive() && skew.has_value() && std::isfinite(*skew) && std::abs(*skew) < 5000.0;
}

QString QmlPlayerBridge::exportSizeEstimate() const {
    const auto gb = [](double bytes) {
        return bytes >= 1024.0 * 1024 * 1024 ? QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024 * 1024), 0, 'f', 2)
                                            : QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024), 0, 'f', 0);
    };
    if (exportRunning()) {
        const double progress = exportProgress();
        const QFileInfo partial(exportTarget() + QStringLiteral(".partial"));
        if (progress > 0.02 && partial.exists() && partial.size() > 0)
            return tr("预计约 %1（按已写入 %2 推算）").arg(gb(partial.size() / progress)).arg(gb(double(partial.size())));
        return tr("开始写入后按已写入量推算");
    }
    const double end = impl_->exportTrimEndSeconds > 0 ? impl_->exportTrimEndSeconds : impl_->snapshot.duration;
    const double seconds = std::max(0.0, end - impl_->exportTrimStartSeconds);
    if (seconds <= 0) return QString();
    if (impl_->exportBitrateMbps > 0)
        return tr("约 %1（视频 %2 Mbps × %3，音轨另计）").arg(gb(impl_->exportBitrateMbps * 1e6 / 8.0 * seconds))
            .arg(impl_->exportBitrateMbps).arg(formatTime(seconds));
    return tr("恒定质量：大小取决于画面，开始后按已写入量推算");
}

QVariantMap QmlPlayerBridge::lastSource() const {
    auto saved = impl_->prefs.value(QStringLiteral("lastSource")).toMap();
    const QString kind = saved.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("file")) {
        saved[QStringLiteral("summary")]=QFileInfo(saved.value(QStringLiteral("label")).toString()).fileName();
    } else if (kind == QLatin1String("capture")) {
        if (!hasCaptureSession()) return {};
        saved[QStringLiteral("summary")] = captureSessionSummary();
    } else if (kind == QLatin1String("ps5")) {
        saved[QStringLiteral("summary")] = tr("PS5 串流 · %1").arg(saved.value(QStringLiteral("label")).toString());
    } else if (kind == QLatin1String("moonlight")) {
        saved[QStringLiteral("summary")] = tr("PC 串流 · %1").arg(saved.value(QStringLiteral("label")).toString());
    } else if (kind == QLatin1String("xbox")) {
        saved[QStringLiteral("summary")] = tr("Xbox 串流 · %1").arg(saved.value(QStringLiteral("label")).toString());
    } else if (kind == QLatin1String("network")) {
        if (saved.value(QStringLiteral("protectedAddress")).toString().isEmpty()) return {};
        const QString label = saved.value(QStringLiteral("label")).toString();
        saved[QStringLiteral("summary")] = label.isEmpty()
            ? tr("网络视频")
            : tr("网络视频 · %1").arg(label);
        saved.remove(QStringLiteral("protectedAddress"));
    } else if (kind == QLatin1String("screen")) {
        saved[QStringLiteral("summary")] = tr("屏幕捕获 · %1").arg(saved.value(QStringLiteral("label")).toString());
    } else if (hasCaptureSession()) {
        // Before this was recorded, only capture sessions were remembered.
        return QVariantMap{{"kind", "capture"}, {"summary", captureSessionSummary()}};
    } else return {};
    return saved;
}
bool QmlPlayerBridge::rememberSource(const QString& kind, const QString& label, const QString& protectedAddress) {
    const auto rememberLive = [&] {
        if (kind == QLatin1String("network")) {
            impl_->liveKind = QStringLiteral("url");
            impl_->liveLabel = label;
        } else if (kind != QLatin1String("file")) {
            impl_->liveKind = kind;
            impl_->liveLabel = label;
        }
    };
    const bool kindChanged = impl_->lastSourceMemoryKind != kind;
    QVariantMap value{{"kind", kind}, {"label", label}};
    if (kind == QLatin1String("network")) {
        if (protectedAddress.isEmpty()) {
            rememberLive();
            return false;
        }
        value[QStringLiteral("protectedAddress")] = protectedAddress;
    }
#ifdef VEYRA_ENABLE_REMOTEPLAY
    if (kind == QLatin1String("ps5"))
        value[QStringLiteral("remotePlay")] = remotePlayResumeForm(impl_->ps5Form, impl_->psn ? impl_->psn->accountId() : QString{});
#endif
    if (kind == QLatin1String("screen")) value[QStringLiteral("screenKind")] = screenOptions().value(QStringLiteral("kind")).toInt();
    if (impl_->prefs.value(QStringLiteral("lastSource")).toMap() != value) {
        const auto previous = impl_->prefs.value(QStringLiteral("lastSource"));
        impl_->prefs[QStringLiteral("lastSource")] = value;
        if (!impl_->savePrefs()) {
            impl_->prefs[QStringLiteral("lastSource")] = previous;
            veyra::log::warn("ui-prefs", "last source not saved");
            return false;
        }
        emit preferencesChanged();
    }
    rememberLive();
    impl_->lastSourceMemoryKind = kind;
    if (kindChanged && !impl_->restoringSourcePreset && impl_->prefBool("sourcePresetMemory", false)) {
        const auto savedMap = impl_->prefs.value(QStringLiteral("sourcePresets")).toMap();
        const QString presetKey = kind == QLatin1String("network") ? QStringLiteral("url") : kind;
        QString token = savedMap.value(presetKey).toString();
        if (token.isEmpty() && presetKey != kind) token = savedMap.value(kind).toString();
        if (!token.isEmpty()) {
            impl_->restoringSourcePreset = true;
            if (token.startsWith(QLatin1String("scenario:"))) {
                applyScenarioPreset(token.mid(9));
            } else if (token.startsWith(QLatin1String("preset:"))) {
                const auto name = wideOf(token.mid(7));
                const auto& entries = impl_->facade.presets().entries();
                for (size_t i = 0; i < entries.size(); ++i) {
                    if (entries[i].name == name && entries[i].kind == impl_->chain.mode) {
                        applyPresetIndex(int(i));
                        break;
                    }
                }
            }
            impl_->restoringSourcePreset = false;
        }
    }
    return true;
}
void QmlPlayerBridge::autoResumeLastSource(bool allowCapture) {
    if(!impl_->prefBool("autoResume",false)||impl_->openingSource||impl_->snapshot.running)return;
    const auto last = lastSource();
    if(last.isEmpty())return;
    if (!allowCapture && last.value(QStringLiteral("kind")).toString() == QLatin1String("capture")) {
        veyra::log::info("ui-startup", "automatic capture skipped while another Veyra holds the primary log");
        return;
    }
    veyra::log::info("ui-startup","automatically resuming the last source");
    // Screen resume only restores a selection and opens its dialog.
    const bool startupFullscreen = impl_->prefBool("startFullscreen", false) &&
        last.value(QStringLiteral("kind")).toString() != QLatin1String("screen");
    if (startupFullscreen && !impl_->startupFullscreen.arm()) return;
    resumeSource(last, startupFullscreen);
}
void QmlPlayerBridge::resumeLastSource() {
    impl_->startupFullscreen.cancel();
    resumeSource(lastSource(), false);
}
void QmlPlayerBridge::resumeSource(const QVariantMap& last, bool startupFullscreen) {
    const QString kind = last.value(QStringLiteral("kind")).toString();
    veyra::log::info("ui-resume-source", "kind=" + kind.toStdString());
    if(kind==QLatin1String("file")){
        const QString path=last.value(QStringLiteral("label")).toString();
        if(!QFileInfo(path).isFile()){emit notice(tr("上次的视频文件不存在：%1").arg(path),true);return;}
        openPath(path, startupFullscreen);return;
    }
    if (kind == QLatin1String("network")) {
        const QString token = impl_->prefs.value(QStringLiteral("lastSource")).toMap()
            .value(QStringLiteral("protectedAddress")).toString();
        const auto restored = ProtectedNetworkAddress::restore(token.toStdString());
        if (!restored || restored->address().empty()) {
            impl_->startupFullscreen.cancel();
            emit notice(tr("上次的网络视频地址无法读取，请重新输入地址打开"), true);
            emit navigate(QStringLiteral("network"));
            return;
        }
        const QString url = utf8Of(restored->address());
        if (media::looksLikeM3uUrl(restored->address())) {
            importM3uUrlInternal(url, /*autoPlayFirst=*/true, /*fallbackDirectStream=*/true, startupFullscreen);
        } else {
            openDirectPath(url, startupFullscreen);
        }
        return;
    }
    if (kind == QLatin1String("capture")) { resumeCaptureSession(startupFullscreen); return; }
    if (kind == QLatin1String("ps5")) {
#ifdef VEYRA_ENABLE_REMOTEPLAY
        ps5Load();
        if (!applyRemotePlayResume(last.value(QStringLiteral("remotePlay")).toMap(), impl_->ps5Form,
                                  impl_->psn ? impl_->psn->accountId() : QString{})) {
            impl_->startupFullscreen.cancel();
            emit notice(tr("上次的 PlayStation 连接信息不完整或账号已更换，请重新选择主机后连接。"), true);
            emit navigate(QStringLiteral("ps5"));
            return;
        }
        emit ps5Changed();
        if (!ps5Connect(startupFullscreen)) {
            emit notice(tr("没能继续上次的 PlayStation 串流：%1").arg(impl_->ps5Status), true);
            emit navigate(QStringLiteral("ps5"));
        }
#else
        emit notice(tr("此版本不含 PS5 串流"), true);
#endif
        return;
    }
    if (kind == QLatin1String("xbox")) {
#ifdef VEYRA_ENABLE_XBOX
        if (!impl_->xbox || !impl_->xbox->resumeLast(startupFullscreen)) {
            emit notice(tr("没能继续上次的 Xbox 串流，请在 Xbox 串流窗口里重新选择"), true);
            emit navigate(QStringLiteral("xbox"));
        }
#else
        emit notice(tr("此版本不含 Xbox 串流"), true);
#endif
        return;
    }
    if (kind == QLatin1String("moonlight")) {
#ifdef VEYRA_ENABLE_MOONLIGHT
        if (!impl_->moonlight || !impl_->moonlight->resumeLast(startupFullscreen)) {
            emit notice(tr("没能继续上次的 PC 串流，请在 PC 串流窗口里重新选择"), true);
            emit navigate(QStringLiteral("moonlight"));
        }
#else
        emit notice(tr("此版本不含 PC 串流"), true);
#endif
        return;
    }
    if (kind == QLatin1String("screen")) {
        const int screenKind = last.value(QStringLiteral("screenKind")).toInt();
        if (screenOptions().value(QStringLiteral("kind")).toInt() != screenKind) setScreenOption(QStringLiteral("kind"), screenKind);
        refreshCaptureTargets();
        const QString label = last.value(QStringLiteral("label")).toString();
        for (const auto& item : screenTargets()) {
            const auto map = item.toMap();
            if (map.value(QStringLiteral("label")).toString() == label) {
                setScreenTargetId(map.value(QStringLiteral("id")).toString());
                emit navigate(QStringLiteral("screen"));
                return;
            }
        }
        emit notice(tr("上次的捕获目标「%1」已不在，请重新选择").arg(label), true);
        emit navigate(QStringLiteral("screen"));
        return;
    }
    emit notice(tr("还没有可以继续的片源"), true);
}

bool QmlPlayerBridge::resetNrLayer(int index) {
    auto& c = impl_->chain;
    if (c.mode != engine::ChainMode::List || index < 0 || index >= int(c.nodeCount) ||
        c.nodes[size_t(index)].type != engine::EffectType::NrEnhance) return false;
    auto& node = c.nodes[size_t(index)];
    if(node.nr.residualStack)return setNrLayerParameter(index,"resetStack",1);
    const auto before = node;
    const engine::NrLayerSettings defaults;
    // The model and residual parameters, the size and the temporal option go
    // back to their defaults; the shared runtime and the on/off state stay.
    node.nr.model = defaults.model; node.nr.residual = defaults.residual;
    node.nr.temporal = defaults.temporal; node.nr.sizePolicy = defaults.sizePolicy;
    node.nr.stackStrength=defaults.stackStrength;node.nr.stackLimit=defaults.stackLimit;node.nr.stackDetail=defaults.stackDetail;
    if (node == before) return true;
    if (!impl_->revalidate(true)) {
        const auto error = impl_->validation.message; node = before; impl_->revalidate();
        emit notice(uiText(error), true); return false;
    }
    emit settingsChanged(); emitChainChanged();
    return true;
}

QVariantList QmlPlayerBridge::frameTimes() const {
    QVariantList out;
    for (const double v : impl_->frameTimes) out << v;
    return out;
}

bool QmlPlayerBridge::hdrOutputActive() const {
    return impl_->snapshot.running && (impl_->snapshot.hdrOutput || impl_->snapshot.videoHdrActive);
}


} // namespace veyra::ui
