#include "veyra/ui/PlayerUiFacade.h"

#include "veyra/RuntimePaths.h"
#include "veyra/Log.h"
#include "veyra/engine/PresetStore.h"
#include "veyra/media/NetworkScheme.h"
#include "veyra/ui/NetworkHistory.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <format>
#include <iomanip>
#include <sstream>

namespace veyra::ui {
namespace {
constexpr std::string_view protectedRecentPrefix = "dpapi:";
std::string utf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string r(n > 0 ? size_t(n) : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), r.data(), n, nullptr, nullptr);
    return r;
}
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring r(n > 0 ? size_t(n) : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), r.data(), n);
    return r;
}
// Network buffering keeps the playback position frozen, so its own numbers have
// to count as a change. Rounded to what the panel prints so the 100 ms stat
// refresh does not repaint on every poll.
bool sameNetwork(const veyra::media::NetworkStats& a, const veyra::media::NetworkStats& b) {
    return a.active == b.active && a.live == b.live && a.state == b.state && a.bandwidthLow == b.bandwidthLow &&
        a.httpMatroskaSubtitles == b.httpMatroskaSubtitles &&
        a.reconnects == b.reconnects && a.reconnectAttempt == b.reconnectAttempt && a.stalls == b.stalls &&
        a.corruptPackets == b.corruptPackets && a.corruptFrames == b.corruptFrames && a.skippedFrames == b.skippedFrames &&
        a.message == b.message &&
        std::llround(a.bufferedSeconds * 10) == std::llround(b.bufferedSeconds * 10) &&
        std::llround(a.targetSeconds * 10) == std::llround(b.targetSeconds * 10) &&
        std::llround(a.downloadBytesPerSecond / 1.0e5) == std::llround(b.downloadBytesPerSecond / 1.0e5);
}
// Only the fields the UI can show are compared. Comparing the whole struct is
// fine too, but calling it out keeps the intent visible: a change here is what
// makes the UI repaint.
bool sameSnapshot(const veyra::engine::PlayerSnapshot& a, const veyra::engine::PlayerSnapshot& b) {
    return sameNetwork(a.network, b.network) &&
        (!a.network.active || (a.metrics.flow.counters.realPresented > 0) == (b.metrics.flow.counters.realPresented > 0)) &&
        a.displayVrrMinimumHz==b.displayVrrMinimumHz&&a.displayCompositionMode==b.displayCompositionMode&&
        a.presentationStatus==b.presentationStatus&&a.presentationEffective==b.presentationEffective&&
        a.presentationRevision==b.presentationRevision&&a.presentationProviderOwned==b.presentationProviderOwned&&
        a.transport == b.transport && a.sessionId == b.sessionId && a.position == b.position &&
        a.duration == b.duration && a.frames == b.frames && a.generated == b.generated &&
        a.captureHalfRateSuggested == b.captureHalfRateSuggested &&
        a.status == b.status && a.savedFramePath == b.savedFramePath && a.savedFrameSecondaryPath == b.savedFrameSecondaryPath && a.savedFrameConvertedToSdr == b.savedFrameConvertedToSdr && a.backendWarning == b.backendWarning && a.nrPreparing == b.nrPreparing && a.sourceNotice == b.sourceNotice &&
        a.applying == b.applying && a.captureEnhancementLoading == b.captureEnhancementLoading &&
        a.rejectedRevision == b.rejectedRevision &&
        a.desired == b.desired && a.applied == b.applied && a.nrActive == b.nrActive &&
        a.nrModelLabModels == b.nrModelLabModels &&
        a.srActive == b.srActive && a.fgActive == b.fgActive && a.failed == b.failed &&
        a.fsrSrProviderVersion == b.fsrSrProviderVersion &&
        a.fgStepDownActive == b.fgStepDownActive && a.fgStepDownRequested == b.fgStepDownRequested &&
        a.fgStepDownEffective == b.fgStepDownEffective && a.fgStepDownFasterModel == b.fgStepDownFasterModel &&
        a.fgStepDownMixed == b.fgStepDownMixed && a.fgStepDownAutoRegulate == b.fgStepDownAutoRegulate &&
        a.fgStepDownEffectiveVfgQuality == b.fgStepDownEffectiveVfgQuality &&
        a.fgAreaState == b.fgAreaState && a.fgAreaReduced == b.fgAreaReduced && a.fgAreaOutputFps == b.fgAreaOutputFps && a.fgAreaWantedFps == b.fgAreaWantedFps &&
        a.smartSrActive == b.smartSrActive && a.smartSrSettled == b.smartSrSettled && a.smartSrBlocked == b.smartSrBlocked &&
        a.smartSrWidth == b.smartSrWidth && a.smartSrHeight == b.smartSrHeight &&
        a.volume == b.volume && a.muted == b.muted && a.selectedAudioTrack == b.selectedAudioTrack &&
        a.audioTracks.size() == b.audioTracks.size() && a.running == b.running &&
        a.captureAudio.inputChannels == b.captureAudio.inputChannels &&
        a.captureAudio.inputBitstream == b.captureAudio.inputBitstream && a.captureAudio.error == b.captureAudio.error &&
        a.sourceWidth == b.sourceWidth && a.sourceHeight == b.sourceHeight &&
        a.sourceDisplayAspect == b.sourceDisplayAspect && a.sourceRotationDegrees == b.sourceRotationDegrees &&
        a.capture == b.capture && a.image == b.image && a.captureRecovering == b.captureRecovering &&
        a.captureReconnectAttempts == b.captureReconnectAttempts && a.captureDriverWaitMs == b.captureDriverWaitMs &&
        a.playbackRate == b.playbackRate && a.vramRunawayMiB == b.vramRunawayMiB && a.vramFullscreenUnsafe == b.vramFullscreenUnsafe &&
        a.hudLockState == b.hudLockState && a.dynamicHudState == b.dynamicHudState && a.dlssgLiteState == b.dlssgLiteState &&
        a.vfgDmlActive == b.vfgDmlActive &&
        a.metrics.resolution.base.width == b.metrics.resolution.base.width &&
        a.metrics.resolution.base.height == b.metrics.resolution.base.height &&
        a.metrics.resolution.nr.width == b.metrics.resolution.nr.width &&
        a.metrics.resolution.nr.height == b.metrics.resolution.nr.height &&
        a.metrics.resolution.output.width == b.metrics.resolution.output.width &&
        a.metrics.resolution.output.height == b.metrics.resolution.output.height &&
        a.metrics.resolution.firstSrOutput == b.metrics.resolution.firstSrOutput &&
        a.metrics.resolution.dualSrApplied == b.metrics.resolution.dualSrApplied &&
        a.metrics.resolution.srInput == b.metrics.resolution.srInput &&
        a.metrics.resolution.srOutput == b.metrics.resolution.srOutput &&
        a.metrics.resolution.srPrescaleIneffective == b.metrics.resolution.srPrescaleIneffective &&
        a.metrics.resolution.srOutputIneffective == b.metrics.resolution.srOutputIneffective;
}
} // namespace

PlayerUiFacade::PlayerUiFacade(veyra::engine::EngineController& engine, std::filesystem::path dataDirectory)
    : engine_(engine),
      presets_((dataDirectory.empty() ? veyra::runtime::localDataDirectory() : dataDirectory) / L"presets.v1"),
      dataDirectory_(dataDirectory.empty() ? veyra::runtime::localDataDirectory() : dataDirectory),
      chainSessionStore_(dataDirectory_ / L"chain-session.v1") {}

bool PlayerUiFacade::loadChainSession(veyra::engine::ChainSession& session, veyra::engine::ChainSessionStore::StoredOptions& stored) {
    const bool loaded = chainSessionStore_.load(session, &stored);
    error_ = chainSessionStore_.error();
    return loaded;
}

bool PlayerUiFacade::saveChainSession(const veyra::engine::ChainSession& session) {
    if (chainSessionStore_.save(session)) return true;
    error_ = chainSessionStore_.error(); return false;
}

PlayerUiFacade::Frame PlayerUiFacade::poll() {
    // The engine owns the snapshot lock; taking it here and comparing keeps the
    // UI free of the read-modify pattern it used to do at 4 Hz.
    const auto snapshot = engine_.snapshot();
    const bool rejectedLabEdit = pendingNrRevision_ && snapshot.rejectedRevision == pendingNrRevision_;
    const auto& recoveredLab = snapshot.desired.nrModelLab;
    const bool stockFallback = snapshot.rejectedRevision > pendingNrRevision_ &&
        snapshot.desired.revision == snapshot.rejectedRevision && recoveredLab.enabledModels == 0 &&
        !snapshot.backendWarning.empty() &&
        veyra::engine::NrModelLabSettings::sameValues(recoveredLab.values(), pending_.nrModelLab.values());
    if ((rejectedLabEdit || stockFallback) && recoveredLab != pending_.nrModelLab) {
        pending_.nrModelLab = recoveredLab;
        lastAcceptedSettings_.reset();
        veyra::log::info("ui-nr-lab", std::format("rejectedRevision={} restoredModels={}",
            snapshot.rejectedRevision, unsigned(recoveredLab.enabledModels)));
    }
    if(pendingNrRevision_&&snapshot.rejectedRevision==pendingNrRevision_&&pending_.nrRuntime==requestedNrRuntime_) {
        pending_.nr=snapshot.desired.nr;
        if(pending_.nrLayerCount==snapshot.desired.nrLayerCount){
            for(uint32_t i=0;i<pending_.nrLayerCount&&i<pending_.nrLayers.size();++i)
                pending_.nrLayers[i].enabled=snapshot.desired.nrLayers[i].enabled;
        }
        pending_.nrRuntime=snapshot.desired.nrRuntime;pendingNrRevision_=0;
        lastAcceptedSettings_.reset();
        for(uint32_t i=0;i<pending_.nrLayerCount&&i<pending_.nrLayers.size();++i)
            pending_.nrLayers[i].runtime=pending_.nrRuntime;
        veyra::log::info("ui-nr-rollback",std::format("rejectedRevision={} restoredRuntime={}",snapshot.rejectedRevision,veyra::engine::nrRuntimeName(pending_.nrRuntime)));
    }
    // Area frame generation that failed while playing, or a request that was undone. Not older than the latest edit.
    if(snapshot.rejectedRevision!=0&&snapshot.rejectedRevision!=lastHandledAreaRejection_&&snapshot.rejectedRevision>=pendingFgRevision_){
        lastHandledAreaRejection_=snapshot.rejectedRevision;
        if(pending_.fgAreas!=snapshot.desired.fgAreas||pending_.fgTargetFps!=snapshot.desired.fgTargetFps){
            pending_.fgAreas=snapshot.desired.fgAreas;pending_.fgTargetFps=snapshot.desired.fgTargetFps;
            lastAcceptedSettings_.reset();
            veyra::log::info("ui-fg-rollback",std::format("rejectedRevision={} restoredAreas={} restoredTargetFps={}",
                snapshot.rejectedRevision,pending_.fgAreas?1:0,pending_.fgTargetFps));
        }
    }
    // A GPU/provider failure arrives after command admission. Match the exact
    // accepted revision so a stale rejection cannot overwrite a newer choice.
    // Opening a source assigns a new revision to the already accepted request.
    // VFG/ANR startup/runtime recovery keeps that revision and disables only FG.
    // Never reconcile a rejection older than the UI's latest accepted edit.
    const bool recoveredGraphFg=snapshot.rejectedRevision>=pendingFgRevision_&&
        snapshot.desired.revision==snapshot.rejectedRevision&&
        (requestedFgBackend_==veyra::engine::FrameGenerationBackend::Vfg||requestedFgBackend_==veyra::engine::FrameGenerationBackend::AmdVfg||requestedFgBackend_==veyra::engine::FrameGenerationBackend::Anr||
         requestedFgBackend_==veyra::engine::FrameGenerationBackend::AmdFrc||requestedFgBackend_==veyra::engine::FrameGenerationBackend::Rife)&&
        snapshot.desired.frameGenerationBackend==requestedFgBackend_&&
        snapshot.desired.vfgQuality==requestedVfgQuality_&&
        snapshot.desired.amdVfgFlowResolution==requestedAmdVfgFlowResolution_&&
        requestedFgMultiplier_>1&&snapshot.desired.multiplier==1&&
        !snapshot.backendWarning.empty();
    if(pendingFgRevision_&&(snapshot.rejectedRevision==pendingFgRevision_||recoveredGraphFg)&&
       pending_.frameGenerationBackend==requestedFgBackend_&&pending_.multiplier==requestedFgMultiplier_&&
       pending_.vfgQuality==requestedVfgQuality_&&pending_.amdVfgFlowResolution==requestedAmdVfgFlowResolution_&&
       pending_.vfgPerfOptimized==requestedVfgPerfOptimized_&&pending_.fgSmooth==requestedFgSmooth_){
        pending_.frameGenerationBackend=snapshot.desired.frameGenerationBackend;
        pending_.multiplier=snapshot.desired.multiplier;
        pending_.vfgQuality=snapshot.desired.vfgQuality;pending_.vfgAutoRegulate=snapshot.desired.vfgAutoRegulate;
        pending_.fgSmooth=snapshot.desired.fgSmooth;
        pending_.vfgPerfOptimized=snapshot.desired.vfgPerfOptimized;
        pending_.amdVfgFlowResolution=snapshot.desired.amdVfgFlowResolution;pendingFgRevision_=0;
        lastHandledFgRejection_=snapshot.rejectedRevision;
        lastAcceptedSettings_.reset();
        veyra::log::info("ui-fg-rollback",std::format("rejectedRevision={} restoredBackend={} restoredMultiplier={}",
            snapshot.rejectedRevision,int(pending_.frameGenerationBackend),pending_.multiplier));
    }else if(snapshot.rejectedRevision!=0&&snapshot.rejectedRevision!=lastHandledFgRejection_&&
             (pendingFgRevision_==0||snapshot.rejectedRevision>=pendingFgRevision_)&&
             snapshot.desired.frameGenerationBackend==veyra::engine::FrameGenerationBackend::Vfg&&
             pending_.frameGenerationBackend==veyra::engine::FrameGenerationBackend::Vfg&&
             !snapshot.backendWarning.empty()&&
             (snapshot.desired.vfgQuality!=pending_.vfgQuality||
              snapshot.desired.vfgAutoRegulate!=pending_.vfgAutoRegulate||
              snapshot.desired.fgSmooth!=pending_.fgSmooth||
              (pending_.multiplier>1&&snapshot.desired.multiplier==1))){
        // Source-open, capture-startup (`pendingFgRevision_ == 0`), or runtime Ada fault
        // recovery may downgrade VFG quality/auto-regulate (or disable VFG on CUDA poison)
        // under an engine-assigned revision without changing multiplier to 1 or matching
        // requestedVfgQuality_. Reconcile once per rejection without clobbering newer edits.
        pending_.frameGenerationBackend=snapshot.desired.frameGenerationBackend;
        pending_.multiplier=snapshot.desired.multiplier;
        pending_.vfgQuality=snapshot.desired.vfgQuality;
        pending_.vfgAutoRegulate=snapshot.desired.vfgAutoRegulate;
        pending_.fgSmooth=snapshot.desired.fgSmooth;
        pending_.amdVfgFlowResolution=snapshot.desired.amdVfgFlowResolution;
        pendingFgRevision_=0;
        lastHandledFgRejection_=snapshot.rejectedRevision;
        lastAcceptedSettings_.reset();
        veyra::log::info("ui-fg-rollback",std::format(
            "vfg-downgrade rejectedRevision={} restoredQuality={} restoredAutoRegulate={} restoredFgSmooth={} restoredMultiplier={}",
            snapshot.rejectedRevision,pending_.vfgQuality,pending_.vfgAutoRegulate?1:0,pending_.fgSmooth?1:0,pending_.multiplier));
    }
    // A source open can assign a fresh revision to a saved SR choice. Wait
    // for the safe tier to be applied and leave any newer request alone.
    if(pendingSrRevision_&&snapshot.rejectedRevision==pendingSrRevision_)pending_.sr=snapshot.desired.sr;
    if (pendingSrRevision_ && snapshot.rejectedRevision >= pendingSrRevision_ &&
        snapshot.applied.revision >= snapshot.rejectedRevision &&
        snapshot.applied.revision == snapshot.desired.revision && !snapshot.applying &&
        pending_.sr && snapshot.applied.sr) {
        using namespace veyra::engine;
        constexpr auto ultra = videoSrQualityFor(VideoSrFamily::Deblur, 4);
        constexpr auto medium = videoSrQualityFor(VideoSrFamily::Deblur, 2);
        const auto restoreTier = [&](uint32_t& pending, uint32_t desired, uint32_t applied) {
            if (pending != ultra || desired != medium || applied != medium) return false;
            pending = medium;
            return true;
        };
        const bool primary = restoreTier(pending_.videoSrQuality,
            snapshot.desired.videoSrQuality, snapshot.applied.videoSrQuality);
        const bool secondary = pending_.dualSrEnabled && snapshot.applied.dualSrEnabled &&
            restoreTier(pending_.dualSrQuality, snapshot.desired.dualSrQuality, snapshot.applied.dualSrQuality);
        if (primary || secondary) {
            pendingSrRevision_ = snapshot.applied.revision;
            lastAcceptedSettings_.reset();
            veyra::log::info("ui-sr-rollback", std::format("rejectedRevision={} quality={} dualQuality={}",
                snapshot.rejectedRevision, pending_.videoSrQuality, pending_.dualSrQuality));
        }
    }
    if (haveLast_ && snapshot.sessionId != last_.sessionId) {
        lastAcceptedSettings_.reset();
    }
    Frame frame;
    frame.snapshot = snapshot;
    frame.changed = !haveLast_ || !sameSnapshot(snapshot, last_);
    if (frame.changed) {
        last_ = snapshot;
        haveLast_ = true;
        ++revision_;
    }
    frame.revision = revision_;
    return frame;
}

bool PlayerUiFacade::applySettings(const veyra::engine::EnhancementSettings& savedSettings,
                                  std::optional<veyra::engine::ChainRuntimeOrder> order) {
    auto settings=savedSettings;
    settings.content=veyra::engine::currentContentRate(settings.content);
    // Same-value gate, complementing the engine-side one in
    // EngineController::publishSettingsRequest. That gate returns early for a
    // request EQUAL to desired_, but a request that differs in any non-video
    // field (audio, subtitle, preference state carried along in the struct) still
    // bumps the revision and flips snapshot_.applying - measured 2026-12-05:
    // during one playback start, such requests arrived every 40-50 ms for about
    // three seconds, 25 revisions in a row, and each flip made the UI show the
    // "applying picture settings" spinner even though the video configuration
    // never changed (sameVideoConfiguration stays true, so no graph rebuild -
    // the cost is the spinner flicker and the churn, not a rebuild).
    //
    // Call sites re-commit without checking: mode switches that re-apply the
    // active configuration, preference writes that rebuild settings from
    // scratch, session restore paths. A request identical to the last ACCEPTED
    // one is a no-op by definition: report success and leave the engine alone.
    // Compared AFTER the content-rate normalisation above, because that is the
    // field the engine actually sees. Requests carrying an `order` (chain
    // layout) bypass the gate on purpose - a different runtime order is never a
    // no-op even when the settings struct happens to compare equal.
    if (lastAcceptedSettings_ && settings == *lastAcceptedSettings_ && !order) {
        return true;
    }
    uint64_t acceptedRevision=0;
    if (!engine_.requestSettings(settings, order,&acceptedRevision)) return false;
    veyra::log::info("ui-settings-request", std::format(
        "accepted srTarget={} quality={} fgBackend={} flowBackend={} srPrescale={} srOutput={}",
        int(settings.srTarget), settings.videoSrQuality, int(settings.frameGenerationBackend), int(settings.opticalFlowBackend),
        uint32_t(settings.srPrescale), uint32_t(settings.srOutput)));
    pending_ = settings;
    lastAcceptedSettings_ = settings;
    pendingFgRevision_=acceptedRevision;
    pendingNrRevision_=acceptedRevision;requestedNrRuntime_=settings.nrRuntime;
    pendingSrRevision_=acceptedRevision;
    requestedFgBackend_=settings.frameGenerationBackend;requestedFgMultiplier_=settings.multiplier;
    requestedVfgQuality_=settings.vfgQuality;
    requestedVfgPerfOptimized_=settings.vfgPerfOptimized;
    requestedFgSmooth_=settings.fgSmooth;
    requestedAmdVfgFlowResolution_=settings.amdVfgFlowResolution;
    return true;
}

bool PlayerUiFacade::applying() const {
    // The engine publishes both the desired and the applied settings; a
    // difference means a transaction is still in flight.
    return engine_.snapshot().applying;
}

bool PlayerUiFacade::applyPreset(size_t index) {
    const auto& entries = presets_.entries();
    if (index >= entries.size()) { error_ = L"预设不存在"; return false; }
    auto settings = pending_;
    veyra::engine::PresetLibrary::apply(entries[index], settings);
    return applySettings(settings);
}

bool PlayerUiFacade::savePreset(const veyra::engine::PresetEntry& entry, bool replace) {
    if (!presets_.put(entry, replace)) { error_ = presets_.error(); return false; }
    return true;
}

bool PlayerUiFacade::importLegacyStores() {
    // The library has to be read first: importing into an unloaded library would
    // save it as built-ins plus imports and overwrite the user's own presets.v1.
    // A corrupt file stays loaded-as-corrupt, and the library then refuses to save.
    if (!presetsLoaded_) {
        presetsLoaded_ = true;
        // 2.0 ships no built-in presets (user decision 2026-09-29).
        presets_.setIncludeBuiltins(false);
        if (!presets_.load()) { error_ = presets_.error(); return false; }
        error_ = presets_.error(); // Successful legacy migration carries an explicit notice.
    }
    // The old files are read-only inputs: they stay on disk untouched so a
    // downgrade still finds them. Their positional schema is owned by
    // PresetStore, so the migration goes through that parser instead of
    // re-implementing it (and silently reading fields in the wrong order).
    std::vector<veyra::engine::PresetEntry> imported;
    auto readStore = [&imported](const std::filesystem::path& path, bool chainOnly) {
        if (!std::filesystem::exists(path)) return;
        veyra::engine::PresetStore store(path);
        if (!store.load()) return;   // corrupt or unsupported: leave it alone
        for (const auto& legacy : store.entries()) {
            if (legacy.name.empty()) continue;
            veyra::engine::PresetEntry entry;
            entry.name = legacy.name;
            entry.note = chainOnly ? L"由旧的 NR 预设导入" : L"由旧预设导入";
            entry.kind = veyra::engine::ChainMode::List;
            entry.builtin = false;
            if (chainOnly) {
                auto settings = legacy.settings;
                settings.color = {};
                settings.videoHdr = {};
                settings.multiplier = 1;
                entry.contents = veyra::engine::presetContentMask(veyra::engine::PresetContent::Chain);
                entry.chain = veyra::engine::toChain(settings);
            } else {
                entry.contents = veyra::engine::kPresetAllContent;
                entry.chain = veyra::engine::toChain(legacy.settings);
                entry.color = legacy.settings.color;
                entry.fg = {std::max(2u, legacy.settings.multiplier), legacy.settings.frameGenerationBackend};
                entry.audioSync = legacy.settings.audioSync;
                entry.audioOffsetMs = legacy.settings.audioOffsetMs;
            }
            imported.push_back(std::move(entry));
        }
    };
    readStore(dataDirectory_ / L"user-presets.v1", false);
    readStore(dataDirectory_ / L"nr-presets.v1", true);
    // Old colour looks are a separate store with its own schema; they keep their
    // own file and loader, so they are not duplicated into the library here.
    if (imported.empty()) return true;
    if (!presets_.importLegacy(imported)) { error_ = presets_.error(); return false; }
    return true;
}

void PlayerUiFacade::noteRecentFile(const std::wstring& path) {
    if (path.empty() || media::networkMediaInput(path)) return;
    const auto slash = path.find_last_of(L"\\/");
    noteRecent({path, slash == std::wstring::npos ? path : path.substr(slash + 1), true, {}});
}

void PlayerUiFacade::noteRecentNetwork(const ProtectedNetworkAddress& address) {
    noteRecent({address.address(), {}, true, address.storage()});
}

void PlayerUiFacade::noteRecent(RecentEntry entry) {
    recent_.erase(std::remove_if(recent_.begin(), recent_.end(),
        [&](const RecentEntry& old) { return old.path == entry.path; }), recent_.end());
    recent_.insert(recent_.begin(), std::move(entry));
    if (recent_.size() > 8) recent_.resize(8);
    savePreferences();
}

void PlayerUiFacade::refreshRecentFiles() {
    for (auto& entry : recent_) {
        if (!entry.isNetwork()) entry.exists = std::filesystem::exists(entry.path);
    }
}

bool PlayerUiFacade::clearRecentFiles() {
    if (recent_.empty()) return true;
    std::vector<RecentEntry> previous;
    recent_.swap(previous);
    if (savePreferences()) return true;
    recent_.swap(previous);
    return false;
}

void PlayerUiFacade::noteCaptureSession(const CaptureSession& session) {
    captureSession_ = session;
    captureSession_.valid = !session.devicePath.empty();
    savePreferences();
}

std::filesystem::path PlayerUiFacade::preferencesPath() const {
    return dataDirectory_ / L"ui-session.v1";
}

bool PlayerUiFacade::savePreferencesLocked() {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "VEYRA_UI_SESSION 1\n";
    out << recent_.size() << '\n';
    for (const auto& entry : recent_) {
        // The legacy reader skips empty paths, so a downgrade still loads
        // the surrounding local history and the capture and UI preferences.
        if (entry.isNetwork()) {
            out << std::quoted("") << ' '
                << std::quoted(std::string(protectedRecentPrefix) + entry.protectedAddress) << '\n';
        } else {
            out << std::quoted(utf8(entry.path)) << ' ' << std::quoted(utf8(entry.label)) << '\n';
        }
    }
    out << (captureSession_.valid ? 1 : 0) << ' ' << std::quoted(utf8(captureSession_.devicePath)) << ' '
        << std::quoted(utf8(captureSession_.formatKey)) << ' ' << std::quoted(utf8(captureSession_.presetName)) << ' '
        << captureSession_.fps << '\n';
    // Appended after the capture session so a file written by an earlier build
    // still loads: the reader treats a missing tail as defaults.
    out << (reducedMotion_ ? 1 : 0) << ' ' << std::quoted(utf8(defaultPage_)) << '\n';
    const auto temporary = std::filesystem::path(preferencesPath()).concat(L".tmp");
    const auto data = out.str();
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) { error_ = L"界面状态写入失败"; return false; }
    DWORD written = 0;
    const bool ok = WriteFile(file, data.data(), DWORD(data.size()), &written, nullptr) && written == data.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok || !MoveFileExW(temporary.c_str(), preferencesPath().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ec;
        std::filesystem::remove(temporary, ec);
        error_ = ok ? L"界面状态替换失败" : L"界面状态写入失败";
        return false;
    }
    return true;
}

bool PlayerUiFacade::savePreferences() { return savePreferencesLocked(); }

bool PlayerUiFacade::loadPreferences() {
    // Missing file is the normal first-run case.
    if (!std::filesystem::exists(preferencesPath())) return true;
    std::ifstream f(preferencesPath(), std::ios::binary);
    if (!f) { error_ = L"界面状态无法读取"; return false; }
    const std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    std::string magic;
    int version = 0;
    size_t count = 0;
    if (!(in >> magic >> version) || magic != "VEYRA_UI_SESSION" || version != 1) { error_ = L"界面状态版本不支持"; return false; }
    if (!(in >> count) || count > 32) { error_ = L"界面状态条目数非法"; return false; }
    std::vector<RecentEntry> recent;
    for (size_t i = 0; i < count; ++i) {
        std::string path, label;
        if (!(in >> std::quoted(path) >> std::quoted(label))) { error_ = L"界面状态条目损坏"; return false; }
        if (path.empty()) {
            if (std::string_view(label).starts_with(protectedRecentPrefix)) {
                const auto network = ProtectedNetworkAddress::restore(std::string_view(label).substr(protectedRecentPrefix.size()));
                if (network) recent.push_back({network->address(), {}, true, network->storage()});
            }
            continue;
        }
        auto local = wide(path);
        if (local.empty() || media::networkMediaInput(local)) continue;
        // Skip synchronous existence checks for UNC shares and mapped network drives
        // (offline NAS/SMB can stall startup for 15-30 seconds), while preserving fast
        // local-drive presence checks.
        bool exists = true;
        const bool isUnc = (local.size() >= 2 && ((local[0] == L'\\' && local[1] == L'\\') || (local[0] == L'/' && local[1] == L'/')));
        if (!isUnc) {
            bool remoteDrive = false;
            if (local.size() >= 2 && local[1] == L':') {
                const wchar_t root[4]{local[0], L':', L'\\', L'\0'};
                const UINT dtype = GetDriveTypeW(root);
                remoteDrive = (dtype == DRIVE_REMOTE || dtype == DRIVE_NO_ROOT_DIR);
            }
            if (!remoteDrive) {
                std::error_code ec;
                exists = std::filesystem::exists(local, ec);
            }
        }
        recent.push_back({std::move(local), wide(label), exists, {}});
    }
    CaptureSession session;
    int valid = 0;
    std::string device, format, preset;
    if (!(in >> valid >> std::quoted(device) >> std::quoted(format) >> std::quoted(preset) >> session.fps)) { error_ = L"界面状态采集会话损坏"; return false; }
    session.devicePath = wide(device);
    session.formatKey = wide(format);
    session.presetName = wide(preset);
    session.valid = valid != 0 && !session.devicePath.empty();
    recent_ = std::move(recent);
    captureSession_ = std::move(session);
    // The shell preferences were appended after the capture session. A file from a
    // build that predates them simply has no tail, and that is not an error: the
    // defaults stand and the rest of the file is still valid.
    int reduced = 0;
    std::string defaultPage;
    if (in >> reduced >> std::quoted(defaultPage)) {
        reducedMotion_ = reduced != 0;
        if (!defaultPage.empty()) defaultPage_ = wide(defaultPage);
    }
    return true;
}
}
