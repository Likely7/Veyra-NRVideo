// QML bridge: Recording responsibilities.
#include "../QmlPlayerBridge_p.h"
#include "veyra/engine/MicrophoneCapture.h"
#include "veyra/ui/PlaybackServer.h"

namespace veyra::ui {
// --- live recording of the processed picture --------------------------------
// The engine owns the encoder and the file; this side only starts, stops and
// shows the state. The 3 second countdown is an interface animation and runs
// before the request is sent.
QString QmlPlayerBridge::recordingDirectory() const {
    const QString chosen = impl_->prefString("recordDir");
    if (!chosen.isEmpty()) return chosen;
    const QString videos = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    return QDir(videos.isEmpty() ? QDir::homePath() : videos).filePath(QStringLiteral("Veyra"));
}
// 0 = automatic from the picture size and frame rate (LiveRecorder).
int QmlPlayerBridge::recordingBitrateMbps() const { return std::clamp(impl_->prefInt("recordBitrateMbps", 0), 0, 400); }
int QmlPlayerBridge::recordingFpsLimit() const { return std::clamp(impl_->prefInt("recordFps", 0), 0, 240); }
bool QmlPlayerBridge::recordingHevc() const { return impl_->prefBool("recordHevc", false); }
bool QmlPlayerBridge::recordingAudio() const { return impl_->prefBool("recordAudio", true); }
bool QmlPlayerBridge::recording() const { return impl_->recordingState.value("active").toBool(); }
QVariantMap QmlPlayerBridge::recordingState() const { return impl_->recordingState; }
void QmlPlayerBridge::updateRecordingHud(const QVariantMap& state) {
    updateCaptureHud(state);
}

bool QmlPlayerBridge::recordingMicrophone() const { return impl_->prefBool("recordMic", false); }
QString QmlPlayerBridge::recordingMicrophoneId() const { return impl_->prefString("recordMicDevice"); }
bool QmlPlayerBridge::recordingMicrophoneTrack() const { return impl_->prefBool("recordMicTrack", false); }
QVariantList QmlPlayerBridge::microphoneDevices() const { return impl_->microphones; }
bool QmlPlayerBridge::replayEnabled() const { return impl_->prefBool("replayEnabled", false); }
int QmlPlayerBridge::replaySeconds() const { return std::clamp(impl_->prefInt("replaySeconds", 60), 15, 600); }
QVariantMap QmlPlayerBridge::replayState() const { return impl_->replayState; }

// 设置 → 录制: what a recording and the replay buffer both follow.
engine::RecordingSettings QmlPlayerBridge::recordingOptions() const {
    engine::RecordingSettings options;
    options.directory = wideOf(recordingDirectory());
    options.bitrateMbps = uint32_t(recordingBitrateMbps());
    options.hevc = recordingHevc();
    options.fpsLimit = uint32_t(std::max(0, recordingFpsLimit()));
    options.cfr = impl_->prefBool("recordCfr", false);
    options.audio = recordingAudio();
    options.microphone = recordingMicrophone();
    options.microphoneId = recordingMicrophoneId().toStdWString();
    options.microphoneTrack = recordingMicrophoneTrack();
    options.splitSeconds = uint32_t(std::clamp(impl_->prefInt("recordSplitSeconds", 0), 0, 86400));
    options.splitBytes = uint64_t(std::clamp(impl_->prefInt("recordSplitMiB", 0), 0, 1048576)) << 20;
    // NVENC tuning (设置 → 录制): two-pass and psycho-visual AQ, both off by default.
    options.multipass = uint32_t(std::clamp(impl_->prefInt("recordMultipass", 0), 0, 2));
    options.psychoAq = impl_->prefBool("recordPsychoAq", false);
    options.includeOverlays = impl_->prefBool("recordGameSubHud", true);
    options.replaySeconds = uint32_t(replaySeconds());
    // Tests only: a small memory cap shows what the cap does.
    if (const int mb = qEnvironmentVariableIntValue("VEYRA_TEST_REPLAY_MEMORY_MB"); mb > 0) options.replayMemoryBytes = uint64_t(mb) << 20;
    return options;
}

// Every start and stop names its trigger, and a shortcut also the key the
// shortcut map was offered just before (field report 2026-11-08: recording
// toggled on and off around clicks and window activation, and the log could not
// tell a key from the 专业 button).
// (A template so the private Impl's key record is passed without naming it.)
template <class Key>
static void logRecordingRequest(const char* what, const QString& source, const QString& binding, const Key& k, const char* outcome) {
    std::string detail;
    if (source.startsWith(QStringLiteral("shortcut"))) {
        const qint64 age = k.atMs ? QDateTime::currentMSecsSinceEpoch() - k.atMs : -1;
        const QKeySequence pressed(QKeyCombination(Qt::KeyboardModifiers(k.modifiers & ~Qt::KeypadModifier), Qt::Key(k.key)));
        detail = std::format(" binding={}",binding.toStdString());
        if(age>=0&&age<=1000&&pressed==QKeySequence(binding,QKeySequence::PortableText)){
            detail += std::format(" key={} vk=0x{:X} scan=0x{:X} repeat={} receiver={} ageMs={}",
                                  binding.toStdString(),k.virtualKey,k.scanCode,k.autoRepeat,k.window.toStdString(),age);
        }else detail += " keyEvent=unobserved";
    }
    veyra::log::info("ui-record", std::format("{} source={}{} {}", what, source.isEmpty() ? std::string("unnamed") : source.toStdString(), detail, outcome));
}
bool QmlPlayerBridge::startRecording(const QString& source) {
    const QString binding=source==QLatin1String("shortcut")?shortcuts().value("record").toString():QString();
    if (recording()) { logRecordingRequest("start", source, binding, impl_->lastShortcutKey, "refused=already-recording"); emit notice(tr("录制已在进行中"), true); return false; }
    if (!hasSource()) { logRecordingRequest("start", source, binding, impl_->lastShortcutKey, "refused=no-source"); emit notice(tr("没有正在播放的画面，无法录制"), true); return false; }
    logRecordingRequest("start", source, binding, impl_->lastShortcutKey, "requested");
    std::wstring error;
    auto options=recordingOptions();
    if (!impl_->engine.requestRecording(options, error)) { emit notice(uiText(error), true); return false; }
    impl_->activeRecordingHudMailbox.reset();
    impl_->recordingState["includeGameSubHud"]=options.includeOverlays;
    // Shown at once; the poll fills in the file and the counters.
    impl_->recordingState["active"] = true;
    impl_->recordingState["failed"] = false;
    drawSubtitleOverlay();
    emit recordingChanged();
    return true;
}
bool QmlPlayerBridge::stopRecording(const QString& source) {
    const QString binding=source==QLatin1String("shortcut")?shortcuts().value("record").toString():QString();
    if (!recording()) { logRecordingRequest("stop", source, binding, impl_->lastShortcutKey, "refused=not-recording"); return false; }
    logRecordingRequest("stop", source, binding, impl_->lastShortcutKey, "requested");
    impl_->engine.stopRecording();
    impl_->activeRecordingHudMailbox.reset();
    const bool keepCaptureHud = (replayEnabled() && impl_->prefBool("recordGameSubHud", true))
        || (virtualCameraEnabled() && impl_->prefBool("virtualCameraSubtitles", true));
    if (impl_->recordingHud) {
        impl_->recordingHud->setRecordingMailbox({});
        if (!keepCaptureHud) impl_->recordingHud.reset();
    }
    if (!keepCaptureHud) {
        impl_->captureSubtitleRasterizer.clearCache();
        if (impl_->engine.captureOverlays().subtitles.serial() != 0)
            impl_->engine.captureOverlays().subtitles.publish({});
        if (impl_->engine.captureOverlays().gameSubHud.serial() != 0)
            impl_->engine.captureOverlays().gameSubHud.publish({});
    }
    impl_->recordingState["includeGameSubHud"] = false;
    impl_->recordingState["active"] = false;
    updateGameSubGpuPriorityCap();
    emit recordingChanged();
    return true;
}
void QmlPlayerBridge::toggleRecording(const QString& source) { if (recording()) stopRecording(source); else startRecording(source); }
// --- instant replay (#103) -----------------------------------------------------
// The buffer follows 设置 → 即时回放 and the recording settings; armed from
// startup, it takes frames only while something is presented.
void QmlPlayerBridge::syncReplay() {
    std::wstring error;
    const bool enabled = replayEnabled();
    if (!impl_->engine.setReplay(enabled, recordingOptions(), error)) emit notice(uiText(error), true);
    veyra::log::info("ui-replay", std::format("replay {} seconds={} microphone={}", enabled ? "on" : "off", replaySeconds(),
                                              recordingMicrophone() ? (recordingMicrophoneTrack() ? "track" : "mixed") : "off"));
    drawSubtitleOverlay();
    pollReplay();
}
bool QmlPlayerBridge::saveReplay(const QString& source) {
    const QString binding = source.startsWith(QStringLiteral("shortcut")) ? shortcuts().value("replay").toString() : QString();
    if (!replayEnabled()) {
        logRecordingRequest("replay-save", source, binding, impl_->lastShortcutKey, "refused=off");
        emit notice(tr("即时回放未开启：设置 → 播放 → 即时回放"), true);
        return false;
    }
    std::wstring error;
    if (!impl_->engine.saveReplay(wideOf(recordingDirectory()), error)) {
        logRecordingRequest("replay-save", source, binding, impl_->lastShortcutKey, "refused");
        emit notice(uiText(error), true);
        return false;
    }
    logRecordingRequest("replay-save", source, binding, impl_->lastShortcutKey, "requested");
    pollReplay();
    return true;
}

void QmlPlayerBridge::attachLocalCaptureControl(PlaybackServer& server) {
    impl_->localCaptureServer = &server;
    const QPointer<QmlPlayerBridge> bridge(this);
    server.setCommandHandlers([bridge](const ControlCommand& command) {
        return bridge ? bridge->dispatchControlCommand(command) : ControlReply{CaptureControlResult::Unavailable, {}};
    }, [bridge] { return bridge ? bridge->localCaptureControlState() : QJsonObject{}; },
       [bridge] { return bridge ? bridge->localControlPresets() : QJsonObject{}; });
    connect(&server, &PlaybackServer::controlChanged, this, &QmlPlayerBridge::localCaptureControlChanged);
    connect(&server, &PlaybackServer::controlChanged, this, &QmlPlayerBridge::syncLocalControlFile);
    // A control.json left by a run that crashed holds a dead token: remove it.
    removeStaleLocalControlFile();
    emit localCaptureControlChanged();
    // Off at launch unless the user opted in (Settings → 启动时开启本机控制); the
    // token is new either way, never stored. Deferred to the event loop so the
    // interface exists to show a notice if control.json cannot be written.
    if (!impl_->prefBool("localControlAtStartup", false)) return;
    QTimer::singleShot(0, this, [this] {
        auto* server = impl_->localCaptureServer.data();
        if (!server) return;
        if (!server->serverPort()) {
            veyra::log::warn("local-control", "start-up enable skipped: the local server is not listening");
            return;
        }
        if (server->setControlEnabled(true)) veyra::log::info("local-control", "enabled at start-up (preference)");
    });
}

bool QmlPlayerBridge::localCaptureControlAvailable() const {
    return impl_->localCaptureServer && impl_->localCaptureServer->controlAvailable();
}

bool QmlPlayerBridge::localCaptureControlEnabled() const {
    return impl_->localCaptureServer && impl_->localCaptureServer->controlEnabled();
}

void QmlPlayerBridge::setLocalCaptureControlEnabled(bool enabled) {
    if (impl_->localCaptureServer) impl_->localCaptureServer->setControlEnabled(enabled);
}

void QmlPlayerBridge::copyLocalCaptureConnection() {
    if (!localCaptureControlEnabled()) return;
    if (auto* clipboard = QGuiApplication::clipboard()) {
        const auto* server = impl_->localCaptureServer.data();
        clipboard->setText(QStringLiteral("http://127.0.0.1:%1/control/\nAuthorization: Bearer %2")
            .arg(server->serverPort()).arg(QString::fromLatin1(server->controlToken())));
        emit notice(tr("已复制本次本机控制连接"), false);
    }
}

CaptureControlResult QmlPlayerBridge::dispatchLocalCaptureControl(CaptureControlAction action) {
    using Action = CaptureControlAction;
    using Result = CaptureControlResult;
    const QString source = QStringLiteral("http");
    if (impl_->openingSource && action != Action::RecordStop) return Result::Busy;
    switch (action) {
    case Action::Screenshot:
        if (screenshotBusy()) return Result::Busy;
        return takeScreenshot() ? Result::Accepted : Result::Unavailable;
    case Action::RecordStart:
        if (recording()) return Result::Unchanged;
        return startRecording(source) ? Result::Accepted : Result::Unavailable;
    case Action::RecordStop:
        return stopRecording(source) ? Result::Accepted : Result::Unchanged;
    case Action::ReplaySave:
        if (impl_->replayState.value("saving").toBool()) return Result::Busy;
        return saveReplay(source) ? Result::Accepted : Result::Unavailable;
    }
    return Result::Unavailable;
}

QJsonObject QmlPlayerBridge::localCaptureControlState() const {
    QJsonObject state{{"recording", recording()}, {"recordingFailed", impl_->recordingState.value("failed").toBool()},
            {"replayEnabled", replayEnabled()}, {"replaySaving", impl_->replayState.value("saving").toBool()},
            {"screenshotBusy", screenshotBusy()}, {"screenshotSaved", !impl_->lastScreenshot.isEmpty()}};
    // Enhancement state for the control API (LocalControl.cpp). submitFps is the
    // rate frames were submitted for presentation, not the display refresh or
    // latency; null while it is not measured.
    const auto preset = matchedPresetName();
    QJsonArray choices;
    for (const auto& choice : fgMultiplierChoices()) choices.append(choice.toMap().value("id").toInt());
    state.insert("preset", preset.isEmpty() ? QJsonValue() : QJsonValue(preset));
    state.insert("fgEnabled", fgEnabled());
    state.insert("fgMultiplier", fgMultiplier());
    state.insert("fgMultiplierChoices", choices);
    state.insert("srEnabled", srEnabled());
    state.insert("nrEnabled", nrAnyEnabled());
    state.insert("compareMode", compareMode());
    // captureFps: the measured capture callback rate, only for a running capture
    // source past its first second (as the live status history gates it).
    const auto& s = impl_->snapshot;
    const bool captureKnown = s.running && s.capture && s.captureReceived > 30 && s.captureFps > 0;
    state.insert("captureFps", captureKnown ? QJsonValue(s.captureFps) : QJsonValue());
    state.insert("submitFps", submitFpsKnown() ? QJsonValue(submitFps()) : QJsonValue());
    // Under XeSS the SDK presents generated frames itself: its submit count, not ours.
    const bool xessSdk = s.fgActive && s.applied.frameGenerationBackend == engine::FrameGenerationBackend::XeSS &&
                         s.metrics.flow.xessSdkSubmitFps > 0;  // as submitFps() decides (Playback.cpp)
    state.insert("submitFpsSource", !submitFpsKnown() ? QJsonValue() : QJsonValue(xessSdk ? "xess-sdk" : "engine"));
    return state;
}
// Whole seconds and 10 MB steps: the state changes about once a second, not
// at the poll rate.
void QmlPlayerBridge::pollReplay() {
    const auto live = impl_->engine.replaySnapshot();
    const int secs = int(std::floor(live.bufferedSeconds));
    const int mb = int(live.bufferedBytes / (uint64_t(10) << 20) * 10);
    auto& i = *impl_;
    if (i.hasLastReplay &&
        live.active == i.lastRpActive && secs == i.lastRpSecs && mb == i.lastRpMb &&
        live.memoryLimited == i.lastRpMemLim && live.saving == i.lastRpSaving &&
        live.failed == i.lastRpFailed && live.audio == i.lastRpAudio &&
        live.microphone == i.lastRpMic && live.saved == i.lastRpSaved &&
        live.error == i.lastRpErr && live.path == i.lastRpPath &&
        live.encoder == i.lastRpEnc && live.microphoneError == i.lastRpMicErr) return;
    i.hasLastReplay = true;
    i.lastRpActive = live.active; i.lastRpSecs = secs; i.lastRpMb = mb;
    i.lastRpMemLim = live.memoryLimited; i.lastRpSaving = live.saving;
    i.lastRpFailed = live.failed; i.lastRpAudio = live.audio;
    i.lastRpMic = live.microphone; i.lastRpSaved = live.saved;
    i.lastRpErr = live.error; i.lastRpPath = live.path;
    i.lastRpEnc = live.encoder; i.lastRpMicErr = live.microphoneError;
    QVariantMap state;
    state["active"] = live.active;
    state["seconds"] = secs;
    state["megabytes"] = mb;
    state["memoryLimited"] = live.memoryLimited;
    state["saving"] = live.saving;
    state["failed"] = live.failed;
    state["error"] = live.error.empty() ? QString() : uiText(live.error);
    state["path"] = QString::fromStdWString(live.path);
    state["encoder"] = uiText(live.encoder);
    state["audio"] = live.audio;
    state["microphone"] = live.microphone;
    state["microphoneError"] = live.microphoneError.empty() ? QString() : uiText(live.microphoneError);
    state["saved"] = QVariant::fromValue(qulonglong(live.saved));
    if (state == impl_->replayState) return;
    const auto previous = impl_->replayState;
    impl_->replayState = state;
    emit replayChanged();
    if (live.saved != impl_->replaySaved) {
        impl_->replaySaved = live.saved;
        emit notice(tr("即时回放已保存：%1").arg(state.value("path").toString()), false);
    }
    const QString error = state.value("error").toString();
    if (live.failed && !error.isEmpty() && error != previous.value("error").toString()) emit notice(error, true);
}
void QmlPlayerBridge::refreshMicrophones() {
    QVariantList list;
    for (const auto& device : engine::microphoneDevices())
        list.push_back(QVariantMap{{"id", QString::fromStdWString(device.id)}, {"label", QString::fromStdWString(device.name)}});
    impl_->microphones = list;
    veyra::log::info("ui-record", std::format("microphones listed={}", list.size()));
    emit microphoneDevicesChanged();
}

void QmlPlayerBridge::chooseRecordingDirectory() {
    const QString dir = QFileDialog::getExistingDirectory(nullptr, tr("选择录制保存位置"), recordingDirectory());
    if (!dir.isEmpty()) setPreference(QStringLiteral("recordDir"), dir);
}
void QmlPlayerBridge::openRecordingDirectory() {
    const QString dir = recordingDirectory();
    QDir().mkpath(dir);
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(dir))) emit notice(tr("无法打开目录：%1").arg(dir), true);
}

void QmlPlayerBridge::chooseExportPath() {
    if (impl_->chain.mode == engine::ChainMode::Node) {
        emit notice(tr("节点链尚未接入导出执行器，请切换列表模式后导出"), true);
        return;
    }
    const QString path = QFileDialog::getExistingDirectory(nullptr,tr("选择导出目录"),exportTarget());
    setExportPath(path);
}

void QmlPlayerBridge::setExportPath(const QString& path) {
    if (path.isEmpty()) return;
    impl_->exportOutput = wideOf(path);
    impl_->exportStatus = QFileInfo(path).fileName();
    emit exportChanged();
}

void QmlPlayerBridge::startExport() {
    QString error;auto settings=impl_->exportSettings(error);
    if(!settings){emit notice(error,true);return;}
    if(impl_->exportQueue.count()==0){
        if(!QFileInfo(utf8Of(impl_->sourceLabel)).isFile()){emit notice(tr("请先添加要导出的文件"),true);return;}
        const QString target=exportTarget();
        const bool fileTarget=!target.isEmpty()&&!QFileInfo(target).isDir();
        const auto id=impl_->exportQueue.addFile(utf8Of(impl_->sourceLabel),fileTarget?target:QString());
        impl_->exportQueue.queue().setTrim(id,impl_->exportTrimStartSeconds,impl_->exportTrimEndSeconds);
        impl_->exportQueue.setSelectedId(id);
    }
    if(impl_->exportOutput.empty())chooseExportPath();
    if(impl_->exportOutput.empty())return;
    const QFileInfo target(exportTarget());
    const QString folder=target.isDir()?target.absoluteFilePath():target.absolutePath();
    std::wstring reason;
    if(!impl_->exportQueue.queue().start(wideOf(folder),*settings,impl_->exportHevc,impl_->exportRateControl,reason)){
        emit notice(uiText(reason),true);emit exportChanged();return;
    }
    veyra::log::info("qml-export",std::format("export frozen bitrateMbps={} rateControl={} hevc={} srTarget={} srPrescale={} srOutput={}",
        settings->exportBitrateMbps,int(impl_->exportRateControl),impl_->exportHevc,int(settings->srTarget),uint32_t(settings->srPrescale),uint32_t(settings->srOutput)));
    impl_->exportQueue.refresh();pollExport();emit navigate(QStringLiteral("exp"));
    // Leave the GPU to the export (field request 2026-10-02): whatever plays is closed,
    // unless 导出页 → 导出时关闭正在播放的内容 is off.
    if(impl_->prefBool("exportStopsPlayback",true)&&(hasSource()||impl_->openingSource)){
        veyra::log::info("qml-export","export started: closing the playing source");
        stopPlayback();emit notice(tr("已关闭正在播放的内容，显卡全部留给导出"),false);
    }
}
void QmlPlayerBridge::cancelExport() {
    impl_->exportQueue.queue().cancel();impl_->exportQueue.refresh();pollExport();emit exportChanged();
}

void QmlPlayerBridge::restartApplication() {
    requestApplicationRestart(false);
}
void QmlPlayerBridge::restartForOverlayCompatibility() {
    requestApplicationRestart(true);
}
void QmlPlayerBridge::requestApplicationRestart(bool overlayCompatibility) {
    if (exportRunning()) {
        emit notice(tr("设置已保存，请等待导出结束后重启软件"), true);
        return;
    }
    rememberPosition(true);
    qApp->setProperty("veyraOverlayCompatRestart", overlayCompatibility);
    // main launches the replacement only after UI/engine owners unwind.
    QCoreApplication::exit(42);
}

void QmlPlayerBridge::quit() {
    rememberPosition(true);
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) app->quit();
}

void QmlPlayerBridge::openCaptureDialog() { emit navigate(QStringLiteral("capture")); }
void QmlPlayerBridge::openPs5Dialog() { emit navigate(QStringLiteral("ps5")); }
void QmlPlayerBridge::openScreenCaptureDialog() { emit navigate(QStringLiteral("screen")); }
void QmlPlayerBridge::openAudioDialog() { emit navigate(QStringLiteral("audio")); }
void QmlPlayerBridge::openSubtitleDialog() { emit navigate(QStringLiteral("subtitle")); }


} // namespace veyra::ui
