// QML bridge: Export responsibilities.
#include "../QmlPlayerBridge_p.h"

namespace veyra::ui {
// --- image export (P4-b) -----------------------------------------------------
bool QmlPlayerBridge::imageBatchActive() const { return impl_->imagePhase != Impl::ImagePhase::Idle; }
int QmlPlayerBridge::imageBatchDone() const { return impl_->imageDone; }
int QmlPlayerBridge::imageBatchTotal() const { return int(impl_->imageFiles.size()); }
int QmlPlayerBridge::imageBatchFailures() const { return impl_->imageFailures; }
QString QmlPlayerBridge::imageBatchStatus() const { return impl_->imageStatus; }
void QmlPlayerBridge::saveFrameDialog() {
    if(!impl_->pendingFrameExport.isEmpty()||!impl_->pendingScreenshot.isEmpty()||imageBatchActive()){emit notice(tr("Wait for the current image export to finish"),true);return;}
    if (!hasSource()) { emit notice(tr("No picture to save"), true); return; }
    const QString suggested = QDir(screenshotDirectory()).filePath(
        QFileInfo(QString::fromStdWString(impl_->sourceLabel)).completeBaseName() + QStringLiteral("-veyra.png"));
    const QString path = QFileDialog::getSaveFileName(nullptr, tr("Export the current picture"), suggested,
                                                      tr("PNG image (*.png);;JPEG image (*.jpg)"));
    if (path.isEmpty()) return;
    if (QFileInfo::exists(path)) { emit notice(tr("The target file already exists; choose another file name"), true); return; }
    uint64_t revision=0;
    if(!restoreNrLabPreview(&revision))return;
    const QString modeStr = hdrScreenshotMode();
    const auto hdrMode = modeStr == QLatin1String("both") ? sink::HdrScreenshotMode::Both
        : modeStr == QLatin1String("hdr") ? sink::HdrScreenshotMode::HdrOnly
        : sink::HdrScreenshotMode::AutoSdr;
    impl_->engine.saveFrame(wideOf(QDir::toNativeSeparators(path)),revision,hdrMode);
    impl_->pendingFrameExport=path;impl_->pendingFrameDeadline=QDateTime::currentMSecsSinceEpoch()+30000;
    emit notice(tr("Saving: %1").arg(QDir::toNativeSeparators(path)), false);
}
void QmlPlayerBridge::exportImagesDialog() {
    const auto files = QFileDialog::getOpenFileNames(nullptr, tr("Choose images to process"), QString(),
        tr("Images (*.png *.jpg *.jpeg)"));
    if (files.isEmpty()) return;
    const QString folder = QFileDialog::getExistingDirectory(nullptr, tr("Save to"), QFileInfo(files.front()).absolutePath());
    if (!folder.isEmpty()) startImageBatch(files, folder);
}
bool QmlPlayerBridge::startImageBatch(const QStringList& files, const QString& folder) {
    auto& i = *impl_;
    if (i.imagePhase != Impl::ImagePhase::Idle) { emit notice(tr("A batch of images is already being processed"), true); return false; }
    if (i.chain.mode == engine::ChainMode::Node) {
        emit notice(tr("Image export works in list mode only; switch back to list mode to export"), true); return false;
    }
    if (files.isEmpty() || !QFileInfo(folder).isDir()) { emit notice(tr("Choose images and an existing output folder"), true); return false; }
    i.imageFiles = files; i.imageFolder = folder;
    i.imageIndex = -1; i.imageDone = 0; i.imageFailures = 0;
    i.imagePhase = Impl::ImagePhase::Opening; i.imageWaits = 0;
    veyra::log::info("image-batch", std::format("start files={} folder={}", files.size(), folder.toStdString()));
    emit imageBatchChanged();
    return true;
}
void QmlPlayerBridge::cancelImageBatch() {
    if (impl_->imagePhase == Impl::ImagePhase::Idle) return;
    impl_->imagePhase = Impl::ImagePhase::Idle;
    impl_->imageStatus = tr("Cancelled: %1 / %2 done").arg(impl_->imageDone).arg(impl_->imageFiles.size());
    veyra::log::info("image-batch", "cancelled");
    emit imageBatchChanged();
}
void QmlPlayerBridge::tickImageBatch() {
    auto& i = *impl_;
    if(!i.pendingScreenshot.isEmpty()){
        const QString written=QDir::fromNativeSeparators(QString::fromStdWString(i.snapshot.savedFramePath));
        const QString secondary=QDir::fromNativeSeparators(QString::fromStdWString(i.snapshot.savedFrameSecondaryPath));
        const QString hdr=QFileInfo(i.pendingScreenshot).path()+QLatin1Char('/')+QFileInfo(i.pendingScreenshot).completeBaseName()+QStringLiteral(".jxr");
        if(written==i.pendingScreenshot||written==hdr){
            i.lastScreenshot=written;i.pendingScreenshot.clear();
            veyra::log::info("ui-screenshot","saved path="+written.toStdString()+(secondary.isEmpty()?"":" secondary="+secondary.toStdString()));
            emit preferencesChanged();
            if(!secondary.isEmpty()){
                emit notice(tr("Saved both SDR and HDR screenshots: %1 + %2").arg(QDir::toNativeSeparators(written), QFileInfo(secondary).fileName()),false);
            }else if(i.snapshot.savedFrameConvertedToSdr){
                emit notice(tr("HDR screenshot auto-converted to SDR: %1").arg(QDir::toNativeSeparators(written)),false);
            }else{
                emit notice(tr("Screenshots are saved to: %1").arg(QDir::toNativeSeparators(written)),false);
            }
        }
        if(!i.pendingScreenshot.isEmpty()&&QDateTime::currentMSecsSinceEpoch()>i.pendingScreenshotDeadline){
            i.pendingScreenshot.clear();emit notice(tr("Image save not confirmed as complete; see diagnostics"),true);
        }
    }
    if(!i.pendingFrameExport.isEmpty()){
        const QString written=QDir::fromNativeSeparators(QString::fromStdWString(i.snapshot.savedFramePath));
        const QString secondary=QDir::fromNativeSeparators(QString::fromStdWString(i.snapshot.savedFrameSecondaryPath));
        QString path=i.pendingFrameExport;
        if(!QFileInfo(path).isFile())path=QFileInfo(path).path()+QLatin1Char('/')+QFileInfo(path).completeBaseName()+QStringLiteral(".jxr");
        const bool reported=i.snapshot.status.find(L"Saved")!=std::wstring::npos;
        const bool secondaryOk=secondary.isEmpty()||(QFileInfo(secondary).size()>0&&exportFileClosed(secondary));
        if(reported&&QFileInfo(path).size()>0&&exportFileClosed(path)&&secondaryOk){
            const bool valid=path.endsWith(QStringLiteral(".jxr"),Qt::CaseInsensitive)||!QImageReader(path).read().isNull();
            if(valid){
                i.pendingFrameExport.clear();
                exportCompletionNotice(exportCompletionSound(),++i.imageCompletionEvent,"image");
                if(!secondary.isEmpty()&&written==path){
                    emit notice(tr("Image exported (SDR + HDR): %1 + %2").arg(QDir::toNativeSeparators(path), QFileInfo(secondary).fileName()),false);
                }else{
                    emit notice(tr("Image export finished: %1").arg(QDir::toNativeSeparators(path)),false);
                }
            }
        }
        if(!i.pendingFrameExport.isEmpty()&&QDateTime::currentMSecsSinceEpoch()>i.pendingFrameDeadline){i.pendingFrameExport.clear();emit notice(tr("Image save not confirmed as complete; see diagnostics"),true);}
    }
    if (i.imagePhase == Impl::ImagePhase::Idle) return;
    auto fail = [&](const QString& why) {
        ++i.imageFailures;
        veyra::log::warn("image-batch", std::format("item failed index={} reason={}", i.imageIndex, why.toStdString()));
        emit notice(tr("Image not exported: %1 (%2)").arg(QFileInfo(i.imageFiles[i.imageIndex]).fileName(), why), true);
        i.imagePhase = Impl::ImagePhase::Opening; i.imageSession = 0;
    };
    const auto& s = i.snapshot;
    if (i.imagePhase == Impl::ImagePhase::Opening && i.imageSession == 0) {
        // Next item.
        if (++i.imageIndex >= i.imageFiles.size()) {
            i.imagePhase = Impl::ImagePhase::Idle;
            i.imageStatus = tr("%1 done, %2 failed").arg(i.imageDone).arg(i.imageFailures);
            veyra::log::info("image-batch", std::format("finished done={} failed={}", i.imageDone, i.imageFailures));
            emit imageBatchChanged();
            emit notice(i.imageStatus, i.imageFailures > 0);
            if(i.imageDone>0&&i.imageFailures==0)exportCompletionNotice(exportCompletionSound(),++i.imageCompletionEvent,"image-batch");
            return;
        }
        const QString input = i.imageFiles[i.imageIndex];
        i.imageTarget = QDir(i.imageFolder).filePath(QFileInfo(input).completeBaseName() + QStringLiteral("-veyra.png"));
        i.imageStatus = tr("Processing %1 / %2: %3").arg(i.imageIndex + 1).arg(i.imageFiles.size()).arg(QFileInfo(input).fileName());
        emit imageBatchChanged();
        if (!QFileInfo(input).isFile()) { fail(tr("The file does not exist")); return; }
        if (QFileInfo::exists(i.imageTarget)) { fail(tr("The output already exists; not overwriting")); return; }
        openPath(input);
        i.imageSession = i.openingSessionId ? i.openingSessionId : UINT64_MAX;
        i.imageWaits = 0;
        return;
    }
    ++i.imageWaits;
    if (i.imagePhase == Impl::ImagePhase::Opening) {
        if (s.sessionId == i.imageSession && s.failed) { fail(tr("Could not open")); return; }
        if (s.sessionId == i.imageSession && s.image && s.frames > 0 && !applying()) {
            impl_->engine.saveFrame(wideOf(QDir::toNativeSeparators(i.imageTarget)));
            i.imagePhase = Impl::ImagePhase::Saving; i.imageWaits = 0;
        } else if (i.imageWaits > 60 * 20) { fail(tr("Opening timed out")); }
        return;
    }
    // Saving: the engine writes on its own thread; HDR output becomes .jxr.
    QString written = i.imageTarget;
    if (!QFileInfo(written).isFile()) written = QFileInfo(i.imageTarget).path() + QLatin1Char('/') + QFileInfo(i.imageTarget).completeBaseName() + QStringLiteral(".jxr");
    if (QFileInfo(written).isFile() && QFileInfo(written).size() > 0 && s.status.find(L"Saved")!=std::wstring::npos && exportFileClosed(written)) {
        ++i.imageDone;
        veyra::log::info("image-batch", std::format("saved index={} path={}", i.imageIndex, written.toStdString()));
        i.imagePhase = Impl::ImagePhase::Opening; i.imageSession = 0;
        emit imageBatchChanged();
    } else if (i.imageWaits > 60 * 15) {
        fail(tr("Save timed out"));
    }
}

// --- export -----------------------------------------------------------------
// Poll the export job once per UI tick. Its snapshot is the source of the
// numbers below; nothing here keeps a parallel counter that could drift.
void QmlPlayerBridge::pollExport() {
    const auto& queue=impl_->exportQueue.queue();
    const bool changed=impl_->exportQueue.tick();
    impl_->exportSnapshot=queue.snapshot();
    const auto event=queue.successEvent();
    if(event&&event!=impl_->exportNotifiedBatch){
        impl_->exportNotifiedBatch=event;
        exportCompletionNotice(exportCompletionSound(),event,"video-batch");
        emit notice(uiText(queue.status()),false);
    }
    if(changed)emit exportChanged();
}

bool QmlPlayerBridge::exportRunning() const { return impl_->exportQueue.queue().busy(); }
bool QmlPlayerBridge::exportPaused() const {
    return impl_->exportSnapshot.state == engine::ExportState::Paused;
}
double QmlPlayerBridge::exportProgress() const { return impl_->exportSnapshot.progress; }
QString QmlPlayerBridge::exportStatus() const {
    if(impl_->exportSnapshot.active())return uiText(impl_->exportSnapshot.message);
    return uiText(impl_->exportQueue.queue().status());
}
QString QmlPlayerBridge::exportTarget() const { return utf8Of(impl_->exportOutput); }
int QmlPlayerBridge::exportEncoded() const { return int(impl_->exportSnapshot.encoded); }
int QmlPlayerBridge::exportGenerated() const { return int(impl_->exportSnapshot.generated); }
double QmlPlayerBridge::exportEtaSeconds() const { return impl_->exportSnapshot.etaSeconds; }
int QmlPlayerBridge::exportQueueCount() const { return int(std::count_if(impl_->exportQueue.queue().items().begin(),impl_->exportQueue.queue().items().end(),[](const auto& i){return i.state==engine::ExportItemState::Queued;})); }
int QmlPlayerBridge::exportQueueFailures() const { return int(impl_->exportQueue.queue().failures()); }
QString QmlPlayerBridge::exportQueueFailure() const { return uiText(impl_->exportSnapshot.lastQueueFailure); }

// HEVC or H.264: the engine's export entry takes this as a flag, so it is a real
// choice with a real effect rather than a label.
bool QmlPlayerBridge::exportHevc() const { return impl_->exportHevc; }
void QmlPlayerBridge::setExportHevc(bool value) {
    if (impl_->exportHevc == value) return;
    impl_->exportHevc = value;
    emit exportChanged();
}

// Export bitrate: 0 means the encoder's constant-quality default, which is what
// the engine's exportBitrateMbps field documents.
int QmlPlayerBridge::exportBitrateMbps() const { return int(impl_->exportBitrateMbps); }
void QmlPlayerBridge::setExportBitrateMbps(int value) {
    const uint32_t want = uint32_t(std::clamp(value, 0, 300));
    if (impl_->exportBitrateMbps == want) return;
    impl_->exportBitrateMbps = want;
    emit exportChanged();
}

int QmlPlayerBridge::exportRateControl() const { return int(impl_->exportRateControl); }
void QmlPlayerBridge::setExportRateControl(int value) {
    if (value < 0 || value > 2) return;
    const auto want = static_cast<sink::ExportRateControl>(value);
    if (impl_->exportRateControl == want) return;
    impl_->exportRateControl = want;
    emit exportChanged();
}

QString QmlPlayerBridge::exportPresetName() const {
    return impl_->exportPresetName.empty() ? tr("Current playback settings") : utf8Of(impl_->exportPresetName);
}

int QmlPlayerBridge::exportSrTargetIndex() const {
    return impl_->exportResolutionIndex;
}
void QmlPlayerBridge::setExportSrTargetIndex(int index) {
    if (index < -1 || index > 6 || impl_->exportResolutionIndex == index) return;
    impl_->exportResolutionIndex = index;
    emit exportChanged();
}

double QmlPlayerBridge::exportTrimStart() const { return impl_->exportTrimStartSeconds; }
void QmlPlayerBridge::setExportTrimStart(double seconds) {
    if (!std::isfinite(seconds)) return;
    const double duration = impl_->snapshot.duration;
    const double end = impl_->exportTrimEndSeconds > 0.0 ? impl_->exportTrimEndSeconds : duration;
    const double maxStart = end > 0.05 ? end - 0.05 : 0.0;
    const double value = std::clamp(seconds, 0.0, std::max(0.0, maxStart));
    if (std::abs(impl_->exportTrimStartSeconds - value) < 0.0005) return;
    const auto selected=impl_->exportQueue.selectedId();
    if(selected&&!impl_->exportQueue.queue().setTrim(selected,value,impl_->exportTrimEndSeconds))return;
    impl_->exportTrimStartSeconds = value;
    emit exportChanged();
}

double QmlPlayerBridge::exportTrimEnd() const { return impl_->exportTrimEndSeconds; }
void QmlPlayerBridge::setExportTrimEnd(double seconds) {
    if (!std::isfinite(seconds)) return;
    const double duration = impl_->snapshot.duration;
    const double sourceEnd = duration > 0.0 ? duration : seconds;
    const double value = std::clamp(seconds, 0.0, std::max(0.0, sourceEnd));
    const double start = impl_->exportTrimStartSeconds;
    if (value > 0.0 && value <= start + 0.05) return;
    if (std::abs(impl_->exportTrimEndSeconds - value) < 0.0005) return;
    const auto selected=impl_->exportQueue.selectedId();
    if(selected&&!impl_->exportQueue.queue().setTrim(selected,impl_->exportTrimStartSeconds,value))return;
    impl_->exportTrimEndSeconds = value;
    emit exportChanged();
}

QString QmlPlayerBridge::srTargetLabel() const {
    if(engine::deblurVideoSr(settings().videoSrQuality))return tr("Source size");
    switch (srTargetIndex()) {
    case 1: return QStringLiteral("2K");
    case 2: return QStringLiteral("4K");
    case 3: return QStringLiteral("8K");
    case 4: return QStringLiteral("5K");
    case 5: return QStringLiteral("6K");
    case 6: return QStringLiteral("7K");
    default: return tr("Source size");
    }
}

// G2a (deep-perf 2026-11-30). Measured 2026-11-30 (RTX 5070, 1440p monitor, 1080p source,
// RTX Video SR + NR + VFG High 2X): SR to QHD instead of 4K took 4.7 % less GPU time and the
// present became 1:1. Following picks the smallest listed target that covers the monitor the
// main window is on (QHD on 1440p, 4K on 4K or 3440x1440); picking a size turns it off.
bool QmlPlayerBridge::srTargetFollowDisplay() const {
    return impl_->prefs.value(QStringLiteral("srTargetFollowDisplay")).toBool();
}
void QmlPlayerBridge::setSrTargetFollowDisplay(bool follow) {
    if (follow == srTargetFollowDisplay()) { if (follow) applyDisplaySrTarget(); return; }
    const auto previous=impl_->prefs;
    impl_->prefs[QStringLiteral("srTargetFollowDisplay")] = follow;
    if(!impl_->savePrefs()){
        impl_->prefs=previous;
        return;
    }
    if (follow) applyDisplaySrTarget();
    emit settingsChanged();
}
int QmlPlayerBridge::applyDisplaySrTarget() {
    if (!srTargetFollowDisplay()) return 0;
    QSize size;
    MONITORINFO info{sizeof(info)};
    const auto monitor=MonitorFromWindow(impl_->videoWindow,MONITOR_DEFAULTTOPRIMARY);
    if(monitor&&GetMonitorInfoW(monitor,&info))
        size=QSize(info.rcMonitor.right-info.rcMonitor.left,info.rcMonitor.bottom-info.rcMonitor.top);
    if(size.isEmpty())return 0;
    struct Choice { int index; int width, height; };
    static constexpr Choice choices[] = {{1, 2560, 1440}, {2, 3840, 2160}, {4, 5120, 2880}, {5, 6144, 3456}, {6, 7168, 4032}, {3, 7680, 4320}};
    int index = 3;
    for (const auto& c : choices)
        if (c.width >= size.width() && c.height >= size.height()) { index = c.index; break; }
    if (index != srTargetIndex()) {
        veyra::log::info("sr-target", std::format("follow display: monitor {}x{} -> SR target index {}", size.width(), size.height(), index));
        setSrTargetIndex(index);
    }
    return index;
}

int QmlPlayerBridge::srTargetIndex() const {
    // UI IDs 1/2/3 remain 2K/4K/8K; append 4/5/6 for 5K/6K/7K.
    switch (settings().srTarget) {
    case pipeline::SrTarget::Qhd: return 1;
    case pipeline::SrTarget::Uhd4K: return 2;
    case pipeline::SrTarget::Uhd8K: return 3;
    case pipeline::SrTarget::Uhd5K: return 4;
    case pipeline::SrTarget::Uhd6K: return 5;
    case pipeline::SrTarget::Uhd7K: return 6;
    }
    return 0;
}
void QmlPlayerBridge::setSrTargetIndex(int index) {
    if(index<1||index>6)return;
    auto s = settings();
    pipeline::SrTarget want = pipeline::SrTarget::Uhd4K;
    switch (index) {
    case 1: want = pipeline::SrTarget::Qhd; break;
    case 2: want = pipeline::SrTarget::Uhd4K; break;
    case 3: want = pipeline::SrTarget::Uhd8K; break;
    case 4: want = pipeline::SrTarget::Uhd5K; break;
    case 5: want = pipeline::SrTarget::Uhd6K; break;
    case 6: want = pipeline::SrTarget::Uhd7K; break;
    default: break;
    }
    if (s.srTarget == want) return;
    s.srTarget = want;
    impl_->commit(std::move(s));
    emit settingsChanged();
}

QVariantList QmlPlayerBridge::presetChoices() const {
    // One list for both kinds; the label carries the distinction so the export page
    // can offer "any preset" without a second control.
    QVariantList out;
    out << QVariantMap{{"id", QStringLiteral("-1")}, {"label", tr("Current playback settings")}};
    const auto& entries = impl_->facade.presets().entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        QVariantMap item;
        item["id"] = QString::number(i);
        item["label"] = utf8Of(entries[i].name)
                        + (entries[i].kind == engine::ChainMode::Node ? tr(" · node") : QString());
        item["disabled"] = entries[i].kind == engine::ChainMode::Node;
        out << item;
    }
    return out;
}

void QmlPlayerBridge::pauseExport(bool paused) {
    impl_->exportJob.pause(paused);
    pollExport();
}

QString QmlPlayerBridge::formatTime(double seconds) const { return mmss(seconds); }

QString QmlPlayerBridge::diagnosticsReport() const {
    // Engine-reported values, plus the fork identity on the first line.
    // A diagnostic that guesses a measurement is worse than none.
    const auto& s = impl_->snapshot;
    QStringList lines;
    lines << tr("Version: Veyra - CodyKoInABox Edition (experimental), not an official Veyra release");
    lines << tr("Status: %1").arg(uiText(s.status));
    lines << tr("Source: %1x%2 rotated %3° nominal %4 fps")
                 .arg(s.sourceWidth).arg(s.sourceHeight).arg(s.sourceRotationDegrees)
                 .arg(s.nominalSourceFps, 0, 'f', 2);
    if (s.scanoutStatsSupported && s.scanoutFps) {
        QString line = tr("Display FPS: %1 (1% low %2 · dropped %3 · repeated %4)")
                           .arg(*s.scanoutFps, 0, 'f', 2)
                           .arg(s.scanoutLow1Fps ? QString::number(*s.scanoutLow1Fps, 'f', 2) : QStringLiteral("—"))
                           .arg(s.scanoutSlotCountsKnown ? QString::number(qulonglong(s.scanoutDrops)) : QStringLiteral("—"))
                           .arg(s.scanoutSlotCountsKnown ? QString::number(qulonglong(s.scanoutRepeats)) : QStringLiteral("—"));
        if (s.displayLockActive) line += QStringLiteral(" [DisplayLock]");
        lines << line;
    } else {
        QString line = tr("Display FPS: Not measured");
        if (s.displayLockActive) line += QStringLiteral(" [DisplayLock]");
        lines << line;
    }
    lines << tr("Submit FPS: %1").arg(s.submissionFps ? QString::number(*s.submissionFps, 'f', 2) : tr("Not measured"));
    lines << tr("Late: now %1 ms / P95 %2 ms").arg(s.lateMs, 0, 'f', 2).arg(s.lateP95Ms, 0, 'f', 2);
    lines << tr("Scheduling wait P95: %1 ms").arg(s.schedulingWaitP95Ms, 0, 'f', 2);
    lines << tr("Processing CPU P95: %1 ms").arg(s.processCpuP95Ms, 0, 'f', 2);
    lines << tr("Present CPU P95: %1 ms").arg(s.presentCpuP95Ms, 0, 'f', 2);
    lines << tr("Frames: processed %1, generated %2").arg(s.frames).arg(s.generated);
    lines << tr("NR evaluate %1 / NVOF %2").arg(s.nrEvaluated).arg(s.nvofExecuted);
    if (s.capture) {
        lines << tr("Capture: received %1, dropped %2, rate %3 fps")
                     .arg(s.captureReceived).arg(s.captureDropped).arg(s.captureFps, 0, 'f', 2);
    }
    if (!s.backendWarning.empty()) lines << tr("Backend warning: %1").arg(uiText(s.backendWarning));
    if (!s.colorStatus.empty()) lines << tr("Color: %1").arg(uiText(s.colorStatus));
    if (!s.videoHdrStatus.empty()) lines << tr("Video HDR: %1").arg(uiText(s.videoHdrStatus));
    return lines.join(QLatin1Char('\n'));
}


} // namespace veyra::ui
