// QML bridge: Status responsibilities.
#include "veyra/media/FormatBadgeWindow.h"
#include "../QmlPlayerBridge_p.h"
#include <unordered_map>

namespace veyra::ui {
namespace {
struct FrameTimeTracker {
    uint64_t sessionId = 0;
    uint64_t revision = 0;
    uint64_t lastPresented = 0;
    int64_t lastPresent100ns = 0;
    std::chrono::steady_clock::time_point lastProgressWall{};
    bool valid = false;
};
std::unordered_map<const QmlPlayerBridge*, FrameTimeTracker>& frameTimeTrackers() {
    static std::unordered_map<const QmlPlayerBridge*, FrameTimeTracker> map;
    return map;
}
std::optional<std::vector<int>> timingPath(const engine::EffectChain& chain, const engine::NodeGraphLayout& layout,
                                           const engine::EffectChain& acceptedChain) {
    std::vector<int> path;
    if (chain.mode == engine::ChainMode::List) {
        for (uint32_t i = 0; i < chain.nodeCount; ++i) path.push_back(int(i));
    } else {
        uint32_t id = layout.inputNext;
        while (id > engine::NodeGraphLayout::Output && path.size() <= chain.nodeCount) {
            const int index = layout.indexOf(chain, id);
            if (index < 0) break;
            path.push_back(index);
            id = layout.next[size_t(index)];
        }
        engine::EffectChain projected;
        if (id != engine::NodeGraphLayout::Output || !layout.project(chain, projected).accepted ||
            engine::runtimeOrder(projected) != engine::runtimeOrder(acceptedChain)) return std::nullopt;
    }
    return path;
}

std::optional<diagnostics::GpuStage> nrTimingStage(const engine::ChainNode& node, unsigned& nextLayer) {
    // Performance stack layers ahead of the first real NR layer have no GPU slot.
    if (!node.enabled || (node.nr.residualStack && nextLayer == 0) || nextLayer >= diagnostics::kTimedNrLayers)
        return std::nullopt;
    return diagnostics::nrLayerStage(nextLayer++);
}
}
bool QmlPlayerBridge::captureHalfRateSuggested() const{return impl_->snapshot.captureHalfRateSuggested;}
// --- professional-page readouts ---------------------------------------------
// These read fields the engine genuinely publishes. Where it publishes nothing,
// the getter says so and the UI shows an explicit "unmeasured" rather than a
// zero or a stand-in.
QString QmlPlayerBridge::outputSummary() const {
    const auto& s = impl_->snapshot;
    const auto& plan = s.metrics.resolution;
    if (!s.running || !plan.output.valid() || plan.settingsRevision != s.applied.revision) return {};
    return QStringLiteral("%1x%2").arg(plan.output.width).arg(plan.output.height);
}
// Staged SR as the running plan has it. Double SR: source -> first result ->
// reduction -> second result; supersampling: source -> SR result -> shrunk
// output. Empty for single-step SR.
QString QmlPlayerBridge::srStageSummary() const {
    const auto& s = impl_->snapshot;
    const auto& plan = s.metrics.resolution;
    if (!s.running || !plan.output.valid() || plan.settingsRevision != s.applied.revision || !plan.srApplied) return {};
    if (!plan.dualSrApplied && plan.base == plan.srOutput) return {};
    const auto size = [](pipeline::Extent e) { return QStringLiteral("%1x%2").arg(e.width).arg(e.height); };
    QStringList parts{size(plan.source)};
    if (plan.dualSrApplied) parts << size(plan.firstSrOutput) << size(plan.srInput);
    parts << size(plan.srOutput);
    if (plan.base != plan.srOutput) parts << size(plan.base);
    return parts.join(QStringLiteral(" → "));
}
bool QmlPlayerBridge::srUnscaled4kNotice() const {
    const auto& s = impl_->snapshot;
    const auto& plan = s.metrics.resolution;
    if (!s.running || s.image || s.applying || !plan.output.valid() || plan.settingsRevision != s.applied.revision)
        return false;
    return s.applied.sr && !plan.srApplied && !s.smartSrActive &&
        !engine::deblurVideoSr(s.applied.videoSrQuality) &&
        plan.source.width >= 3840 && plan.source.height >= 2160;
}
QString QmlPlayerBridge::srStageNote() const {
    const auto& s = impl_->snapshot;
    const auto& plan = s.metrics.resolution;
    if (!s.running || !plan.output.valid() || plan.settingsRevision != s.applied.revision) return {};
    QStringList notes;
    if (plan.srApplied && !s.fsrSrProviderVersion.empty() && s.fsrSrProviderVersion != "unknown")
        notes << tr("Active super resolution: %1").arg(QString::fromStdString(s.fsrSrProviderVersion));
    if(s.applied.sr&&(!engine::videoSrAvailableForSource(s.applied.videoSrQuality,s.image,s.capture)||
        (s.applied.dualSrEnabled&&!engine::videoSrAvailableForSource(s.applied.dualSrQuality,s.image,s.capture))))
        notes << tr("Intel XeSS Super Resolution is currently available for video playback only");
    if (plan.srPrescaleIneffective) notes << tr("Second SR was not applied: its reduced input must be smaller than the base result and the second target.");
    if (plan.srOutputIneffective) notes << tr("Shrink after SR was not applied: SR must enlarge the picture, and the shrink size must be smaller than the SR result.");
    if (s.applied.sr && engine::deblurVideoSr(s.applied.videoSrQuality) && !plan.srApplied && s.srActive)
        notes << tr("1:1 AI Deblur active (same-resolution clarity restoration)");
    // Only show generic size hints when the dedicated 4K unscaled banner is not active.
    if (!srUnscaled4kNotice()) {
        if (s.applied.sr && engine::vfxVideoSr(s.applied.videoSrQuality) && !plan.srApplied)
            notes << tr("High bitrate and Sharp modes only upscale: the source already matches the target size, so SR is bypassed. Switch to 1:1 AI Deblur for same-resolution restoration.");
        if (s.applied.sr && engine::spatialVideoSr(s.applied.videoSrQuality) && !plan.srApplied)
            notes << tr("The source already meets the target size. Choose a larger target to use this algorithm.");
    }
    return notes.join(QStringLiteral("; "));
}

// Smart SR as the running graph has it: blocked by a stage ahead of SR, still
// measuring, the render extent SR enlarges, or a source its sender did not upscale.
bool QmlPlayerBridge::smartSrRunning() const { return impl_->snapshot.running && impl_->snapshot.smartSrActive; }
QString QmlPlayerBridge::smartSrStatus() const {
    const auto& s = impl_->snapshot;
    if (s.running && s.smartSrBlocked)
        return tr("Something ahead of SR changes the picture (NR, denoise, anti-aliasing or beauty), so smart SR is not running. Switch it off or move it after SR.");
    if (!s.running || !s.smartSrActive) return {};
    if (s.smartSrWidth && s.smartSrHeight)
        return tr("Render resolution %1x%2 detected; restored to it before SR").arg(s.smartSrWidth).arg(s.smartSrHeight);
    if (!s.smartSrSettled) return tr("Detecting the render resolution…");
    return tr("The picture is not an upscaled output; processed as it is");
}
double QmlPlayerBridge::queuedFrames() const {
    // Valid output opportunities held by presenter jobs, not cumulative skips
    // and not the OS/display queue. Zero is meaningful only with a live window.
    return queuedFramesKnown() ? double(impl_->snapshot.metrics.flow.pendingOutputFrames) : 0.0;
}
bool QmlPlayerBridge::queuedFramesKnown() const {
    const auto& s = impl_->snapshot;
    const auto& flow = s.metrics.flow;
    return s.running && !s.image && s.sessionId != 0 &&
        flow.latest.sessionId == s.sessionId && flow.lastReady100ns > 0 &&
        flow.latest.frame.settingsRevision == s.applied.revision;
}

int QmlPlayerBridge::skippedFrames() const { return int(impl_->snapshot.previewSkipped); }

QString QmlPlayerBridge::flowBackend() const {
    const auto& s = impl_->snapshot;
    if (!s.running) return {};
    const auto& a = s.applied;
    const bool flowUsed = a.usesDlaa() || (a.nr && (engine::motionUsesFlow(a.nrMotion) || a.usesNrTemporal())) ||
        (a.sr && a.temporalSr() && engine::motionUsesFlow(a.srMotion)) ||
        (a.multiplier > 1 && (engine::motionUsesFlow(a.fgMotion, a.frameGenerationBackend) ||
            (a.fgBorderGuard && !engine::presentSinkFrameGeneration(a.frameGenerationBackend))));
    if (!flowUsed && s.flowPerf == 0) return {};
    switch (a.opticalFlowBackend) {
    case engine::OpticalFlowBackend::Nvidia: return tr("NVIDIA Optical Flow");
    case engine::OpticalFlowBackend::AmdFidelityFx:
        return a.amdFlowHalfResolution ? tr("AMD Optical Flow · Performance") : tr("AMD optical flow");
    case engine::OpticalFlowBackend::GpuDis: return tr("GPU DIS Optical Flow");
    }
    return tr("GPU optical flow");
}

int QmlPlayerBridge::opticalFlowChoice() const { return int(settings().opticalFlowBackend); }
bool QmlPlayerBridge::setOpticalFlowChoice(int backend) {
    if(backend<0||backend>2)return false;
    const auto cap = effectCapabilities().value("flow" + QString::number(backend)).toMap();
    if (!cap.value("available").toBool()) { emit notice(cap.value("reason").toString(), true); return false; }
    const auto before=settings();auto next=before;
    next.opticalFlowBackend=engine::OpticalFlowBackend(backend);
    if(next.opticalFlowBackend==before.opticalFlowBackend)return true;
    if(!impl_->commit(next)){
        emit notice(tr("The engine did not accept the optical flow settings; previous settings kept"),true);return false;
    }
    emit settingsChanged();return true;
}

QVariantList QmlPlayerBridge::stageTimings() const {
    const QString lang = i18n::current();
    if (impl_->stageTimingsGen == impl_->telemetryGeneration && impl_->stageTimingsLang == lang)
        return impl_->cachedStageTimings;
    // Consume the existing GPU timestamp aggregates. Repeated NR layers share
    // a timestamp slot: this is stage sampling, NOT per-node attribution.
    // XeSS-internal FG is not measured by the graph's DLSS FG batch query.
    const auto& s = impl_->snapshot;
    QVariantList out;
    using Stage = diagnostics::GpuStage;
    struct Row { const char* label; Stage stage; const char* color; };
    const Row rows[] = {
        {"Input", Stage::Color, "#A8A8B8"},
        {"Video denoise", Stage::VideoDenoise, "#62CDB7"},
        {"Anti-aliasing", Stage::AaNode0, "#7FD4FF"},
        {"Anti-aliasing 2", Stage::AaNode1, "#A9E2FF"},
        {"Face detection", Stage::BeautyDetect, "#FFB3D1"},
        {"Beauty", Stage::BeautyNode0, "#FF8FBF"},
        {"Beauty 2", Stage::BeautyNode1, "#FF9DC7"},
        {"Beauty 3", Stage::BeautyNode2, "#FFABCF"},
        {"Beauty 4", Stage::BeautyNode3, "#FFB9D7"},
        {"Beauty 5", Stage::BeautyNode4, "#FFC7DF"},
        {"Beauty 6", Stage::BeautyNode5, "#FFD5E7"},
        {"SR", Stage::Sr, "#6EA8FF"},
        {"Optical flow", Stage::Flow, "#9A85FF"},
        {"NR", Stage::Nr, "#FF8A3D"},
        {"Residual", Stage::Residual, "#E7B868"},
        {"FG", Stage::FgBatch, "#3DDC84"},
        {"HDR", Stage::VideoHdr, "#E58BD9"},
        {"Present", Stage::Blit, "#58CAD4"},
    };
    const double budget = stageBudgetMs();
    const auto& chain = impl_->chain;
    const auto path = timingPath(chain, impl_->layout, impl_->acceptedChain);
    std::array<unsigned, engine::kMaxChainNodes> ordinals{};
    unsigned ordinal = 0;
    for (uint32_t i = 0; i < chain.nodeCount; ++i)
        if (chain.nodes[i].type == engine::EffectType::NrEnhance) ordinals[i] = ++ordinal;
    struct NrRow { unsigned ordinal; bool residualStack; Stage stage; };
    std::vector<NrRow> nrRows;
    bool measuredStack = false;
    unsigned enabledNr = 0;
    if (path) for (const int i : *path) {
        const auto& node = chain.nodes[i];
        if (!ordinals[i]) continue;
        const auto stage = nrTimingStage(node, enabledNr);
        if (!stage || s.metrics.flow.gpuTiming[size_t(*stage)].samples == 0) continue;
        nrRows.push_back({ordinals[i], node.nr.residualStack, *stage});
        measuredStack |= node.nr.residualStack;
    }
    static const char* const layerLabels[] = {"NR layer 1", "NR layer 2", "NR layer 3", "NR layer 4"};
    static const char* const layerColors[] = {"#FF8A3D", "#FFA866", "#FFC28F", "#FFD9B8"};
    const auto append = [&](const QString& label, Stage stage, const char* color) {
        const auto& sample = s.metrics.flow.gpuTiming[size_t(stage)];
        const bool measured = queuedFramesKnown() && sample.samples > 0 &&
            sample.mean && std::isfinite(*sample.mean) && *sample.mean >= 0.0;
        const double ms = measured ? *sample.mean : 0.0;
        QVariantMap item;
        item["label"] = label;
        item["ms"] = ms;
        item["p95"] = measured && sample.p95 ? *sample.p95 : 0.0;
        item["measured"] = measured;
        // XeSS generates its frames inside the SDK, where the graph's FG query
        // cannot time them: say so instead of a bare "unmeasured".
        item["sdk"] = stage == Stage::FgBatch && fgBackendName() == QLatin1String("xess");
        item["samples"] = measured ? QVariant::fromValue<qulonglong>(sample.samples) : QVariant::fromValue<qulonglong>(0);
        item["domain"] = QStringLiteral("GPU timestamp P95");
        item["color"] = QString::fromUtf8(color);
        item["fraction"] = (measured && budget > 0.01) ? ms / budget : 0.0;
        out << item;
    };
    for (const auto& r : rows) {
        const bool optional = r.stage == Stage::AaNode0 || r.stage == Stage::AaNode1 ||
            (r.stage >= Stage::BeautyNode0 && r.stage <= Stage::BeautyDetect);
        if (optional && s.metrics.flow.gpuTiming[size_t(r.stage)].samples == 0) continue;
        if (r.stage == Stage::Nr && (nrRows.size() >= 2 || measuredStack)) {
            for (const auto& layer : nrRows) {
                const auto label = layer.residualStack ? tr("NR residual layer %1").arg(layer.ordinal)
                    : uiText(std::string_view(layerLabels[layer.ordinal - 1]));
                append(label, layer.stage, layerColors[layer.ordinal - 1]);
            }
        } else append(uiText(std::string_view(r.label)), r.stage, r.color);
    }
    impl_->stageTimingsGen = impl_->telemetryGeneration;
    impl_->stageTimingsLang = lang;
    impl_->cachedStageTimings = out;
    return out;
}

QVariantList QmlPlayerBridge::cpuTimings() const {
    const QString lang = i18n::current();
    if (impl_->cpuTimingsGen == impl_->telemetryGeneration && impl_->cpuTimingsLang == lang)
        return impl_->cachedCpuTimings;
    const auto& flow=impl_->snapshot.metrics.flow;
    using Stage=diagnostics::CpuStage;
    const auto row=[&](const QString& label,Stage stage) {
        const auto& sample=flow.cpuTiming[size_t(stage)];
        const bool measured=queuedFramesKnown()&&sample.samples&&sample.p95.has_value();
        return QVariantMap{{"label",label},{"measured",measured},{"p95",measured?*sample.p95:0.0}};
    };
    QVariantList out{row(tr("Decode"),Stage::Decode),row(tr("Submit"),Stage::Submit),
        row(tr("Command slot wait"),Stage::SlotWait),row(tr("GPU ready wait"),Stage::ReadyWait),
        row(tr("Scheduling wait"),Stage::DeadlineWait),row(tr("Present"),Stage::Present)};
    impl_->cpuTimingsGen = impl_->telemetryGeneration;
    impl_->cpuTimingsLang = lang;
    impl_->cachedCpuTimings = out;
    return out;
}

QVariantMap QmlPlayerBridge::nodeTimings() const {
    const QString lang = i18n::current();
    if (impl_->nodeTimingsGen == impl_->telemetryGeneration && impl_->nodeTimingsLang == lang)
        return impl_->cachedNodeTimings;
    // Per-node GPU timestamp P95, keyed by the card id chain() publishes. An
    // editor node borrows a number only when the wired path it sits on is the
    // chain actually running; drafts, detached and disabled nodes never do.
    using Stage = diagnostics::GpuStage;
    const auto& c = impl_->chain;
    const auto& flow = impl_->snapshot.metrics.flow;
    const bool node = c.mode == engine::ChainMode::Node;
    const auto path = timingPath(c, impl_->layout, impl_->acceptedChain);
    const bool live = queuedFramesKnown();
    const auto& snapshot = impl_->snapshot;
    // A failed optical-flow/NR backend can leave the requested editor layer
    // enabled while the engine has deliberately resumed playback without NR.
    // Show that confirmed recovery, not an endless timing warmup or stale ms.
    const bool nrRejected = live && !snapshot.applying && snapshot.rejectedRevision != 0 &&
        snapshot.desired.revision == snapshot.applied.revision &&
        !snapshot.desired.nr && !snapshot.applied.nr && !snapshot.backendWarning.empty();
    const bool xess = fgBackendName() == QLatin1String("xess");
    QVariantMap out;
    auto publish = [&](uint32_t i, const QString& state, std::optional<Stage> stage) {
        QVariantMap item{{"state", state}, {"ms", 0.0}, {"samples", QVariant::fromValue<qulonglong>(0)}};
        if (state == QLatin1String("failed")) item["reason"] = uiText(snapshot.backendWarning);
        if (stage) {
            const auto& sample = flow.gpuTiming[size_t(*stage)];
            if (live && sample.samples > 0 && sample.mean && std::isfinite(*sample.mean) && *sample.mean >= 0.0) {
                item["state"] = QStringLiteral("measured");
                item["ms"] = *sample.mean;
                item["samples"] = QVariant::fromValue<qulonglong>(sample.samples);
            }
        }
        const QVariant key = node ? QVariant(impl_->layout.ids[i]) : QVariant(i + 2);
        out[key.toString()] = item;
    };
    std::vector<bool> onPath(c.nodeCount, false);
    if (path) for (const int i : *path) onPath[size_t(i)] = true;
    for (uint32_t i = 0; i < c.nodeCount; ++i)
        if (!onPath[i]) publish(i, path ? QStringLiteral("idle") : QStringLiteral("draft"), std::nullopt);
    if (!path) {
        impl_->nodeTimingsGen = impl_->telemetryGeneration;
        impl_->nodeTimingsLang = lang;
        impl_->cachedNodeTimings = out;
        return out;
    }
    unsigned enabledNr = 0, colour = 0, antiAlias = 0, beauty = 0;
    for (const int index : *path) {
        const auto i = uint32_t(index);
        const auto& n = c.nodes[i];
        std::optional<Stage> stage;
        QString waiting = live ? QStringLiteral("pending") : QStringLiteral("stopped");
        switch (n.type) {
        case engine::EffectType::NrEnhance:
            if (nrRejected) waiting = QStringLiteral("failed");
            else {
                stage = nrTimingStage(n, enabledNr);
                if (!stage) waiting = QStringLiteral("untimed");
            }
            break;
        case engine::EffectType::Color:
            // Parameter 0 before any SR/NR is fused into the input conversion
            // shader: it has no separable GPU span of its own.
            if (colour < diagnostics::kTimedColorNodes) stage = diagnostics::colorNodeStage(colour);
            if (colour == 0) waiting = live ? QStringLiteral("fused") : waiting;
            ++colour;
            break;
        case engine::EffectType::AntiAliasing:
            // Indexed by parameter ordinal, like Color: every anti-aliasing node on the path counts.
            if (antiAlias < diagnostics::kTimedAaNodes) stage = diagnostics::aaNodeStage(antiAlias);
            ++antiAlias;
            break;
        case engine::EffectType::Beauty:
            if (beauty < diagnostics::kTimedBeautyNodes) stage = diagnostics::beautyNodeStage(beauty);
            ++beauty;
            break;
        case engine::EffectType::VideoDenoise: stage = Stage::VideoDenoise; break;
        case engine::EffectType::SuperResolution: stage = Stage::Sr; break;
        case engine::EffectType::VideoHdr:
            stage = Stage::VideoHdr;
            // SDR display path: the node is wired but TrueHDR is not built.
            if (live && !impl_->snapshot.videoHdrActive) waiting = QStringLiteral("hdr-sdr");
            break;
        case engine::EffectType::FrameGeneration:
            if (xess) waiting = QStringLiteral("sdk"); else stage = Stage::FgBatch;
            // Realtime admission declined the pairs inside this window.
            if (!xess && live && flow.counters.fgSkippedBeforeEval > 0 && flow.counters.fgEvaluated < flow.counters.fgCandidate)
                waiting = QStringLiteral("fg-skipped");
            break;
        case engine::EffectType::NrStabilizer:
        case engine::EffectType::Exclusion:
        default: waiting = QStringLiteral("untimed"); break;
        }
        if (!n.enabled) { publish(i, QStringLiteral("disabled"), std::nullopt); continue; }
        publish(i, waiting, stage);
    }
    impl_->nodeTimingsGen = impl_->telemetryGeneration;
    impl_->nodeTimingsLang = lang;
    impl_->cachedNodeTimings = out;
    return out;
}

double QmlPlayerBridge::stageBudgetMs() const {
    // Budget per content frame entering enhancement. Intentional dedup and
    // playback speed change that interval; a presentation cap alone does not.
    // Reuse the bounded status sample, without sampling or repainting faster.
    const auto& s=impl_->snapshot;const auto& h=impl_->history;
    const double fps=h.session==s.sessionId&&h.revision==s.applied.revision&&h.output.contentFps>0
        ?h.output.contentFps:s.nominalSourceFps*(s.captureHalfRate?.5:1.0);
    return fps > 0.01 ? 1000.0 / fps : 0.0;
}

double QmlPlayerBridge::scheduleP95Ms() const { return impl_->snapshot.schedulingWaitP95Ms; }

double QmlPlayerBridge::chainTotalMs() const {
    // Engine merges same-frame measured intervals before aggregation. Never
    // sum unrelated percentiles. This excludes uninstrumented stages/nodes.
    // Mean of the last second, the same statistic as the stage rows (see stageTimings).
    return chainTotalMsKnown() ? *impl_->snapshot.metrics.flow.enhancementProcessing.mean : 0.0;
}
bool QmlPlayerBridge::chainTotalMsKnown() const {
    const auto& sample = impl_->snapshot.metrics.flow.enhancementProcessing;
    return queuedFramesKnown() && sample.samples > 0 && sample.mean &&
        std::isfinite(*sample.mean) && *sample.mean >= 0.0;
}

bool QmlPlayerBridge::captureFpsKnown() const {
    const auto& s = impl_->snapshot;
    return s.running && s.capture;
}
live_diagnostics::TimingReading QmlPlayerBridge::decodeTiming() const {
    const auto& sample = impl_->snapshot.metrics.flow.cpuTiming[size_t(diagnostics::CpuStage::Decode)];
    return live_diagnostics::timing(queuedFramesKnown(), sample.samples, sample.mean, sample.p95);
}
bool QmlPlayerBridge::decodeMsKnown() const { return decodeTiming().known; }
double QmlPlayerBridge::decodeMs() const { const auto reading = decodeTiming(); return reading.known ? reading.mean : 0.0; }
bool QmlPlayerBridge::decodeP95Known() const { return decodeTiming().p95Known; }
double QmlPlayerBridge::decodeP95Ms() const { const auto reading = decodeTiming(); return reading.p95Known ? reading.p95 : 0.0; }
bool QmlPlayerBridge::enhanceP95Known() const {
    const auto& sample = impl_->snapshot.metrics.flow.enhancementProcessing;
    return chainTotalMsKnown() && sample.p95 && std::isfinite(*sample.p95) && *sample.p95 >= 0.0;
}
double QmlPlayerBridge::enhanceP95Ms() const {
    return enhanceP95Known() ? *impl_->snapshot.metrics.flow.enhancementProcessing.p95 : 0.0;
}
live_diagnostics::TimingReading QmlPlayerBridge::presentTiming() const {
    const auto& flow = impl_->snapshot.metrics.flow;
    return live_diagnostics::timing(queuedFramesKnown(), flow.latencySamples, flow.softwareLatencyMs, flow.softwareLatencyP95Ms);
}
bool QmlPlayerBridge::presentLatencyKnown() const { return presentTiming().known; }
double QmlPlayerBridge::presentLatencyMs() const { const auto reading = presentTiming(); return reading.known ? reading.mean : 0.0; }
bool QmlPlayerBridge::presentLatencyP95Known() const { return presentTiming().p95Known; }
double QmlPlayerBridge::presentLatencyP95Ms() const { const auto reading = presentTiming(); return reading.p95Known ? reading.p95 : 0.0; }
double QmlPlayerBridge::liveDropped() const {
    return double(impl_->liveCounters.droppedSince(impl_->snapshot.captureDropped));
}
double QmlPlayerBridge::liveSkipped() const {
    return double(impl_->liveCounters.skippedSince(impl_->snapshot.captureRateSkipped));
}
bool QmlPlayerBridge::commandSlotsKnown() const { return queuedFramesKnown(); }
double QmlPlayerBridge::commandSlots() const {
    return commandSlotsKnown() ? double(impl_->snapshot.metrics.flow.counters.commandSlotsInFlight) : 0.0;
}
void QmlPlayerBridge::resetLiveDiagnostics() {
    impl_->liveCounters.reset(impl_->snapshot.captureDropped, impl_->snapshot.captureRateSkipped);
    emit snapshotChanged();
}


// --- performance orbs and status light (#13) --------------------------------
QVariantMap QmlPlayerBridge::autoTuneSample() const {
    const auto& s = impl_->snapshot;
    const auto& f = s.metrics.flow;
    const auto& c = f.counters;
    auto n = [](uint64_t v) { return QVariant::fromValue<qulonglong>(v); };
    return {{"running", s.running && !s.failed}, {"capture", s.capture}, {"image", s.image},
            {"submitFps", f.presentSubmitFps}, {"low1", f.presentLow1Fps.value_or(-1.0)},
            {"realPresented", n(c.realPresented)}, {"generatedPresented", n(c.generatedPresented)},
            {"expired", n(c.generatedExpiredAfterEval)}, {"skipped", n(c.fgSkippedBeforeEval)},
            {"reduced", n(c.fgReduced)}, {"evaluated", n(c.fgEvaluated)}, {"candidates", n(c.fgCandidate)},
            {"sourceAccepted", n(c.sourceAccepted)}, {"mailboxOverwritten", n(c.mailboxOverwritten)},
            {"xessPresented", n(c.xessSdkPresented)},
            {"processingP95", f.enhancementProcessing.p95.value_or(-1.0)},
            {"stepDown", s.fgStepDownActive}, {"budgetLimited", s.fgBudgetLimited},
            {"effectiveMultiplier", int(s.previewFgMultiplier)}, {"contentFps", s.contentFps},
            {"gpu", gpuUtilizationKnown() ? gpuUtilization() : -1.0}};
}
double QmlPlayerBridge::gpuUtilization() const { return std::max(0.0, impl_->gpuUtil.load()); }
bool QmlPlayerBridge::gpuUtilizationKnown() const { return impl_->gpuUtil.load() >= 0.0; }
QString QmlPlayerBridge::runStatus() const { return impl_->runStatus; }
QString QmlPlayerBridge::runStatusLevel() const { return impl_->runLevel; }
QString QmlPlayerBridge::runStatusDetail() const { return impl_->runDetail; }
QString QmlPlayerBridge::runStatusAction() const { return impl_->runAction; }
QString QmlPlayerBridge::runStatusHint() const { return impl_->runHint; }
QStringList QmlPlayerBridge::runOptions() const { return impl_->runOptions; }
double QmlPlayerBridge::effectiveOutputFps() const { return impl_->effectiveOutputFps; }
double QmlPlayerBridge::outputRateRatio() const { return impl_->rateRatio; }

void QmlPlayerBridge::startGpuSampler() {
    // Task Manager's source: the "GPU Engine" utilization counters, summed per
    // engine type across processes, busiest type wins. Sampled once a second on
    // its own thread; -1 means the counters are unavailable.
    auto* impl = impl_.get();
    impl->gpuSampler = std::jthread([this, impl](std::stop_token stop) {
        bool luidsReported = false;
        PDH_HQUERY query = nullptr; PDH_HCOUNTER counter = nullptr;
        if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS) return;
        if (PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &counter) != ERROR_SUCCESS) {
            PdhCloseQuery(query); veyra::log::warn("perf", "GPU engine counters unavailable"); return;
        }
        PdhCollectQueryData(query);
        std::vector<unsigned char> buffer;
        while (!stop.stop_requested()) {
            for (int i = 0; i < 10 && !stop.stop_requested(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (stop.stop_requested()) break;
            if (PdhCollectQueryData(query) != ERROR_SUCCESS) continue;
            DWORD bytes = 0, count = 0;
            if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count, nullptr) != PDH_MORE_DATA) continue;
            buffer.resize(bytes);
            auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
            if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count, items) != ERROR_SUCCESS) continue;
            if (!luidsReported) {
                // Which adapters have engines (the real GPUs, not a virtual display driver's
                // shadow adapter): hand the set to the GUI thread once, which rebuilds the
                // adapter list (P1, B6). The sampler is joined before the bridge goes away.
                luidsReported = true;
                std::set<uint64_t> luids;
                for (DWORD i = 0; i < count; ++i) {
                    unsigned high = 0, low = 0;
                    if (const wchar_t* at = items[i].szName ? wcsstr(items[i].szName, L"luid_") : nullptr;
                        at && swscanf_s(at, L"luid_0x%x_0x%x", &high, &low) == 2) luids.insert(uint64_t(high) << 32 | low);
                }
                if (!luids.empty())
                    QMetaObject::invokeMethod(this, [this, luids] {
                        impl_->gpuEngineLuidSet = luids;
                        if (!impl_->enumerateGpuAdapters()) return;
                        impl_->resolveGpuMonitor();
                        impl_->applyComputeGpu();
                        emit preferencesChanged();
                    }, Qt::QueuedConnection);
            }
            std::map<std::wstring, double> byEngine;
            // Instance names carry the adapter: pid_<n>_luid_0x<high>_0x<low>_phys_<p>_eng_<e>_engtype_<type>.
            // D2 (2.2.3 plan, issue #435): sum each engine node over the processes and take the
            // busiest node, as Task Manager does. Summing every node of one engine type (all
            // Copy engines, all 3D nodes) read 95-100% on a 4090 with every effect off (~29%),
            // and this value feeds the engine's overload guard.
            const uint64_t luid = impl->gpuMonitorLuid.load();
            const std::wstring luidKey = luid ? std::format(L"luid_0x{:08x}_0x{:08x}_", uint32_t(luid >> 32), uint32_t(luid)) : std::wstring{};
            for (DWORD i = 0; i < count; ++i) {
                if (items[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
                std::wstring name = items[i].szName ? items[i].szName : L"";
                std::transform(name.begin(), name.end(), name.begin(), [](wchar_t ch) { return wchar_t(towlower(ch)); });
                if (!luidKey.empty() && name.find(luidKey) == std::wstring::npos) continue;
                const auto at = name.find(L"luid_");
                byEngine[at == std::wstring::npos ? name : name.substr(at)] += items[i].FmtValue.doubleValue;
            }
            double busiest = 0;
            for (const auto& [engine, value] : byEngine) busiest = std::max(busiest, value);
            impl->gpuUtil = std::clamp(busiest, 0.0, 100.0);
            // Same sample for the engine's GPU overload guard (P0-1); no UI thread involved.
            impl->engine.reportGpuUtilization(impl->gpuUtil.load());
        }
        PdhCloseQuery(query);
    });
}

void QmlPlayerBridge::updateRunStatus() {
    auto& i = *impl_;
    const auto& s = i.snapshot;
    // QScreen's cached rate for the actual video host, not an arbitrary popup
    // or another monitor. This uses the existing bounded status cadence.
    double refresh=0;
    const HWND owner=i.videoWindow?GetAncestor(i.videoWindow,GA_ROOT):nullptr;
    for(auto* window:QGuiApplication::topLevelWindows())
        if(window->isVisible()&&window->screen()&&reinterpret_cast<HWND>(window->winId())==owner){refresh=window->screen()->refreshRate();break;}
    i.history.sample(s,{refresh,i.compareMode!=0});
    const auto& rate=i.history.output;
    const auto& f = s.metrics.flow;
    const bool active = s.running && !s.image && s.transport == engine::TransportState::Playing;
    QString status = tr("Standby"), level = QStringLiteral("idle");
    QString action, hint;
    bool secondaryFgWarning = false;
    // Explain a sustained scheduling downgrade and show what reached Present.
    QString fgStepText, fgStepAdvice, fgEffBadge, fgEffDetail;
    if (active && !s.applying && !s.failed && !s.remoteRecovering &&
        s.fgStepDownActive && s.applied.multiplier > 1 && i.compareMode == 0) {
        static const char* const vfgNames[] = {"Low", "Medium", "High", "High+Medium", "High+Low", "Medium+Low"};
        auto vfgTierName = [&](int q) {
            const int clamped = (q >= 0 && q < int(engine::kVfgQualityCount)) ? q : 2;
            return QStringLiteral("VFG ") + tr(vfgNames[clamped]);
        };
        QString tier;
        switch (s.applied.frameGenerationBackend) {
        case engine::FrameGenerationBackend::Vfg:
            tier = vfgTierName(int(s.applied.vfgQuality));
            break;
        case engine::FrameGenerationBackend::Dlss: tier = tr("DLSS"); break;
        case engine::FrameGenerationBackend::XeSS: tier = tr("XeSS"); break;
        case engine::FrameGenerationBackend::Fsr: tier = tr("FSR 3.1"); break;
        case engine::FrameGenerationBackend::Fsr4: tier = tr("FSR 4 ML"); break;
        case engine::FrameGenerationBackend::Anr: tier = QStringLiteral("ANR FG"); break;
        case engine::FrameGenerationBackend::AmdFrc: tier = QStringLiteral("AMD FRC"); break;
        case engine::FrameGenerationBackend::Rife: tier = QStringLiteral("RIFE"); break;
        case engine::FrameGenerationBackend::AmdVfg: tier = QStringLiteral("VFG"); break;
        }
        const unsigned requested = s.fgStepDownRequested ? s.fgStepDownRequested : s.applied.multiplier;
        const bool isVfg = s.applied.frameGenerationBackend == engine::FrameGenerationBackend::Vfg;
        const QString plannedTier = isVfg && s.fgStepDownEffectiveVfgQuality >= 0
            ? vfgTierName(s.fgStepDownEffectiveVfgQuality) : tier;
        const QString what = s.fgStepDownEffective <= 1 ? tr("frame generation is skipped for now")
            : tr("scheduled %1").arg(tr("%1 · %2X").arg(plannedTier).arg(s.fgStepDownEffective));
        fgEffBadge = uiText(L"Frame generation stepped down");
        if (const auto& group = f.fgPresented) {
            if (const auto multiplier = group->completeMultiplier()) {
                const QString submittedTier = group->vfgQuality >= 0 ? vfgTierName(group->vfgQuality) : tier;
                fgEffBadge = tr("Last group submitted %1").arg(tr("%1 · %2X").arg(submittedTier).arg(*multiplier));
            } else if (group->submitted > 0) {
                fgEffBadge = tr("Last group submitted %1/%2 generated frames").arg(group->submitted).arg(group->planned);
            } else {
                fgEffBadge = tr("Last group submitted no generated frames");
            }
        }
        // Two decimals when one would print the same number for cost and budget.
        const int digits = QString::number(s.fgStepDownFullMs, 'f', 1) == QString::number(s.fgStepDownBudgetMs, 'f', 1) ? 2 : 1;
        if (s.fgStepDownAutoRegulate) {
            fgStepText = tr("%1 %2X triggered VFG auto-regulation: %3").arg(tier).arg(requested).arg(what);
        } else {
            fgStepText = s.fgStepDownFullMs > 0 && s.fgStepDownBudgetMs > 0 && s.fgStepDownFullMs > s.fgStepDownBudgetMs
                ? tr("%1 %2X takes about %3 ms per pair, over the %4 ms budget; %5").arg(tier).arg(requested)
                      .arg(s.fgStepDownFullMs, 0, 'f', digits).arg(s.fgStepDownBudgetMs, 0, 'f', digits).arg(what)
                : tr("%1 %2X exceeds what the GPU can sustain; %3").arg(tier).arg(requested).arg(what);
        }
        fgStepAdvice = s.applied.fgBorderGuard
            ? tr("To run it in full every time, use Medium quality or 2X, or lower NR/super resolution; screen-edge repair adds about 0.5 ms per generated frame at 4K and can also be turned off.")
            : tr("To run it in full every time, use Medium quality or 2X, or lower NR/super resolution.");
        fgEffDetail = fgStepText + tr(". ") + fgStepAdvice;
    }
    if (s.failed) { status = tr("Error"); level = QStringLiteral("err"); }
    else if (s.remoteRecovering) { status = tr("Recovering"); level = QStringLiteral("warn"); }
    // Paused to buffer a network source (#48): no pictures are due, so the output rate is not judged.
    else if (s.running && s.network.active && (s.network.holding() || s.network.state == media::NetworkStats::State::Reconnecting)) {
        status = tr("Buffering"); level = QStringLiteral("warn");
    }
    else if (active && !s.applying && f.rateWindowReady) {
        // Judged on the engine's own words, shown in the interface language.
        const std::wstring rateStatus = i.history.rateStatus(s);
        status = uiText(rateStatus);
        level = rateStatus == L"Normal" ? QStringLiteral("ok") : QStringLiteral("warn");
        secondaryFgWarning = rateStatus != L"Frame generation stepped down" && i.history.fgScheduleLimited(s);
        if (rateStatus == L"Input frame rate too low" && sourceKind() == QLatin1String("capture")) {
            action = tr("Check the capture card connection");
            hint = tr("The capture card delivers fewer frames than the signal rate. Plug a USB capture card directly into a USB 3.0 or faster port on the back of the motherboard, not through a hub, extension cable or front-panel port, and make sure the console’s output rate matches the selected capture format.");
        } else if (rateStatus == L"Frame generation stepped down") {
            action = tr("Not enough performance");
            hint = tr("The GPU cannot keep up with the current frame generation settings, so some frames use a lower setting or are skipped. Lower the multiplier or quality, or turn off some enhancements.");
        }
    }
    else if (s.applying && s.running) { status = tr("Adjusting"); level = QStringLiteral("warn"); }
    else if (active) status = tr("Sampling");
    else if (s.transport == engine::TransportState::Paused) status = tr("Paused");
    // P0-2: a step-down the user did not choose is named with its numbers. Applied after
    // the regular judgement, never over an error, recovery or settings change, and not for
    // refresh-alignment-only VFG auto-regulate when GPU is within budget.
    if (!fgStepText.isEmpty() && !s.fgStepDownAutoRegulate && active && !s.applying && !s.failed && !s.remoteRecovering) {
        status = uiText(L"Frame generation stepped down"); level = QStringLiteral("warn");
        action = tr("Not enough performance"); hint = fgStepText + tr(". ") + fgStepAdvice;
        secondaryFgWarning = false;
    }
    // E3 (2.2.3 plan): high-quality present scaling costs 0.1-1.2 ms per present
    // (field logs, 2026-11-22) and runs once per presented frame, so at 180 fps and
    // more it adds up while the GPU is nearly full. Only a hint; nothing is changed.
    if (action.isEmpty() && active && !s.applying && !s.failed && i.presentation.highQualityScaling &&
        f.presentSubmitFps >= 180.0 && gpuUtilizationKnown() && gpuUtilization() >= 90.0) {
        action = tr("GPU under load");
        hint = tr("%1 frames per second are presented and the GPU is at %2%. High-quality output scaling runs once for every presented frame; you can set Display → Display Output Scaling to \"Fast (Lower GPU)\".")
            .arg(qRound(f.presentSubmitFps)).arg(qRound(gpuUtilization()));
    }
    QStringList options;
    const auto chosen=settings();
    const auto content=engine::currentContentRate(chosen.content);
    if(content!=engine::ContentRate::Transport){
        const auto cadence=content==engine::ContentRate::Capture60To30?tr("60→30 (Adaptive Dedup)"):
            engine::isCaptureHalfRate(content)?QStringLiteral("60→30"):tr("Automatic removal");
        if(s.running&&rate.halfRate)options<<tr("%1 · currently about %2 fps").arg(cadence).arg(rate.contentFps,0,'f',0);
        else if(s.running&&rate.deduplicating)options<<tr("%1 · about %2 fps after deduplication").arg(cadence).arg(rate.contentFps,0,'f',0);
        else if(s.running&&!s.capture)options<<tr("%1 · deduplication inactive for this source").arg(cadence);
        else if(s.running)options<<tr("%1 · no intentional frame skips observed yet").arg(cadence);
        else options<<cadence;
    }
    if(i.presentation.display!=engine::DisplaySync::Tearing){
        const auto sync=i.presentation.display==engine::DisplaySync::Vsync?tr("VSync"):tr("Automatic display sync");
        options<<((refresh>0)?tr("%1 · display %2 Hz").arg(sync).arg(refresh,0,'f',1):sync);
    }
    // Variable refresh (NVIDIA G-SYNC / G-SYNC Compatible), Windows HDR and the
    // refresh rate: the presenting monitor while playing, otherwise the main
    // window's monitor. They come from the engine's DisplayStateService,
    // queried in the background on events only (startup, another monitor,
    // WM_DISPLAYCHANGE, the switch turned on, refresh the display status), never on a timer.
    // The driver and Windows settings are the user's; the variable refresh switch decides
    // how Veyra presents when it is possible.
    auto& displays=i.engine.displayStates();
    if(i.displayChanged){i.displayChanged=false;displays.invalidate("display-change");}
    HWND host=s.running&&i.videoWindow?i.videoWindow:owner;
    if(!host)if(auto* window=QGuiApplication::focusWindow())host=reinterpret_cast<HWND>(window->winId());
    // request() starts a query only when this monitor's state is stale or
    // missing (the presenter asks for the same monitor while playing).
    if(host)displays.request(host,i.displayRecheckPending?"manual":"ui");
    const auto display=host?displays.state(displays.monitorOf(host)):std::nullopt;
    const int vrrLevel=s.running?int(s.displayVrr):display?int(gfx::vrrLevel(display->vrr)):0;
    const int hdr=display&&display->color.hdr?int(*display->color.hdr):-1;
    const double refreshHz=display?display->refreshHz:0;
    QString recheckNotice;bool recheckFailed=false;
    if(i.displayRecheckPending){
        // Answered once the shown monitor has a state of the re-check's generation.
        if(display&&display->generation>=i.displayRecheckGeneration){
            i.displayRecheckPending=false;
            recheckNotice=tr("Display state refreshed: Windows HDR %1 · variable refresh %2")
                .arg(hdr>0?tr("On"):hdr==0?tr("Off"):tr("Unknown"),vrrSummaryText(int(gfx::vrrLevel(display->vrr))));
        }else if(std::chrono::steady_clock::now()-i.displayRecheckSince>std::chrono::seconds(5)){
            i.displayRecheckPending=false;recheckNotice=tr("Refreshing the display state did not finish; try again later");recheckFailed=true;
        }
    }
    const bool displayChecking=i.displayRecheckPending||displays.busy();
    if(i.presentation.variableRefresh){
        if(vrrLevel>=4)options<<tr("Variable refresh · active");
        else if(vrrLevel==3)options<<tr("Variable refresh · awaiting driver confirmation");
        else options<<tr("Variable refresh · unavailable on this display");
    }else if(s.running&&vrrLevel>=4)options<<tr("Display variable refresh active");
    if(i.presentation.outputRate!=engine::OutputRateMode::Off){
        if(s.running&&s.presentationEffective.outputRate==engine::OutputRateMode::Off)
            options<<tr("Output cap · currently inactive");
        else if(i.presentation.outputRate==engine::OutputRateMode::FollowDisplay)
            options<<tr("Output cap · follow display");
        else options<<tr("Output cap · %1 fps").arg(i.presentation.customFps,0,'f',1);
    }
    // On NVIDIA the low-latency choice owns the low queue.
    if(nvidiaLowLatencyAvailable()&&i.presentation.nvidiaLowLatency!=engine::NvidiaLowLatency::Off){
        if(s.running&&s.presentationEffective.nvidiaLowLatency==engine::NvidiaLowLatency::Off)options<<tr("NVIDIA Low Latency · currently inactive");
        else options<<tr("NVIDIA Low Latency · On");
    }
    else if(i.presentation.enabled)options<<(s.running&&!s.presentationEffective.enabled?tr("Low-latency queue · currently inactive"):tr("Low-latency queue"));
    if(!s.capture&&std::abs(s.playbackRate-1.0)>.001)options<<tr("Playback speed %1×").arg(s.playbackRate,0,'f',2);
    if(i.compareMode!=0)options<<tr("Image comparison · frame generation paused");
    // Ported from PushFPS: frame pacing repair and Live HUD Lock state.
    if(s.running&&!s.image&&s.applied.multiplier>1&&s.applied.pacingRepair){
        if(s.pacingFrames>0)options<<tr("Frame pacing repair · %1% re-timed").arg(qRound(100.0*double(s.pacingRepaired)/double(s.pacingFrames)));
        else options<<tr("Frame pacing repair · waiting for duplicate removal to measure the frame rate");
    }
    if(s.running&&!s.image&&(s.applied.multiplier>1||s.applied.hudAllEffects)&&s.applied.hudLock){
        if(s.hudLockState==1)options<<tr("Auto HUD lock");
        else if(s.hudLockState==2)options<<tr("Auto HUD lock · could not start");
        else if(s.hudLockState==3)options<<tr("Auto HUD lock · not available with this frame generation");
    }
    if (s.running && !s.image && (s.applied.multiplier > 1 || s.applied.hudAllEffects) && s.applied.dynamicHud) {
        if (s.dynamicHudState == 1) options << tr("Dynamic HUD protection");
        else if (s.dynamicHudState == 2) options << tr("Dynamic HUD protection · Unavailable");
        else if (s.dynamicHudState == 3) options << tr("Dynamic HUD protection · Unsupported by the current frame generation method");
    }
    if (s.running && !s.image && s.applied.multiplier > 1 && s.applied.fgAntiFlicker) {
        if (engine::presentSinkFrameGeneration(s.applied.frameGenerationBackend))
            options << tr("Frame Generation Anti-Flicker · Unsupported by current FG backend");
        else
            options << tr("Frame Generation Anti-Flicker");
    }
    QStringList detail;
    if (secondaryFgWarning) detail << tr("Frame generation reduced");
    if(s.transport==engine::TransportState::Playing&&!s.image&&i.presentation.fullscreen){
        const double fps=s.submissionFps.value_or(0);
        if(i.presentation.variableRefresh&&vrrLevel>=3&&fps>0&&s.displayVrrMinimumHz>0&&
                std::abs(fps-s.displayVrrMinimumHz)<=0.25)
            detail<<tr("Submitted FPS is near the variable refresh floor of %1 Hz. If fullscreen stutters, try VSync with variable refresh off.")
                        .arg(s.displayVrrMinimumHz,0,'f',2);
        if(s.displayCompositionMode==0){
            detail<<tr("Windows is compositing the fullscreen video. If it stutters, try another refresh rate supported by the monitor.");
            if(std::abs(refreshHz-120.0)<0.04)
                detail<<tr("If Windows offers 119.88 Hz, compare it with the current 120 Hz mode.");
        }
    }
    // Live output hint: also shown under the magnification control (fgDisplayHint).
    QString fgHint;
    if (s.running && !s.image && s.applied.multiplier > 1 && i.compareMode == 0 && s.displayFgSuggestion > 0 &&
        s.displayFgContentFps > 0 && s.displayFgRefreshHz > 0) {
        const double output = s.displayFgContentFps * s.applied.multiplier;
        fgHint = s.displayFgSuggestion == 1
            ? tr("Current frame rate %1 fps exceeds the %2 Hz refresh rate; turn frame generation off for lower latency")
                  .arg(output, 0, 'f', 0).arg(s.displayFgRefreshHz, 0, 'f', 0)
            : tr("Current frame rate %1 fps exceeds the %2 Hz refresh rate; lower it to %3X for lower latency")
                  .arg(output, 0, 'f', 0).arg(s.displayFgRefreshHz, 0, 'f', 0).arg(s.displayFgSuggestion);
    }
    if (!fgStepText.isEmpty()) fgHint = fgStepText;
    if (s.running && !s.image) {
        if (s.applied.multiplier > 1) {
            QString backend;
            switch (s.applied.frameGenerationBackend) {
            case engine::FrameGenerationBackend::Dlss: backend = tr("DLSS"); break;
            case engine::FrameGenerationBackend::XeSS: backend = tr("XeSS"); break;
            case engine::FrameGenerationBackend::Fsr: backend = tr("FSR 3.1"); break;
            case engine::FrameGenerationBackend::Fsr4: backend = tr("FSR 4 ML"); break;
            case engine::FrameGenerationBackend::Anr: backend = QStringLiteral("ANR FG"); break;
            case engine::FrameGenerationBackend::AmdFrc: backend = QStringLiteral("AMD FRC"); break;
            case engine::FrameGenerationBackend::Rife: backend = QStringLiteral("RIFE"); break;
            case engine::FrameGenerationBackend::AmdVfg: backend = tr("VFG (Performance Optimized)"); break;
            case engine::FrameGenerationBackend::Vfg: backend = s.vfgDmlActive ? tr("VFG (Performance Optimized)") : tr("VFG (Original)"); break;
            }
            detail << tr("Frame generation %1X · %2").arg(s.applied.multiplier)
                          .arg(backend);
            // Adaptive multiplier (from PushFPS): the multiplier the last pair used.
            if (s.applied.fgAdaptive && s.previewFgMultiplier > 1 && s.applied.multiplier > 2)
                detail << tr("Adaptive · now %1X").arg(s.previewFgMultiplier);
        }
        else detail << tr("No FG");
        if (s.applied.multiplier > 1 && impl_->compareMode != 0) detail << tr("Frame generation paused");
        // Live output hint (DisplayFgBudget.h): a suggestion only, the
        // multiplier stays the user's choice.
        else if (!fgHint.isEmpty()) detail << fgHint;
        if (!fgStepText.isEmpty() && fgHint != fgStepText) detail << fgStepText;
        // Why VFG cannot hold the requested multiplier. One VFG interpolation
        // costs about the same at any resolution, so what fits follows from its
        // measured cost, the rest of the chain and the source interval; the
        // display refresh caps what can be shown. A hint only: no setting changes.
        if (s.applied.multiplier > 1 && s.applied.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && i.compareMode == 0) {
            const double source = rate.contentFps;
            const auto perRun = f.gpuTiming[size_t(diagnostics::GpuStage::Fg1)].p95;
            const auto batch = f.gpuTiming[size_t(diagnostics::GpuStage::FgBatch)].p95;
            const auto whole = f.enhancementProcessing.p95;
            // A mixed tier runs its first model once per pair (the middle
            // subframe) and the second model for the others; Fg1 is then a
            // second-model subframe whenever the group has more than one.
            const bool mixed = engine::vfgMixedQuality(s.applied.vfgQuality) && s.applied.multiplier > 2;
            const auto middleStage = diagnostics::GpuStage(unsigned(diagnostics::GpuStage::Fg1) + engine::vfgPrimarySubframe(s.applied.multiplier) - 1);
            const auto middle = mixed ? f.gpuTiming[size_t(middleStage)].p95 : perRun;
            if (s.fgBudgetLimited && (!rate.policyLimited()||i.history.overloaded) && source > 1 && perRun && *perRun > 0 && middle && *middle > 0 && batch && whole) {
                const double base = std::max(0.0, *whole - *batch), budget = 1000.0 / source - base;
                // generated = 1 middle + k others; fits = generated + the real frame.
                const int generated = budget < *middle ? 0 : 1 + int(std::floor((budget - *middle) / *perRun));
                const int fits = std::clamp(1 + generated, 1, int(s.applied.multiplier));
                if (fits < int(s.applied.multiplier)) {
                    if (mixed) detail << tr("VFG takes about %1 ms for the middle frame and %2 ms for each other frame; about %3X holds at the current load").arg(*middle, 0, 'f', 1).arg(*perRun, 0, 'f', 1).arg(fits);
                    else detail << tr("VFG takes about %1 ms per frame; about %2X holds at the current load").arg(*perRun, 0, 'f', 1).arg(fits);
                }
            }
            if (fgHint.isEmpty() && refresh > 1 && source > 1 && source * s.applied.multiplier > refresh * 1.02)
                detail << tr("A %1 Hz display shows at most about %2X").arg(refresh, 0, 'f', 0).arg(std::max(1, int(refresh / source)));
        }
        if (s.nominalSourceFps > 0.01) detail << tr("Source %1 fps").arg(s.nominalSourceFps, 0, 'f', 2);
        if(active&&f.rateWindowReady&&rate.targetFps>0)detail<<tr("Effective target %1 fps").arg(rate.targetFps,0,'f',1);
        const auto autoState=nrAutoStatus();if(!autoState.isEmpty())detail<<autoState;
    }
    double ratio = -1.0;
    if (active && f.rateWindowReady && rate.targetFps>0)ratio=rate.actualFps/rate.targetFps;
    const bool ratioChanged = std::abs(ratio - i.rateRatio) > 0.005;
    i.rateRatio = ratio;
    // Frame-time line: real per-tick present pace (delta lastPresent100ns / delta presented,
    // plus active stall detection) combined with real panel-displayed FPS when available,
    // instead of a synthetic flat 1000 / 1s-average submitFps line (L4-3.1). 48 samples = 12 s.
    {
        auto& trackers = frameTimeTrackers();
        if (trackers.size() > 16 && !trackers.contains(this)) trackers.clear();
        if (!s.running) {
            trackers.erase(this);
            if (!i.frameTimes.empty()) i.frameTimes.clear();
        } else if (!active || s.applying) {
            if (auto it = trackers.find(this); it != trackers.end()) it->second.valid = false;
        } else {
            auto& tracker = trackers[this];
            const bool xess = s.applied.multiplier > 1
                && s.applied.frameGenerationBackend == engine::FrameGenerationBackend::XeSS
                && f.xessSdkSubmitFps > 0.0;
            const uint64_t presented = xess ? f.counters.xessSdkPresented
                : (f.counters.realPresented + f.counters.generatedPresented);
            const int64_t presentTime = f.lastPresent100ns;
            const auto wallNow = std::chrono::steady_clock::now();
            double tickIntervalMs = 0.0;
            if (tracker.valid && tracker.sessionId == s.sessionId && tracker.revision == s.applied.revision
                && presented >= tracker.lastPresented) {
                if (presented > tracker.lastPresented && presentTime > tracker.lastPresent100ns) {
                    tickIntervalMs = double(presentTime - tracker.lastPresent100ns)
                        / (10000.0 * double(presented - tracker.lastPresented));
                    tracker.lastProgressWall = wallNow;
                } else if (presented > tracker.lastPresented) {
                    const double wallMs = std::chrono::duration<double, std::milli>(wallNow - tracker.lastProgressWall).count();
                    if (wallMs > 1.0) tickIntervalMs = wallMs / double(presented - tracker.lastPresented);
                    tracker.lastProgressWall = wallNow;
                } else if (tracker.lastPresented > 0) {
                    const double stallMs = std::chrono::duration<double, std::milli>(wallNow - tracker.lastProgressWall).count();
                    if (stallMs >= 100.0) tickIntervalMs = std::min(stallMs, 5000.0);
                }
            } else {
                tracker.lastProgressWall = wallNow;
            }
            tracker.sessionId = s.sessionId;
            tracker.revision = s.applied.revision;
            tracker.lastPresented = presented;
            tracker.lastPresent100ns = presentTime;
            tracker.valid = true;

            const double displayIntervalMs = (s.metrics.displayFps && std::isfinite(*s.metrics.displayFps) && *s.metrics.displayFps > 0.5)
                ? (1000.0 / *s.metrics.displayFps) : 0.0;
            double sampleMs = 0.0;
            if (tickIntervalMs > 0.0 && displayIntervalMs > 0.0) sampleMs = std::max(tickIntervalMs, displayIntervalMs);
            else if (displayIntervalMs > 0.0) sampleMs = displayIntervalMs;
            else if (tickIntervalMs > 0.0) sampleMs = tickIntervalMs;
            else if (submitFpsKnown() && submitFps() > 0.5) sampleMs = 1000.0 / submitFps();

            if (sampleMs > 0.0 && std::isfinite(sampleMs)) {
                i.frameTimes.push_back(std::clamp(sampleMs, 0.5, 5000.0));
                while (i.frameTimes.size() > 48) i.frameTimes.pop_front();
            }
        }
    }
    const QString text = detail.join(QStringLiteral(" · "));
    const double gpu = i.gpuUtil.load();
    const double target=active&&f.rateWindowReady&&rate.targetFps>0?rate.targetFps:-1;
    const bool changed = ratioChanged || active || status != i.runStatus || level != i.runLevel || text != i.runDetail ||
                         action != i.runAction || hint != i.runHint ||
                         options!=i.runOptions || std::abs(target-i.effectiveOutputFps)>.05 || std::abs(gpu - i.gpuPublished) > 0.05 ||
                         fgHint != i.fgDisplayHint || fgEffBadge != i.fgEffectiveBadge || fgEffDetail != i.fgEffectiveDetail ||
                         vrrLevel != i.vrrState || displayChecking != i.displayChecking ||
                         hdr != i.displayHdr || std::abs(refreshHz - i.displayRefreshHz) > .01;
    i.runStatus = status; i.runLevel = level; i.runDetail = text; i.gpuPublished = gpu;
    i.runAction = action; i.runHint = hint;
    i.runOptions=options;i.effectiveOutputFps=target;i.fgDisplayHint=fgHint;
    i.fgEffectiveBadge=fgEffBadge;i.fgEffectiveDetail=fgEffDetail;
    i.vrrState=vrrLevel;i.displayChecking=displayChecking;
    i.displayHdr=hdr;i.displayRefreshHz=refreshHz;
    if (changed) emit perfChanged();
    if (!recheckNotice.isEmpty()) emit notice(recheckNotice, recheckFailed);
    syncAutoWindowsHdr();
}

void QmlPlayerBridge::syncAutoWindowsHdr(bool immediate) {
    auto& i = *impl_;
    const auto now = std::chrono::steady_clock::now();
    constexpr auto kDebounce = std::chrono::milliseconds(1000);
    constexpr auto kCooldown = std::chrono::milliseconds(2500);

    const bool enabled = i.prefBool("autoWindowsHdr", false);
    const auto& s = i.snapshot;
    const auto curSettings = settings();

    // Keep last known HDR-signal state during transient opening/rebuild windows
    // so display mode reconfiguration never triggers an on/off oscillation loop.
    const bool opening = i.openingSource || s.transport == engine::TransportState::Opening;
    if (!s.running) {
        i.autoHdrLastSignal = false;
    } else if (!opening) {
        i.autoHdrLastSignal = s.sourceHdr || curSettings.videoHdr.enabled;
    }

    const bool want = enabled && i.presentation.fullscreen && s.running &&
                      !curSettings.forceSdrPreview && i.autoHdrLastSignal;

    auto restoreManaged = [&](const char* reason) {
        if (!i.autoHdrManaged) return;
        const HMONITOR mon = i.autoHdrMonitor;
        const bool shouldDisable = i.autoHdrSavedState.has_value() && !*i.autoHdrSavedState;
        i.autoHdrManaged = false;
        i.autoHdrMonitor = nullptr;
        i.autoHdrSavedState.reset();
        i.autoHdrPendingWant.reset();
        if (shouldDisable && mon && gfx::PresentSink::setMonitorHdrEnabled(mon, false)) {
            i.autoHdrCooldownUntil = now + kCooldown;
            i.engine.displayStates().invalidate(reason);
            veyra::log::info("display-color", std::format("auto-windows-hdr disabled ({})", reason));
        }
    };

    if (!enabled) {
        restoreManaged("auto-windows-hdr-off");
        return;
    }

    if (want == i.autoHdrManaged) {
        i.autoHdrPendingWant.reset();
        return;
    }

    if (!immediate) {
        if (!i.autoHdrPendingWant || *i.autoHdrPendingWant != want) {
            i.autoHdrPendingWant = want;
            i.autoHdrPendingSince = now;
            return;
        }
        if (now - i.autoHdrPendingSince < kDebounce || now < i.autoHdrCooldownUntil) return;
    }
    i.autoHdrPendingWant.reset();

    if (want) {
        HWND wnd = i.videoWindow ? GetAncestor(i.videoWindow, GA_ROOT) : nullptr;
        if (!wnd && i.videoWindow) wnd = i.videoWindow;
        if (!wnd) if (auto* focus = QGuiApplication::focusWindow()) wnd = reinterpret_cast<HWND>(focus->winId());
        if (!wnd) { for (auto* w : QGuiApplication::topLevelWindows()) { if (w && w->isVisible()) { wnd = reinterpret_cast<HWND>(w->winId()); break; } } }
        const HMONITOR mon = wnd ? MonitorFromWindow(wnd, MONITOR_DEFAULTTONEAREST) : nullptr;
        const auto current = gfx::PresentSink::queryMonitorHdrEnabled(mon);
        if (!current) return;
        if (*current) {
            // User already had Windows HDR on: leave it untouched on exit.
            i.autoHdrManaged = false;
            i.autoHdrSavedState.reset();
            i.autoHdrMonitor = nullptr;
            return;
        }
        if (gfx::PresentSink::setMonitorHdrEnabled(mon, true)) {
            i.autoHdrManaged = true;
            i.autoHdrMonitor = mon;
            i.autoHdrSavedState = false;
            i.autoHdrCooldownUntil = now + kCooldown;
            i.engine.displayStates().invalidate("auto-windows-hdr-on");
            veyra::log::info("display-color", "auto-windows-hdr enabled on fullscreen HDR");
        }
    } else {
        restoreManaged("auto-windows-hdr-restore");
    }
}


void QmlPlayerBridge::showFormatBadge(const engine::PlayerSnapshot& s) {
    if (!impl_->videoWindow) return;
    impl_->formatBadgeSession = s.sessionId;
    impl_->formatBadgeLabel = s.sourceHdrLabel;
    if (!impl_->formatBadge) {
        impl_->formatBadge = std::make_unique<media::FormatBadgeWindow>();
        if (!impl_->formatBadge->create(impl_->videoWindow)) {
            impl_->formatBadge.reset();
            return;
        }
    }
    const QString title = uiText(s.sourceHdrLabel);
    QStringList detailParts;
    const QString rate = sourceRateText();
    if (!rate.isEmpty()) detailParts << rate;
    QString summary = sourceSummary();
    if (!summary.isEmpty()) detailParts << summary.replace(QLatin1Char('x'), QString::fromUtf8("×"));
    const QString detail = detailParts.join(QString::fromUtf8(" · "));
    impl_->formatBadge->show(impl_->videoWindow, title.toStdWString(), detail.toStdWString());
    veyra::log::info("format-badge", std::format("shown title={} detail={} session={}",
        title.toStdString(), detail.toStdString(), s.sessionId));
    const auto serial = ++impl_->formatBadgeSerial;
    QTimer::singleShot(3200, this, [this, serial]() {
        if (impl_->formatBadge && serial == impl_->formatBadgeSerial) impl_->formatBadge->hide();
    });
}

} // namespace veyra::ui
