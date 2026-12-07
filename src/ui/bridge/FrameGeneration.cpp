// QML bridge: FrameGeneration responsibilities.
#include "veyra/engine/DisplayFgBudget.h"
#include "veyra/pipeline/VfgAmdDmlBackend.h"
#include "../QmlPlayerBridge_p.h"

namespace veyra::ui {
// --- frame generation --------------------------------------------------------
QString QmlPlayerBridge::fgBackendName() const {
    switch(settings().frameGenerationBackend){
    case engine::FrameGenerationBackend::Dlss:return QStringLiteral("dlss");
    case engine::FrameGenerationBackend::XeSS:return QStringLiteral("xess");
    case engine::FrameGenerationBackend::Fsr:return QStringLiteral("fsr3");
    case engine::FrameGenerationBackend::Fsr4:return QStringLiteral("fsr4");
    case engine::FrameGenerationBackend::Vfg:
    case engine::FrameGenerationBackend::AmdVfg:return QStringLiteral("vfg");
    case engine::FrameGenerationBackend::Anr:return QStringLiteral("anr");
    case engine::FrameGenerationBackend::AmdFrc:return QStringLiteral("amdfrc");
    case engine::FrameGenerationBackend::Rife:return QStringLiteral("rife");
    }
    return {};
}
QVariantList QmlPlayerBridge::fgBackendChoices() const {
    QVariantList choices = {
        QVariantMap{{"id","vfg"},{"label",tr("VFG (Recommended · Best Quality)")},{"gold",true}},
        QVariantMap{{"id","dlss"},{"label",tr("DLSS Frame Generation")}},
        QVariantMap{{"id","fsr4"},{"label",tr("FSR 4 ML (RX 9000)")}},
        QVariantMap{{"id","fsr3"},{"label",tr("FSR 3.1 (Universal · 2X)")}},
        QVariantMap{{"id","xess"},{"label",tr("Intel XeSS (Experimental)")}},
        QVariantMap{{"id","amdfrc"},{"label",tr("AMD FRC (Video FG · 2X)")}},
        QVariantMap{{"id","rife"},{"label",tr("RIFE (AI Video FG · 2X / 3X)")}},
        QVariantMap{{"id","anr"},{"label",tr("ANR FG (Experimental · Lower Quality)")},{"danger",true}}
    };
    const auto caps = effectCapabilities();
    for (auto& choice : choices) {
        auto row = choice.toMap();
        const auto id = row.value("id").toString();
        const auto cap = caps.value(id).toMap();
        const bool downloadable = cap.value("downloadable").toBool();
        row["download"] = downloadable;
        row["disabled"] = !cap.value("available").toBool() && !downloadable;
        row["note"] = downloadable
            ? (id == QLatin1String("rife")
                ? tr("Click to download and enable ONNX Runtime DirectML & RIFE models (~250 MB)")
                : tr("Download from Apex Compute and enable (about 4.1 MB)"))
            : cap.value("reason");
        choice = row;
    }
    return choices;
}
QString QmlPlayerBridge::fgProviderText() const {
    if(fgBackendName()==QLatin1String("anr"))return tr("Experimental local FG (2X–6X) with more ghosting — fallback option only");
    const auto& s=impl_->snapshot;
    if(fgBackendName()==QLatin1String("vfg")){
        const auto cap=effectCapabilities().value("vfg").toMap();
        if(!vfgHardwarePossible())return tr("VFG requires an NVIDIA RTX 30 / 40 / 50 or AMD GPU");
        if(!cap.value("available").toBool())return cap.value("reason").toString();
        if(primaryGpuVendor()==0x1002u)
            return tr("Most stable AI frame generation (2X–8X · SDR/HDR10); AMD GPUs always use Perf Optimized (DirectML + HLSL feature caching) with High/Medium tiers and native flow resolution scaling");
        if(vfgPerfOptimized() && vfgPerfOptimizedAvailable())
            return tr("Most stable AI frame generation (2X–8X); Perf Optimized is ON, caching features on High/Medium for major 3X+ speedups—turn off anytime to revert to original CUDA VFG");
        if(effectGpu().ampere)return tr("RTX 30 compatibility mode · supports 2X–8X; 2X High or Medium recommended");
        return tr("Highest-stability AI frame generation (2X–8X); 'High' for 30→60, 'Mixed' for 3X/4X; 6X–8X is very GPU-heavy");
    }
    if(engine::fsrFrameGeneration(s.applied.frameGenerationBackend)&&s.applied.multiplier>1&&!s.fsrProviderVersion.empty())
        return tr("Actually running: FSR %1 · 2X").arg(QString::fromStdString(s.fsrProviderVersion));
    if(fgBackendName()==QLatin1String("rife"))return tr("Universal AI video frame generation (2X / 3X) for any DX12 GPU; clean picture with higher GPU cost and latency");
    if(fgBackendName()==QLatin1String("amdfrc"))return tr("Low-overhead 2X video frame generation built into AMD drivers for smooth lightweight playback");
    if(fgBackendName()==QLatin1String("fsr4"))return tr("AMD RX 9000 exclusive ML frame generation (2X); falls back to FSR 3.1 if unsupported by driver");
    if(fgBackendName()==QLatin1String("fsr3"))return tr("Universal FSR 3.1 frame generation (up to 2X), works on NVIDIA, AMD, and Intel GPUs");
    if(fgBackendName()==QLatin1String("xess")){
        if(s.xessIntelNative)
            return s.xessMaxInterpolatedFrames>0?tr("Native Intel XeSS frame generation · up to %1X").arg(fgMaxMultiplier()):
                tr("Intel XeSS native frame generation · auto-detects max multiplier on playback");
        return fgMaxMultiplier()<4?tr("Intel XeSS cross-vendor FG · currently supports 2X"):
            tr("Intel XeSS cross-vendor FG · 2X native, 3X / 4X experimental");
    }
    return tr("Native NVIDIA RTX frame generation with high multipliers and low-latency support");
}
// XeSS ceiling (SettingsWindow): 4X with the audited unlock provider, else 2X,
// or a running session's reported interpolation count above 2X.
int xessCeiling(const engine::PlayerSnapshot& s) {
    if(s.xessIntelNative)return std::clamp(s.xessMaxInterpolatedFrames+1,2,4);
    static const bool audited = gfx::XessMfgUnlock::providerIsAudited(
        (runtime::localDataDirectory() / L"intel" / L"experimental" / L"libxess_fg.dll").wstring());
    int cap = audited ? 4 : 2;
    // A running context reports the count it was CREATED with (3X -> 2), not
    // what the provider allows: it may raise the ceiling, never lower it.
    // Lowering it made 4X vanish after picking 3X until the backend was reset.
    // The highest ceiling any context has reported this run stays offered:
    // a later context created at 2X reports 1 and must not hide 3X/4X again.
    static int seen = 0;
    if (s.xessMaxInterpolatedFrames > 1) seen = std::max(seen, std::clamp(s.xessMaxInterpolatedFrames + 1, 2, 4));
    return std::max(cap, seen);
}
void QmlPlayerBridge::setFgBackendName(const QString& rawValue) {
    // Transparently alias legacy "amdvfg" callers to unified "vfg".
    const bool legacyAmdAlias = rawValue == QLatin1String("amdvfg");
    const QString value = legacyAmdAlias ? QStringLiteral("vfg") : rawValue;
    if(value!=QLatin1String("anr")&&value!=QLatin1String("dlss")&&value!=QLatin1String("xess")&&value!=QLatin1String("fsr3")&&value!=QLatin1String("fsr4")&&value!=QLatin1String("vfg")&&value!=QLatin1String("amdfrc")&&value!=QLatin1String("rife")){emit notice(tr("Unknown frame generation backend"),true);return;}
    const auto availability = effectCapabilities().value(value).toMap();
    if (availability.value("downloadable").toBool()) {
        if (value == QLatin1String("rife")) downloadRife();
        else downloadAnr();
        return;
    }
    if (!availability.value("available").toBool()) { emit notice(availability.value("reason").toString(), true); emit settingsChanged(); return; }
    auto s = settings();
    const auto want = value == QLatin1String("anr") ? engine::FrameGenerationBackend::Anr
                    : value == QLatin1String("xess") ? engine::FrameGenerationBackend::XeSS
                    : value == QLatin1String("fsr3") ? engine::FrameGenerationBackend::Fsr
                    : value == QLatin1String("fsr4") ? engine::FrameGenerationBackend::Fsr4
                    : value == QLatin1String("vfg") ? engine::FrameGenerationBackend::Vfg
                    : value == QLatin1String("amdfrc") ? engine::FrameGenerationBackend::AmdFrc
                    : value == QLatin1String("rife") ? engine::FrameGenerationBackend::Rife
                    : engine::FrameGenerationBackend::Dlss;
    if (s.frameGenerationBackend == want && !(want == engine::FrameGenerationBackend::Vfg && legacyAmdAlias && !s.vfgPerfOptimized)) return;
    if (want == engine::FrameGenerationBackend::Fsr4 && !fsr4Possible()) {
        // Keep the previous choice; the menu snaps back to it.
        emit notice(tr("FSR 4 ML frame generation only supports AMD RX 9000 GPUs; this GPU cannot use it, so the current frame generation is kept"), true);
        emit settingsChanged();
        return;
    }
    s.frameGenerationBackend = want;
    if (want == engine::FrameGenerationBackend::Vfg) {
        if (primaryGpuVendor() == 0x1002u) {
            s.vfgPerfOptimized = true;
            if (s.vfgQuality != 1u && s.vfgQuality != 2u)
                s.vfgQuality = 2u; // AMD VFG supports High (2) and Medium (1)
        } else if (legacyAmdAlias) {
            s.vfgPerfOptimized = true;
        }
    }
    // A DLSS multiplier above XeSS's ceiling used to make the switch fail
    // silently in effect (the backend stayed DLSS). Clamp to the ceiling instead.
    auto& chain = impl_->chain;
    const auto beforeMultiplier = chain.fgMultiplier;
    const int cap = want == engine::FrameGenerationBackend::XeSS ? xessCeiling(impl_->snapshot)
                  : engine::twoXFrameGeneration(want) ? 2 : want==engine::FrameGenerationBackend::Rife ? 3 : (want==engine::FrameGenerationBackend::Vfg||want==engine::FrameGenerationBackend::AmdVfg)?8:6;
    chain.fgMultiplier=normalizeFgMultiplier(chain.fgMultiplier,want,uint32_t(cap));
    const bool clamped = chain.fgMultiplier != beforeMultiplier;
    if(!impl_->commit(s)){
        chain.fgMultiplier = beforeMultiplier;
        emit notice(tr("The frame generation backend change was not accepted; previous setting kept"),true);return;
    }
    if (clamped) emit notice(tr("The selected frame-generation backend adjusted the multiplier to %1X.").arg(chain.fgMultiplier), false);
    emit settingsChanged();
    emitChainChanged();
}

int QmlPlayerBridge::fgMaxMultiplier() const {
    // AppShell/SettingsWindow rules. Capabilities report GENERATED frames, so the
    // multiplier ceiling is that count + 1 (DLSS MultiFrameCountMax 5 = 6X on
    // Blackwell, 1 = 2X on Ada). Unknown DLSS capability offers the full list; a
    // new context validates it. XeSS: 4X with the audited unlock provider, else
    // 2X, or what a running session already reported above 2X.
    const auto& s = impl_->snapshot;
    if(settings().frameGenerationBackend==engine::FrameGenerationBackend::Anr)
        return s.applied.frameGenerationBackend==engine::FrameGenerationBackend::Anr&&s.fgCapabilityKnown&&s.fgMultiFrameMax>0?std::clamp(s.fgMultiFrameMax+1,2,6):6;
    if(settings().frameGenerationBackend==engine::FrameGenerationBackend::Vfg||settings().frameGenerationBackend==engine::FrameGenerationBackend::AmdVfg)return 8;
    if(engine::twoXFrameGeneration(settings().frameGenerationBackend))return 2;
    if(settings().frameGenerationBackend==engine::FrameGenerationBackend::Rife)return 3;
    if (settings().frameGenerationBackend == engine::FrameGenerationBackend::XeSS)
        return xessCeiling(s);
    if (s.fgCapabilityKnown && s.fgMultiFrameMax > 0) return std::clamp(s.fgMultiFrameMax + 1, 2, 6);
    return 6;
}

QVariantList QmlPlayerBridge::fgMultiplierChoices() const {
    // Only multipliers the chosen backend supports are offered: DLSS reaches 6X on
    // capable hardware, XeSS stops at 4X. Offering a value the provider would
    // refuse is the same lie as a dead control.
    const bool xess = settings().frameGenerationBackend
                      == engine::FrameGenerationBackend::XeSS;
    const int ceiling = xess ? std::min(fgMaxMultiplier(), 4) : fgMaxMultiplier();
    QVariantList out;
    const auto choices = engine::frameGenerationMultiplierChoices(settings().frameGenerationBackend);
    for (const auto choice : choices) {
        const int m = int(choice);
        if (m < 2 || m > ceiling) continue;
        QVariantMap item;
        item["id"] = QString::number(m);
        item["label"] = QString::number(m) + QStringLiteral("X");
        out << item;
    }
    return out;
}

int QmlPlayerBridge::vfgQuality()const{
    const auto q = settings().vfgQuality;
    if (primaryGpuVendor() == 0x1002u) return (q == 1u) ? 1 : 2;
    return int(q);
}
void QmlPlayerBridge::setVfgQuality(int value){
    if(value<0||uint32_t(value)>=engine::kVfgQualityCount)return;
    if (primaryGpuVendor() == 0x1002u && value != 1 && value != 2) {
        emit notice(tr("AMD GPUs currently only support VFG High and Medium tiers"), true);
        emit settingsChanged();
        return;
    }
    auto s=settings();if(s.vfgQuality==uint32_t(value))return;
    s.vfgQuality=uint32_t(value);
    if(!impl_->commit(s)){emit notice(tr("VFG quality was not accepted; the previous setting was kept."),true);return;}
    emit settingsChanged();emitChainChanged();
}
QVariantList QmlPlayerBridge::vfgQualityChoices() const {
    const bool amdLimited = primaryGpuVendor() == 0x1002u;
    const QString amdNote = tr("AMD GPUs currently only support VFG High and Medium tiers");
    auto make = [&](const char* id, const QString& label, bool enabled) {
        QVariantMap item{{"id", QString::fromLatin1(id)}, {"label", label}};
        if (!enabled) {
            item["disabled"] = true;
            item["note"] = amdNote;
        }
        return QVariant(item);
    };
    return {
        make("0", tr("Low"), !amdLimited),
        make("1", tr("Medium"), true),
        make("2", tr("High"), true),
        make("3", tr("High+Medium"), !amdLimited),
        make("4", tr("High+Low"), !amdLimited),
        make("5", tr("Medium+Low"), !amdLimited)
    };
}
bool QmlPlayerBridge::vfgPerfOptimized() const {
    if (primaryGpuVendor() == 0x1002u) return true;
    return settings().vfgPerfOptimized;
}
void QmlPlayerBridge::setVfgPerfOptimized(bool value) {
    if (primaryGpuVendor() == 0x1002u) {
        emit settingsChanged();
        return;
    }
    auto s = settings();
    if (s.vfgPerfOptimized == value) return;
    s.vfgPerfOptimized = value;
    if (!impl_->commit(s)) { emit notice(tr("VFG Performance Optimized toggle was not accepted; previous setting kept"), true); return; }
    impl_->prefs[QStringLiteral("vfgPerfOptimized")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "VFG perf-optimized preference not saved");
    emit settingsChanged();
    emit fgChoicesChanged();
    emitChainChanged();
}
bool QmlPlayerBridge::vfgPerfOptimizedLocked() const {
    return primaryGpuVendor() == 0x1002u;
}
bool QmlPlayerBridge::vfgPerfOptimizedAvailable() const {
    return effectCapabilities().value(QStringLiteral("vfg")).toMap().value(QStringLiteral("perfAvailable")).toBool();
}
bool QmlPlayerBridge::vfgPerfOptimizedActive() const {
    return impl_->snapshot.vfgDmlActive;
}
int QmlPlayerBridge::vfgFlowResolution()const{return int(settings().vfgFlowResolution);}
void QmlPlayerBridge::setVfgFlowResolution(int value){
    const uint32_t r=uint32_t(std::max(0,value));
    if(!engine::validVfgMediumFlowResolution(r))return;
    auto s=settings();if(s.vfgFlowResolution==r)return;
    s.vfgFlowResolution=r;
    if(!impl_->commit(s)){emit notice(tr("VFG render resolution was rejected; previous setting kept"),true);return;}
    impl_->prefs[QStringLiteral("vfgFlowResolution")]=int(r);
    if(!impl_->savePrefs())veyra::log::warn("ui-prefs","VFG flow resolution preference not saved");
    emit settingsChanged();emitChainChanged();
}
int QmlPlayerBridge::vfgHighFlowResolution() const {
    const auto s = settings();
    return int(s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg
        ? s.amdVfgFlowResolution : s.vfgHighFlowResolution);
}
void QmlPlayerBridge::setVfgHighFlowResolution(int value){
    const uint32_t r=uint32_t(std::max(0,value));
    if(!engine::validVfgHighFlowResolution(r))return;
    auto s = settings();
    const bool amd = s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg;
    auto& resolution = amd ? s.amdVfgFlowResolution : s.vfgHighFlowResolution;
    if (resolution == r) return;
    resolution = r;
    if(!impl_->commit(s)){emit notice(tr("VFG High render resolution was rejected; previous setting kept"),true);return;}
    if (!amd) {
        impl_->prefs[QStringLiteral("vfgHighFlowResolution")] = int(r);
        if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "VFG high flow resolution preference not saved");
    }
    emit settingsChanged();emitChainChanged();
}

bool QmlPlayerBridge::fgStrict() const { return impl_->chain.fgStrictAdmission; }
void QmlPlayerBridge::setFgStrict(bool value) {
    if (impl_->chain.fgStrictAdmission == value) return;
    impl_->chain.fgStrictAdmission = value;
    if (!impl_->revalidate(true)) {
        const auto error = impl_->validation.message;
        impl_->chain.fgStrictAdmission = !value; impl_->revalidate();
        emit notice(uiText(error), true);
    }
    emit settingsChanged();
    emitChainChanged();
}

// The low-latency queue is the presentation queue (1.4.4 PresentationSettings.enabled),
// not EnhancementSettings::lowLatency, which means "NR before SR".
bool QmlPlayerBridge::fgLowQueue() const { return impl_->presentation.enabled; }
void QmlPlayerBridge::setFgLowQueue(bool value) {
    if (impl_->presentation.enabled == value) return;
    impl_->presentation.enabled = value;
    if(nvidiaLowLatencyAvailable())impl_->presentation.nvidiaLowLatency=value?engine::NvidiaLowLatency::On:engine::NvidiaLowLatency::Off;
    applyPresentation();
}
int QmlPlayerBridge::nvidiaLowLatency()const{return int(impl_->presentation.nvidiaLowLatency);}
bool QmlPlayerBridge::nvidiaLowLatencyAvailable()const{return primaryGpuVendor()==0x10de;}
void QmlPlayerBridge::setNvidiaLowLatency(int value){
    const bool nvidia=nvidiaLowLatencyAvailable();
    if(value<0||value>2||(!nvidia&&value!=0))return;
    auto p=impl_->presentation;p.nvidiaLowLatency=engine::savedNvidiaLowLatency(value);
    engine::syncNvidiaLowLatencyQueue(p,nvidia);
    if(p==impl_->presentation)return;
    impl_->presentation=p;applyPresentation();
}
int QmlPlayerBridge::latencyProfile()const{return int(impl_->presentation.latencyProfile);}
void QmlPlayerBridge::setLatencyProfile(int value){
    if(value<0||value>2)return;
    const auto profile=engine::savedLatencyProfile(value);
    if(impl_->presentation.latencyProfile==profile)return;
    impl_->presentation.latencyProfile=profile;
    applyPresentation();
}

// --- design gap A1-A5: flow, cadence, presentation ----------------------------
int QmlPlayerBridge::hdrOutputMode()const{return int(settings().hdrOutputMode);}
void QmlPlayerBridge::setHdrOutputMode(int value){if(value<0||value>1)return;auto s=settings();if(int(s.hdrOutputMode)==value)return;s.hdrOutputMode=engine::HdrOutputMode(value);if(impl_->commit(std::move(s)))emit settingsChanged();}
int QmlPlayerBridge::fgMotionSource() const {
    const auto s = settings();
    return engine::motionUsesFlow(s.effectiveFgMotion(), s.frameGenerationBackend) ? 1 : 0;
}
void QmlPlayerBridge::setFgMotionSource(int value){if(value<0||value>1)return;auto s=settings();s.fgMotion=engine::MotionSource(value);if(impl_->commit(std::move(s)))emit settingsChanged();}
int QmlPlayerBridge::srMotionSource()const{return engine::motionUsesFlow(settings().srMotion)?1:0;}
void QmlPlayerBridge::setSrMotionSource(int value){if(value<0||value>1)return;auto s=settings();s.srMotion=engine::MotionSource(value);if(impl_->commit(std::move(s)))emit settingsChanged();}
int QmlPlayerBridge::nrMotionSource()const{return engine::motionUsesFlow(settings().nrMotion)?1:0;}
void QmlPlayerBridge::setNrMotionSource(int value){if(value<0||value>1)return;auto s=settings();s.nrMotion=engine::MotionSource(value);if(impl_->commit(std::move(s)))emit settingsChanged();}
bool QmlPlayerBridge::nrUsesOpticalFlow() const {
    const auto s = settings();
    return s.nr && (engine::motionUsesFlow(s.nrMotion) || s.usesNrTemporal());
}
int QmlPlayerBridge::nvidiaFlowGrid() const { return int(settings().nvidiaFlowGrid); }
void QmlPlayerBridge::setNvidiaFlowGrid(int value) {
    const auto grid = static_cast<uint32_t>(value);
    if (!engine::validNvidiaFlowGrid(grid)) return;
    auto s = settings();
    if (s.nvidiaFlowGrid == grid) return;
    s.nvidiaFlowGrid = grid;
    if (impl_->commit(std::move(s))) emit settingsChanged();
}
int QmlPlayerBridge::activeNvidiaFlowGrid() const { return int(impl_->snapshot.activeNvidiaFlowGrid); }
int QmlPlayerBridge::flowQuality() const { return int(settings().flow); }
void QmlPlayerBridge::setFlowQuality(int value) {
    if (value < 0 || value > 2) return;
    auto s = settings();
    if (int(s.flow) == value) return;
    s.flow = static_cast<engine::FlowQuality>(value);
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept the motion estimation quality; previous setting kept"), true); return; }
    emit settingsChanged();
}
bool QmlPlayerBridge::amdFlowHalf() const { return settings().amdFlowHalfResolution; }
void QmlPlayerBridge::setAmdFlowHalf(bool value) {
    auto s = settings();
    if (s.amdFlowHalfResolution == value) return;
    s.amdFlowHalfResolution = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept AMD performance mode; previous setting kept"), true); return; }
    emit settingsChanged();
}
bool QmlPlayerBridge::amdFlowPyramid() const { return settings().amdFlowPyramid; }
void QmlPlayerBridge::setAmdFlowPyramid(bool value) {
    auto s = settings();
    if (s.amdFlowPyramid == value) return;
    s.amdFlowPyramid = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept the AMD periodic texture flow setting; previous setting kept"), true); return; }
    impl_->prefs[QStringLiteral("amdFlowPyramid")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "AMD flow pyramid preference not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::amdFlowObject() const { return settings().amdFlowObject; }
bool QmlPlayerBridge::amdFlowObjectForcesMotion() const { return settings().usesAmdPlaneFlow(effectGpu().vendor == 0x1002); }
void QmlPlayerBridge::setAmdFlowObject(bool value) {
    auto s = settings();
    if (s.amdFlowObject == value) return;
    s.amdFlowObject = value;
    if (!impl_->commit(std::move(s))) {
        emit notice(tr("The engine rejected the AMD foreground stabilization setting and kept the previous value"), true);
        return;
    }
    impl_->prefs[QStringLiteral("amdFlowObject")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "AMD object motion preference not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::edgeAegis() const { return settings().fgMotionRefine; }
void QmlPlayerBridge::setEdgeAegis(bool value) {
    auto s = settings();
    if (s.fgMotionRefine == value) return;
    s.fgMotionRefine = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept Edge Aegis; previous setting kept"), true); return; }
    impl_->prefs[QStringLiteral("edgeAegis")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "edge aegis not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::edgeRepair() const { return settings().fgBorderGuard; }
void QmlPlayerBridge::setEdgeRepair(bool value) {
    auto s = settings();
    if (s.fgBorderGuard == value) return;
    s.fgBorderGuard = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept screen-edge repair; the previous setting is kept"), true); return; }
    impl_->prefs[QStringLiteral("fgBorderGuard")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "screen-edge repair not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::fgAntiFlicker() const { return settings().fgAntiFlicker; }
void QmlPlayerBridge::setFgAntiFlicker(bool value) {
    auto s = settings();
    if (s.fgAntiFlicker == value) return;
    s.fgAntiFlicker = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept Frame Generation Anti-Flicker; previous setting kept"), true); return; }
    impl_->prefs[QStringLiteral("fgAntiFlicker")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "FG anti-flicker preference not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::dlssgLite() const { return settings().dlssgLite; }
void QmlPlayerBridge::setDlssgLite(bool value) {
    auto s = settings();
    if (s.dlssgLite == value) return;
    s.dlssgLite = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept the DLSS performance mode; the previous setting is kept"), true); return; }
    impl_->prefs[QStringLiteral("dlssgPerformance")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "DLSS performance mode not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::vfgAutoRegulate() const { return settings().vfgAutoRegulate; }
void QmlPlayerBridge::setVfgAutoRegulate(bool value) {
    auto s = settings();
    if (s.vfgAutoRegulate == value) return;
    s.vfgAutoRegulate = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept VFG auto regulation; the previous setting is kept"), true); return; }
    impl_->prefs[QStringLiteral("vfgAutoRegulate")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "VFG auto regulation not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::fgSmooth() const { return settings().fgSmooth; }
void QmlPlayerBridge::setFgSmooth(bool value) {
    auto s = settings();
    const bool switchContent = value && s.content != engine::ContentRate::Capture60To30;
    if (s.fgSmooth == value && !switchContent) return;
    s.fgSmooth = value;
    if (switchContent) s.content = engine::ContentRate::Capture60To30;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept the FG smooth setting; the previous setting is kept"), true); return; }
    impl_->prefs[QStringLiteral("fgSmooth")] = value;
    if (switchContent) impl_->prefs[QStringLiteral("contentRate")] = int(engine::ContentRate::Capture60To30);
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "FG smooth not saved");
    emit settingsChanged();
}
// Ported from PushFPS (GPL-3.0-or-later): adaptive multiplier, frame pacing repair and Live
// HUD Lock. The first two only change what the engine loop reads per pair; HUD Lock
// rebuilds the graph (EffectChain.cpp) because its passes exist only when it is on.
bool QmlPlayerBridge::fgAdaptive() const { return settings().fgAdaptive; }
void QmlPlayerBridge::setFgAdaptive(bool value) {
    auto s = settings();
    if (s.fgAdaptive == value) return;
    s.fgAdaptive = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept the adaptive multiplier; the previous setting is kept"), true); return; }
    impl_->prefs[QStringLiteral("fgAdaptive")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "adaptive multiplier not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::pacingRepair() const { return settings().pacingRepair; }
void QmlPlayerBridge::setPacingRepair(bool value) {
    auto s = settings();
    if (s.pacingRepair == value) return;
    s.pacingRepair = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept frame pacing repair; the previous setting is kept"), true); return; }
    impl_->prefs[QStringLiteral("pacingRepair")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "frame pacing repair not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::hudAllEffects() const { return settings().hudAllEffects; }
void QmlPlayerBridge::setHudAllEffects(bool value) {
    auto s = settings();
    if (s.hudAllEffects == value) return;
    const bool enableTextLock = value && !s.hudLock && !s.dynamicHud && !s.subtitleHold && s.hudProtect == engine::HudProtectMode::Off;
    if (enableTextLock) s.hudLock = true;
    s.hudAllEffects = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("Could not exclude the HUD from all effects."), true); return; }
    impl_->prefs[QStringLiteral("hudAllEffects")] = value;
    if (enableTextLock) impl_->prefs[QStringLiteral("hudLock")] = true;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "HUD effect scope not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::hudLock() const { return settings().hudLock; }
void QmlPlayerBridge::setHudLock(bool value) {
    auto s = settings();
    if (s.hudLock == value) return;
    s.hudLock = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine did not accept auto HUD lock; the previous setting is kept"), true); return; }
    impl_->prefs[QStringLiteral("hudLock")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "HUD lock not saved");
    emit settingsChanged();
}
int QmlPlayerBridge::hudProtect() const { return int(settings().hudProtect); }
void QmlPlayerBridge::setHudProtect(int value) {
    if(value<0||value>int(engine::HudProtectMode::Regions))return;
    auto s=settings();
    const auto mode=engine::HudProtectMode(value);
    if(s.hudProtect==mode)return;
    s.hudProtect=mode;
    if(!impl_->commit(std::move(s))){emit settingsChanged();return;}
    if(mode!=engine::HudProtectMode::Regions){
        endExclusionMove(false);
        impl_->exclusionSelected=-1;
        if(impl_->protHud)beginProtectionDraw({});
    }
    impl_->prefs[QStringLiteral("hudProtect")]=value;
    if(!impl_->savePrefs())veyra::log::warn("ui-prefs","HUD protection not saved");
    emit settingsChanged();
    emit protectionChanged();
    updateMaskOverlay();
}
bool QmlPlayerBridge::subtitleHold() const { return settings().subtitleHold; }
void QmlPlayerBridge::setSubtitleHold(bool value) {
    auto s = settings();
    if (s.subtitleHold == value) return;
    s.subtitleHold = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("Subtitle protection could not be applied"), true); return; }
    impl_->prefs[QStringLiteral("subtitleHold")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "subtitle hold setting not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::dynamicHud() const { return settings().dynamicHud; }
void QmlPlayerBridge::setDynamicHud(bool value) {
    auto s = settings();
    if (s.dynamicHud == value) return;
    s.dynamicHud = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The dynamic HUD protection setting could not be applied"), true); return; }
    impl_->prefs[QStringLiteral("dynamicHud")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "dynamic HUD setting not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::dlssgLiteAvailable() const {
    static const bool present = ngx::dlssgLiteRuntimePresent(runtime::localRuntimeDirectory());
    return present;
}
QString QmlPlayerBridge::dlssgLiteHint() const {
    if (!dlssgLiteAvailable()) return tr("This package does not include the DLSS Frame Generation 310.9.16 runtime the performance mode needs");
    const auto& s = impl_->snapshot;
    if (s.running && s.dlssgLiteState == 3) return tr("RTX 40 at 3x and above, and RTX 30, keep the standard runtime: the multi-frame unlock applies only to it. RTX 40 at 2x can turn performance mode on");
    if (s.running && s.dlssgLiteState == 4) return tr("The performance-mode runtime did not start on this GPU, so standard DLSS frame generation is running");
    if (s.running && s.dlssgLiteState == 1) return tr("Active: NVIDIA DLSS Frame Generation performance mode (beta)");
    return tr("NVIDIA DLSS frame-generation performance mode (beta): frame generation uses less GPU and quality may drop slightly. On RTX 40 this runtime is used only at 2x; 3x and above stay on the standard runtime. Export keeps the standard mode");
}
int QmlPlayerBridge::contentRate() const { return int(engine::currentContentRate(settings().content)); }
void QmlPlayerBridge::setContentRate(int value) {
    if (!engine::validContentRate(static_cast<engine::ContentRate>(value))) return;
    value=int(engine::currentContentRate(static_cast<engine::ContentRate>(value)));
    auto s = settings();
    const auto nextContent = static_cast<engine::ContentRate>(value);
    const bool clearSmooth = s.fgSmooth && nextContent != engine::ContentRate::Capture60To30;
    if (s.content == nextContent && !clearSmooth) return;
    s.content = nextContent;
    if (clearSmooth) s.fgSmooth = false;
    if (!impl_->commit(std::move(s))) { emit notice(tr("The engine rejected the duplicate-removal setting. The previous setting was kept."), true); return; }
    // Shared cadence stays in shell preferences and can be included in presets.
    impl_->prefs[QStringLiteral("contentRate")] = value;
    if (clearSmooth) impl_->prefs[QStringLiteral("fgSmooth")] = false;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "content cadence not saved");
    emit settingsChanged();
}

int QmlPlayerBridge::displaySync() const { return int(impl_->presentation.display); }
bool QmlPlayerBridge::fullscreenMemorySafe() const { return !impl_->prefBool("fullscreenMemoryProtection",false)||!impl_->snapshot.vramFullscreenUnsafe; }
void QmlPlayerBridge::setPresentationFullscreen(bool value) {
    if(impl_->presentation.fullscreen==value)return;
    impl_->presentation.fullscreen=value;
    impl_->engine.requestPresentation(impl_->presentation);
    applyAutomaticGpuPriority();
    emit presentationChanged();
    syncAutoWindowsHdr();
}
double QmlPlayerBridge::previewAspect() const {
    const int mode=impl_->screenFillActive?2:impl_->aspectMode;
    auto view=impl_->engine.previewView();
    view.mode=mode;
    view.rotationDegrees=impl_->snapshot.sourceRotationDegrees;
    view.displayAspect=impl_->snapshot.sourceDisplayAspect;
    const auto e=impl_->snapshot.metrics.resolution.output;
    if(mode==1&&e.height)return view.aspect(float(e.width),float(e.height));
    return view.aspect(float(impl_->snapshot.sourceWidth),float(impl_->snapshot.sourceHeight));
}
void QmlPlayerBridge::setDisplaySync(int value) {
    if (value < 0 || value > 2 || int(impl_->presentation.display) == value) return;
    impl_->presentation.display = static_cast<engine::DisplaySync>(value);
    applyPresentation();
}
bool QmlPlayerBridge::variableRefresh() const { return impl_->presentation.variableRefresh; }
void QmlPlayerBridge::setVariableRefresh(bool value) {
    if (impl_->presentation.variableRefresh == value) return;
    impl_->presentation.variableRefresh = value;
    // Turning it on reads the monitor again: the driver setting may have changed.
    if (value) impl_->engine.displayStates().invalidate("vrr-switch-on");
    applyPresentation();
}
int QmlPlayerBridge::vrrState() const { return impl_->vrrState; }
int QmlPlayerBridge::displayHdr() const { return impl_->displayHdr; }
double QmlPlayerBridge::displayRefreshHz() const { return impl_->displayRefreshHz; }
bool QmlPlayerBridge::displayChecking() const { return impl_->displayChecking; }
void QmlPlayerBridge::recheckDisplay() {
    // Every stored display state becomes stale; the next status update (or the
    // presenter's next loop) queries the shown monitor in the background.
    auto& i = *impl_;
    i.displayRecheckGeneration = i.engine.displayStates().invalidate("manual");
    i.displayRecheckPending = true;
    i.displayRecheckSince = std::chrono::steady_clock::now();
    if (!i.displayChecking) { i.displayChecking = true; emit perfChanged(); }
}
QString QmlPlayerBridge::vrrHint() const { return vrrHintText(impl_->vrrState); }
QString QmlPlayerBridge::vrrSummary() const { return vrrSummaryText(impl_->vrrState); }
// The signal card's short form of vrrHintText.
QString QmlPlayerBridge::vrrSummaryText(int level) const {
    switch (level) {
    case 0: return tr("Cannot detect");
    case 1: return tr("Not supported");
    case 2: return tr("Unavailable now");
    case 3: return impl_->presentation.variableRefresh && impl_->snapshot.running ? tr("Requested") : tr("Available");
    default: return tr("Active");
    }
}
QString QmlPlayerBridge::vrrHintText(int level) const {
    // The variable refresh switch is available (not gray) from level 2: the monitor
    // can do VRR even if the driver setting is still off.
    const bool on = impl_->presentation.variableRefresh, running = impl_->snapshot.running;
    switch (level) {
    case 0: return tr("Cannot detect whether the display supports it (NVIDIA and AMD GPUs only for now)");
    case 1: return tr("This display does not support variable refresh");
    case 2: return tr("The display supports VRR, but it is unavailable in the current display mode. Check the connection, refresh rate and driver settings.");
    case 3:
        if (!on) return tr("The display refreshes when each frame arrives: no tearing and almost no waiting");
        return running ? tr("VRR presentation requested; the driver has not confirmed activation (AMD drivers do not report it; check the refresh rate in the monitor's menu). Check windowed/fullscreen G-SYNC or FreeSync settings. This does not mean the driver setting is off.")
                       : tr("Enabled. VRR will be requested during playback; activation is confirmed by the driver.");
    default: return on ? tr("Active: the display refreshes with each frame") : tr("The display is in variable refresh (enabled by the driver)");
    }
}
QString QmlPlayerBridge::fgDisplayHint() const { return impl_->fgDisplayHint; }
QString QmlPlayerBridge::fgEffectiveBadge() const { return impl_->fgEffectiveBadge; }
QString QmlPlayerBridge::fgEffectiveDetail() const { return impl_->fgEffectiveDetail; }
bool QmlPlayerBridge::fgOverBudget() const {
    const auto& s = impl_->snapshot;
    return s.running && !s.image && s.applied.multiplier > 1 &&
        (impl_->history.fgScheduleLimited(s) || impl_->runAction == tr("Not enough performance"));
}
bool QmlPlayerBridge::vfgAdaMediumLocked() const {
    return impl_->engine.vfgAdaFaultLockActive();
}
bool QmlPlayerBridge::isAdaGpu() const {
    const auto gpu = effectGpu();
    return gpu.ada || (gpu.vendor == 0x10DE && gpu.deviceId >= 0x2680 && gpu.deviceId <= 0x28FF);
}
bool QmlPlayerBridge::clearVfgAdaMediumLock() {
    const bool removed = impl_->engine.clearVfgAdaFaultLock();
    emit effectCapabilitiesChanged();
    emit fgChoicesChanged();
    emit notice(removed
        ? tr("Cleared the RTX 40 (Ada) VFG Medium fault lock record; before testing Medium again, consider updating the driver or restarting the GPU device")
        : tr("No VFG Medium fault lock record currently exists"), false);
    return removed;
}
QString QmlPlayerBridge::fgDowngradeLabel() const {
    if (!fgOverBudget()) return {};
    const auto s = settings();
    const int mult = fgMultiplier();
    if (s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg ||
        (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && primaryGpuVendor() == 0x1002u)) {
        const bool amdMedium = s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && s.vfgQuality == 1u;
        if (amdMedium) {
            if (s.vfgFlowResolution > 540) return tr("One-click step-down: Lower VFG render resolution to 540p");
            if (mult > 2) {
                const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
                return tr("Quick Step Down: FG %1X → %2X").arg(mult).arg(next);
            }
        } else {
            const uint32_t flowRes = s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg
                ? s.amdVfgFlowResolution : s.vfgHighFlowResolution;
            if (flowRes > 480) return tr("Quick step-down: Lower VFG render resolution to 480p");
            if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg) return tr("Quick Step Down: VFG High → Medium");
            if (mult > 2) {
                const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
                return tr("Quick Step Down: FG %1X → %2X").arg(mult).arg(next);
            }
            if (flowRes > 384) return tr("Quick step-down: Lower VFG render resolution to 384p");
        }
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg) {
        const bool dmlMedSafe = vfgPerfOptimized() && vfgPerfOptimizedAvailable();
        const bool skipMedium = !dmlMedSafe && (isAdaGpu() || vfgAdaMediumLocked());
        if (s.vfgQuality == 2) {
            if (mult > 2) return tr("Quick Step Down: VFG High → Mixed");
            return skipMedium ? tr("Quick Step Down: VFG High → Low") : tr("Quick Step Down: VFG High → Medium");
        }
        if (mult > 2) {
            const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
            return tr("Quick Step Down: FG %1X → %2X").arg(mult).arg(next);
        }
        if (s.vfgQuality != 0) return tr("Quick Step Down: VFG → Low");
    } else if (mult > 2) {
        const int next = mult > 4 ? 4 : mult - 1;
        return tr("Quick Step Down: FG %1X → %2X").arg(mult).arg(next);
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::Dlss && dlssgLiteAvailable() && !s.dlssgLite) {
        return tr("Quick Reduce: Enable DLSS Performance");
    }
    if (nrAnyEnabled() && s.nrReuse == engine::NrReuseMode::Off) {
        return tr("Quick Reduce: Enable NR Frame Reuse");
    }
    return tr("Quick Fix: Turn Off Frame Gen");
}
bool QmlPlayerBridge::applyFgDowngrade() {
    if (!fgOverBudget()) return false;
    auto finish = [&]() {
        impl_->history.clearFgScheduleLimited();
        if (impl_->runAction == tr("Not enough performance")) impl_->runAction.clear();
        emit perfChanged();
        return true;
    };
    const auto s = settings();
    const int mult = fgMultiplier();
    if (s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg ||
        (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && primaryGpuVendor() == 0x1002u)) {
        const bool amdMedium = s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && s.vfgQuality == 1u;
        if (amdMedium) {
            if (s.vfgFlowResolution > 540) {
                setVfgFlowResolution(540);
                emit notice(tr("Lowered VFG render resolution to 540p to keep playback smooth"), false);
                return finish();
            }
            if (mult > 2) {
                const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
                setFgMultiplier(next);
                emit notice(tr("Lowered frame generation to %1X for smooth playback").arg(next), false);
                return finish();
            }
        } else {
            const uint32_t flowRes = s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg
                ? s.amdVfgFlowResolution : s.vfgHighFlowResolution;
            if (flowRes > 480) {
                setVfgHighFlowResolution(480);
                emit notice(tr("Lowered VFG render resolution to 480p for smoother playback"), false);
                return finish();
            }
            if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg) {
                setVfgQuality(1);
                emit notice(tr("Switched VFG to Medium for smooth playback"), false);
                return finish();
            }
            if (mult > 2) {
                const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
                setFgMultiplier(next);
                emit notice(tr("Lowered frame generation to %1X for smooth playback").arg(next), false);
                return finish();
            }
            if (flowRes > 384) {
                setVfgHighFlowResolution(384);
                emit notice(tr("Lowered VFG render resolution to 384p for smoother playback"), false);
                return finish();
            }
        }
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg) {
        const bool dmlMedSafe = vfgPerfOptimized() && vfgPerfOptimizedAvailable();
        const bool skipMedium = !dmlMedSafe && (isAdaGpu() || vfgAdaMediumLocked());
        if (s.vfgQuality == 2) {
            if (mult > 2) {
                setVfgQuality(4);
                emit notice(tr("Switched VFG to Mixed for smooth playback"), false);
            } else if (skipMedium) {
                setVfgQuality(0);
                emit notice(tr("Switched VFG to Low for smooth playback"), false);
            } else {
                setVfgQuality(1);
                emit notice(tr("Switched VFG to Medium for smooth playback"), false);
            }
            return finish();
        }
        if (mult > 2) {
            const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
            setFgMultiplier(next);
            emit notice(tr("Lowered frame generation to %1X for smooth playback").arg(next), false);
            return finish();
        }
        if (s.vfgQuality != 0) {
            setVfgQuality(0);
            emit notice(tr("Switched VFG to Low for smooth playback"), false);
            return finish();
        }
    } else if (mult > 2) {
        const int next = mult > 4 ? 4 : mult - 1;
        setFgMultiplier(next);
        emit notice(tr("Lowered frame generation to %1X for smooth playback").arg(next), false);
        return finish();
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::Dlss && dlssgLiteAvailable() && !s.dlssgLite) {
        setDlssgLite(true);
        emit notice(tr("Enabled DLSS Performance mode to reduce GPU load"), false);
        return finish();
    }
    if (nrAnyEnabled() && s.nrReuse == engine::NrReuseMode::Off) {
        setNrReuseMode(1);
        emit notice(tr("Enabled automatic NR frame reuse to reduce GPU load"), false);
        return finish();
    }
    setFgEnabled(false);
    emit notice(tr("Frame generation turned off to keep source frames smooth"), false);
    return finish();
}
int QmlPlayerBridge::outputRateMode() const { return int(impl_->presentation.outputRate); }
void QmlPlayerBridge::setOutputRateMode(int value) {
    if (value < 0 || value > 2 || int(impl_->presentation.outputRate) == value) return;
    impl_->presentation.outputRate = static_cast<engine::OutputRateMode>(value);
    applyPresentation();
}
double QmlPlayerBridge::outputCustomFps() const { return impl_->presentation.customFps; }
void QmlPlayerBridge::setOutputCustomFps(double value) {
    if (!std::isfinite(value) || value < 1.0 || value > 1000.0) { emit notice(tr("The output cap must be between 1 and 1000 fps"), true); return; }
    if (std::abs(impl_->presentation.customFps - value) < 1e-6) return;
    impl_->presentation.customFps = value;
    applyPresentation();
}
bool QmlPlayerBridge::presentationOwned() const { return impl_->snapshot.presentationProviderOwned; }
QString QmlPlayerBridge::presentationStatus() const { return uiText(impl_->snapshot.presentationStatus); }
void QmlPlayerBridge::applyPresentation() {
    auto& p = impl_->presentation;
    if (!p.valid()) return;
    impl_->engine.requestPresentation(p);
    impl_->prefs[QStringLiteral("presentation")] = QVariantMap{
        {"lowQueue", p.enabled}, {"nvidiaLowLatency",int(p.nvidiaLowLatency)}, {"display", int(p.display)}, {"outputRate", int(p.outputRate)}, {"customFps", p.customFps}, {"vrr", p.variableRefresh}, {"latencyProfile", int(p.latencyProfile)}};
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "presentation settings not saved");
    veyra::log::info("ui-presentation", std::format("lowQueue={} nvidiaLowLatency={} display={} outputRate={} customFps={:.3f} variableRefresh={} latencyProfile={}",
        p.enabled, int(p.nvidiaLowLatency), int(p.display), int(p.outputRate), p.customFps, p.variableRefresh, int(p.latencyProfile)));
    emit presentationChanged();
    emit settingsChanged();
    emit perfChanged();
}


} // namespace veyra::ui
