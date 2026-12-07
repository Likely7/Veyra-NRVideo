// QML bridge: Playback responsibilities.
#include "../QmlPlayerBridge_p.h"
#include "../LiveTranslation.h"

#include <QCollator>
#include <QRegularExpression>
#include <regex>
#include "veyra/pipeline/NrReuse.h"
#include "veyra/ui/NetworkHistory.h"

namespace veyra::ui {
// --- playback ---------------------------------------------------------------
QString QmlPlayerBridge::statusText() const {
    const auto& snapshot = impl_->snapshot;
    if (snapshot.captureDriverWaitMs) {
        return tr("The capture card driver is slow to respond (%1 s). You can stop capture or close Veyra.")
            .arg(snapshot.captureDriverWaitMs / 1000);
    }
    return uiText(snapshot.status);
}
bool QmlPlayerBridge::running() const { return impl_->snapshot.running; }
bool QmlPlayerBridge::paused() const { return impl_->snapshot.transport == engine::TransportState::Paused; }
bool QmlPlayerBridge::failed() const { return impl_->snapshot.failed; }
bool QmlPlayerBridge::isImage() const { return impl_->snapshot.image; }
bool QmlPlayerBridge::isCapture() const { return impl_->snapshot.capture; }
bool QmlPlayerBridge::hasSource() const { return impl_->snapshot.running || impl_->snapshot.image; }
bool QmlPlayerBridge::openingSource() const { return impl_->openingSource; }
bool QmlPlayerBridge::captureEnhancementLoading() const { return impl_->snapshot.captureEnhancementLoading && !impl_->snapshot.failed; }
bool QmlPlayerBridge::nrPreparing() const { return impl_->snapshot.running && impl_->snapshot.nrPreparing && !impl_->snapshot.failed; }
double QmlPlayerBridge::position() const { return impl_->snapshot.position; }
double QmlPlayerBridge::duration() const { return impl_->snapshot.duration; }
double QmlPlayerBridge::progress() const {
    const auto& n=impl_->snapshot.network;
    if (n.timeshiftEnabled&&n.timeshiftEndSeconds>n.timeshiftStartSeconds) {
        const double span=n.timeshiftEndSeconds-n.timeshiftStartSeconds;
        return std::clamp((position()-n.timeshiftStartSeconds)/span,0.0,1.0);
    }
    const double d = impl_->snapshot.duration;
    return d > 0.01 ? std::clamp(impl_->snapshot.position / d, 0.0, 1.0) : 0.0;
}
QString QmlPlayerBridge::positionText() const {
    const auto& n=impl_->snapshot.network;
    if(n.timeshiftEnabled&&n.timeshiftEndSeconds>n.timeshiftStartSeconds) {
        const double behind=std::max(0.0,n.timeshiftEndSeconds-position());
        return behind<1 ? tr("Live") : QStringLiteral("−")+mmss(behind);
    }
    return mmss(impl_->snapshot.position);
}
QString QmlPlayerBridge::durationText() const {
    return impl_->snapshot.network.live ? tr("Live") : mmss(impl_->snapshot.duration);
}
bool QmlPlayerBridge::timelineSeekable() const {
    const auto& n=impl_->snapshot.network;
    return n.live ? n.timeshiftEnabled&&n.timeshiftEndSeconds>n.timeshiftStartSeconds : duration()>0&&!isCapture();
}
QVariantMap QmlPlayerBridge::liveTimeshift() const {
    const auto& n=impl_->snapshot.network;
    return {{"enabled",n.timeshiftEnabled},{"available",n.live&&timelineSeekable()},
            {"start",n.timeshiftStartSeconds},{"end",n.timeshiftEndSeconds}};
}
double QmlPlayerBridge::timelineSeconds(double fraction) const {
    const auto& n=impl_->snapshot.network;
    fraction=std::clamp(fraction,0.0,1.0);
    if(n.timeshiftEnabled)return n.timeshiftStartSeconds+fraction*(n.timeshiftEndSeconds-n.timeshiftStartSeconds);
    return fraction*duration();
}
void QmlPlayerBridge::returnToLive() {
    if(!impl_->snapshot.network.timeshiftEnabled||!timelineSeekable()) return;
    seekTo(impl_->snapshot.network.timeshiftEndSeconds);
    if(paused())togglePlayPause();
}

// --- source -----------------------------------------------------------------
QString QmlPlayerBridge::sourceName() const {
    if (impl_->sourceLabel.empty()) return QString();
    if(impl_->liveKind==QLatin1String("url"))return tr("Network video · %1").arg(impl_->liveLabel);
    return QFileInfo(utf8Of(impl_->sourceLabel)).fileName();
}
QString QmlPlayerBridge::sourceSummary() const {
    const auto& s = impl_->snapshot;
    if (!s.sourceWidth) return QString();
    // Reported values only: no upscaling claim, no invented bit depth.
    return QStringLiteral("%1x%2").arg(s.sourceWidth).arg(s.sourceHeight);
}

int QmlPlayerBridge::sourceWidth() const { return int(impl_->snapshot.sourceWidth); }
int QmlPlayerBridge::sourceHeight() const { return int(impl_->snapshot.sourceHeight); }
double QmlPlayerBridge::sourceFps() const { return impl_->snapshot.nominalSourceFps; }
int QmlPlayerBridge::sourceRotation() const { return impl_->snapshot.sourceRotationDegrees; }
int QmlPlayerBridge::previewRotation() const { return int(impl_->engine.previewView().userQuarterTurns)*90; }
void QmlPlayerBridge::rotatePictureClockwise() {
    if(impl_->screenCropPreview||!hasSource()||!impl_->engine.rotatePreviewClockwise(impl_->snapshot.sessionId))return;
    // An in-progress protection selection uses the previous coordinate system.
    beginProtectionDraw(QString());
    tickSubtitles();
    veyra::log::info("ui-rotation",std::format("session={} clockwise={}",impl_->snapshot.sessionId,previewRotation()));
    emit compareChanged();
}
double QmlPlayerBridge::sourceAspect() const {
    const auto& s = impl_->snapshot;
    // A known DAR already includes SAR/rotation. With no DAR, rotate the coded
    // extent as the presenter does; phone files can omit SAR yet carry a matrix.
    engine::PreviewView view;
    view.displayAspect=s.sourceDisplayAspect;
    view.rotationDegrees=s.sourceRotationDegrees;
    return view.aspect(float(s.sourceWidth),float(s.sourceHeight));
}

// --- live performance -------------------------------------------------------
// XeSS generates inside the provider: the engine only submits source frames,
// so its own rate would read 60 while the SDK presents 120. Show the provider's
// reported submissions for XeSS (AppShell: "SDK submissions (non-screen testing)").
static bool xessPresenting(const engine::PlayerSnapshot& s) {
    return s.fgActive && s.applied.frameGenerationBackend == engine::FrameGenerationBackend::XeSS &&
        s.metrics.flow.xessSdkSubmitFps > 0;
}
double QmlPlayerBridge::submitFps() const {
    const auto& s = impl_->snapshot;
    return xessPresenting(s) ? s.metrics.flow.xessSdkSubmitFps : s.submissionFps.value_or(0.0);
}
bool QmlPlayerBridge::submitFpsKnown() const { return xessPresenting(impl_->snapshot) || impl_->snapshot.submissionFps.has_value(); }
// Our own presents only: while the XeSS SDK presents its frames itself the
// intervals between them are not observed here, so there is no 1% low.
double QmlPlayerBridge::submitLowFps() const { return submitLowFpsKnown() ? *impl_->snapshot.submissionLow1Fps : 0.0; }
bool QmlPlayerBridge::submitLowFpsKnown() const { return !xessPresenting(impl_->snapshot) && impl_->snapshot.submissionLow1Fps.has_value(); }
QString QmlPlayerBridge::submitFpsLabel() const { return xessPresenting(impl_->snapshot) ? tr("SDK submit") : tr("Submit"); }
bool QmlPlayerBridge::scanoutStatsActive() const {
    const auto& s = impl_->snapshot;
    return !xessPresenting(s) && s.scanoutStatsSupported && s.scanoutFps.has_value();
}
bool QmlPlayerBridge::scanoutFpsKnown() const { return scanoutStatsActive(); }
double QmlPlayerBridge::scanoutFps() const { return scanoutStatsActive() ? *impl_->snapshot.scanoutFps : 0.0; }
bool QmlPlayerBridge::scanoutLowFpsKnown() const {
    return scanoutStatsActive() && impl_->snapshot.scanoutDisplayLow1Fps.has_value();
}
double QmlPlayerBridge::scanoutLowFps() const {
    return scanoutLowFpsKnown() ? *impl_->snapshot.scanoutDisplayLow1Fps : 0.0;
}
bool QmlPlayerBridge::scanoutComposed() const { return impl_->snapshot.scanoutComposed; }
double QmlPlayerBridge::scanoutDrops() const {
    const auto& s = impl_->snapshot;
    return s.scanoutSlotCountsKnown ? double(s.scanoutDrops) : -1.0;
}
double QmlPlayerBridge::scanoutRepeats() const {
    const auto& s = impl_->snapshot;
    return s.scanoutSlotCountsKnown ? double(s.scanoutRepeats) : -1.0;
}
QString QmlPlayerBridge::scanoutFpsHint() const {
    const auto& s = impl_->snapshot;
    if (scanoutStatsActive()) {
        const QString drops = s.scanoutSlotCountsKnown ? QString::number(qulonglong(s.scanoutDrops)) : QStringLiteral("—");
        const QString repeats = s.scanoutSlotCountsKnown ? QString::number(qulonglong(s.scanoutRepeats)) : QStringLiteral("—");
        if (s.scanoutComposed) {
            return tr("True display frame rate (windowed composition, DXGI refresh stats) · Scanout drops %1 · Repeats %2")
                .arg(qulonglong(s.scanoutDrops)).arg(qulonglong(s.scanoutRepeats));
        }
        return tr("True display frame rate (independent flip, DXGI refresh stats) · Scanout drops %1 · Repeats %2")
            .arg(qulonglong(s.scanoutDrops)).arg(qulonglong(s.scanoutRepeats));
    }
    return tr("Windows cannot directly measure true display scanout in Allow tearing or XeSS mode");
}
QString QmlPlayerBridge::scanoutLowFpsHint() const {
    return tr("Average of the slowest 1% of true display scanout intervals over the last 10 s (converted to FPS), never mixed with submission rate; requires ~10 s of scanout samples and is unavailable in Allow Tearing or XeSS mode");
}
double QmlPlayerBridge::lateMs() const { return impl_->snapshot.lateMs; }
double QmlPlayerBridge::lateP95Ms() const { return impl_->snapshot.lateP95Ms; }
QString QmlPlayerBridge::metricsSummary() const {
    const auto& s = impl_->snapshot;
    // Submit FPS, named as such: it is what we handed to the presenter, not what
    // the panel scanned out. There is no "display FPS" because we cannot measure
    // one, and a number we did not measure must not be shown as if we had.
    if (!s.submissionFps) return tr("Not measured");
    return tr("Submit %1").arg(*s.submissionFps, 0, 'f', 1);
}
bool QmlPlayerBridge::nrActive() const { return impl_->snapshot.nrActive; }
bool QmlPlayerBridge::nrAutoActive() const {return impl_->snapshot.nrAutoActive;}
int QmlPlayerBridge::nrAutoPercent() const {return int(impl_->snapshot.nrAutoPercent);}
QString QmlPlayerBridge::nrAutoStatus() const {
    const auto& s=impl_->snapshot;
    if(s.nrAutoActive)return tr("Auto NR %1% · %2×%3").arg(s.nrAutoPercent).arg(s.nrAutoWidth).arg(s.nrAutoHeight);
    if(s.nrAutoStatus==L"Auto NR instance pool unavailable; keeping 1080p NR")return tr("Auto NR instance pool unavailable; keeping the fixed 1080p policy");
    if(!s.nrAutoStatus.empty())return tr("Auto NR is inactive for this configuration; keeping the fixed 1080p policy");
    return {};
}
// NR inference reuse: what the running preview graph actually does. Nothing
// while the mode is off or nothing plays; a reason when the mode is on but
// this chain cannot reuse (EnhanceGraph::nrReuseIneligibility, ASCII).
bool QmlPlayerBridge::nrReuseActive() const { return impl_->snapshot.nrReuseActive; }
QString QmlPlayerBridge::nrReuseStatus() const {
    const auto& s=impl_->snapshot;
    if(settings().nrReuse==engine::NrReuseMode::Off)return {};
    if(s.nrReuseActive){
        const unsigned every=pipeline::NrReuseScheduler::framesPerReuse(s.nrReuseLevel);
        const QString state=every==0?tr("keeping up, inferring every frame"):tr("reusing 1 frame in %1").arg(every);
        // No running count: hours of play reach millions of frames.
        return s.nrReuseAutomatic?tr("Automatic · ")+state:state;
    }
    const auto& why=s.nrReuseUnavailable;
    if(why.empty())return {};
    QString reason;
    if(why=="not a realtime preview graph"||why=="still image")reason=tr("live preview only");
    else if(why=="NR not created")reason=tr("NR is not running");
    else if(why=="NVIDIA NGX NR only")reason=tr("NVIDIA NR only");
    else if(why=="SDR only")reason=tr("not used for HDR processing");
    else if(why=="NR motion must use optical flow")reason=tr("the NR motion source must be optical flow");
    else if(why=="NR split across SR")reason=tr("not used when NR is split around super resolution");
    else if(why=="protection between NR stages")reason=tr("not used with protected areas between NR layers");
    else if(why=="node mode")reason=tr("not available in node mode yet");
    else if(why=="automatic NR size pool")reason=tr("not used with automatic NR size");
    else if(why=="NR fine-tune absolute limits")reason=tr("Run inference on every frame while picture limits are enabled");
    else reason=tr("not enough resources");
    return tr("Inactive: ")+reason;
}
bool QmlPlayerBridge::srActive() const { return impl_->snapshot.srActive; }
bool QmlPlayerBridge::fgActive() const { return impl_->snapshot.fgActive; }
bool QmlPlayerBridge::captureRecovering() const { return impl_->snapshot.captureRecovering; }
double QmlPlayerBridge::captureFps() const { return impl_->snapshot.captureFps; }
double QmlPlayerBridge::captureDropped() const { return double(impl_->snapshot.captureDropped); }
QString QmlPlayerBridge::backendWarning() const {
    const auto& snapshot=impl_->snapshot;
    if(snapshot.running&&snapshot.nrPreparing&&snapshot.backendWarning.empty())
        return tr("Preparing RX 7000 NR. Video continues without NR during startup.");
    return uiText(snapshot.backendWarning);
}

// --- commands ---------------------------------------------------------------
void QmlPlayerBridge::openFileDialog() {
    veyra::log::info("qml-file", "openFileDialog entered");
    const QString path = QFileDialog::getOpenFileName(
        nullptr, tr("Open a video or image"), QString(),
        tr("Media Files (*.mp4 *.mkv *.mov *.avi *.webm *.ts *.m2ts *.strm *.jpg *.jpeg *.png *.bmp *.webp);;All Files (*)"));
    veyra::log::info("qml-file", path.isEmpty() ? "openFileDialog cancelled" : "openFileDialog selected file");
    if (!path.isEmpty()) openPath(path);
}
int QmlPlayerBridge::thumbnailGeneration() const { return impl_->thumbnailGeneration; }

QObject* QmlPlayerBridge::playlist() const { return impl_->playlist; }
void QmlPlayerBridge::showPlaylist() { emit playlistRequested(); }
bool QmlPlayerBridge::playAdjacentTrack(int delta) {
    if (delta == 0) return false;
    const int dir = delta > 0 ? 1 : -1;
    // Prefer the active playlist when it has multiple tracks.
    if (impl_->playlist && impl_->playlist->count() > 1 && impl_->playlist->currentIndex() >= 0) {
        if (dir > 0 ? impl_->playlist->next() : impl_->playlist->previous()) return true;
        emit notice(dir > 0 ? tr("Already at the end of the playlist") : tr("Already at the start of the playlist"), false);
        return false;
    }
    // Single-file playback: naturally step through sibling media in the same folder.
    const QString currentPath = impl_->playlistPath;
    if (currentPath.isEmpty()) return false;
    const QFileInfo currentInfo(currentPath);
    if (!currentInfo.isFile()) return false;
    static const QSet<QString> imageExts{"jpg", "jpeg", "png", "bmp", "webp"};
    const bool currentIsImage = imageExts.contains(currentInfo.suffix().toLower());
    const QDir dirObj = currentInfo.absoluteDir();
    QFileInfoList entries = dirObj.entryInfoList(QDir::Files | QDir::Readable, QDir::NoSort);
    QFileInfoList siblings;
    siblings.reserve(entries.size());
    for (const auto& info : entries) {
        if (!PlaylistModel::supported(info.absoluteFilePath())) continue;
        const bool itemIsImage = imageExts.contains(info.suffix().toLower());
        if (itemIsImage != currentIsImage) continue;
        siblings.push_back(info);
    }
    if (siblings.size() <= 1) {
        emit notice(tr("No other media files to switch to in this folder"), false);
        return false;
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(siblings.begin(), siblings.end(), [&](const QFileInfo& a, const QFileInfo& b) {
        return collator.compare(a.fileName(), b.fileName()) < 0;
    });
    const QString currentKey = QDir::cleanPath(currentInfo.absoluteFilePath()).toCaseFolded();
    int currentIdx = -1;
    for (int k = 0; k < siblings.size(); ++k) {
        if (QDir::cleanPath(siblings[k].absoluteFilePath()).toCaseFolded() == currentKey) {
            currentIdx = k;
            break;
        }
    }
    if (currentIdx < 0) return false;
    const int targetIdx = currentIdx + dir;
    if (targetIdx < 0 || targetIdx >= siblings.size()) {
        emit notice(dir > 0 ? tr("Already at the last file in this folder") : tr("Already at the first file in this folder"), false);
        return false;
    }
    openPath(QDir::toNativeSeparators(siblings[targetIdx].absoluteFilePath()));
    return true;
}
void QmlPlayerBridge::addPlaylistFilesDialog() {
    const auto paths = QFileDialog::getOpenFileNames(nullptr, tr("Add files to playlist"), {},
        tr("Media Files (*.mp4 *.mkv *.mov *.avi *.webm *.ts *.m2ts *.mts *.m4v *.wmv *.mpg *.mpeg *.vob *.flv *.ogv *.asf *.3gp *.strm *.jpg *.jpeg *.png *.bmp *.webp);;All Files (*)"));
    if (!paths.isEmpty()) { impl_->playlist->addPaths(paths); emit playlistRequested(); }
}
void QmlPlayerBridge::addPlaylistFolderDialog() {
    const auto path = QFileDialog::getExistingDirectory(nullptr, tr("Import folder into playlist"));
    if (!path.isEmpty()) { impl_->playlist->addPaths({path}); emit playlistRequested(); }
}
void QmlPlayerBridge::openDroppedUrls(const QList<QUrl>& urls) {
    // A single file on the video retains drag-to-open. Folder/multi-file drops
    // append to the playlist; dropping inside PlaylistWindow always appends.
    if (urls.size() == 1) {
        const QUrl url = urls.front();
        if(!url.isLocalFile()){openUrl(url);return;}
        if (url.isLocalFile() && !QFileInfo(url.toLocalFile()).isDir()) { openUrl(url); return; }
    }
    impl_->playlist->addUrls(urls);
    emit playlistRequested();
}
void QmlPlayerBridge::tickPlaylist() {
    const auto& s = impl_->snapshot;
    using T = engine::TransportState;
    if (!impl_->playlistSession) return;
    const bool network = impl_->liveKind == QLatin1String("url");
    if (!network && (!impl_->liveKind.isEmpty() || utf8Of(impl_->sourceLabel) != impl_->playlistPath)) {
        impl_->playlistSession = 0; impl_->playlist->setPlayback({}, {}); return;
    }
    if (s.sessionId != impl_->playlistSession) return; // Ignore old session snapshots after open.
    if (s.capture || s.remotePlay) { impl_->playlistSession = 0; impl_->playlist->setPlayback({}, {}); return; }
    QString state = QStringLiteral("stopped");
    switch (s.transport) {
    case T::Opening: state = QStringLiteral("opening"); break;
    case T::Playing: state = s.image ? QStringLiteral("image") : QStringLiteral("playing"); break;
    case T::Paused: state = QStringLiteral("paused"); break;
    case T::Ended: state = QStringLiteral("ended"); break;
    case T::Failed: state = QStringLiteral("failed"); break;
    default: break;
    }
    impl_->playlist->setPlayback(impl_->playlistPath, state);
    if (network) {
        if (!s.failed && s.metrics.flow.counters.realPresented > 0 && impl_->networkHistorySession != s.sessionId) {
            impl_->networkHistorySession = s.sessionId;
            if (const auto address = ProtectedNetworkAddress::protect(impl_->sourceLabel)) {
                impl_->facade.noteRecentNetwork(*address);
                impl_->playlist->noteNetworkAddress(*address);
                emit recentFilesChanged();
            } else {
                veyra::log::warn("playlist", "network playback address could not be protected");
            }
        }
        return; // Network playback never triggers local automatic advance.
    }
    if (s.transport != T::Ended || s.failed || s.image || impl_->openingSource ||
        impl_->playlistCompletedSession == s.sessionId) return;
    impl_->playlistCompletedSession = s.sessionId;
    // Wait for this GUI tick to finish, then recheck the engine session. A stop,
    // new file, or live source selected in between must cancel auto-advance.
    QTimer::singleShot(0, this, [this, session = s.sessionId] {
        const auto latest = impl_->engine.snapshot();
        if (impl_->playlistSession == session && latest.sessionId == session &&
            latest.transport == T::Ended && !latest.failed && !latest.image && impl_->liveKind.isEmpty())
            impl_->playlist->advanceAfterEnd();
    });
}

bool QmlPlayerBridge::acceptSourceRequest(bool startupFullscreen) {
    if (startupFullscreen && !impl_->startupFullscreen.awaitingSession()) return false;
    if (!startupFullscreen) impl_->startupFullscreen.cancel();
    applyDisplaySrTarget();
    return true;
}

void QmlPlayerBridge::bindOpeningSession(bool startupFullscreen) {
    impl_->openingSessionId = impl_->engine.snapshot().sessionId;
    if (startupFullscreen) impl_->startupFullscreen.bind(impl_->openingSessionId);
}

void QmlPlayerBridge::openPath(const QString& path) { openPath(path, false); }

void QmlPlayerBridge::openMedia(const QString& path, double startPositionSec,
                                const QString& subtitlePath) {
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) return;
    openPath(trimmed, false);
    if (startPositionSec >= 0.0) {
        if (startPositionSec >= 0.5 && impl_->openingSessionId) {
            impl_->resumeSession = impl_->openingSessionId;
            impl_->resumeAt = startPositionSec;
        } else {
            impl_->resumeSession = 0;
            impl_->resumeAt = 0.0;
        }
    }
    const QString sub = subtitlePath.trimmed();
    if (!sub.isEmpty()) {
        loadSubtitleFile(sub);
    }
}

void QmlPlayerBridge::openPath(const QString& path, bool startupFullscreen) {
    const bool live = path.startsWith(QLatin1String("capture:")) || path.startsWith(QLatin1String("capture2:")) || path.startsWith(QLatin1String("screen:"));
    if (!live) {
        qInfo("file and network playback removed from this fork");
        return;
    }
    if (path.isEmpty() || !acceptSourceRequest(startupFullscreen)) return;
    QString openTarget = path;
    std::wstring sidecarHint;
    QString strmDisplayName;
    bool network = media::networkMediaInput(wideOf(openTarget));
    if (!network && QFileInfo(path).isDir()) {
        impl_->playlist->addPaths({path}); emit playlistRequested(); return;
    }
    // Resolve .strm pointer files (Kodi/Emby/Jellyfin/CloudDrive style) while keeping
    // the local .strm folder as sidecar subtitle & sibling episode context.
    if (!network && QFileInfo(path).suffix().compare(QLatin1String("strm"), Qt::CaseInsensitive) == 0) {
        QFile strmFile(path);
        if (!strmFile.open(QIODevice::ReadOnly)) {
            emit notice(tr("Unable to read STRM file: %1").arg(QFileInfo(path).fileName()), true);
            return;
        }
        const QByteArray raw = strmFile.read(16384);
        QString content = QString::fromUtf8(raw);
        if (content.startsWith(QChar(0xFEFF))) content.remove(0, 1);
        QString resolved;
        for (const QString& rawLine : content.split(QRegularExpression(QStringLiteral("\\r?\\n")))) {
            const QString line = rawLine.trimmed();
            if (line.isEmpty() || line.startsWith(u'#')) continue;
            resolved = line;
            break;
        }
        if (resolved.isEmpty()) {
            emit notice(tr("STRM file is empty or contains no valid media URL"), true);
            return;
        }
        sidecarHint = wideOf(path);
        strmDisplayName = QFileInfo(path).completeBaseName();
        if (media::networkMediaInput(wideOf(resolved))) {
            openTarget = resolved;
            network = true;
        } else {
            QFileInfo targetInfo(resolved);
            openTarget = targetInfo.isRelative()
                ? QDir::toNativeSeparators(QDir(QFileInfo(path).absolutePath()).filePath(resolved))
                : QDir::toNativeSeparators(resolved);
            network = media::networkMediaInput(wideOf(openTarget));
        }
        veyra::log::info("ui-strm", std::format("resolved strm={} network={}", QFileInfo(path).fileName().toStdString(), network ? 1 : 0));
    }
    const std::wstring wide = wideOf(openTarget);
    const bool fromLocalStrm = !sidecarHint.empty();
    impl_->screenCropPreview = false;
    endExclusionMove(false);
    impl_->exclusionSelected=-1;
    if ((!network || fromLocalStrm) && PlaylistModel::supported(path) && !impl_->playlist->containsPath(path)) impl_->playlist->addPaths({path});
    impl_->playlistPath = path;
    impl_->playlist->setPlayback(path, QStringLiteral("opening"));
    rememberPosition(true);
    impl_->exportQueue.setSelectedId(0);
    ++impl_->liveOpenGen; impl_->pendingLiveText.clear();   // a waiting live open is dropped
    impl_->exportTrimStartSeconds = 0.0;
    impl_->exportTrimEndSeconds = 0.0;
    emit exportChanged();
    emit mediaOpenRequested();
    impl_->openingSource = true;
    impl_->openingSessionId = 0;
    impl_->sourceLabel = wide;
    impl_->liveKind.clear();
    impl_->liveLabel.clear();
    if(network){
        impl_->liveKind=QStringLiteral("url");
        impl_->liveLabel=!strmDisplayName.isEmpty() ? strmDisplayName : QUrl(openTarget).host();
    }
    ++impl_->thumbnailGeneration;
    emit thumbnailSourceChanged(network?QString():openTarget);
    emit thumbnailGenerationChanged();
    if (!network || fromLocalStrm) {
        impl_->facade.noteRecentFile(wideOf(path));
        emit recentFilesChanged();
    }
    // Switch to a page with a video area, then settle the native window's
    // geometry, and only then open. The presenter samples the window's client
    // size once at initialisation; opening before that point is what produced a
    // 1x1 swapchain.
    if (impl_->currentPage.isEmpty() || impl_->currentPage == QLatin1String("home"))
        emit navigate(QStringLiteral("pro"));
    if(!network || fromLocalStrm)rememberSource(QStringLiteral("file"), path);
    if (impl_->preOpen) impl_->preOpen();
    auto options = impl_->options;
    options.softwareDecode = impl_->prefString("decode") == QLatin1String("software");
    options.hardwareDecodeOnly = impl_->prefString("decode") == QLatin1String("hardware");
    options.deinterlace=deinterlaceAvailable()&&impl_->prefBool("deinterlace",true);
    // Network / server playback (#48): read at open, like the decode choice above.
    options.network.level=media::networkBufferLevelFromId(impl_->prefString("networkBuffer").toStdString());
    options.network.startupPrebufferSeconds=impl_->prefs.value(QStringLiteral("networkPrebuffer"),-1).toInt();
    options.network.autoReconnect=impl_->prefBool("networkAutoReconnect",true);
    options.network.timeshiftSeconds=impl_->prefInt("networkTimeshift",0);
    options.network.corrupt=media::corruptPolicyFromId(impl_->prefString("networkCorrupt").toStdString());
    // "HLG auto-detect", read at open like the options above. Stored as an int
    // preference; older builds wrote a bool, which prefInt maps to 0/1, clamped 0..2.
    options.iptvHlgMode = static_cast<source::IptvHlgMode>(iptvHlgMode());
    impl_->engine.open(impl_->videoWindow, wide, options);
    bindOpeningSession(startupFullscreen);
    impl_->playlistSession = impl_->openingSessionId;
    impl_->resumeSession = 0;
    if ((!network || fromLocalStrm) && (impl_->prefBool("rememberPosition", true) || impl_->prefBool("autoResume", false))) {
        const auto saved = impl_->prefs.value("positions").toMap().value(path).toMap();
        if (!saved.isEmpty()) { impl_->resumeSession = impl_->openingSessionId; impl_->resumeAt = saved.value("at").toDouble(); }
    }
    refreshSubtitles(network ? std::wstring{} : wide, sidecarHint);
}

bool QmlPlayerBridge::deinterlaceAvailable() const { return media::FFmpegDeinterlacer::available(); }
void QmlPlayerBridge::openNetworkDialog(){emit navigate(QStringLiteral("network"));}
bool QmlPlayerBridge::openNetworkAddress(const QString& address){
    const QString trimmed = address.trimmed();
    const QUrl url(trimmed,QUrl::StrictMode);
    const bool datagram = url.scheme()==QLatin1String("rtp") || url.scheme()==QLatin1String("udp");
    if(!url.isValid()||url.host().isEmpty()||(datagram&&url.port()<=0)
       ||!media::networkMediaInput(wideOf(url.scheme()+QStringLiteral(":")))){
        emit notice(tr("Enter a valid HTTP, HTTPS, RTSP, RTP, or UDP video URL."),true);return false;
    }
    openPath(url.adjusted(QUrl::RemoveFragment).toString(QUrl::FullyEncoded));return true;
}

void QmlPlayerBridge::bringToFront() {
    // Windows only allows foreground processes to setForegroundWindow directly. The click happens in the browser,
    // Veyra is a background process, so the first call will be rejected (taskbar flashes).
    // Try in this order: direct call -> hang to the foreground thread -> TOPMOST switch to force Z order change.
    for (QWindow* w : QGuiApplication::topLevelWindows()) {
        if (!w->isVisible() || w->flags().testFlag(Qt::Tool)) continue;
        const auto hwnd = reinterpret_cast<HWND>(w->winId());
        if (hwnd == nullptr) continue;

        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        w->show();
        w->raise();
        w->requestActivate();
        if (SetForegroundWindow(hwnd)) {
            log::info("playback-server", "window brought to front");
            break;
        }

        const HWND fg = GetForegroundWindow();
        const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
        const DWORD selfThread = GetCurrentThreadId();
        if (fgThread != 0 && fgThread != selfThread) {
            AttachThreadInput(selfThread, fgThread, TRUE);
            SetForegroundWindow(hwnd);
            AttachThreadInput(selfThread, fgThread, FALSE);
        }
        if (GetForegroundWindow() == hwnd) {
            log::info("playback-server", "window brought to front");
            break;
        }

        // The system still refuses: put it on top briefly and then cancel it, force the Z order to change and then grab the front desk again.
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(hwnd);
        if (GetForegroundWindow() == hwnd) {
            log::info("playback-server", "window brought to front (topmost)");
        } else {
            log::warn("playback-server", "window could not be activated; flashing instead");
            FlashWindow(hwnd, TRUE);
        }
        break;
    }
}

void QmlPlayerBridge::togglePlayPause() {
    // AppShell's Play button: a paused session is still "running" (the worker
    // stays alive), so the decision must come from the transport state.
    const auto& s = impl_->snapshot;
    using T = engine::TransportState;
    if (s.image || s.transport == T::Opening || s.transport == T::Stopping) return;
    if(impl_->liveKind==QLatin1String("url")&&(s.transport==T::Ended||
       (s.transport==T::Paused&&s.duration<=0&&!s.network.timeshiftEnabled))){
        openNetworkAddress(QString::fromStdWString(impl_->sourceLabel));return;
    }
    // Capture cards and streams pause too (field request 2026-10-02): the engine stops
    // reading and enhancing, keeps the last picture and resets the source's queue, so
    // play resumes with the newest frame rather than a backlog. The connection stays up.
    if (s.capture && s.running) {
        const bool pause = s.transport == T::Playing;
        impl_->engine.pause(pause);
        if (pause) suspendGameSub();
        veyra::log::info("ui-transport", pause ? "live pause" : "live resume");
        emit notice(pause ? tr("Paused: the picture holds on the current frame and no new frames are processed; press play to continue") : tr("Resumed"), false);
        return;
    }
    if (!s.running || s.transport == T::Ended) {
        // Only a real file is reopened; device/stream labels are not paths.
        const QString file = QString::fromStdWString(impl_->sourceLabel);
        if (!file.isEmpty() && QFileInfo(file).isFile()) openPath(file);
        return;
    }
    const bool pause = s.transport == T::Playing;
    if (!pause && !restoreNrLabPreview()) return;
    impl_->engine.pause(pause);
    if (pause) suspendGameSub();
    veyra::log::info("ui-transport", pause ? "pause" : "resume");
}
void QmlPlayerBridge::setPaused(bool pause) {
    const auto& s = impl_->snapshot;
    using T = engine::TransportState;
    if (s.image || s.transport == T::Opening || s.transport == T::Stopping) return;
    if (pause) {
        if (s.running && s.transport == T::Playing) {
            impl_->engine.pause(true);
            suspendGameSub();
            veyra::log::info("ui-transport", "pause");
        }
        return;
    }
    if (s.running && s.transport == T::Paused) {
        impl_->engine.pause(false);
        veyra::log::info("ui-transport", "resume");
        return;
    }
    if (!s.running || s.transport == T::Ended) {
        const QString file = QString::fromStdWString(impl_->sourceLabel);
        if (!file.isEmpty() && (QFileInfo(file).isFile() || media::networkMediaInput(impl_->sourceLabel))) {
            openPath(file);
        }
    }
}
QJsonObject QmlPlayerBridge::playbackStatus() const {
    const auto& s = impl_->snapshot;
    using T = engine::TransportState;
    QString state = QStringLiteral("idle");
    if (impl_->openingSource || s.transport == T::Opening) {
        state = QStringLiteral("opening");
    } else if (s.transport == T::Playing) {
        state = QStringLiteral("playing");
    } else if (s.transport == T::Paused) {
        state = QStringLiteral("paused");
    } else if (s.transport == T::Ended || s.transport == T::Stopping || s.transport == T::Failed ||
               (!s.running && !impl_->sourceLabel.empty())) {
        state = QStringLiteral("stopped");
    }
    const QString currentPath = utf8Of(impl_->sourceLabel);
    const double pos = std::max(0.0, s.position);
    const double dur = std::max(0.0, s.duration);
    const bool ended = (s.transport == T::Ended && !s.failed);
    const int playlistIndex = impl_->playlist ? impl_->playlist->currentIndex() : -1;
    const int playlistCount = impl_->playlist ? impl_->playlist->count() : 0;
    const bool autoAdvance = impl_->playlist ? impl_->playlist->autoAdvance() : true;
    return QJsonObject{
        {QStringLiteral("state"), state},
        {QStringLiteral("path"), currentPath},
        {QStringLiteral("positionSec"), pos},
        {QStringLiteral("durationSec"), dur},
        {QStringLiteral("paused"), s.transport == T::Paused},
        {QStringLiteral("ended"), ended},
        {QStringLiteral("playlistIndex"), playlistIndex},
        {QStringLiteral("playlistCount"), playlistCount},
        {QStringLiteral("autoAdvance"), autoAdvance},
    };
}
void QmlPlayerBridge::stopPlayback() {
    suspendGameSub();
    impl_->startupFullscreen.cancel();
    impl_->screenCropPreview = false;
    flushHdrMemory();
    impl_->playlistSession = 0;
    impl_->playlist->setPlayback(impl_->playlistPath, QStringLiteral("stopped"));
    rememberPosition(true);
    ++impl_->liveOpenGen; impl_->pendingLiveText.clear();
    impl_->openingSource = false;
    impl_->openingSessionId = 0;
    impl_->engine.stop();
    stopPs5Control();
}
void QmlPlayerBridge::seekTo(double seconds) {
    if(!timelineSeekable())return;
    if(!restoreNrLabPreview())return;
    suspendGameSub();
    liveTranslation_->setPlayback(impl_->snapshot.sessionId, false, true);
    impl_->engine.seek(seconds);
}
void QmlPlayerBridge::seekBy(double seconds) {
    seekTo(std::max(0.0, impl_->snapshot.position + seconds));
}
void QmlPlayerBridge::openUrl(const QUrl& url) {
    if(!url.isLocalFile()){openNetworkAddress(url.toString(QUrl::FullyEncoded));return;}
    if (!url.isLocalFile()) {
        emit notice(tr("Only local files can be opened"), true);
        return;
    }
    // Opened inside the drop, as AppShell's WM_DROPFILES does.
    veyra::log::info("ui-drop", url.toLocalFile().toStdString());
    openPath(QDir::toNativeSeparators(url.toLocalFile()));
}
void QmlPlayerBridge::logUi(const QString& channel, const QString& text) {
    const std::string c = channel.toStdString();
    veyra::log::info(c.c_str(), text.toStdString());
}
namespace {
QRegion roundedRectRegion(const QRect& rect, int radius) {
    if (rect.isEmpty()) return {};
    const int r = std::min({std::max(0, radius), rect.width() / 2, rect.height() / 2});
    if (r <= 0) return QRegion(rect);
    QRegion region;
    if (rect.height() > 2 * r)
        region += QRect(rect.left(), rect.top() + r, rect.width(), rect.height() - 2 * r);
    const double rf = double(r);
    for (int i = 0; i < r; ++i) {
        const double dy = rf - (double(i) + 0.5);
        const double hx = std::sqrt(std::max(0.0, rf * rf - dy * dy));
        const int inset = std::max(0, int(std::ceil(rf - hx - 0.35)));
        const int w = rect.width() - 2 * inset;
        if (w <= 0) continue;
        region += QRect(rect.left() + inset, rect.top() + i, w, 1);
        region += QRect(rect.left() + inset, rect.bottom() - i, w, 1);
    }
    return region;
}
} // namespace

void QmlPlayerBridge::setWindowMask(QObject* window, const QRectF& rect, qreal radius, const QRectF& extraRect) {
    auto* w = qobject_cast<QWindow*>(window);
    if (!w) return;
    QRegion region = roundedRectRegion(rect.toAlignedRect(), int(std::lround(std::max(0.0, double(radius)))));
    const QRect extra = extraRect.toAlignedRect();
    if (!extra.isEmpty()) region += extra;
    w->setMask(region);
}
void QmlPlayerBridge::holdOriginal(bool held) {
    // Releasing the key returns to whatever the display page chose (off or split).
    if (held) impl_->engine.comparison(1, false);
    else impl_->engine.comparison(impl_->compareMode, impl_->compareBase, float(impl_->compareSplit));
    veyra::log::info("ui-compare", held ? "hold original on" : "hold original off");
}
void QmlPlayerBridge::stepFrame(int direction) {
    // A frame step is a small seek. The engine owns the real frame duration, so
    // this is honest about being approximate rather than pretending to be exact.
    if (!direction) return;
    if (!restoreNrLabPreview()) return;
    impl_->engine.seek(std::max(0.0, impl_->snapshot.position + (direction > 0 ? 1.0 / 60.0 : -1.0 / 60.0)));
}

bool QmlPlayerBridge::screenshotBusy() const {
    return !impl_->pendingScreenshot.isEmpty() || !impl_->pendingFrameExport.isEmpty() || imageBatchActive();
}

bool QmlPlayerBridge::takeScreenshot() {
    if (!hasSource()) { emit notice(tr("Nothing is playing, so no screenshot can be taken"), true); return false; }
    if (screenshotBusy()) { emit notice(tr("Wait for the current image export to finish"), true); return false; }
    const QString folder = screenshotDirectory();
    if (!QDir().mkpath(folder)) { emit notice(tr("Screenshot folder unavailable: %1").arg(folder), true); return false; }
    const QString name = QStringLiteral("veyra-%1.png")
                             .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
    const QString path = QDir(folder).filePath(name);
    uint64_t revision=0;
    if(!restoreNrLabPreview(&revision))return false;
    const QString modeStr = hdrScreenshotMode();
    const auto hdrMode = modeStr == QLatin1String("both") ? sink::HdrScreenshotMode::Both
        : modeStr == QLatin1String("hdr") ? sink::HdrScreenshotMode::HdrOnly
        : sink::HdrScreenshotMode::AutoSdr;
    impl_->engine.saveFrame(wideOf(QDir::toNativeSeparators(path)),revision,hdrMode);
    impl_->pendingScreenshot=path;
    impl_->pendingScreenshotDeadline=QDateTime::currentMSecsSinceEpoch()+30000;
    impl_->lastScreenshot.clear();
    veyra::log::info("ui-screenshot", "requested path=" + path.toStdString());
    emit preferencesChanged();
    return true;
}

// ---- network / server playback (#48) ------------------------------------------------
bool QmlPlayerBridge::networkActive() const { return impl_->snapshot.network.active; }
bool QmlPlayerBridge::networkHolding() const {
    const auto& n = impl_->snapshot.network;
    return n.active && (n.holding() || n.state == media::NetworkStats::State::Reconnecting);
}
QString QmlPlayerBridge::networkSummary() const {
    const auto& n = impl_->snapshot.network;
    if (!n.active) return {};
    QStringList parts;
    parts << tr("Buffer %1 s").arg(n.bufferedSeconds, 0, 'f', 1);
    parts << (n.downloadBytesPerSecond > 0 ? tr("Download %1 MB/s").arg(n.downloadBytesPerSecond / 1048576.0, 0, 'f', 1)
                                           : tr("Download —"));
    parts << tr("Reconnects %1").arg(n.reconnects);
    if (const uint64_t lost = std::max(n.corruptPackets, n.corruptFrames); lost > 0) parts << tr("Lost %1").arg(qulonglong(lost));
    return parts.join(QStringLiteral(" · "));
}
QString QmlPlayerBridge::networkNotice() const {
    const auto& n = impl_->snapshot.network;
    return n.active ? uiText(n.message) : QString();
}


} // namespace veyra::ui
