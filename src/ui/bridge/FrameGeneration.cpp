// QML bridge: FrameGeneration responsibilities.
#include "veyra/base/NvidiaPowerProfile.h"
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/engine/DisplayFgBudget.h"
#include "veyra/pipeline/VfgAmdDmlBackend.h"
#include "../QmlPlayerBridge_p.h"
#include <QThread>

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
        QVariantMap{{"id","vfg"},{"label",tr("VFG（推荐 · 画质最佳）")},{"gold",true}},
        QVariantMap{{"id","dlss"},{"label",tr("DLSS 帧生成")}},
        QVariantMap{{"id","fsr4"},{"label",tr("FSR 4 ML（RX 9000）")}},
        QVariantMap{{"id","fsr3"},{"label",tr("FSR 3.1（通用 · 2X）")}},
        QVariantMap{{"id","xess"},{"label",tr("Intel XeSS（实验）")}},
        QVariantMap{{"id","amdfrc"},{"label",tr("AMD FRC（视频补帧 · 2X）")}},
        QVariantMap{{"id","rife"},{"label",tr("RIFE（AI 视频补帧 · 2X / 3X）")}},
        QVariantMap{{"id","anr"},{"label",tr("ANR FG（实验 · 画质较低）")},{"danger",true}}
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
                ? tr("点击自动下载 ONNX Runtime DirectML 与 RIFE 模型并启用（约 250 MB）")
                : tr("点击从 Apex Compute 下载并启用（约 4.1 MB）"))
            : cap.value("reason");
        choice = row;
    }
    return choices;
}
QString QmlPlayerBridge::fgProviderText() const {
    if(fgBackendName()==QLatin1String("anr"))return tr("实验性本地补帧（2X～6X），鬼影较多，仅作备选");
    const auto& s=impl_->snapshot;
    if(fgBackendName()==QLatin1String("vfg")){
        const auto cap=effectCapabilities().value("vfg").toMap();
        if(!vfgHardwarePossible())return tr("VFG 需要 NVIDIA RTX 30 / 40 / 50 或 AMD 显卡");
        if(!cap.value("available").toBool())return cap.value("reason").toString();
        if(primaryGpuVendor()==0x1002u)
            return tr("画质最稳的 AI 补帧（2X～8X · 支持 SDR/HDR10）；AMD 显卡固定使用性能优化版（DirectML + HLSL 特征缓存），支持高/中两档与原生光流分辨率调节");
        if(vfgPerfOptimized() && vfgPerfOptimizedAvailable())
            return tr("画质最稳的 AI 补帧（2X～8X）；已启用性能优化版，高/中档在 3X 及以上复用特征缓存大幅提速，关闭可随时切回原版 CUDA VFG");
        if(effectGpu().ampere)return tr("RTX 30 兼容模式 · 支持 2X～8X；建议优先 2X 高或中档");
        return tr("画质最稳的 AI 补帧（2X～8X）；30→60 推荐「高」，3X/4X 推荐「混合」，6X～8X 显卡负载极高");
    }
    if(engine::fsrFrameGeneration(s.applied.frameGenerationBackend)&&s.applied.multiplier>1&&!s.fsrProviderVersion.empty())
        return tr("实际运行：FSR %1 · 2X").arg(QString::fromStdString(s.fsrProviderVersion));
    if(fgBackendName()==QLatin1String("rife"))return tr("通用 AI 视频补帧（2X / 3X），任意 DX12 显卡可用，画面干净但显卡开销和延迟略高");
    if(fgBackendName()==QLatin1String("amdfrc"))return tr("AMD 驱动自带低开销 2X 视频补帧，适合轻负载流畅播放");
    if(fgBackendName()==QLatin1String("fsr4"))return tr("AMD RX 9000 专属 ML 补帧（2X），驱动不支持时自动改用 FSR 3.1");
    if(fgBackendName()==QLatin1String("fsr3"))return tr("FSR 3.1 通用补帧（最高 2X），N / A / I 显卡皆可用");
    if(fgBackendName()==QLatin1String("xess")){
        if(s.xessIntelNative)
            return s.xessMaxInterpolatedFrames>0?tr("Intel XeSS 原生补帧 · 最高 %1X").arg(fgMaxMultiplier()):
                tr("Intel XeSS 原生补帧 · 播放后自动检测最高倍率");
        return fgMaxMultiplier()<4?tr("Intel XeSS 跨卡补帧 · 当前支持 2X"):
            tr("Intel XeSS 跨卡补帧 · 2X 原生，3X / 4X 为实验档");
    }
    return tr("NVIDIA RTX 原生帧生成，支持高倍率与低延迟配合");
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
    if(value!=QLatin1String("anr")&&value!=QLatin1String("dlss")&&value!=QLatin1String("xess")&&value!=QLatin1String("fsr3")&&value!=QLatin1String("fsr4")&&value!=QLatin1String("vfg")&&value!=QLatin1String("amdfrc")&&value!=QLatin1String("rife")){emit notice(tr("未知补帧后端"),true);return;}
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
        emit notice(tr("FSR 4 ML 补帧只支持 AMD RX 9000 显卡，当前显卡不能使用，已保持原来的补帧方式"), true);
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
        emit notice(tr("补帧后端切换未被接受，原设置保留"),true);return;
    }
    if (clamped) emit notice(tr("所选补帧后端的倍率已调整为 %1X").arg(chain.fgMultiplier), false);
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
        emit notice(tr("AMD 显卡当前仅支持 VFG 高档与中档"), true);
        emit settingsChanged();
        return;
    }
    auto s=settings();if(s.vfgQuality==uint32_t(value))return;
    s.vfgQuality=uint32_t(value);
    if(!impl_->commit(s)){emit notice(tr("VFG 质量设置未被接受，原设置保留"),true);return;}
    emit settingsChanged();emitChainChanged();
}
QVariantList QmlPlayerBridge::vfgQualityChoices() const {
    const bool amdLimited = primaryGpuVendor() == 0x1002u;
    const QString amdNote = tr("AMD 显卡当前仅支持 VFG 高档与中档");
    auto make = [&](const char* id, const QString& label, bool enabled) {
        QVariantMap item{{"id", QString::fromLatin1(id)}, {"label", label}};
        if (!enabled) {
            item["disabled"] = true;
            item["note"] = amdNote;
        }
        return QVariant(item);
    };
    return {
        make("0", tr("低"), !amdLimited),
        make("1", tr("中"), true),
        make("2", tr("高"), true),
        make("3", tr("高+中"), !amdLimited),
        make("4", tr("高+低"), !amdLimited),
        make("5", tr("中+低"), !amdLimited)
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
    if (!impl_->commit(s)) { emit notice(tr("VFG 性能优化版切换未被接受，原设置保留"), true); return; }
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
    if(!impl_->commit(s)){emit notice(tr("VFG 渲染分辨率未被接受，原设置保留"),true);return;}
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
    if(!impl_->commit(s)){emit notice(tr("VFG 高档渲染分辨率未被接受，原设置保留"),true);return;}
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

// 低延迟队列 is the presentation queue (1.4.4 PresentationSettings.enabled),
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
bool QmlPlayerBridge::nvidiaLowLatencyActive()const{
    const auto& s=impl_->snapshot;
    return s.running&&s.presentationEffective.nvidiaLowLatency!=engine::NvidiaLowLatency::Off;
}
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
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受运动估算质量，原设置保留"), true); return; }
    emit settingsChanged();
}
bool QmlPlayerBridge::amdFlowHalf() const { return settings().amdFlowHalfResolution; }
void QmlPlayerBridge::setAmdFlowHalf(bool value) {
    auto s = settings();
    if (s.amdFlowHalfResolution == value) return;
    s.amdFlowHalfResolution = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受 AMD 性能档，原设置保留"), true); return; }
    emit settingsChanged();
}
bool QmlPlayerBridge::amdFlowPyramid() const { return settings().amdFlowPyramid; }
void QmlPlayerBridge::setAmdFlowPyramid(bool value) {
    auto s = settings();
    if (s.amdFlowPyramid == value) return;
    s.amdFlowPyramid = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受 AMD 纹理稳流设置，原设置保留"), true); return; }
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
        emit notice(tr("引擎未接受 AMD 前景稳流设置，原设置保留"), true);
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
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受边缘神盾，原设置保留"), true); return; }
    impl_->prefs[QStringLiteral("edgeAegis")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "edge aegis not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::edgeRepair() const { return settings().fgBorderGuard; }
void QmlPlayerBridge::setEdgeRepair(bool value) {
    auto s = settings();
    if (s.fgBorderGuard == value) return;
    s.fgBorderGuard = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受画面边缘修补，原设置保留"), true); return; }
    impl_->prefs[QStringLiteral("fgBorderGuard")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "screen-edge repair not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::fgAntiFlicker() const { return settings().fgAntiFlicker; }
void QmlPlayerBridge::setFgAntiFlicker(bool value) {
    auto s = settings();
    if (s.fgAntiFlicker == value) return;
    s.fgAntiFlicker = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受补帧防闪烁，原设置保留"), true); return; }
    impl_->prefs[QStringLiteral("fgAntiFlicker")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "FG anti-flicker preference not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::dlssgLite() const { return settings().dlssgLite; }
void QmlPlayerBridge::setDlssgLite(bool value) {
    auto s = settings();
    if (s.dlssgLite == value) return;
    s.dlssgLite = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受 DLSS 性能模式，原设置保留"), true); return; }
    impl_->prefs[QStringLiteral("dlssgPerformance")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "DLSS performance mode not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::fgAreas() const { return settings().fgAreas; }
void QmlPlayerBridge::setFgAreas(bool value) {
    auto s = settings();
    if (s.fgAreas == value) return;
    s.fgAreas = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受分区补帧，原设置保留"), true); return; }
    impl_->prefs[QStringLiteral("fgAreas")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "area frame generation not saved");
    emit settingsChanged();
}
int QmlPlayerBridge::fgTargetFps() const { return int(settings().fgTargetFps); }
void QmlPlayerBridge::setFgTargetFps(int value) {
    auto s = settings();
    if (value < 0 || int(s.fgTargetFps) == value) return;
    s.fgTargetFps = uint32_t(value);
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受输出帧率，原设置保留"), true); return; }
    impl_->prefs[QStringLiteral("fgTargetFps")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "frame generation output rate not saved");
    emit settingsChanged();
}
QVariantList QmlPlayerBridge::fgTargetFpsChoices() const {
    QVariantList out{QVariantMap{{"id", "0"}, {"label", tr("按倍率")}}};
    for (const int fps : {60, 72, 90, 96, 120, 144, 165, 180, 240})
        out << QVariantMap{{"id", QString::number(fps)}, {"label", tr("%1 帧/秒").arg(fps)}};
    return out;
}
// With DLSS not every card: the chosen one, unless none is known yet.
static bool fgAreasCard(engine::FrameGenerationBackend backend) {
    const auto gpu = effectGpu();
    return backend != engine::FrameGenerationBackend::Dlss || !gpu.vendor || pipeline::areaFgCard(gpu.vendor, gpu.deviceId);
}
bool QmlPlayerBridge::fgAreasAvailable() const {
    static const bool present = !pipeline::locateAreaFgModel().empty();
    return present && fgAreasCard(settings().frameGenerationBackend);
}
QString QmlPlayerBridge::fgAreasHint() const {
    const auto& s = impl_->snapshot;
    const auto wanted = settings();
    const bool vfg = wanted.frameGenerationBackend == engine::FrameGenerationBackend::Vfg, asMedium = vfg && wanted.vfgQuality != 1 && wanted.vfgQuality != 2;
    if (!fgAreasCard(wanted.frameGenerationBackend) || (s.running && s.fgAreaState == 5)) return tr("搭配 DLSS 需要 RTX 50 系列显卡，其他显卡请改用 VFG");
    if (!fgAreasAvailable()) return tr("此软件包没有附带分区补帧模型");
    if (vfg && !vfgPerfOptimized()) return tr("搭配 VFG 需要打开「性能优化版」，目前使用普通补帧");
    if (s.running && s.fgAreaState == 1 && impl_->compareMode != 0) return tr("补帧暂停");
    if (s.running && s.fgAreaState == 1 && s.fgAreaReduced) return tr("显卡跟不上，先输出 %1 帧/秒；跟得上时自动恢复").arg(QString::number(s.fgAreaOutputFps, 'f', s.fgAreaOutputFps == std::floor(s.fgAreaOutputFps) ? 0 : 2));
    if (s.running && s.fgAreaState == 1) return (asMedium ? tr("生效中：输出 %1 帧/秒，VFG 按中档运行") : tr("生效中：输出 %1 帧/秒")).arg(QString::number(s.fgAreaOutputFps, 'f', s.fgAreaOutputFps == std::floor(s.fgAreaOutputFps) ? 0 : 2));
    if (s.running && s.fgAreaState == 2) return tr("当前片源使用普通补帧：分区补帧只用于 50 帧以内的本地视频");
    if (s.running && s.fgAreaState == 4) return tr("补帧保护或保护区域开着时不能用，已改用普通补帧");
    if (s.running && s.fgAreaState == 3) return tr("未能启动，已改用普通补帧；原因见日志");
    if (asMedium) return tr("动画用：人物、近景、远景补到同一帧率。VFG 只有高档和中档可用，其余档位按中档运行");
    return tr("动画用：人物、近景、远景各按自己的作画节奏，补到同一帧率。只用于本地视频");
}
bool QmlPlayerBridge::vfgAutoRegulate() const { return settings().vfgAutoRegulate; }
void QmlPlayerBridge::setVfgAutoRegulate(bool value) {
    auto s = settings();
    if (s.vfgAutoRegulate == value) return;
    s.vfgAutoRegulate = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受 VFG 自动调控，原设置保留"), true); return; }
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
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受补帧丝滑设置，原设置保留"), true); return; }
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
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受自适应倍率，原设置保留"), true); return; }
    impl_->prefs[QStringLiteral("fgAdaptive")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "adaptive multiplier not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::pacingRepair() const { return settings().pacingRepair; }
void QmlPlayerBridge::setPacingRepair(bool value) {
    auto s = settings();
    if (s.pacingRepair == value) return;
    s.pacingRepair = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受帧节奏修复，原设置保留"), true); return; }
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
    if (!impl_->commit(std::move(s))) { emit notice(tr("无法应用 HUD 全效果剔除"), true); return; }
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
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受 GTA6 HUD 自动锁定，原设置保留"), true); return; }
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
    if (!impl_->commit(std::move(s))) { emit notice(tr("GTA6 游戏字幕防拖影设置未生效"), true); return; }
    impl_->prefs[QStringLiteral("subtitleHold")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "subtitle hold setting not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::dynamicHud() const { return settings().dynamicHud; }
void QmlPlayerBridge::setDynamicHud(bool value) {
    auto s = settings();
    if (s.dynamicHud == value) return;
    s.dynamicHud = value;
    if (!impl_->commit(std::move(s))) { emit notice(tr("GTA6 动态 HUD 保护设置未生效"), true); return; }
    impl_->prefs[QStringLiteral("dynamicHud")] = value;
    if (!impl_->savePrefs()) veyra::log::warn("ui-prefs", "dynamic HUD setting not saved");
    emit settingsChanged();
}
bool QmlPlayerBridge::dlssgLiteAvailable() const {
    static const bool present = ngx::dlssgLiteRuntimePresent(runtime::localRuntimeDirectory());
    return present;
}
QString QmlPlayerBridge::dlssgLiteHint() const {
    if (!dlssgLiteAvailable()) return tr("此软件包没有附带性能模式所需的 DLSS 帧生成 310.9.16 运行库");
    const auto& s = impl_->snapshot;
    if (s.running && s.dlssgLiteState == 3) return tr("RTX 40 的 3 倍及以上、以及 RTX 30，继续使用原版运行库：多帧解锁只适用于它。RTX 40 的 2 倍可以打开性能模式");
    if (s.running && s.dlssgLiteState == 4) return tr("性能模式运行库未能在这张显卡上启动，已改回原版 DLSS 补帧");
    if (s.running && s.dlssgLiteState == 1) return tr("生效中：NVIDIA DLSS 帧生成性能模式（测试版）");
    if (s.running && s.fgAreaState == 1) return tr("分区补帧使用标准模式：性能模式在那里会出现重影");
    return tr("NVIDIA 的 DLSS 补帧性能模式（测试版）：补帧更省 GPU，画质可能略降。RTX 40 仅在 2 倍时使用这份运行库，3 倍及以上仍用原版；导出仍用标准模式");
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
    if (!impl_->commit(std::move(s))) { emit notice(tr("引擎未接受去除重复帧设置，原设置保留"), true); return; }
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
bool QmlPlayerBridge::nvidiaDrsRestartPending() const { return impl_->nvidiaDrsRestartPending; }
void QmlPlayerBridge::syncNvidiaPowerProfileAsync() {
    // Synchronize the isolated NVIDIA DRS profile against the G-SYNC partitioned
    // policy (#707) on a background thread so UI stays non-blocking. Rely on NVAPI
    // availability directly (not primaryGpuVendor()) so hybrid/Optimus systems stay
    // in sync, and use a monotonic generation so rapid toggles are latest-wins.
    const auto genPtr = impl_->vrrDrsSyncGen;
    const uint64_t myGen = genPtr->fetch_add(1, std::memory_order_acq_rel) + 1;
    const auto selfPath = QCoreApplication::applicationFilePath().toStdWString();
    const bool wantVrr = impl_->presentation.variableRefresh;
    const auto powerMode = base::parseNvidiaPowerProfileMode(nvidiaPowerProfileMode().toStdString());
    auto result = std::make_shared<base::NvidiaPowerProfileResult>();
    auto skipped = std::make_shared<bool>(false);
    auto* worker = QThread::create([selfPath, wantVrr, powerMode, genPtr, myGen, result, skipped] {
        if (genPtr->load(std::memory_order_acquire) != myGen) {
            *skipped = true;
            return;
        }
        *result = base::ensureNvidiaPreferMaxPowerProfile(selfPath, wantVrr, powerMode, genPtr.get(), myGen);
    });
    connect(worker, &QThread::finished, this, [this, genPtr, myGen, result, skipped] {
        if (*skipped || genPtr->load(std::memory_order_acquire) != myGen) return;
        if (result->status != base::NvidiaPowerProfileStatus::Unavailable)
            log::info("gpu-power-profile", base::formatNvidiaPowerProfileDiagnostic(*result));
        if (result->changed && result->status == base::NvidiaPowerProfileStatus::Applied) {
            if (!impl_->nvidiaDrsRestartPending) {
                impl_->nvidiaDrsRestartPending = true;
                emit nvidiaDrsRestartPendingChanged();
            }
            emit notice(tr("配置已写入 NVIDIA 驱动，需重启 Veyra 生效"), false);
        }
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}
bool QmlPlayerBridge::variableRefresh() const { return impl_->presentation.variableRefresh; }
void QmlPlayerBridge::setVariableRefresh(bool value) {
    if (impl_->presentation.variableRefresh == value) return;
    impl_->presentation.variableRefresh = value;
    // Turning it on reads the monitor again: the driver setting may have changed.
    if (value) impl_->engine.displayStates().invalidate("vrr-switch-on");
    applyPresentation();
    syncNvidiaPowerProfileAsync();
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
// The 信号 card's short form of vrrHintText.
QString QmlPlayerBridge::vrrSummaryText(int level) const {
    switch (level) {
    case 0: return tr("无法检测");
    case 1: return tr("不支持");
    case 2: return tr("当前不可用");
    case 3: return impl_->presentation.variableRefresh && impl_->snapshot.running ? tr("已请求") : tr("可用");
    default: return tr("生效中");
    }
}
QString QmlPlayerBridge::vrrHintText(int level) const {
    // The 可变刷新 switch is available (not grey) from level 2: the monitor
    // can do VRR even if the driver setting is still off.
    const bool on = impl_->presentation.variableRefresh, running = impl_->snapshot.running;
    switch (level) {
    case 0: return tr("无法检测屏幕是否支持（目前只支持 NVIDIA 和 AMD 显卡）");
    case 1: return tr("当前屏幕不支持可变刷新");
    case 2: return tr("屏幕支持可变刷新，但当前显示模式不可用；请检查连接、刷新率及驱动设置");
    case 3:
        if (!on) return tr("屏幕跟着画面刷新：不撕裂，也几乎不用等刷新");
        return running ? tr("已请求可变刷新，驱动尚未确认生效（AMD 驱动不报告是否生效，可看显示器菜单中的刷新率）；可检查窗口/全屏 G-SYNC 或 FreeSync 设置，当前状态不代表驱动已关闭")
                       : tr("已开启，将在播放时请求可变刷新；是否生效以驱动报告为准");
    default: return on ? tr("生效中：屏幕跟着画面刷新") : tr("屏幕正处于可变刷新（驱动已开启）");
    }
}
QString QmlPlayerBridge::fgDisplayHint() const { return impl_->fgDisplayHint; }
QString QmlPlayerBridge::fgEffectiveBadge() const { return impl_->fgEffectiveBadge; }
QString QmlPlayerBridge::fgEffectiveDetail() const { return impl_->fgEffectiveDetail; }
bool QmlPlayerBridge::fgOverBudget() const {
    const auto& s = impl_->snapshot;
    return s.running && !s.image && s.applied.multiplier > 1 &&
        (impl_->history.fgScheduleLimited(s) || impl_->runAction == tr("性能不足"));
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
        ? tr("已清除 RTX 40（Ada）VFG 中档故障锁记录；如需再次测试中档，建议先更新驱动或重启显卡设备")
        : tr("当前没有 VFG 中档故障锁记录"), false);
    return removed;
}
QString QmlPlayerBridge::fgDowngradeLabel() const {
    if (!fgOverBudget()) return {};
    const auto s = settings();
    const int mult = fgMultiplier();
    if (impl_->snapshot.running && impl_->snapshot.fgAreaState == 1) {
        if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && s.vfgQuality == 2) return tr("一键降档：VFG 高 → 中");
        return tr("一键省载：改用普通补帧");
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg ||
        (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && primaryGpuVendor() == 0x1002u)) {
        const bool amdMedium = s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && s.vfgQuality == 1u;
        if (amdMedium) {
            if (s.vfgFlowResolution > 540) return tr("一键降档：VFG 渲染分辨率降至 540p");
            if (mult > 2) {
                const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
                return tr("一键降档：补帧 %1X → %2X").arg(mult).arg(next);
            }
        } else {
            const uint32_t flowRes = s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg
                ? s.amdVfgFlowResolution : s.vfgHighFlowResolution;
            if (flowRes > 480) return tr("一键降档：VFG 渲染分辨率降至 480p");
            if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg) return tr("一键降档：VFG 高 → 中");
            if (mult > 2) {
                const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
                return tr("一键降档：补帧 %1X → %2X").arg(mult).arg(next);
            }
            if (flowRes > 384) return tr("一键降档：VFG 渲染分辨率降至 384p");
        }
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg) {
        const bool dmlMedSafe = vfgPerfOptimized() && vfgPerfOptimizedAvailable();
        const bool skipMedium = !dmlMedSafe && (isAdaGpu() || vfgAdaMediumLocked());
        if (s.vfgQuality == 2) {
            if (mult > 2) return tr("一键降档：VFG 高 → 混合");
            return skipMedium ? tr("一键降档：VFG 高 → 低") : tr("一键降档：VFG 高 → 中");
        }
        if (mult > 2) {
            const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
            return tr("一键降档：补帧 %1X → %2X").arg(mult).arg(next);
        }
        if (s.vfgQuality != 0) return tr("一键降档：VFG 降至低档");
    } else if (mult > 2) {
        const int next = mult > 4 ? 4 : mult - 1;
        return tr("一键降档：补帧 %1X → %2X").arg(mult).arg(next);
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::Dlss && dlssgLiteAvailable() && !s.dlssgLite) {
        return tr("一键省载：开启 DLSS 性能模式");
    }
    if (nrAnyEnabled() && s.nrReuse == engine::NrReuseMode::Off) {
        return tr("一键省载：开启 NR 隔帧复用");
    }
    return tr("一键保流畅：关闭补帧");
}
bool QmlPlayerBridge::applyFgDowngrade() {
    if (!fgOverBudget()) return false;
    auto finish = [&]() {
        impl_->history.clearFgScheduleLimited();
        if (impl_->runAction == tr("性能不足")) impl_->runAction.clear();
        emit perfChanged();
        return true;
    };
    const auto s = settings();
    const int mult = fgMultiplier();
    if (impl_->snapshot.running && impl_->snapshot.fgAreaState == 1) {
        if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && s.vfgQuality == 2) {
            setVfgQuality(1);
            emit notice(tr("已将 VFG 降为中档以保流畅"), false);
        } else {
            setFgAreas(false);
            emit notice(tr("已关闭分区补帧，改用普通补帧"), false);
        }
        return finish();
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg ||
        (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && primaryGpuVendor() == 0x1002u)) {
        const bool amdMedium = s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && s.vfgQuality == 1u;
        if (amdMedium) {
            if (s.vfgFlowResolution > 540) {
                setVfgFlowResolution(540);
                emit notice(tr("已将 VFG 渲染分辨率降至 540p 以保流畅"), false);
                return finish();
            }
            if (mult > 2) {
                const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
                setFgMultiplier(next);
                emit notice(tr("已将补帧倍率降至 %1X 以保流畅").arg(next), false);
                return finish();
            }
        } else {
            const uint32_t flowRes = s.frameGenerationBackend == engine::FrameGenerationBackend::AmdVfg
                ? s.amdVfgFlowResolution : s.vfgHighFlowResolution;
            if (flowRes > 480) {
                setVfgHighFlowResolution(480);
                emit notice(tr("已将 VFG 渲染分辨率降至 480p 以保流畅"), false);
                return finish();
            }
            if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg) {
                setVfgQuality(1);
                emit notice(tr("已将 VFG 降为中档以保流畅"), false);
                return finish();
            }
            if (mult > 2) {
                const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
                setFgMultiplier(next);
                emit notice(tr("已将补帧倍率降至 %1X 以保流畅").arg(next), false);
                return finish();
            }
            if (flowRes > 384) {
                setVfgHighFlowResolution(384);
                emit notice(tr("已将 VFG 渲染分辨率降至 384p 以保流畅"), false);
                return finish();
            }
        }
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg) {
        const bool dmlMedSafe = vfgPerfOptimized() && vfgPerfOptimizedAvailable();
        const bool skipMedium = !dmlMedSafe && (isAdaGpu() || vfgAdaMediumLocked());
        if (s.vfgQuality == 2) {
            if (mult > 2) {
                setVfgQuality(4);
                emit notice(tr("已将 VFG 降为混合档以保流畅"), false);
            } else if (skipMedium) {
                setVfgQuality(0);
                emit notice(tr("已将 VFG 降为低档以保流畅"), false);
            } else {
                setVfgQuality(1);
                emit notice(tr("已将 VFG 降为中档以保流畅"), false);
            }
            return finish();
        }
        if (mult > 2) {
            const int next = mult > 6 ? 6 : mult > 4 ? 4 : mult - 1;
            setFgMultiplier(next);
            emit notice(tr("已将补帧倍率降至 %1X 以保流畅").arg(next), false);
            return finish();
        }
        if (s.vfgQuality != 0) {
            setVfgQuality(0);
            emit notice(tr("已将 VFG 降为低档以保流畅"), false);
            return finish();
        }
    } else if (mult > 2) {
        const int next = mult > 4 ? 4 : mult - 1;
        setFgMultiplier(next);
        emit notice(tr("已将补帧倍率降至 %1X 以保流畅").arg(next), false);
        return finish();
    } else if (s.frameGenerationBackend == engine::FrameGenerationBackend::Dlss && dlssgLiteAvailable() && !s.dlssgLite) {
        setDlssgLite(true);
        emit notice(tr("已开启 DLSS 性能模式以降低显卡负载"), false);
        return finish();
    }
    if (nrAnyEnabled() && s.nrReuse == engine::NrReuseMode::Off) {
        setNrReuseMode(1);
        emit notice(tr("已开启 NR 隔帧复用（自动）以降低显卡负载"), false);
        return finish();
    }
    setFgEnabled(false);
    emit notice(tr("已关闭补帧以优先保证源帧流畅"), false);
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
    if (!std::isfinite(value) || value < 1.0 || value > 1000.0) { emit notice(tr("输出上限需在 1–1000 fps 之间"), true); return; }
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
