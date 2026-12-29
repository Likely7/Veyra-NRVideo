// QML bridge: Core responsibilities.
#include "QmlPlayerBridge_p.h"
#include "LiveTranslation.h"
#include "GameSubController.h"
#include "GameSubUpdates.h"
#include "veyra/sink/AudioGain.h"
#include "veyra/engine/MicrophoneCapture.h"
#include "veyra/ui/NvidiaVrrProfileController.h"

namespace veyra::ui {
namespace {bool prepareStartupPreset(const engine::PresetEntry& entry, engine::ChainSession& session,
                          engine::EnhancementSettings& settings, QString& error) {
    if (!session.select(entry.kind)) {
        error = QObject::tr("默认预设的编辑模式无效");
        return false;
    }
    auto& configuration = session.configurations[size_t(entry.kind)];
    configuration.apply(settings);
    if (entry.kind == engine::ChainMode::List) {
        auto chain = configuration.chain;
        const auto result = engine::PresetLibrary::applyToChain(entry, chain, settings);
        if (!result.accepted) { error = uiText(result.message); return false; }
        configuration = engine::ChainConfiguration::capture(chain, settings);
    } else {
        engine::NodeEditorDocument document;
        if (configuration.editor) document = *configuration.editor;
        else {
            document.nodes = configuration.chain;
            const auto result = document.layout.initialize(document.nodes);
            if (!result.accepted) { error = uiText(result.message); return false; }
        }
        if (!document.globals)
            document.globals = static_cast<const engine::ChainGlobalSettings&>(configuration);
        auto draftSettings = settings;
        const auto result = engine::PresetLibrary::applyToEditor(entry, document, draftSettings);
        if (!result.accepted) { error = uiText(result.message); return false; }
        auto runtime = configuration.chain;
        const auto projected = document.layout.project(document.nodes, runtime);
        if (!projected.accepted) {
            uint32_t end = document.layout.inputNext;
            while (end > engine::NodeGraphLayout::Output)
                end = document.layout.next[size_t(document.layout.indexOf(document.nodes, end))];
            if (end != engine::NodeGraphLayout::Input) { error = uiText(projected.message); return false; }
            runtime = configuration.chain;
        } else {
            document.globals->apply(settings);
            engine::fromChain(runtime, settings);
        }
        settings.audioSync = draftSettings.audioSync;
        settings.audioOffsetMs = draftSettings.audioOffsetMs;
        settings.content = draftSettings.content;
        if (entry.tuning) entry.tuning->apply(settings, entry.contents);
        configuration = engine::ChainConfiguration::capture(runtime, settings);
        configuration.editor = std::make_shared<engine::NodeEditorDocument>(std::move(document));
    }
    if (!session.valid() || !settings.validate().empty()) {
        error = QObject::tr("默认预设参数无效，已保留恢复会话");
        return false;
    }
    return true;
}
} // namespace
QmlPlayerBridge::QmlPlayerBridge(engine::EngineController& engine, std::filesystem::path dataDirectory,
                                QObject* parent)
    : QObject(parent), impl_(std::make_unique<Impl>(engine, std::move(dataDirectory))) {
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive) emit launchAtLoginChanged();
        });
    }
    liveTranslation_ = new LiveTranslation(QString::fromStdWString(impl_->dataDir.wstring()), this);
    auto* gameSubUpdates = new GameSubUpdates(this);
    gameSubUpdates_ = gameSubUpdates;
    connect(gameSubUpdates, &GameSubUpdates::notice, this, &QmlPlayerBridge::notice);
    connect(gameSubUpdates, &GameSubUpdates::changed, this, [this, gameSubUpdates] {
        if (!gameSubUpdates->busy()) {
            impl_->gameSubHudSourceChecked = false;
            emit gameSubChanged();
        }
    });
    gameSub_ = new GameSubController(this);
    connect(gameSub_, &GameSubController::changed, this, [this] {
        drawSubtitleOverlay();
        emit gameSubChanged();
    });
    connect(this,&QmlPlayerBridge::mediaOpenRequested,this,[this]{
        suspendGameSub();
        flushHdrMemory();
        impl_->hdrTitleApplied.clear();
        impl_->gpuOverloadNoticed=false;
        liveTranslation_->setPlayback(impl_->snapshot.sessionId, false, true);
        endExclusionMove(false);impl_->exclusionSelected=-1;beginProtectionDraw(QString{});
        emit protectionChanged();
    });
    auto* vrrProfile = new NvidiaVrrProfileController(impl_->dataDir, this);
    nvidiaVrrProfile_ = vrrProfile;
    connect(vrrProfile, &NvidiaVrrProfileController::notice, this, &QmlPlayerBridge::notice);
    connect(vrrProfile, &NvidiaVrrProfileController::changed, this, [this, vrrProfile] {
        if (vrrProfile->restartRequired() && !impl_->nvidiaDrsRestartPending) {
            impl_->nvidiaDrsRestartPending = true;
            emit nvidiaDrsRestartPendingChanged();
        }
    });
    connect(this, &QmlPlayerBridge::preferencesChanged, vrrProfile, &NvidiaVrrProfileController::changed);
    auto* checker = new UpdateChecker(version(), this);
    updates_ = checker;
    connect(checker, &UpdateChecker::notice, this, &QmlPlayerBridge::notice);
    createPerfDiagnostics();
    impl_->playlist = new PlaylistModel(utf8Of((impl_->dataDir / L"playlist.v1.json").wstring()), this);
    connect(impl_->playlist, &PlaylistModel::playRequested, this, [this](const QString& path) {
        openPath(path);
        // Explicit playlist selection starts at the beginning; opening from
        // recent files retains the existing resume-position preference.
        impl_->resumeSession = 0;
    });
    connect(impl_->playlist, &PlaylistModel::error, this, [this](const QString& text) {
        veyra::log::warn("playlist", text.toStdString()); emit notice(text, true);
    });
    // The compute GPU decides which effects exist, so it is settled before
    // anything below samples the capabilities or restores the saved chain.
    impl_->loadPrefs();
    setupOnlineStream();
    impl_->restoreExportPreferences();
    applySavedGamepadButtonMap();
    gameSub_->setTraditionalChinese(i18n::current() == QLatin1String("zh-TW"));
    gameSub_->setSourceLabels(tr("电台:") + QChar(0x00a0), tr("播客:") + QChar(0x00a0));
    gameSub_->setOffsetMs(gameSubOffsetMs());
    gameSub_->setNpcMode(gameSubNpcMode());
    gameSub_->setAppearance(impl_->gameSubAppearance());
    applyPreference(QStringLiteral("gameSubEnabled"));
#if defined(VEYRA_ENABLE_REMOTEPLAY) || defined(VEYRA_ENABLE_MOONLIGHT) || defined(VEYRA_ENABLE_XBOX)
    impl_->streamInput = std::make_unique<ui::StreamInputCapture>(engine,
        QString::fromStdWString((impl_->dataDir / L"ps5-keyboard-map.v1.json").wstring()),
        [this] { return ps5InputTarget(); }, [this] { return xboxInputTarget(); });
    connect(this, &QmlPlayerBridge::mediaOpenRequested, this, [this] { impl_->streamInput->releasePs5(); });
#if defined(VEYRA_ENABLE_REMOTEPLAY) || defined(VEYRA_ENABLE_XBOX)
    impl_->syncGyroToStick();
    connect(impl_->streamInput.get(), &ui::StreamInputCapture::mappingChanged, this, [this] { impl_->syncGyroToStick(); });
#endif
#endif
    impl_->engine.setCaptureAudioMonitoring(impl_->prefBool("captureAudioMonitor",true));
    // Keep main's established key; also read the PR's key for users of its build.
    // Missing/invalid settings stay at unity, never an automatic boost.
    bool volumeOk=false;
    const auto saved=impl_->prefs.value(impl_->prefs.contains(QStringLiteral("volume"))?QStringLiteral("volume"):QStringLiteral("audioVolume")).toDouble(&volumeOk);
    const float gain=volumeOk&&std::isfinite(saved)&&saved>=0&&saved<=sink::kMaxAudioGain?float(saved):1.0f;
    const bool mute=impl_->prefBool("audioMuted",false);
    impl_->engine.setVolume(gain,mute);impl_->snapshot.volume=gain;impl_->snapshot.muted=mute;
    veyra::log::info("ui-prefs",std::format("volume restored={:.3f} muted={}",gain,mute));
    logShortcuts();
    syncReplay();
    {
        const auto gpuStart = std::chrono::steady_clock::now();
        veyra::log::info("startup", "stage=gpu-enum-start");
        impl_->enumerateGpuAdapters();
        impl_->resolveGpuMonitor();
        impl_->applyComputeGpu();
        const double gpuMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - gpuStart).count();
        veyra::log::info("startup", std::format("stage=gpu-enum-ready adapters={} elapsedMs={:.1f}", impl_->gpuAdapters.size(), gpuMs));
    }
    connect(this,&QmlPlayerBridge::chainChanged,this,[this]{++impl_->telemetryGeneration;});
    connect(this,&QmlPlayerBridge::settingsChanged,this,[this]{++impl_->telemetryGeneration;});
    connect(this,&QmlPlayerBridge::mediaStateChanged,this,
        [this,ceiling=fgMaxMultiplier(),text=fgProviderText()]() mutable {
            const auto nextCeiling=fgMaxMultiplier();const auto nextText=fgProviderText();
            if(nextCeiling==ceiling&&nextText==text)return;
            ceiling=nextCeiling;text=nextText;emit fgChoicesChanged();
        });
    connect(this,&QmlPlayerBridge::settingsChanged,this,&QmlPlayerBridge::fgChoicesChanged);
    const auto publishRifePreviewCapability = [this] {
        const bool blocked = impl_->rifeHdrPreview(impl_->options.settings);
        if (blocked == impl_->reportedRifeHdrRestriction) return;
        impl_->reportedRifeHdrRestriction = blocked;
        emit effectCapabilitiesChanged();
    };
    connect(this, &QmlPlayerBridge::mediaStateChanged, this, publishRifePreviewCapability);
    connect(this, &QmlPlayerBridge::settingsChanged, this, publishRifePreviewCapability);
    connect(this, &QmlPlayerBridge::perfChanged, this, publishRifePreviewCapability);
    // Every 2 s: retry a Pending GPU priority until a D3D12 session exists, and refresh
    // effect availability. Runtime components, asynchronous probes, the HIP self-test and
    // downloads change it without a dedicated notification; the 2.2.3 overhaul dropped
    // this refresh (to save ~30 file checks per tick) so such options could stay greyed
    // out until a restart. Restored in the stabilisation (P1, B5).
    auto* capabilityTimer=new QTimer(this);
    connect(capabilityTimer,&QTimer::timeout,this,[this,reported=currentEffectCapabilities(),reportedVfgLock=vfgAdaMediumLocked(),priorityRevision=uint64_t(-1),overloadNoticeSession=uint64_t(0)]() mutable {
        if(gfx::gpuPriorityStatus().state==gfx::GpuPriorityState::Pending)gfx::applyRequestedGpuPriority();
        const auto priority=gfx::gpuPriorityStatus();
        if(priority.revision!=priorityRevision){priorityRevision=priority.revision;emit preferencesChanged();}
        const uint64_t session=impl_->snapshot.sessionId;
        if(session!=overloadNoticeSession){
            overloadNoticeSession=session;
            impl_->gpuOverloadNoticed=false;
        }
        // The engine's overload guard decides; show the toast at most once per playback session.
        if(priority.overloadCapped&&impl_->snapshot.running&&!impl_->gpuOverloadNoticed){
            impl_->gpuOverloadNoticed=true;
            emit notice(tr("显卡持续满载或上屏等待偏高：GPU 优先级已自动暂降为“高”，避免桌面与其他程序卡顿；恢复正常后将自动切回“实时”"),false);
        }
        const auto next=currentEffectCapabilities(true);
        const bool nextVfgLock=vfgAdaMediumLocked();
        // An action may have refreshed the cache before this tick. Compare with
        // the last reported map so that QML still learns about that change.
        if(next==reported&&nextVfgLock==reportedVfgLock)return;
        reported=next;reportedVfgLock=nextVfgLock;emit effectCapabilitiesChanged();emit fgChoicesChanged();
    });
    capabilityTimer->start(2000);
    applyPreference(QStringLiteral("gpuPriority"));
    impl_->obsRunning=qApp&&qApp->property("veyraObsAtStartup").toBool();
    updateLiveCompanionCompat();
    applyCoRunningCap();
    applyPreference(QStringLiteral("prewarmEnhancement"));
    applyPreference(QStringLiteral("prewarmNgxCore"));
    impl_->engine.setFullscreenMemoryProtection(impl_->prefBool("fullscreenMemoryProtection",false));
    impl_->engine.setDisplayProcessing(impl_->prefBool("processAtDisplaySize",false));
    impl_->engine.setVirtualCameraIncludeOverlays(impl_->prefBool("virtualCameraSubtitles",true));
    applyPreference(QStringLiteral("fullscreenFrameStats"));
#ifdef VEYRA_ENABLE_REMOTEPLAY
    impl_->engine.setRemotePlayTouchpadPressOnly(impl_->prefBool("ps5TouchpadPressOnly",false));
#endif
    connect(&impl_->exportQueue,&QmlExportQueueModel::changed,this,&QmlPlayerBridge::exportChanged);
    if (qApp) qApp->installEventFilter(this);
    if (qGuiApp) connect(qGuiApp, &QGuiApplication::focusObjectChanged, this, &QmlPlayerBridge::textInputFocusChanged);
    impl_->displayEventFilter.changed = &impl_->displayChanged;
    if (qApp) qApp->installNativeEventFilter(&impl_->displayEventFilter);
#ifdef VEYRA_ENABLE_MOONLIGHT
    setupMoonlight();
#endif
#ifdef VEYRA_ENABLE_XBOX
    setupXbox();
#endif
    // Before anything opens: the renderer reads the output choice at start().
    applyPreference(QStringLiteral("language"));
    applyPreference(QStringLiteral("updateDownloadRoute"));
    applyPreference(QStringLiteral("audioDevice"));
    applyPreference(QStringLiteral("audioForceStereo"));
    applyPreference(QStringLiteral("magewellLowLatency"));
    applyPreference(QStringLiteral("hdrOverlayNits"));
    const bool presetsLoaded = impl_->facade.importLegacyStores();
    const auto presetNotice = uiText(impl_->facade.error());
    if (!presetNotice.isEmpty())
        QTimer::singleShot(0, this, [this, presetNotice, presetsLoaded] { emit notice(presetNotice, !presetsLoaded); });
    // Recent files, the last capture session and the shell preferences are saved
    // on every change; without this load they were written but never read back,
    // so every restart came up with an empty history. A damaged file is logged
    // and the defaults stand.
    if (!impl_->facade.loadPreferences())
        veyra::log::error("ui", "preferences not loaded: " + utf8Of(impl_->facade.error()).toStdString());
    auto restored = impl_->session;
    QString restoreError;
    engine::ChainSessionStore::StoredOptions stored;
    if (!impl_->facade.loadChainSession(restored, stored)) {
        restoreError = uiText(impl_->facade.error());
    } else {
        const auto migrationNotice = uiText(impl_->facade.error());
        if (!migrationNotice.isEmpty())
            QTimer::singleShot(0, this, [this, migrationNotice] { emit notice(migrationNotice, false); });
        const auto savedConfiguration = restored;
        // Older builds only wrote the last manual VFG and SR choices to preferences.
        // Seed both modes before applying hardware limits and the default preset.
        if (!stored.vfg || !stored.sr) {
            const auto medium = uint32_t(impl_->prefInt("vfgFlowResolution", 0));
            const auto high = uint32_t(impl_->prefInt("vfgHighFlowResolution", 0));
            const auto seed = [&](engine::ChainGlobalSettings& g) {
                if (!stored.sr) {
                    g.vsrStrength = uint32_t(std::clamp(impl_->prefInt("vsrStrength", int(g.vsrStrength)), 0, 100));
                    g.nisSharpness = uint32_t(std::clamp(impl_->prefInt("nisSharpness", int(g.nisSharpness)), 0, 100));
                }
                if (stored.vfg) return;
                if (engine::validVfgMediumFlowResolution(medium)) g.vfgFlowResolution = medium;
                if (engine::validVfgHighFlowResolution(high)) g.vfgHighFlowResolution = high;
                g.vfgPerfOptimized = impl_->prefBool("vfgPerfOptimized", g.vfgPerfOptimized);
            };
            for (auto& c : restored.configurations) {
                seed(c);
                if (c.editor && c.editor->globals) {
                    auto editor = std::make_shared<engine::NodeEditorDocument>(*c.editor);
                    seed(*editor->globals);
                    c.editor = std::move(editor);
                }
            }
        }
        QStringList disabled;
        for (auto& configuration : restored.configurations) {
            const auto reason = disableUnavailableEffects(configuration);
            if (!reason.isEmpty()) disabled << reason;
        }
        if (!disabled.isEmpty()) {
            const auto message = tr("已关闭当前硬件或包不支持的效果，参数仍保留：") + disabled.join("; ");
            veyra::log::warn("effect-availability", message.toStdString());
            QTimer::singleShot(0, this, [this, message] { emit notice(message, false); });
        }
        auto settings = impl_->facade.pendingSettings();
        const auto& configuration = restored.configurations[size_t(restored.active)];
        configuration.apply(settings);
        if (restored.originalHalfRate) settings.content = engine::ContentRate::Capture60To30Original;
        const auto previous = impl_->facade.pendingSettings();
        if (settings.validate().empty() && impl_->facade.applySettings(settings,engine::runtimeOrder(configuration.chain))) {
            impl_->session = restored;
            // Persist a repaired backend as well as the active mode. Otherwise
            // every restart reloads the unavailable DLSS value again.
            impl_->savedSession = savedConfiguration;
            impl_->restoreConfiguration(configuration);
            impl_->options = engine::PlayerOptions::from(settings,engine::runtimeOrder(impl_->activeRuntime()),&impl_->options);
            impl_->revalidate();
        } else {
            impl_->facade.setPending(previous);
            restoreError = tr("模式会话未被引擎接受，保留初始状态");
        }
    }
    // Custom: the Dolby Vision follow is a viewing preference rather than part of
    // the grade, so it is stored in the shell preferences and re-applied here -
    // after the restored session has reached the engine, so it wins over a value
    // the session round trip never carried.
    if (impl_->prefBool("doviFollow", false) && !settings().doviFollow) {
        auto followed = settings();
        followed.doviFollow = true;
        commitHdrTuning(std::move(followed));
    }
    // The P7 composite is its own preference. It used to be restored inside the
    // doviFollow branch above, so a profile without that flag could never turn it
    // on no matter what the preferences said.
    if (impl_->prefBool("doviP7Compose", false) && !settings().doviP7Compose) {
        auto composed = settings();
        composed.doviP7Compose = true;
        commitHdrTuning(std::move(composed));
    }
    if (impl_->prefBool("doviFollowAverage", false) && !settings().doviFollowAverage) {
        auto averaged = settings();
        averaged.doviFollowAverage = true;
        commitHdrTuning(std::move(averaged));
    }
    // Restore the last manual choices first. Only the checked groups of an
    // accepted startup preset may take precedence over them.
    {
        auto s = impl_->facade.pendingSettings();
        const auto& p = impl_->prefs;
        bool changed = false;
        if (p.contains(QStringLiteral("audioSync"))) {
            const int m = p.value(QStringLiteral("audioSync")).toInt();
            if (m >= 0 && m <= 2 && int(s.audioSync) != m) { s.audioSync = static_cast<engine::AudioSyncMode>(m); changed = true; }
        }
        if (p.contains(QStringLiteral("audioOffsetMs"))) {
            const int ms = p.value(QStringLiteral("audioOffsetMs")).toInt();
            if (ms >= -250 && ms <= 250 && s.audioOffsetMs != ms) { s.audioOffsetMs = ms; changed = true; }
        }
        for (const auto& flag : Impl::presetFlags) {
            const auto saved = p.constFind(QLatin1String(flag.key));
            if (saved == p.cend()) continue;
            const bool on = saved.value().toBool();
            auto& target = s.*flag.field;
            if (target != on) { target = on; changed = true; }
        }
        if(p.contains(QStringLiteral("hudProtect"))){
            const int mode=p.value(QStringLiteral("hudProtect"),-1).toInt();
            if(mode>=0&&mode<=int(engine::HudProtectMode::Regions)&&int(s.hudProtect)!=mode){
                s.hudProtect=engine::HudProtectMode(mode);
                changed=true;
            }
        }
        if (p.contains(QStringLiteral("contentRate"))) {
            const int rate = p.value(QStringLiteral("contentRate")).toInt();
            if(engine::validContentRate(static_cast<engine::ContentRate>(rate))){
                const auto mode=engine::currentContentRate(static_cast<engine::ContentRate>(rate));
                if(s.content!=mode){s.content=mode;changed=true;}
                if(rate!=int(mode)){
                    impl_->prefs[QStringLiteral("contentRate")]=int(mode);
                    if(!impl_->savePrefs())veyra::log::warn("ui-prefs","duplicate-removal mode migration not saved");
                }
            }
        }
        if (s.fgSmooth && s.content != engine::ContentRate::Capture60To30) {
            s.content = engine::ContentRate::Capture60To30;
            impl_->prefs[QStringLiteral("contentRate")] = int(s.content);
            if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "fgSmooth content cadence binding not saved");
            changed = true;
        }
        auto restoreHold = [&](const char* key, float& target) {
            if (!p.contains(QLatin1String(key))) return;
            bool ok = false;
            const double value = p.value(QLatin1String(key)).toDouble(&ok);
            if (ok && std::isfinite(value) && value >= 0 && value <= 1 && target != float(value)) {
                target = float(value); changed = true;
            }
        };
        if (impl_->chain.mode == engine::ChainMode::List && !impl_->chain.firstOf(engine::EffectType::NrStabilizer)) {
            restoreHold("nrHoldStrength", s.nrHoldStrength);
            restoreHold("nrHoldTolerance", s.nrHoldTolerance);
        }
        if (p.contains(QStringLiteral("nrReuse"))) {
            const int value = p.value(QStringLiteral("nrReuse")).toInt();
            const auto mode = static_cast<engine::NrReuseMode>(value);
            if (value >= 0 && engine::validNrReuseMode(mode) && s.nrReuse != mode) { s.nrReuse = mode; changed = true; }
        }
        if (p.contains(QStringLiteral("smartSrLimit"))) {
            const int value = p.value(QStringLiteral("smartSrLimit")).toInt();
            if (value >= 0 && pipeline::validSmartSrLimit(uint32_t(value)) && s.smartSrLimit != uint32_t(value)) { s.smartSrLimit = uint32_t(value); changed = true; }
        }
        if (const uint32_t file = impl_->smartSrFileFor({}); s.smartSrFile != file) { s.smartSrFile = file; changed = true; }
        for(const auto& pair : {std::pair{"captureFlipVertical",&s.captureFlipVertical},std::pair{"captureForceSdr",&s.forceSdrPreview}})
            if(p.contains(QLatin1String(pair.first))){const bool value=p.value(QLatin1String(pair.first)).toBool();changed|=*pair.second!=value;*pair.second=value;}
        if(p.contains("captureAudioIngress")){const int value=p.value("captureAudioIngress").toInt();if(value>=0&&value<=2){changed|=int(s.captureAudio)!=value;s.captureAudio=static_cast<engine::CaptureAudioIngress>(value);}}
        if(p.contains("captureBufferMode")){const int value=p.value("captureBufferMode").toInt();if(value>=0&&value<=2){changed|=int(s.captureBuffer)!=value;s.captureBuffer=static_cast<source::CaptureBufferMode>(value);}}
        if (changed) {
            // These values belong to playback, not the node document. A normal
            // editor commit would replace detached SR/FG controls with the
            // active graph's defaults when restoring e.g. an audio offset.
            const auto order = engine::runtimeOrder(impl_->activeRuntime());
            if (impl_->facade.applySettings(s, order))
                impl_->options = engine::PlayerOptions::from(s, order, &impl_->options);
            else veyra::log::warn("ui-prefs", "saved global controls not accepted");
        }
    }
    if (!restoreError.isEmpty()) {
        veyra::log::error("ui-session", restoreError.toStdString());
        QTimer::singleShot(0, this, [this, restoreError] { emit notice(restoreError, true); });
    } else if (presetsLoaded) {
        const auto defaultIndex = impl_->facade.presets().defaultIndex();
        if (defaultIndex) {
            const auto before = impl_->currentSession();
            auto candidate = before;
            auto settings = impl_->facade.pendingSettings();
            QString error;
            const auto& entry = impl_->facade.presets().entries()[*defaultIndex];
            if (!prepareStartupPreset(entry, candidate, settings, error)) {
                veyra::log::error("ui-preset", error.toStdString());
            } else {
                auto& configuration = candidate.configurations[size_t(candidate.active)];
                const auto disabled = disableUnavailableEffects(configuration);
                configuration.apply(settings);
                if (!disabled.isEmpty()) veyra::log::warn("effect-availability", "default preset disabled: " + disabled.toStdString());
                const bool clearSmooth = settings.fgSmooth && settings.content != engine::ContentRate::Capture60To30;
                if (clearSmooth) settings.fgSmooth = false;
                if (!impl_->facade.applySettings(settings, engine::runtimeOrder(configuration.chain))) {
                    error = tr("引擎未接受默认预设，已保留恢复会话");
                } else {
                    candidate.originalHalfRate = settings.content == engine::ContentRate::Capture60To30Original;
                    impl_->session = candidate;
                    impl_->restoreConfiguration(candidate.configurations[size_t(candidate.active)]);
                    impl_->revalidate();
                    impl_->options = engine::PlayerOptions::from(settings, engine::runtimeOrder(impl_->activeRuntime()),&impl_->options);
                    impl_->rememberPresetPreferences(entry, settings, clearSmooth);
                    if (candidate != before && !impl_->facade.saveChainSession(candidate))
                        error = tr("默认预设已应用，但会话保存失败：") + uiText(impl_->facade.error());
                    else impl_->savedSession = candidate;
                }
            }
            if (!error.isEmpty())
                QTimer::singleShot(0, this, [this, error] { emit notice(error, true); });
        }
    }
    // Presentation (低延迟队列 / 显示同步 / 输出上限) and the picture aspect.
    {
        const auto saved = impl_->prefs.value(QStringLiteral("presentation")).toMap();
        auto& pr = impl_->presentation;
        pr.hdrFgCompatibility = impl_->prefBool("hdrFgCompatibility", false);
        pr.highQualityScaling = impl_->prefString("presentScaling") != QLatin1String("fast");
        if (!saved.isEmpty()) {
            pr.enabled = saved.value(QStringLiteral("lowQueue")).toBool();
            // Before NVIDIA-specific choices, the low queue meant On on NVIDIA.
            const int savedLatency=saved.value(QStringLiteral("nvidiaLowLatency"),pr.enabled&&nvidiaLowLatencyAvailable()?1:0).toInt();
            pr.nvidiaLowLatency=engine::savedNvidiaLowLatency(savedLatency);
            if(savedLatency!=int(pr.nvidiaLowLatency)){
                auto migrated=saved;migrated[QStringLiteral("nvidiaLowLatency")]=int(pr.nvidiaLowLatency);
                impl_->prefs[QStringLiteral("presentation")]=migrated;
                if(!impl_->savePrefs())veyra::log::warn("ui-prefs","retired NVIDIA latency mode migration not saved");
            }
            engine::syncNvidiaLowLatencyQueue(pr,nvidiaLowLatencyAvailable());
            pr.display = static_cast<engine::DisplaySync>(std::clamp(saved.value(QStringLiteral("display")).toInt(), 0, 2));
            pr.outputRate = static_cast<engine::OutputRateMode>(std::clamp(saved.value(QStringLiteral("outputRate")).toInt(), 0, 2));
            pr.customFps = std::clamp(saved.value(QStringLiteral("customFps"), 60.0).toDouble(), 1.0, 1000.0);
            pr.variableRefresh = saved.value(QStringLiteral("vrr")).toBool();
            pr.latencyProfile = engine::savedLatencyProfile(saved.value(QStringLiteral("latencyProfile"), 0).toInt());
        }
        if (pr.valid()) impl_->engine.requestPresentation(pr);
        impl_->aspectMode = std::clamp(impl_->prefs.value(QStringLiteral("aspect")).toInt(), 0, engine::PreviewView::kAdaptiveWideMode);
        impl_->adaptivePreservation = std::clamp(impl_->prefInt("adaptivePreservation", 87), 0, 100);
        impl_->adaptiveZoom = std::clamp(impl_->prefInt("adaptiveZoom", 0), 0, 15);
    }
    impl_->sessionSaveTimer = new QTimer(this);
    impl_->sessionSaveTimer->setSingleShot(true);
    impl_->sessionSaveTimer->setInterval(300);
    const auto scheduleSave = [this] { impl_->sessionSaveTimer->start(); };
    connect(this, &QmlPlayerBridge::chainChanged, this, scheduleSave);
    connect(this, &QmlPlayerBridge::settingsChanged, this, scheduleSave);
    connect(this, &QmlPlayerBridge::settingsChanged, this, [this] { (void)restoreNrLabPreview(); });
    connect(impl_->sessionSaveTimer, &QTimer::timeout, this, [this] {
        if (!impl_->persistSession()) {
            veyra::log::error("ui-session", utf8Of(impl_->facade.error()).toStdString());
            emit notice(tr("当前修改尚未保存：") + uiText(impl_->facade.error()), true);
        }
    });
    // 60 Hz ceiling, and it does nothing at all when the snapshot is unchanged.
    impl_->hdrMemorySaveTimer=new QTimer(this);
    impl_->hdrMemorySaveTimer->setSingleShot(true);impl_->hdrMemorySaveTimer->setInterval(400);
    connect(impl_->hdrMemorySaveTimer,&QTimer::timeout,this,[this]{flushHdrMemory();});
    impl_->prefsSaveTimer=new QTimer(this);
    impl_->prefsSaveTimer->setSingleShot(true);impl_->prefsSaveTimer->setInterval(500);
    connect(impl_->prefsSaveTimer,&QTimer::timeout,this,[this]{
        if(!impl_->savePrefs())veyra::log::warn("ui-prefs","pending preferences not saved");
    });
    impl_->timer = new QTimer(this);
    connect(impl_->timer, &QTimer::timeout, this, [this] {
        const bool had = impl_->haveSnapshot;
        const uint64_t before = impl_->publishedRevision;
        const auto prevSnap = impl_->snapshot;
        const bool wasOpeningSource = impl_->openingSource;
        const bool wasRunning = prevSnap.running;
        const bool wasImage = prevSnap.image;
        const bool wasXeSSSrRestricted=wasRunning&&(wasImage||prevSnap.capture);
        const bool wasFailed = prevSnap.failed;
        const bool wasEngineHung = prevSnap.status == engine::kEngineHangStatus;
        const bool wasCaptureDriverWaiting = prevSnap.captureDriverWaitMs != 0;
        const bool wasFullscreenUnsafe = prevSnap.vramFullscreenUnsafe;
        const auto wasTransport = prevSnap.transport;
        const uint64_t wasSession = prevSnap.sessionId;
        const auto oldSourceAspect=sourceAspect();
        bool enterStartupFullscreen = false;
        const bool settingsRolledBack = impl_->poll(enterStartupFullscreen);
        if (impl_->nrPreviewMode && (impl_->snapshot.sessionId!=impl_->nrPreviewSession || !impl_->snapshot.running ||
            (impl_->nrPreviewRevision && impl_->snapshot.rejectedRevision==impl_->nrPreviewRevision))) (void)restoreNrLabPreview();
        if (enterStartupFullscreen && impl_->prefBool("autoResume", false) && impl_->prefBool("startFullscreen", false)) {
            veyra::log::info("ui-startup", std::format("fullscreen requested after first presentation session={}", impl_->snapshot.sessionId));
            emit startupFullscreenRequested();
        }
        if (settingsRolledBack) {
            emit settingsChanged();
            emitChainChanged();
            emit effectCapabilitiesChanged();
        }
        {
            const auto& curSnap = impl_->snapshot;
            const bool newVfgWarning = !curSnap.backendWarning.empty() &&
                curSnap.backendWarning != prevSnap.backendWarning &&
                curSnap.backendWarning.find(L"VFG") != std::wstring::npos;
            if ((settingsRolledBack && !curSnap.backendWarning.empty()) || newVfgWarning)
                emit warningNotice(uiText(curSnap.backendWarning));
        }
        if(wasXeSSSrRestricted!=(impl_->snapshot.running&&(impl_->snapshot.image||impl_->snapshot.capture)))
            emit effectCapabilitiesChanged();
        if(wasSession!=impl_->snapshot.sessionId||oldSourceAspect!=sourceAspect())emit compareChanged();
        // Live recording state: skip QVariantMap allocations on idle/unchanged ticks.
        {
            pollVirtualCamera();
            const auto live=impl_->engine.recordingSnapshot();
            const int qSec = int(std::floor(live.seconds * 4.0));
            const bool recSame = impl_->hasLastRecording &&
                live.active == impl_->lastRecActive && live.paused == impl_->lastRecPaused && live.failed == impl_->lastRecFailed &&
                live.finishing == impl_->lastRecFinishing && live.audio == impl_->lastRecAudio &&
                live.microphone == impl_->lastRecMic && live.frames == impl_->lastRecFrames &&
                live.dropped == impl_->lastRecDropped && live.saved == impl_->lastRecSaved &&
                int(live.files) == impl_->lastRecFiles && qSec == impl_->lastRecQuarterSec &&
                live.path == impl_->lastRecPath && live.savedPath == impl_->lastRecSavedPath &&
                live.error == impl_->lastRecError &&
                live.note == impl_->lastRecNote && live.encoder == impl_->lastRecEncoder;
            if (!recSame) {
                impl_->hasLastRecording = true;
                impl_->lastRecActive = live.active; impl_->lastRecPaused = live.paused; impl_->lastRecFailed = live.failed;
                impl_->lastRecFinishing = live.finishing; impl_->lastRecAudio = live.audio;
                impl_->lastRecMic = live.microphone; impl_->lastRecFrames = live.frames;
                impl_->lastRecDropped = live.dropped; impl_->lastRecSaved = live.saved;
                impl_->lastRecFiles = int(live.files); impl_->lastRecQuarterSec = qSec;
                impl_->lastRecPath = live.path; impl_->lastRecSavedPath = live.savedPath;
                impl_->lastRecError = live.error;
                impl_->lastRecNote = live.note; impl_->lastRecEncoder = live.encoder;
                QVariantMap state;
                state["active"]=live.active;
                state["paused"]=live.paused;
                state["failed"]=live.failed;
                if (!live.active && impl_->recordingState.value("includeGameSubHud").toBool()) {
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
                    updateGameSubGpuPriorityCap();
                }
                state["includeGameSubHud"] = live.active && impl_->prefBool("recordGameSubHud", true);
                state["finishing"]=live.finishing;
                state["path"]=QString::fromStdWString(live.path);
                const QString savedPath=QString::fromStdWString(live.savedPath.empty()?live.path:live.savedPath);
                state["savedPath"]=savedPath;
                state["error"]=live.error.empty()?QString():uiText(live.error);
                state["note"]=live.note.empty()?QString():uiText(live.note);
                state["encoder"]=uiText(live.encoder);
                state["frames"]=QVariant::fromValue(qulonglong(live.frames));
                state["dropped"]=QVariant::fromValue(qulonglong(live.dropped));
                state["seconds"]=live.seconds;
                state["files"]=int(live.files);
                state["audio"]=live.audio;
                state["microphone"]=live.microphone;
                if(state!=impl_->recordingState){
                    const auto previous=impl_->recordingState;
                    const bool wasActive=previous.value("active").toBool();
                    impl_->recordingState=state;
                    emit recordingChanged();
                    if(wasActive&&!live.active){
                        syncAutoWindowsHdr();
                        if(impl_->pendingDisplaySrTarget)applyDisplaySrTarget();
                    }
                    // One notice per event: a failure, a finished file, a new file.
                    const QString error=state.value("error").toString(),note=state.value("note").toString();
                    if(live.failed&&!error.isEmpty()&&error!=previous.value("error").toString())emit notice(error,true);
                    if(live.saved!=impl_->recordingSaved){
                        impl_->recordingSaved=live.saved;
                        emit notice(note.isEmpty()?tr("录制已保存：%1").arg(savedPath)
                                                  :tr("录制已保存：%1（%2）").arg(savedPath,note),false);
                    }else if(live.active&&!note.isEmpty()&&note!=previous.value("note").toString())emit notice(note,false);
                }
            }
        }
        pollReplay();
        {
            // One notice per microphone failure, whichever recorder listens.
            const bool listening=impl_->recordingState.value("microphone").toBool()||impl_->replayState.value("microphone").toBool();
            const auto mic=listening?engine::microphoneStatus():engine::MicrophoneStatus{};
            const QString reason=listening&&!mic.open&&!mic.error.empty()?uiText(mic.error):QString();
            if(reason!=impl_->microphoneNotice){impl_->microphoneNotice=reason;if(!reason.isEmpty())emit notice(tr("麦克风：%1").arg(reason),true);}
        }
  // Custom: a display change re-applies that device's HDR curve. The id check is
  // a few Win32 calls, so this is safe on the polling path.
  syncHdrDisplayProfile();
  syncHdrTitleProfile();
        if (impl_->snapshot.vramRunawayMiB && (impl_->vramNoticeSession != impl_->snapshot.sessionId ||
            (!wasFullscreenUnsafe && impl_->snapshot.vramFullscreenUnsafe))) {
            impl_->vramNoticeSession = impl_->snapshot.sessionId;
            if (impl_->snapshot.vramFullscreenUnsafe)
                emit notice(tr("全屏期间显存持续增长了 %1 GB，已退出全屏保护播放；当前会话使用窗口播放。增强设置保留。"
                               "原因尚未确认，可开启设置中的 OBS 游戏采集兼容、重启后测试全屏。")
                                .arg(impl_->snapshot.vramRunawayMiB / 1024.0, 0, 'f', 1), true);
            else emit notice(tr("显存在设置未变时增加了 %1 GB，正在尝试回收；回收结果见诊断日志。原因尚未确认。")
                                 .arg(impl_->snapshot.vramRunawayMiB / 1024.0, 0, 'f', 1), true);
        }
        const auto& displayed = impl_->snapshot;
        if (displayed.running && !displayed.image && displayed.tearingHint != engine::TearingHint::None
            && displayed.sessionId != impl_->tearingNoticeSession) {
            impl_->tearingNoticeSession = displayed.sessionId;
            emit warningNotice(displayed.tearingHint == engine::TearingHint::Nvidia
                ? tr("检测到可能导致画面撕裂的送显时序。如果看到了撕裂，请在 NVIDIA 控制面板的程序设置中，将 veyra_qml_ui.exe 的垂直同步设为“使用 3D 应用程序设置”。")
                : tr("检测到可能导致画面撕裂的送显时序。如果看到了撕裂，请检查显卡驱动中的垂直同步设置。"));
        }
        // The source looks like an undeclared IPTV HLG feed and the switch is off.
        // Nothing is inferred - the picture stays SDR - this only says where the
        // switch is. Same once-per-session pattern as the hint above.
        if (displayed.running && !displayed.image && displayed.sourceLooksLikeUndeclaredHlg
            && displayed.sourceLooksLikeUndeclaredHlgSession != impl_->iptvHlgHintSession) {
            impl_->iptvHlgHintSession = displayed.sourceLooksLikeUndeclaredHlgSession;
            emit warningNotice(tr("当前视频可能是 HLG（码流未声明），画面按 SDR 显示。可在「专业 → 显示」开启「HLG 自动识别」修正。"));
        }
        updateMaskOverlay();
        tickSubtitles();
        tickOnlineStream();
        tickImageBatch();
        tickCapture();
        tickPs5();
        tickMoonlight();
        tickXbox();
        // Geometry uses the source DAR and the same transform as mouse/compare.
        if (impl_->snapshot.running && impl_->videoWindow) {
            const bool fresh = impl_->aspectSession != impl_->snapshot.sessionId;
            impl_->aspectSession = impl_->snapshot.sessionId;
            applyAspect(fresh);
        }
        {
            const auto& s = impl_->snapshot;
            if (impl_->resumeSession && s.sessionId == impl_->resumeSession && s.running && s.duration > 0) {
                const double at = impl_->resumeAt;
                impl_->resumeSession = 0;
                if (at >= 0.5 && at < s.duration - 0.5) {
                    seekTo(at);
                    veyra::log::info("ui-resume", std::format("resumed at {:.1f}s", at));
                    emit notice(tr("已从上次位置 %1 继续").arg(formatTime(at)), false);
                }
            }
            if (++impl_->positionTicks >= 120) {
                impl_->positionTicks = 0; rememberPosition(false);
                if(s.running&&!s.capture&&!s.image&&s.sourceWidth>=64&&s.sourceHeight>=64&&s.sourceWidth<=3840&&s.sourceHeight<=2160){
                    const QVariantMap extent{{"width",s.sourceWidth},{"height",s.sourceHeight}};
                    if(impl_->prefs.value(QStringLiteral("lastSourceExtent")).toMap()!=extent){
                        impl_->prefs[QStringLiteral("lastSourceExtent")]=extent;
                        if(!impl_->savePrefs())veyra::log::warn("ui-prefs","last source extent not saved");
                    }
                }
            }
        }
        // Status light: 1.4.4 sampled its dashboard history every 250 ms.
        const bool telemetryTick = (++impl_->historyTicks >= 16);
        if (telemetryTick) {
            impl_->historyTicks = 0;
            updateRunStatus();
        }
        // The renderer reopens on its own thread (device change, fallback); pick
        // up what it opened about twice a second.
        if (++impl_->audioPollTicks >= 30) {
            impl_->audioPollTicks = 0;
            const auto hdmi = impl_->engine.hdmiBitstream().state();
            if (impl_->hdmiState != hdmi) {
                impl_->hdmiState = hdmi;
                emit audioDevicesChanged();
            }
            const auto active = sink::activeRenderEndpoint();
            if (active.valid != impl_->audioActive.valid || active.id != impl_->audioActive.id ||
                active.fallback != impl_->audioActive.fallback || active.channels != impl_->audioActive.channels ||
                active.downmix != impl_->audioActive.downmix) {
                const bool fellBack = active.fallback && !impl_->audioActive.fallback;
                impl_->audioActive = active;
                emit audioDevicesChanged();
                if (fellBack) emit notice(tr("所选音频设备不可用，已切到系统默认设备"), true);
            }
        }
        if (!had || impl_->publishedRevision != before) {
            const auto& s = impl_->snapshot;
            if (!had || wasSession != s.sessionId || wasTransport != s.transport ||
                wasRunning != s.running || wasImage != s.image || wasFailed != s.failed)
                veyra::log::info("qml-window", std::format(
                    "source-state session={} transport={} running={} image={} failed={} opening={} revision={}",
                    s.sessionId, int(s.transport), s.running, s.image, s.failed,
                    impl_->openingSource, impl_->publishedRevision));
            impl_->power.update(s.running && !s.failed && !s.image && s.transport == engine::TransportState::Playing);
            // Custom (format badge): announce the source format once per session,
            // when the picture actually starts. `frames > 0` matters: the transport
            // flips to Playing when the source opens, which is before the first
            // frame carried its dynamic metadata, so announcing there would say
            // "SDR" for an HDR Vivid or HDR10+ stream.
            if (s.transport == engine::TransportState::Playing && !s.image && !s.failed &&
                s.frames > 0 && !s.sourceHdrLabel.empty() &&
                (impl_->formatBadgeSession != s.sessionId || impl_->formatBadgeLabel != s.sourceHdrLabel))
                showFormatBadge(s);
            if (had && !wasFailed && s.failed && !s.capture && !s.remotePlay &&
                impl_->prefString("decode") == QLatin1String("hardware"))
                emit notice(tr("已设为“强制硬解”，这个文件无法用硬件解码打开；可在 设置 → 播放 改回“自动”"), true);
            if (!s.failed && s.running && s.metrics.flow.counters.realPresented > 0 && impl_->onlineFailed) {
                clearOnlineFailure();
            }
            if (had && !wasFailed && s.failed && impl_->liveKind == QLatin1String("url") &&
                (impl_->onlineActiveStream.ok || !impl_->onlineSourcePageUrl.isEmpty() ||
                 (impl_->onlinePlaybackSession != 0 && s.sessionId == impl_->onlinePlaybackSession))) {
                const QString why = veyra::ui::i18n::text(!s.network.message.empty() ? s.network.message : s.status);
                setOnlineFailure(why.isEmpty() ? tr("在线视频播放失败，请检查网络或重试") : why);
            }
            // A live source that fails says why, and the user is taken back to the
            // start page: the reason used to land only in the (closed) PS5 panel,
            // leaving a black cinema strip that looked like a minimised window.
            if (had && !wasFailed && s.failed && (s.capture || s.remotePlay)) {
                const QString why = veyra::ui::i18n::text(s.status);
                veyra::log::warn("ui-live-failed", std::format("remote={} status={}", s.remotePlay, utf8Of(s.status).toStdString()));
                QString text = why.isEmpty() ? (s.remotePlay ? tr("PS5 串流没有连上") : tr("采集没有开始")) : why;
                // The interface itself may be gone with the device (Qt loses it too), so
                // the hint is also left for the next start.
                const QString injected = utf8Of(gfx::riskyInjections());
                if (const QString advice = injectionAdvice(injected); !advice.isEmpty()) {
                    text += QStringLiteral("；") + advice;
                    QFile marker(lastFailurePath());
                    if (marker.open(QIODevice::WriteOnly)) marker.write((QStringLiteral("device\n") + injected + QStringLiteral("\n")).toUtf8());
                }
                const auto now = std::chrono::steady_clock::now();
                const bool reconnect = s.gpuFailed && !s.remotePlay && impl_->liveKind == QLatin1String("capture") &&
                    (impl_->gpuReconnectLast == std::chrono::steady_clock::time_point{} || now - impl_->gpuReconnectLast > std::chrono::minutes(10));
                if (s.gpuFailed) veyra::log::warn("gpu-reconnect", std::format("session={} kind={} automatic={}", s.sessionId, impl_->liveKind.toStdString(), reconnect));
                if (reconnect) {
                    impl_->gpuReconnectSession = s.sessionId;
                    impl_->gpuReconnectDue = {};
                    text += QStringLiteral("；") + (fgEnabled()
                        ? tr("将暂时关闭补帧并自动重新连接采集卡一次")
                        : tr("将自动重新连接采集卡一次"));
                }
                emit notice(text, true);
                if (!reconnect && impl_->currentPage == QLatin1String("min")) emit navigate(QStringLiteral("home"));
            }
            // Engine watchdog (field logs(15)): a frozen picture says why, once.
            if (had && !wasCaptureDriverWaiting && s.captureDriverWaitMs) emit notice(statusText(), true);
            if (had && !wasEngineHung && s.status == engine::kEngineHangStatus) emit notice(uiText(s.status), true);
            // Network sources (#48): a recovered connection and now-and-then loss summaries.
            if (s.sessionId != impl_->netNoticeSession) {
                impl_->netNoticeSession = s.sessionId;
                impl_->netLossReported = 0;
                impl_->netReconnectsReported = 0;
                impl_->netLossNoticeAt = {};
            }
            if (s.network.active) {
                const auto now = std::chrono::steady_clock::now();
                if (s.network.reconnects > impl_->netReconnectsReported) {
                    impl_->netReconnectsReported = s.network.reconnects;
                    emit notice(tr("网络已重新连接，继续播放"), false);
                }
                const uint64_t lost = std::max(s.network.corruptPackets, s.network.corruptFrames);
                if (lost > impl_->netLossReported &&
                    (impl_->netLossNoticeAt == std::chrono::steady_clock::time_point{} ||
                     now - impl_->netLossNoticeAt >= std::chrono::seconds(20))) {
                    emit notice(tr("检测到网络丢包，已自动跳过 %1 处").arg(qulonglong(lost - impl_->netLossReported)), false);
                    impl_->netLossReported = lost;
                    impl_->netLossNoticeAt = now;
                }
            }
            const bool structuralChanged = !had ||
                wasSession != s.sessionId || wasTransport != s.transport || wasRunning != s.running ||
                wasImage != s.image || wasFailed != s.failed || wasOpeningSource != impl_->openingSource ||
                prevSnap.capture != s.capture || prevSnap.applying != s.applying ||
                prevSnap.captureEnhancementLoading != s.captureEnhancementLoading ||
                prevSnap.nrPreparing != s.nrPreparing ||
                prevSnap.fsrSrProviderVersion != s.fsrSrProviderVersion ||
                prevSnap.sourceWidth != s.sourceWidth || prevSnap.sourceHeight != s.sourceHeight ||
                std::abs(prevSnap.nominalSourceFps - s.nominalSourceFps) > 0.01 ||
                prevSnap.sourceRotationDegrees != s.sourceRotationDegrees ||
                std::abs(prevSnap.sourceDisplayAspect - s.sourceDisplayAspect) > 0.001 ||
                prevSnap.sourceHdr != s.sourceHdr || prevSnap.sourceHdrLabel != s.sourceHdrLabel ||
                prevSnap.sourceMasteringPeakNits != s.sourceMasteringPeakNits ||
                prevSnap.sourceMaxCllNits != s.sourceMaxCllNits || prevSnap.sourceMaxFallNits != s.sourceMaxFallNits ||
                prevSnap.sourceDoviProfile != s.sourceDoviProfile || prevSnap.sourceDoviRpu != s.sourceDoviRpu ||
                prevSnap.sourceDoviEnhancement != s.sourceDoviEnhancement || prevSnap.sourceHdr10Plus != s.sourceHdr10Plus ||
                prevSnap.audioTracks.size() != s.audioTracks.size() || prevSnap.selectedAudioTrack != s.selectedAudioTrack ||
                prevSnap.nrActive != s.nrActive || prevSnap.srActive != s.srActive || prevSnap.fgActive != s.fgActive ||
                prevSnap.nrAutoActive != s.nrAutoActive || prevSnap.nrAutoPercent != s.nrAutoPercent || prevSnap.nrAutoStatus != s.nrAutoStatus ||
                prevSnap.nrReuseActive != s.nrReuseActive || prevSnap.nrReuseLevel != s.nrReuseLevel || prevSnap.nrReuseUnavailable != s.nrReuseUnavailable ||
                prevSnap.videoHdrActive != s.videoHdrActive || prevSnap.captureRecovering != s.captureRecovering ||
                prevSnap.captureHalfRate != s.captureHalfRate || prevSnap.captureHalfRateSuggested != s.captureHalfRateSuggested ||
                prevSnap.captureSampledBlack != s.captureSampledBlack || prevSnap.captureDriverWaitMs != s.captureDriverWaitMs ||
                prevSnap.vramFullscreenUnsafe != s.vramFullscreenUnsafe || prevSnap.fgBudgetLimited != s.fgBudgetLimited ||
                prevSnap.smartSrWidth != s.smartSrWidth || prevSnap.smartSrHeight != s.smartSrHeight || prevSnap.smartSrAboveLimit != s.smartSrAboveLimit || prevSnap.smartSrSettled != s.smartSrSettled ||
                prevSnap.smartSrOrigin != s.smartSrOrigin || prevSnap.smartSrFileState != s.smartSrFileState || prevSnap.smartSrFileHeight != s.smartSrFileHeight || prevSnap.smartSrTwice != s.smartSrTwice ||
                prevSnap.smartSrActive != s.smartSrActive || prevSnap.smartSrBlocked != s.smartSrBlocked ||
                prevSnap.metrics.resolution.settingsRevision != s.metrics.resolution.settingsRevision ||
                prevSnap.network.active != s.network.active || prevSnap.network.state != s.network.state ||
                prevSnap.network.timeshiftEnabled != s.network.timeshiftEnabled || prevSnap.network.live != s.network.live ||
                std::abs(prevSnap.duration - s.duration) > 0.05 ||
                std::abs(prevSnap.volume - s.volume) > 0.001f || prevSnap.muted != s.muted ||
                std::abs(prevSnap.playbackRate - s.playbackRate) > 0.001 ||
                prevSnap.applied.revision != s.applied.revision || prevSnap.desired.revision != s.desired.revision ||
                prevSnap.rejectedRevision != s.rejectedRevision || prevSnap.remotePlay != s.remotePlay ||
                prevSnap.status != s.status || prevSnap.backendWarning != s.backendWarning ||
                prevSnap.colorStatus != s.colorStatus || prevSnap.videoHdrStatus != s.videoHdrStatus ||
                prevSnap.posterWidth != s.posterWidth || prevSnap.posterHeight != s.posterHeight ||
                prevSnap.metrics.resolution.output.width != s.metrics.resolution.output.width ||
                prevSnap.metrics.resolution.output.height != s.metrics.resolution.output.height ||
                prevSnap.xessGenerationSuppressed != s.xessGenerationSuppressed;

            if (structuralChanged || prevSnap.inputVideoBps != s.inputVideoBps ||
                prevSnap.inputAudioBps != s.inputAudioBps || prevSnap.sourceVideoCodec != s.sourceVideoCodec ||
                prevSnap.sourceDeinterlaced != s.sourceDeinterlaced ||
                prevSnap.captureAudio.inputChannels != s.captureAudio.inputChannels ||
                prevSnap.captureAudio.inputChannelMask != s.captureAudio.inputChannelMask ||
                prevSnap.captureAudio.inputBitstream != s.captureAudio.inputBitstream) emit inputSignalChanged();
            if (structuralChanged) {
                ++impl_->telemetryGeneration;
                impl_->playbackTickCounter = 0;
                impl_->lastPublishedPosition = s.position;
                impl_->lastPublishedSpeed = s.playbackSpeed;
                emit mediaStateChanged();
                emit snapshotChanged();
                emit playbackTickChanged();
                emit telemetryChanged();
            } else {
                const bool jumped = std::abs(s.position - impl_->lastPublishedPosition) > 0.45;
                if (jumped || ++impl_->playbackTickCounter >= 15) {
                    impl_->playbackTickCounter = 0;
                    if (std::abs(s.position - impl_->lastPublishedPosition) > 0.04 ||
                        std::abs(s.playbackSpeed - impl_->lastPublishedSpeed) > 0.005) {
                        impl_->lastPublishedPosition = s.position;
                        impl_->lastPublishedSpeed = s.playbackSpeed;
                        emit playbackTickChanged();
                    }
                }
                if (telemetryTick) {
                    ++impl_->telemetryGeneration;
                    emit telemetryChanged();
                }
            }
        } else if (telemetryTick && impl_->snapshot.running) {
            ++impl_->telemetryGeneration;
            emit telemetryChanged();
        }
        // The reconnect waits for the failed session's teardown (the GPU reset can hold it for
        // seconds) and is dropped if anything else was opened meanwhile.
        if (impl_->gpuReconnectSession) {
            const auto& s = impl_->snapshot;
            const auto now = std::chrono::steady_clock::now();
            if (s.sessionId != impl_->gpuReconnectSession || impl_->openingSource) {
                veyra::log::info("gpu-reconnect", "cancelled: another source was opened");
                impl_->gpuReconnectSession = 0;
            } else if (!s.running) {
                if (impl_->gpuReconnectDue == std::chrono::steady_clock::time_point{}) impl_->gpuReconnectDue = now + std::chrono::seconds(3);
                else if (now >= impl_->gpuReconnectDue) {
                    impl_->gpuReconnectSession = 0; impl_->gpuReconnectLast = now;
                    const bool disabledFg = fgEnabled();
                    if (disabledFg) {
                        setFgEnabled(false);
                        veyra::log::warn("gpu-reconnect", "disabled frame generation before capture reconnect after GPU failure");
                    }
                    veyra::log::warn("gpu-reconnect", "reconnecting the capture card after the GPU failure");
                    emit notice(disabledFg
                        ? tr("已暂时关闭补帧以避免再次卡死，正在自动重新连接采集卡")
                        : tr("正在自动重新连接采集卡"), false);
                    resumeCaptureSession();
                }
            }
        }
        // An export in flight needs its own poll; it is a separate job and its
        // snapshot is not part of the player snapshot.
        if (impl_->exportQueue.queue().needsTick()) pollExport();
        tickPlaylist();
    });
    impl_->timer->start(16);
    startGpuSampler();
    // Overlays that hook presentation get injected into this process when a D3D device
    // appears (Qt's at start, the engine's at open); see gfx/PresentationHooks.h for what
    // they broke in the field. Log each once (every 2 s for two minutes, then every 10 s).
    auto* hookTimer = new QTimer(this);
    connect(hookTimer, &QTimer::timeout, this, [this, hookTimer, started = GetTickCount64()] {
        struct Seen { const wchar_t* module; const char* product; };
        static const Seen others[] = {
            {L"graphics-hook64.dll", "OBS game capture"}, {L"DiscordHook64.dll", "Discord overlay"},
            {L"gameoverlayrenderer64.dll", "Steam overlay"}, {L"nvspcap64.dll", "NVIDIA overlay / instant replay"},
            {L"ow-graphics-hook64.dll", "Overwolf overlay"},
        };
        static bool loggedOthers[std::size(others)]{};
        for (size_t k = 0; k < std::size(others); ++k)
            if (!loggedOthers[k] && GetModuleHandleW(others[k].module)) {
                loggedOthers[k] = true;
                veyra::log::info("overlay-hooks", std::format("{} is injected into this process", others[k].product));
            }
        // RivaTuner / GamePP are only logged. The XeSS guard that switched frame generation
        // away from XeSS while they were injected was removed on request (2026-10-02): the
        // interface now draws with Direct3D 12 like 1.4.4's process, which is what they
        // coexisted with.
        static bool handled = false;
        if (const auto* hook = gfx::injectedPresentationHook(); hook && !handled) {
            handled = true;
            veyra::log::warn("overlay-hooks", std::format("{} is injected into this process ({})",
                hook->product, QString::fromWCharArray(hook->module).toStdString()));
            if (GetModuleHandleW(L"RTSSHooks64.dll")) {
                wchar_t path[32768]{};
                GetModuleFileNameW(GetModuleHandleW(L"RTSSHooks64.dll"), path, DWORD(std::size(path)));
                veyra::log::info("overlay-hooks", std::format("RTSS hook module: activeServer={} path={}",
                    gfx::rivaTunerRunning(), QString::fromWCharArray(path).toStdString()));
            }
        }
        // Offload process-table enumeration (CreateToolhelp32Snapshot) to a background
        // thread so periodic overlay checks never stall the GUI thread or Raw Input.
        if (!impl_->overlayScanRunning.exchange(true)) {
            const bool needGpuUiCheck = !qApp->property("veyraSoftwareUi").toBool() && !qApp->property("veyraUiRendererForced").toBool();
            const bool ignoreNv = GetEnvironmentVariableW(L"VEYRA_TEST_IGNORE_NVIDIA_OVERLAY", nullptr, 0) != 0;
            const bool ignoreGpp = GetEnvironmentVariableW(L"VEYRA_TEST_IGNORE_GAMEPP", nullptr, 0) != 0;
            const bool ignoreDouyin = GetEnvironmentVariableW(L"VEYRA_TEST_IGNORE_DOUYIN", nullptr, 0) != 0;
            const bool rtssModule = GetModuleHandleW(L"RTSSHooks64.dll") != nullptr;
            const bool gppModule = gfx::gamePPInjected();
            QPointer<QmlPlayerBridge> guard(this);
            std::thread([guard, needGpuUiCheck, ignoreNv, ignoreGpp, ignoreDouyin, rtssModule, gppModule] {
                const auto scan = gfx::scanPresentationOverlays();
                if (!guard) return;
                QMetaObject::invokeMethod(guard.data(), [guard, scan, needGpuUiCheck, ignoreNv, ignoreGpp, ignoreDouyin, rtssModule, gppModule] {
                    if (!guard) return;
                    auto* self = guard.data();
                    self->impl_->overlayScanRunning.store(false);
                    static bool rivaTunerLate = false;
                    if (!rivaTunerLate && needGpuUiCheck && rtssModule && scan.rivaTuner) {
                        rivaTunerLate = true;
                        const bool automatic = self->impl_->prefString("overlayCompat") != QLatin1String("off");
                        veyra::log::warn("overlay-hooks", std::format("RivaTuner injected into a run with a GPU interface; its OSD is off in this process ({})",
                            automatic ? "active OSD server: compatibility restart suggested" : "monitoring compatibility off"));
                        if (automatic) emit self->overlayRestartSuggested(QStringLiteral("rtss"));
                    }
                    static bool nvidiaOverlayLate = false;
                    if (!nvidiaOverlayLate && needGpuUiCheck && !ignoreNv && scan.nvidiaOverlay) {
                        nvidiaOverlayLate = true;
                        const bool automatic = self->impl_->prefString("overlayCompat") != QLatin1String("off");
                        veyra::log::warn("overlay-hooks", std::format("NVIDIA overlay is on in a run with a GPU interface ({})",
                            automatic ? "compatibility restart suggested" : "monitoring compatibility off"));
                        if (automatic) emit self->overlayRestartSuggested(QStringLiteral("nvidia"));
                    }
                    static bool gamePPLate = false;
                    if (!gamePPLate && needGpuUiCheck && !ignoreGpp && (gppModule || scan.gamePP)) {
                        gamePPLate = true;
                        const bool automatic = self->impl_->prefString("overlayCompat") != QLatin1String("off");
                        veyra::log::warn("overlay-hooks", std::format("GamePP is running or injected in a run with a GPU interface ({})",
                            automatic ? "compatibility restart suggested" : "monitoring compatibility off"));
                        if (automatic) emit self->overlayRestartSuggested(QStringLiteral("gamepp"));
                    }
                    const bool automatic = self->impl_->prefString("overlayCompat") != QLatin1String("off");
                    const bool douyinActive = automatic && !ignoreDouyin && scan.douyin;
                    if (douyinActive != self->impl_->liveCompanionCap) {
                        self->impl_->liveCompanionCap = douyinActive;
                        veyra::log::info("gpu-priority", std::format("Douyin live companion running={} cap={}", douyinActive, douyinActive ? "High" : "none"));
                        emit self->preferencesChanged();
                    }
                    self->applyDisplaySrTarget();   // G2a: the window may have moved to another monitor
                    static const bool ignoreObs = GetEnvironmentVariableW(L"VEYRA_TEST_IGNORE_OBS", nullptr, 0) != 0;
                    const bool wasObsCompatible=self->impl_->obsCompatCap;
                    self->impl_->obsRunning = scan.obs && !ignoreObs;
                    self->applyCoRunningCap();
                    if(!wasObsCompatible&&self->impl_->obsCompatCap&&needGpuUiCheck){
                        const auto p=gfx::gpuPriorityStatus();
                        emit self->notice(p.coRunningCapped
                            ? tr("检测到 OBS。GPU 优先级已限制为“高”，重启 Veyra 后界面将使用软件绘制。")
                            : tr("检测到 OBS。重启 Veyra 后界面将使用软件绘制。"),false);
                    }
                    // O1e: OBS takes the newest frame at its canvas rate (usually 60); an output
                    // rate that is not a whole multiple or divisor of 60 (90 = 30 fps x 3) is
                    // shown unevenly in the stream. Said once while compatibility is in effect.
                    if (self->impl_->obsCompatCap && !self->impl_->obsJudderHintShown) {
                        const double fps = self->submitFps();
                        const double up = fps / 60.0, down = fps > 0 ? 60.0 / fps : 0.0;
                        const bool uneven=self->impl_->snapshot.transport==engine::TransportState::Playing&&fps>=20&&
                            std::abs(up-std::round(up))>.05&&std::abs(down-std::round(down))>.05;
                        self->impl_->obsJudderSamples=uneven?self->impl_->obsJudderSamples+1:0;
                        if (self->impl_->obsJudderSamples>=2) {
                            self->impl_->obsJudderHintShown = true;
                            veyra::log::info("gpu-priority", std::format("streaming hint: output {:.1f} fps is not a whole multiple of a 60 fps canvas", fps));
                            emit self->notice(tr("直播时画面输出 %1 帧，与 OBS 常用的 60 帧画布不成整数倍。请将输出帧率与画布匹配，或用 Veyra 虚拟摄像机按 OBS 帧率取帧").arg(qRound(fps)), false);
                        }
                    }
                }, Qt::QueuedConnection);
            }).detach();
        }
        // RivaTuner's default hooking keeps OBS game capture from hooking any Direct3D 12
        // program (2026-10-03, RTSS 7.3.5.28314 + OBS 32.1.2, a bare D3D12 window included;
        // RTSS version corrected against the executable on 2026-10-04); its
        // "Use Microsoft Detours API hooking" option lets both work. Said once, ever.
        static bool obsWithRivaTuner = false;
        if (!obsWithRivaTuner && GetModuleHandleW(L"graphics-hook64.dll") && GetModuleHandleW(L"RTSSHooks64.dll")) {
            obsWithRivaTuner = true;
            veyra::log::warn("overlay-hooks", "OBS game capture and RivaTuner are both injected: OBS may not get the picture unless RTSS uses Detours hooking for Veyra");
            if (!impl_->prefs.value(QStringLiteral("obsRivaTunerHintShown")).toBool()) {
                impl_->prefs[QStringLiteral("obsRivaTunerHintShown")] = true;
                (void)impl_->savePrefs();
                emit notice(tr("检测到 OBS 游戏采集和小飞机（RTSS）同时注入 Veyra。两者默认的挂钩方式冲突，OBS 游戏采集可能抓不到画面（任何 D3D12 程序都一样）。"
                               "在 RTSS 里添加 veyra_qml_ui.exe，并在它的设置中勾选“Use Microsoft Detours API hooking”；或在 OBS 改用窗口采集（Windows 10 1903+）"), false);
            }
        }
        // Overlays inject when they decide the window is a game, e.g. on entering fullscreen
        // long after start; after the first two minutes look every 10 s instead of every 2 s.
        if (GetTickCount64() - started > 120000 && hookTimer->interval() < 10000) hookTimer->setInterval(10000);
    });
    hookTimer->start(2000);
    // The previous run crashed or lost the GPU with a known-risky component injected:
    // say so once the window is up (the crash handler cannot show anything itself).
    QTimer::singleShot(2500, this, [this] {
        QFile marker(lastFailurePath());
        if (!marker.exists()) return;
        QByteArray raw;
        if (marker.open(QIODevice::ReadOnly)) raw = marker.readAll();
        marker.close();
        marker.remove();
        // The crash handler writes UTF-16 (no allocation in the filter); the bridge UTF-8.
        const QString text = raw.size() > 1 && raw.at(1) == 0
            ? QString::fromUtf16(reinterpret_cast<const char16_t*>(raw.constData()), raw.size() / 2) : QString::fromUtf8(raw);
        const QStringList lines = text.split(QLatin1Char('\n'));
        const QString kind = lines.value(0), modules = lines.value(1);
        QString advice = injectionAdvice(kind + QLatin1Char(',') + modules);
        veyra::log::info("overlay-hooks", std::format("previous run: {} injected={}", kind.toStdString(), modules.toStdString()));
        if (advice.isEmpty()) return;
        const QString head = kind.startsWith(QStringLiteral("crash"))
            ? tr("上次 Veyra 异常退出（崩溃在 %1）").arg(kind.mid(6).trimmed())
            : tr("上次采集时显卡设备丢失");
        emit notice(head + QStringLiteral("；") + advice, true);
    });
    // Unsupported saved FG choices were repaired together with both modes
    // above, using actual provider availability rather than a brand alone.
}
QObject* QmlPlayerBridge::liveTranslation() const { return liveTranslation_; }

QmlPlayerBridge::~QmlPlayerBridge() {
    teardownOnlineStream();
    ++impl_->m3uFetchGen;
    if (impl_->m3uReply) {
        impl_->m3uReply->disconnect(this);
        impl_->m3uReply->abort();
        impl_->m3uReply->deleteLater();
        impl_->m3uReply = nullptr;
    }
    // The child owns the local matcher. Prevent a repaint during bridge teardown.
    gameSub_->disconnect(this);
    gameSub_->setEnabled(false);
    // Tear down offscreen HUD renderers and clear GPU overlay mailboxes before engine stops.
    impl_->displayHud.reset();
    impl_->recordingHud.reset();
    impl_->activeRecordingHudMailbox.reset();
    impl_->displaySubtitleRasterizer.clearCache();
    impl_->captureSubtitleRasterizer.clearCache();
    impl_->engine.displayOverlays().subtitles.publish({});
    impl_->engine.displayOverlays().gameSubHud.publish({});
    impl_->engine.displayOverlays().danmakuChat.publish({});
    impl_->engine.captureOverlays().subtitles.publish({});
    impl_->engine.captureOverlays().gameSubHud.publish({});
    impl_->engine.captureOverlays().danmakuChat.publish({});
#if defined(VEYRA_ENABLE_REMOTEPLAY) || defined(VEYRA_ENABLE_MOONLIGHT)
    impl_->streamInput->releasePs5();
    impl_->streamInput->capture(false);
#endif
    // Before anything is torn down: this reads the playback position.
    // The overlay is a child window: it has to go before the video window does.
    impl_->prefs[QStringLiteral("autoWindowsHdr")] = impl_->prefBool("autoWindowsHdr", false);
    impl_->presentation.fullscreen = false;
    syncAutoWindowsHdr(true);
    flushHdrMemory();
    if (qApp) qApp->removeEventFilter(this);
    if (qApp) qApp->removeNativeEventFilter(&impl_->displayEventFilter);
    // rememberPosition(true) writes every preference, including any pending interactive changes.
    if (impl_->prefsSaveTimer) impl_->prefsSaveTimer->stop();
    rememberPosition(true);
    if (impl_->sessionSaveTimer) impl_->sessionSaveTimer->stop();
    if (!impl_->persistSession())
        veyra::log::error("ui-session", utf8Of(impl_->facade.error()).toStdString());
}



} // namespace veyra::ui
