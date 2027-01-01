// QML bridge: Playback responsibilities.
#include "../QmlPlayerBridge_p.h"
#include "../LiveTranslation.h"

#include <QCollator>
#include <QRegularExpression>
#include <regex>
#include "veyra/media/M3uPlaylist.h"
#include "veyra/pipeline/NrReuse.h"
#include "veyra/ui/NetworkHistory.h"

namespace veyra::ui {
// --- playback ---------------------------------------------------------------
QString QmlPlayerBridge::statusText() const {
    const auto& snapshot = impl_->snapshot;
    if (snapshot.captureDriverWaitMs) {
        return tr("采集卡驱动响应缓慢（已等待 %1 秒）。可以停止采集或退出 Veyra。")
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
        return behind<1 ? tr("直播") : QStringLiteral("−")+mmss(behind);
    }
    return mmss(impl_->snapshot.position);
}
QString QmlPlayerBridge::durationText() const {
    return impl_->snapshot.network.live ? tr("直播") : mmss(impl_->snapshot.duration);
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
    if(impl_->liveKind==QLatin1String("url"))return tr("网络视频 · %1").arg(impl_->liveLabel);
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
// reported submissions for XeSS (AppShell: "SDK提交（非屏幕实测）").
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
// "fps": the frame rate we submitted, not the verb 提交 of a form (the catalog
// lookup ignores context unless an entry has one).
QString QmlPlayerBridge::submitFpsLabel() const { return xessPresenting(impl_->snapshot) ? tr("SDK 提交", "fps") : tr("提交", "fps"); }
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
            return tr("真实上屏帧率（窗口合成，基于 DXGI 刷新统计）· 上屏丢帧 %1 · 重复 %2")
                .arg(drops, repeats);
        }
        return tr("真实上屏帧率（独立翻转，基于 DXGI 刷新统计）· 上屏丢帧 %1 · 重复 %2")
            .arg(drops, repeats);
    }
    return tr("允许撕裂或 XeSS 模式下 Windows 无法直接统计真实上屏");
}
QString QmlPlayerBridge::scanoutLowFpsHint() const {
    return tr("仅统计最近 10 秒真实上屏间隔的最慢 1% 均值（折算为帧率），不混用提交帧率；需要约 10 秒上屏记录，允许撕裂或 XeSS 模式下无法统计");
}
double QmlPlayerBridge::lateMs() const { return impl_->snapshot.lateMs; }
double QmlPlayerBridge::lateP95Ms() const { return impl_->snapshot.lateP95Ms; }
QString QmlPlayerBridge::metricsSummary() const {
    const auto& s = impl_->snapshot;
    // Submit FPS, named as such: it is what we handed to the presenter, not what
    // the panel scanned out. There is no "display FPS" because we cannot measure
    // one, and a number we did not measure must not be shown as if we had.
    if (!s.submissionFps) return tr("未测量");
    return tr("提交 %1").arg(*s.submissionFps, 0, 'f', 1);
}
bool QmlPlayerBridge::nrActive() const { return impl_->snapshot.nrActive; }
bool QmlPlayerBridge::nrAutoActive() const {return impl_->snapshot.nrAutoActive;}
int QmlPlayerBridge::nrAutoPercent() const {return int(impl_->snapshot.nrAutoPercent);}
QString QmlPlayerBridge::nrAutoStatus() const {
    const auto& s=impl_->snapshot;
    if(s.nrAutoActive)return tr("NR 自动 %1% · %2×%3").arg(s.nrAutoPercent).arg(s.nrAutoWidth).arg(s.nrAutoHeight);
    if(s.nrAutoStatus==L"自动NR实例池不可用，保留1080p NR")return tr("自动 NR 实例池不可用，保留固定 1080p 档");
    if(!s.nrAutoStatus.empty())return tr("当前配置未启用自动 NR，保留固定 1080p 档");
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
        const QString state=every==0?tr("跟得上，每帧都推理"):tr("每 %1 帧复用 1 帧").arg(every);
        // No running count: hours of play reach millions of frames.
        return s.nrReuseAutomatic?tr("自动 · ")+state:state;
    }
    const auto& why=s.nrReuseUnavailable;
    if(why.empty())return {};
    QString reason;
    if(why=="not a realtime preview graph"||why=="still image")reason=tr("只在实时预览生效");
    else if(why=="NR not created")reason=tr("NR 未运行");
    else if(why=="NVIDIA NGX NR only")reason=tr("仅支持英伟达 NR");
    else if(why=="SDR only")reason=tr("HDR 处理时不复用");
    else if(why=="NR motion must use optical flow")reason=tr("NR 运动来源需为光流");
    else if(why=="NR split across SR")reason=tr("NR 分在超分前后时不复用");
    else if(why=="protection between NR stages")reason=tr("NR 层之间有保护区域时不复用");
    else if(why=="node mode")reason=tr("节点模式暂不支持");
    else if(why=="automatic NR size pool")reason=tr("自动 NR 尺寸开启时不复用");
    else if(why=="NR fine-tune absolute limits")reason=tr("开启画质限幅时逐帧推理");
    else reason=tr("资源不足");
    return tr("未生效：")+reason;
}
bool QmlPlayerBridge::srActive() const { return impl_->snapshot.srActive; }
bool QmlPlayerBridge::fgActive() const { return impl_->snapshot.fgActive; }
bool QmlPlayerBridge::captureRecovering() const { return impl_->snapshot.captureRecovering; }
double QmlPlayerBridge::captureFps() const { return impl_->snapshot.captureFps; }
double QmlPlayerBridge::captureDropped() const { return double(impl_->snapshot.captureDropped); }
QString QmlPlayerBridge::backendWarning() const {
    const auto& snapshot=impl_->snapshot;
    if(snapshot.running&&snapshot.nrPreparing&&snapshot.backendWarning.empty())
        return tr("正在准备 RX 7000 NR，当前显示未应用 NR 的画面。");
    return uiText(snapshot.backendWarning);
}

// --- commands ---------------------------------------------------------------
void QmlPlayerBridge::openFileDialog() {
    veyra::log::info("qml-file", "openFileDialog entered");
    const QString path = QFileDialog::getOpenFileName(
        nullptr, tr("打开视频或图片"), QString(),
        tr("媒体文件 (*.mp4 *.mkv *.mov *.avi *.webm *.ts *.m2ts *.strm *.m3u *.m3u8 *.jpg *.jpeg *.png *.bmp *.webp);;M3U 播放列表 (*.m3u *.m3u8);;所有文件 (*)"));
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
        emit notice(dir > 0 ? tr("已是播放列表最后一项") : tr("已是播放列表第一项"), false);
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
        emit notice(tr("当前文件夹没有更多可切换的媒体文件"), false);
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
        emit notice(dir > 0 ? tr("已是当前文件夹最后一集") : tr("已是当前文件夹第一集"), false);
        return false;
    }
    openPath(QDir::toNativeSeparators(siblings[targetIdx].absoluteFilePath()));
    return true;
}
void QmlPlayerBridge::addPlaylistFilesDialog() {
    const auto paths = QFileDialog::getOpenFileNames(nullptr, tr("添加文件到播放列表"), {},
        tr("媒体文件 (*.mp4 *.mkv *.mov *.avi *.webm *.ts *.m2ts *.mts *.m4v *.wmv *.mpg *.mpeg *.vob *.flv *.ogv *.asf *.3gp *.strm *.m3u *.m3u8 *.jpg *.jpeg *.png *.bmp *.webp);;M3U 播放列表 (*.m3u *.m3u8);;所有文件 (*)"));
    if (!paths.isEmpty()) { impl_->playlist->addPaths(paths); emit playlistRequested(); }
}
void QmlPlayerBridge::addPlaylistFolderDialog() {
    const auto path = QFileDialog::getExistingDirectory(nullptr, tr("导入文件夹到播放列表"));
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
    if (path.isEmpty()) return;
    const bool network = media::networkMediaInput(wideOf(path));
    if (network) {
        const auto classified = media::classifyOnlineUrl(path);
        if (classified.supported()) {
            openOnlineStreamUrl(classified, startupFullscreen);
            return;
        }
    }
    if (!network && PlaylistModel::isM3uFile(path)) {
        importM3uFileInternal(path, /*autoPlayFirst=*/true, startupFullscreen);
        return;
    }
    openDirectPath(path, startupFullscreen);
}

void QmlPlayerBridge::openDirectPath(const QString& path, bool startupFullscreen) {
    if (path.isEmpty() || !acceptSourceRequest(startupFullscreen)) return;
    stopOnlineStreamSession(false);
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
            emit notice(tr("无法读取 STRM 文件：%1").arg(QFileInfo(path).fileName()), true);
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
            emit notice(tr("STRM 文件为空或未包含有效播放地址"), true);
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
    // The same address again (play after its end or a failure) keeps the source resolution stated for it.
    const bool sameAddress = network && impl_->liveKind == QLatin1String("url") && impl_->sourceLabel == wide;
    impl_->sourceLabel = wide;
    impl_->liveKind.clear();
    impl_->liveLabel.clear();
    const auto channelInfo = (network && impl_->playlist)
        ? impl_->playlist->playbackInfoFor(openTarget)
        : PlaylistModel::PlaybackInfo{};
    if(network){
        impl_->liveKind=QStringLiteral("url");
        if (!strmDisplayName.isEmpty()) impl_->liveLabel = strmDisplayName;
        else if (channelInfo.hasCustomTitle && !channelInfo.title.isEmpty()) impl_->liveLabel = channelInfo.title;
        else impl_->liveLabel = QUrl(openTarget).host();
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
    if(!network || fromLocalStrm) {
        rememberSource(QStringLiteral("file"), path);
    } else if (const auto protectedAddr = ProtectedNetworkAddress::protect(wide)) {
        const QString summaryLabel = (channelInfo.hasCustomTitle && !channelInfo.title.isEmpty())
            ? channelInfo.title
            : PlaylistModel::networkLabel(openTarget);
        rememberSource(QStringLiteral("network"), summaryLabel, utf8Of(protectedAddr->storage()));
    }
    if (impl_->preOpen) impl_->preOpen();
    if (!sameAddress && impl_->selectSrSource(network ? QString() : openTarget)) emit settingsChanged();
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
    // Per-channel HTTP headers / User-Agent from imported M3U playlist; always reset when absent
    // so channel-specific headers, DASH audio URLs, fallback lists, and 403 refresh hooks never bleed into subsequent opens.
    options.audioPath.clear();
    options.network.refreshCallback.reset();
    options.network.fallbackEndpoints.clear();
    options.network.onlineDirectStream = false;
    options.network.userAgent = network ? wideOf(channelInfo.userAgent) : std::wstring{};
    options.network.requestHeaders = network ? wideOf(channelInfo.requestHeaders) : std::wstring{};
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
        emit notice(tr("请输入有效的 HTTP、HTTPS、RTSP、RTP 或 UDP 视频地址"),true);return false;
    }
    const QString encoded = url.adjusted(QUrl::RemoveFragment).toString(QUrl::FullyEncoded);
    if (const auto classified = media::classifyOnlineUrl(encoded); classified.supported()) {
        return openOnlineStreamUrl(classified, false);
    }
    if (media::looksLikeM3uUrl(wideOf(encoded))) {
        return importM3uUrlInternal(encoded, /*autoPlayFirst=*/true, /*fallbackDirectStream=*/true, false);
    }
    openDirectPath(encoded, false);return true;
}

void QmlPlayerBridge::bringToFront() {
    // Windows 只允许前台进程直接 SetForegroundWindow。点击发生在浏览器里，
    // Veyra 是后台进程，所以第一次调用会被拒绝（任务栏闪烁）。
    // 依次尝试：直接调用 -> 挂到前台线程 -> TOPMOST 切换强制改 Z 序。
    for (QWindow* w : QGuiApplication::topLevelWindows()) {
        if (!w->isVisible() || w->flags().testFlag(Qt::Tool) || w->objectName() == QLatin1String("playlistWindow")) continue;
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

        // 系统仍拒绝：短暂置顶再取消，强制改变 Z 序后再抢一次前台。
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
    if (impl_->liveKind == QLatin1String("url") &&
        (s.transport == T::Ended || s.transport == T::Failed ||
         (s.transport == T::Paused && s.duration <= 0 && !s.network.timeshiftEnabled))) {
        if ((impl_->onlineFailed || !impl_->onlineSourcePageUrl.isEmpty()) && retryLastOnlineStream()) return;
        openNetworkAddress(QString::fromStdWString(impl_->sourceLabel));
        return;
    }
    if (!s.running && impl_->onlineFailed && !impl_->lastOnlineAttemptUrl.isEmpty()) {
        retryLastOnlineStream();
        return;
    }
    // Capture cards and streams pause too (field request 2026-10-02): the engine stops
    // reading and enhancing, keeps the last picture and resets the source's queue, so
    // play resumes with the newest frame rather than a backlog. The connection stays up.
    if (s.capture && s.running) {
        const bool pause = s.transport == T::Playing;
        impl_->engine.pause(pause);
        if (pause) suspendGameSub();
        veyra::log::info("ui-transport", pause ? "live pause" : "live resume");
        emit notice(pause ? tr("已暂停：画面停在当前帧，不再处理新画面；点播放继续") : tr("已继续"), false);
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
    stopOnlineStreamSession(false);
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
        emit notice(tr("只能打开本地文件"), true);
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
    // Releasing the key returns to whatever the 显示 page chose (off or split).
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
    if (!hasSource()) { emit notice(tr("没有正在播放的画面，无法截图"), true); return false; }
    if (screenshotBusy()) { emit notice(tr("请等待当前图片导出完成"), true); return false; }
    const QString folder = screenshotDirectory();
    if (!QDir().mkpath(folder)) { emit notice(tr("截图目录不可用：%1").arg(folder), true); return false; }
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
    parts << tr("缓冲 %1 s").arg(n.bufferedSeconds, 0, 'f', 1);
    parts << (n.downloadBytesPerSecond > 0 ? tr("下载 %1 MB/s").arg(n.downloadBytesPerSecond / 1048576.0, 0, 'f', 1)
                                           : tr("下载 —"));
    parts << tr("重连 %1").arg(n.reconnects);
    if (const uint64_t lost = std::max(n.corruptPackets, n.corruptFrames); lost > 0) parts << tr("丢包 %1").arg(qulonglong(lost));
    return parts.join(QStringLiteral(" · "));
}
QString QmlPlayerBridge::networkNotice() const {
    const auto& n = impl_->snapshot.network;
    return n.active ? uiText(n.message) : QString();
}


} // namespace veyra::ui
