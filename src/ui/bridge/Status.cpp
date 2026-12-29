// QML bridge: Status responsibilities.
#include "veyra/media/FormatBadgeWindow.h"
#include "veyra/ui/RecordingFullscreenPolicy.h"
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

QVariantMap QmlPlayerBridge::inputSignal() const {
    const auto& s = impl_->snapshot;
    if (!s.running) return {};
    auto codec = [](const std::string& name) {
        if (name == "h264") return QStringLiteral("H.264");
        if (name == "mpeg2video") return QStringLiteral("MPEG-2");
        if (name == "rawvideo") return QStringLiteral("RAW");
        if (name.starts_with("pcm_")) return QStringLiteral("PCM");
        return QString::fromStdString(name).toUpper();
    };
    auto rate = [](uint64_t bps) {
        if (!bps) return QString{};
        if (bps >= 1000000) return QString::number(bps / 1000000., 'f', 2) + QStringLiteral(" Mb/s");
        return QString::number(bps / 1000., 'f', bps % 1000 ? 1 : 0) + QStringLiteral(" kb/s");
    };
    auto audioLabel = [](QString name, unsigned channels, bool lfe) {
        if (channels) name += QStringLiteral(" %1.%2").arg(channels - lfe).arg(int(lfe));
        return name;
    };
    QString audio;
    for (const auto& track : s.audioTracks) {
        if (track.streamIndex != s.selectedAudioTrack) continue;
        audio = audioLabel(codec(track.codec), track.channels, track.hasLfe);
        break;
    }
    const auto& input = s.captureAudio;
    if (s.captureCardInput && input.inputChannels) {
        audio = audioLabel(input.inputBitstream.empty() ? QStringLiteral("PCM") : QString::fromStdWString(input.inputBitstream),
                           input.inputChannels, (input.inputChannelMask & SPEAKER_LOW_FREQUENCY) != 0);
    }
    const auto total = s.inputVideoBps && (audio.isEmpty() || s.inputAudioBps)
        ? s.inputVideoBps + s.inputAudioBps : 0;
    return {{QStringLiteral("videoCodec"), codec(s.sourceVideoCodec)},
            {QStringLiteral("deinterlaced"), s.sourceDeinterlaced},
            {QStringLiteral("audioFormat"), audio},
            {QStringLiteral("videoBps"), qulonglong(s.inputVideoBps)},
            {QStringLiteral("audioBps"), qulonglong(s.inputAudioBps)},
            {QStringLiteral("totalBps"), qulonglong(total)},
            {QStringLiteral("videoRate"), rate(s.inputVideoBps)},
            {QStringLiteral("audioRate"), rate(s.inputAudioBps)},
            {QStringLiteral("totalRate"), rate(total)}};
}

QString QmlPlayerBridge::previewSummary() const {
    const auto& s = impl_->snapshot;
    const auto size = s.metrics.resolution.output;
    RECT client{};
    if (!s.running || !size.valid() || !impl_->videoWindow || !GetClientRect(impl_->videoWindow, &client) ||
        client.right < 1 || client.bottom < 1) return {};
    // Visible picture in physical pixels, excluding letterbox bars and cropped edges.
    const auto view = impl_->engine.previewView();
    const auto [w,h] = view.renderedSize(float(client.right), float(client.bottom), float(size.width), float(size.height));
    return QStringLiteral("%1x%2").arg(std::min(int(client.right), qRound(w))).arg(std::min(int(client.bottom), qRound(h)));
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
        notes << tr("运行中的超分：%1").arg(QString::fromStdString(s.fsrSrProviderVersion));
    if(s.applied.sr&&(!engine::videoSrAvailableForSource(s.applied.videoSrQuality,s.image,s.capture)||
        (s.applied.dualSrEnabled&&!engine::videoSrAvailableForSource(s.applied.dualSrQuality,s.image,s.capture))))
        notes << tr("Intel XeSS 超分当前仅用于视频播放");
    if (plan.srPrescaleIneffective) notes << tr("第二次超分未执行：再次降低后的尺寸须小于基础超分结果及第二次目标。");
    if (plan.srOutputIneffective) notes << tr("超分后缩回未生效：超分须先放大画面，且缩回尺寸要小于超分结果。");
    if (s.applied.sr && engine::deblurVideoSr(s.applied.videoSrQuality) && !plan.srApplied && s.srActive)
        notes << tr("1:1 AI 去模糊运行中（同分辨率清晰度修复）");
    // Only show generic size hints when the dedicated 4K unscaled banner is not active.
    if (!srUnscaled4kNotice()) {
        // Smart SR runs them on the render it restores, so they are not idle then.
        if (s.applied.sr && engine::vfxVideoSr(s.applied.videoSrQuality) && !plan.srApplied && !s.smartSrActive)
            notes << tr("高码率和强锐化只做放大：片源已达到目标尺寸，所以没有运行；同分辨率修复请切换 1:1 AI 去模糊。");
        if (s.applied.sr && engine::spatialVideoSr(s.applied.videoSrQuality) && !plan.srApplied)
            notes << tr("片源已达到目标尺寸。调高目标尺寸可启用此算法。");
    }
    return notes.join(QStringLiteral("；"));
}

// Smart SR as the running graph has it: blocked by a stage ahead of SR, still
// measuring, the render extent SR enlarges, or a source its sender did not upscale.
bool QmlPlayerBridge::smartSrRunning() const { return impl_->snapshot.running && impl_->snapshot.smartSrActive; }
QString QmlPlayerBridge::smartSrStatus() const {
    const auto& s = impl_->snapshot;
    if (s.running && s.smartSrBlocked)
        return tr("超分前有 NR、降噪、抗锯齿或美颜，智能超分未运行；请关闭，或移到超分之后。");
    if (!s.running) return {};
    if (!s.smartSrActive) {
        // Switched on, but the graph cannot run it.
        const auto& a = s.applied;
        const auto& plan = s.metrics.resolution;
        if (!a.sr || !a.smartSr || a.dualSrEnabled || a.srOutput != pipeline::SrOutput::Target || !engine::smartSrVideoSr(a.videoSrQuality) ||
            s.image || s.applying || !plan.output.valid() || plan.settingsRevision != a.revision) return {};
        if (!smartSrRunsWith(a.videoSrQuality)) return tr("高码率和强锐化的智能超分需要 RTX Video SDK 1.8.3.0（与 1:1 AI 去模糊相同）");
        return s.sourceHdr ? tr("智能超分不支持当前片源：仅限 SDR，以及以 HDR 输出的 HDR10。") : QString();
    }
    using File = pipeline::SmartSrFileState;
    if (s.smartSrWidth && s.smartSrHeight) {
        if (s.smartSrOrigin == pipeline::SmartSrOrigin::Manual)
            return (s.smartSrTwice ? tr("按指定的 %1p 还原到 %2x%3，再分两次超分") : tr("按指定的 %1p 还原到 %2x%3 后超分")).arg(s.smartSrFileHeight).arg(s.smartSrWidth).arg(s.smartSrHeight);
        if (s.smartSrOrigin == pipeline::SmartSrOrigin::Estimated)
            return (s.smartSrTwice ? tr("估计是从约 %1p 放大来的，还原到 %2x%3，再分两次超分") : tr("估计是从约 %1p 放大来的，还原到 %2x%3 后超分")).arg(s.smartSrFileHeight).arg(s.smartSrWidth).arg(s.smartSrHeight);
        return tr("检测到渲染分辨率 %1x%2，按此还原后超分").arg(s.smartSrWidth).arg(s.smartSrHeight);
    }
    if (s.smartSrFileState == File::Off) return {};
    if (s.smartSrFileState == File::Refused)
        return tr("指定的 %1p 不适用：须明显低于片源的分辨率。").arg(s.applied.smartSrFile);
    if (s.smartSrFileState == File::Measuring) return tr("正在估计放大前的分辨率…");
    if (s.smartSrFileState != File::Native && !s.smartSrSettled) return tr("正在检测渲染分辨率…");
    if (s.smartSrAboveLimit) return tr("渲染分辨率 %1p 超过上限，按原画面处理").arg(s.smartSrAboveLimit);
    if (s.smartSrFileState == File::Native) return tr("看不出是放大来的，按原画面处理；偏糊时可以手动指定。");
    if (s.smartSrFileState == File::Small) return tr("画面太小，无法自动估计；可以手动指定放大前的分辨率。");
    return tr("没有检测到可还原的渲染分辨率，按原画面处理");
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
    case engine::OpticalFlowBackend::Nvidia: return tr("NVIDIA 光流");
    case engine::OpticalFlowBackend::AmdFidelityFx:
        return a.amdFlowHalfResolution ? tr("AMD 光流 · 性能档") : tr("AMD 光流");
    case engine::OpticalFlowBackend::GpuDis: return tr("GPU DIS 光流");
    }
    return tr("GPU 光流");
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
        emit notice(tr("引擎未接受光流配置，原设置保留"),true);return false;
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
        {"输入", Stage::Color, "#A8A8B8"},
        {"视频降噪", Stage::VideoDenoise, "#62CDB7"},
        {"抗锯齿", Stage::AaNode0, "#7FD4FF"},
        {"抗锯齿 2", Stage::AaNode1, "#A9E2FF"},
        {"人脸识别", Stage::BeautyDetect, "#FFB3D1"},
        {"美颜", Stage::BeautyNode0, "#FF8FBF"},
        {"美颜 2", Stage::BeautyNode1, "#FF9DC7"},
        {"美颜 3", Stage::BeautyNode2, "#FFABCF"},
        {"美颜 4", Stage::BeautyNode3, "#FFB9D7"},
        {"美颜 5", Stage::BeautyNode4, "#FFC7DF"},
        {"美颜 6", Stage::BeautyNode5, "#FFD5E7"},
        {"超分", Stage::Sr, "#6EA8FF"},
        {"光流", Stage::Flow, "#9A85FF"},
        {"NR采样", Stage::Nr, "#FF8A3D"},
        {"残差", Stage::Residual, "#E7B868"},
        {"FG", Stage::FgBatch, "#3DDC84"},
        {"HDR", Stage::VideoHdr, "#E58BD9"},
        {"呈现", Stage::Blit, "#58CAD4"},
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
    static const char* const layerLabels[] = {"NR 第1层", "NR 第2层", "NR 第3层", "NR 第4层"};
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
                const auto label = layer.residualStack ? tr("NR 残差层 %1").arg(layer.ordinal)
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
    QVariantList out{row(tr("解码"),Stage::Decode),row(tr("提交"),Stage::Submit),
        row(tr("命令槽等待"),Stage::SlotWait),row(tr("GPU 就绪等待"),Stage::ReadyWait),
        row(tr("调度等待"),Stage::DeadlineWait),row(tr("呈现"),Stage::Present)};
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
    QString status = tr("待机"), level = QStringLiteral("idle");
    QString action, hint;
    bool secondaryFgWarning = false;
    // Explain a sustained scheduling downgrade and show what reached Present.
    QString fgStepText, fgStepAdvice, fgEffBadge, fgEffDetail;
    if (active && !s.applying && !s.failed && !s.remoteRecovering &&
        s.fgStepDownActive && s.applied.multiplier > 1 && i.compareMode == 0) {
        static const char* const vfgNames[] = {"低", "中", "高", "高+中", "高+低", "中+低"};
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
        const QString what = s.fgStepDownEffective <= 1 ? tr("补帧已暂时跳过")
            : tr("调度采用 %1").arg(tr("%1 · %2X").arg(plannedTier).arg(s.fgStepDownEffective));
        fgEffBadge = uiText(L"补帧调度降档");
        if (const auto& group = f.fgPresented) {
            if (const auto multiplier = group->completeMultiplier()) {
                const QString submittedTier = group->vfgQuality >= 0 ? vfgTierName(group->vfgQuality) : tier;
                fgEffBadge = tr("最近一组送显 %1").arg(tr("%1 · %2X").arg(submittedTier).arg(*multiplier));
            } else if (group->submitted > 0) {
                fgEffBadge = tr("最近一组送显 %1/%2 张生成帧").arg(group->submitted).arg(group->planned);
            } else {
                fgEffBadge = tr("最近一组未送显生成帧");
            }
        }
        // Two decimals when one would print the same number for cost and budget.
        const int digits = QString::number(s.fgStepDownFullMs, 'f', 1) == QString::number(s.fgStepDownBudgetMs, 'f', 1) ? 2 : 1;
        if (s.fgStepDownAutoRegulate) {
            fgStepText = tr("%1 %2X 已触发 VFG 自动调控，%3").arg(tier).arg(requested).arg(what);
        } else {
            fgStepText = s.fgStepDownFullMs > 0 && s.fgStepDownBudgetMs > 0 && s.fgStepDownFullMs > s.fgStepDownBudgetMs
                ? tr("%1 %2X 每对约 %3 ms，超出 %4 ms 预算，%5").arg(tier).arg(requested)
                      .arg(s.fgStepDownFullMs, 0, 'f', digits).arg(s.fgStepDownBudgetMs, 0, 'f', digits).arg(what)
                : tr("%1 %2X 超出显卡预算，%3").arg(tier).arg(requested).arg(what);
        }
        fgStepAdvice = s.applied.fgBorderGuard
            ? tr("想稳定跑满可改用中档或 2X，或降低 NR/超分；画面边缘修补在 4K 下每张生成帧约多 0.5 ms，也可以关掉。")
            : tr("想稳定跑满可改用中档或 2X，或降低 NR/超分。");
        fgEffDetail = fgStepText + tr("。") + fgStepAdvice;
    }
    if (s.failed) { status = tr("错误"); level = QStringLiteral("err"); }
    else if (s.remoteRecovering) { status = tr("恢复中"); level = QStringLiteral("warn"); }
    // Paused to buffer a network source (#48): no pictures are due, so the output rate is not judged.
    else if (s.running && s.network.active && (s.network.holding() || s.network.state == media::NetworkStats::State::Reconnecting)) {
        status = tr("缓冲中"); level = QStringLiteral("warn");
    }
    else if (active && !s.applying && f.rateWindowReady) {
        // Judged on the engine's own words, shown in the interface language.
        const std::wstring rateStatus = i.history.rateStatus(s);
        status = uiText(rateStatus);
        level = rateStatus == L"正常" ? QStringLiteral("ok") : QStringLiteral("warn");
        secondaryFgWarning = rateStatus != L"补帧调度降档" && i.history.fgScheduleLimited(s);
        if (rateStatus == L"输入帧率不足" && sourceKind() == QLatin1String("capture")) {
            action = tr("请检查采集卡接口");
            hint = tr("采集卡送来的帧率低于信号帧率。USB 采集卡请直接插在主板背部的 USB 3.0 及以上接口，不要经过扩展坞、延长线或前置接口。同时确认主机输出帧率与所选采集格式一致。");
        } else if (rateStatus == L"补帧调度降档") {
            action = tr("性能不足");
            hint = tr("显卡跟不上当前补帧设置，部分帧已改用更低档位或跳过。可降低补帧倍率或档位，或关闭部分增强。");
        }
    }
    else if (s.applying && s.running) { status = tr("调整中"); level = QStringLiteral("warn"); }
    else if (active) status = tr("采样中");
    else if (s.transport == engine::TransportState::Paused) status = tr("已暂停");
    // P0-2: a step-down the user did not choose is named with its numbers. Applied after
    // the regular judgement, never over an error, recovery or settings change, and not for
    // refresh-alignment-only VFG auto-regulate when GPU is within budget.
    if (!fgStepText.isEmpty() && !s.fgStepDownAutoRegulate && active && !s.applying && !s.failed && !s.remoteRecovering) {
        status = uiText(L"补帧调度降档"); level = QStringLiteral("warn");
        action = tr("性能不足"); hint = fgStepText + tr("。") + fgStepAdvice;
        secondaryFgWarning = false;
    }
    // E3 (2.2.3 plan): high-quality present scaling costs 0.1-1.2 ms per present
    // (field logs, 2026-11-22) and runs once per presented frame, so at 180 fps and
    // more it adds up while the GPU is nearly full. Only a hint; nothing is changed.
    if (action.isEmpty() && active && !s.applying && !s.failed && i.presentation.highQualityScaling &&
        f.presentSubmitFps >= 180.0 && gpuUtilizationKnown() && gpuUtilization() >= 90.0) {
        action = tr("显卡吃紧");
        hint = tr("当前每秒送显 %1 帧、显卡占用 %2%。高质量送显缩放每送显一帧都要算一次，可在 显示 → 送显画面缩放 改为「省性能」。")
            .arg(qRound(f.presentSubmitFps)).arg(qRound(gpuUtilization()));
    }
    QStringList options;
    const auto chosen=settings();
    const auto content=engine::currentContentRate(chosen.content);
    if(content!=engine::ContentRate::Transport){
        const auto cadence=content==engine::ContentRate::Capture60To30?tr("60→30（兼容自动去重）"):
            engine::isCaptureHalfRate(content)?QStringLiteral("60→30"):tr("自动去除");
        if(s.running&&rate.halfRate)options<<tr("%1 · 当前约 %2 fps").arg(cadence).arg(rate.contentFps,0,'f',0);
        else if(s.running&&rate.deduplicating)options<<tr("%1 · 去重后约 %2 fps").arg(cadence).arg(rate.contentFps,0,'f',0);
        else if(s.running&&!s.capture)options<<tr("%1 · 当前来源未去重").arg(cadence);
        else if(s.running)options<<tr("%1 · 尚未观察到去重").arg(cadence);
        else options<<cadence;
    }
    if(i.presentation.display!=engine::DisplaySync::Tearing){
        const auto sync=i.presentation.display==engine::DisplaySync::Vsync?tr("垂直同步"):tr("自动显示同步");
        options<<((refresh>0)?tr("%1 · 屏幕 %2 Hz").arg(sync).arg(refresh,0,'f',1):sync);
    }
    // Variable refresh (NVIDIA G-SYNC / G-SYNC Compatible), Windows HDR and the
    // refresh rate: the presenting monitor while playing, otherwise the main
    // window's monitor. They come from the engine's DisplayStateService,
    // queried in the background on events only (startup, another monitor,
    // WM_DISPLAYCHANGE, the switch turned on, 刷新显示器状态), never on a timer.
    // The driver and Windows settings are the user's; the 可变刷新 switch decides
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
            recheckNotice=tr("已刷新显示器状态：系统 HDR %1 · 可变刷新 %2")
                .arg(hdr>0?tr("开"):hdr==0?tr("关"):tr("未知"),vrrSummaryText(int(gfx::vrrLevel(display->vrr))));
        }else if(std::chrono::steady_clock::now()-i.displayRecheckSince>std::chrono::seconds(5)){
            i.displayRecheckPending=false;recheckNotice=tr("刷新显示器状态没有完成，请稍后再试");recheckFailed=true;
        }
    }
    const bool displayChecking=i.displayRecheckPending||displays.busy();
    if(i.presentation.variableRefresh){
        if(vrrLevel>=4)options<<tr("可变刷新 · 生效中");
        else if(vrrLevel==3)options<<tr("可变刷新 · 等待驱动确认");
        else options<<tr("可变刷新 · 当前屏幕不可用");
    }else if(s.running&&vrrLevel>=4)options<<tr("屏幕可变刷新生效中");
    if(i.presentation.outputRate!=engine::OutputRateMode::Off){
        if(s.running&&s.presentationEffective.outputRate==engine::OutputRateMode::Off)
            options<<tr("输出限帧 · 当前未生效");
        else if(i.presentation.outputRate==engine::OutputRateMode::FollowDisplay)
            options<<tr("输出限帧 · 跟随屏幕");
        else options<<tr("输出限帧 · %1 fps").arg(i.presentation.customFps,0,'f',1);
    }
    // On NVIDIA the low-latency choice owns the low queue.
    if(nvidiaLowLatencyAvailable()&&i.presentation.nvidiaLowLatency!=engine::NvidiaLowLatency::Off){
        if(s.running&&s.presentationEffective.nvidiaLowLatency==engine::NvidiaLowLatency::Off)options<<tr("英伟达低延迟 · 当前未生效");
        else options<<tr("英伟达低延迟 · 开");
    }
    else if(i.presentation.enabled)options<<(s.running&&!s.presentationEffective.enabled?tr("低延迟队列 · 当前未生效"):tr("低延迟队列"));
    if(!s.capture&&std::abs(s.playbackRate-1.0)>.001)options<<tr("播放速度 %1×").arg(s.playbackRate,0,'f',2);
    if(i.compareMode!=0)options<<tr("画面对比 · 补帧暂停");
    // Ported from PushFPS: frame pacing repair and Live HUD Lock state.
    if(s.running&&!s.image&&s.applied.multiplier>1&&s.applied.pacingRepair){
        if(s.pacingFrames>0)options<<tr("帧节奏修复 · 已重排 %1%").arg(qRound(100.0*double(s.pacingRepaired)/double(s.pacingFrames)));
        else options<<tr("帧节奏修复 · 等待去重测出帧率");
    }
    if(s.running&&!s.image&&(s.applied.multiplier>1||s.applied.hudAllEffects)&&s.applied.hudLock){
        if(s.hudLockState==1)options<<tr("GTA6 HUD 自动锁定");
        else if(s.hudLockState==2)options<<tr("GTA6 HUD 自动锁定 · 无法启用");
        else if(s.hudLockState==3)options<<tr("GTA6 HUD 自动锁定 · 当前补帧方式不支持");
    }
    if (s.running && !s.image && (s.applied.multiplier > 1 || s.applied.hudAllEffects) && s.applied.dynamicHud) {
        if (s.dynamicHudState == 1) options << tr("GTA6 动态 HUD 保护");
        else if (s.dynamicHudState == 2) options << tr("GTA6 动态 HUD 保护 · 无法启用");
        else if (s.dynamicHudState == 3) options << tr("GTA6 动态 HUD 保护 · 当前补帧方式不支持");
    }
    if (s.running && !s.image && s.applied.multiplier > 1 && s.applied.fgAntiFlicker) {
        if (engine::presentSinkFrameGeneration(s.applied.frameGenerationBackend))
            options << tr("补帧防闪烁 · 当前补帧方式不支持");
        else
            options << tr("补帧防闪烁");
    }
    QStringList detail;
    if (secondaryFgWarning) detail << tr("补帧降档");
    if(s.transport==engine::TransportState::Playing&&!s.image&&i.presentation.fullscreen){
        const double fps=s.submissionFps.value_or(0);
        if(i.presentation.variableRefresh&&vrrLevel>=3&&fps>0&&s.displayVrrMinimumHz>0&&
                std::abs(fps-s.displayVrrMinimumHz)<=0.25)
            detail<<tr("提交帧率接近可变刷新下限 %1 Hz。若全屏卡顿，可试用垂直同步并关闭可变刷新。")
                        .arg(s.displayVrrMinimumHz,0,'f',2);
        if(s.displayCompositionMode==0){
            detail<<tr("全屏画面仍由 Windows 合成。若出现卡顿，可试用显示器支持的其他刷新率。");
            if(std::abs(refreshHz-120.0)<0.04)
                detail<<tr("若系统提供 119.88 Hz，可与当前 120 Hz 对照测试。");
        }
    }
    // Live output hint: also shown under the 倍率 control (fgDisplayHint).
    QString fgHint;
    if (s.running && !s.image && s.applied.multiplier > 1 && i.compareMode == 0 && s.displayFgSuggestion > 0 &&
        s.displayFgContentFps > 0 && s.displayFgRefreshHz > 0) {
        const double output = s.displayFgContentFps * s.applied.multiplier;
        fgHint = s.displayFgSuggestion == 1
            ? tr("当前帧率 %1 fps 超出屏幕刷新率 %2 Hz，建议关闭补帧来获得更好的延迟体验")
                  .arg(output, 0, 'f', 0).arg(s.displayFgRefreshHz, 0, 'f', 0)
            : tr("当前帧率 %1 fps 超出屏幕刷新率 %2 Hz，建议降至 %3X 来获得更好的延迟体验")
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
            case engine::FrameGenerationBackend::AmdVfg: backend = tr("VFG（性能优化版）"); break;
            case engine::FrameGenerationBackend::Vfg: backend = s.vfgDmlActive ? tr("VFG（性能优化版）") : tr("VFG（原版）"); break;
            }
            detail << tr("补帧 %1X · %2").arg(s.applied.multiplier)
                          .arg(backend);
            // Adaptive multiplier (from PushFPS): the multiplier the last pair used.
            if (s.applied.fgAdaptive && s.previewFgMultiplier > 1 && s.applied.multiplier > 2)
                detail << tr("自适应 · 现在 %1X").arg(s.previewFgMultiplier);
        }
        else detail << tr("未补帧");
        if (s.applied.multiplier > 1 && impl_->compareMode != 0) detail << tr("补帧暂停");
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
                    if (mixed) detail << tr("VFG 中间帧约 %1 ms、其余每张约 %2 ms，当前负载约可稳定 %3X").arg(*middle, 0, 'f', 1).arg(*perRun, 0, 'f', 1).arg(fits);
                    else detail << tr("VFG 每张约 %1 ms，当前负载约可稳定 %2X").arg(*perRun, 0, 'f', 1).arg(fits);
                }
            }
            if (fgHint.isEmpty() && refresh > 1 && source > 1 && source * s.applied.multiplier > refresh * 1.02)
                detail << tr("屏幕 %1 Hz 最多显示约 %2X").arg(refresh, 0, 'f', 0).arg(std::max(1, int(refresh / source)));
        }
        if (s.nominalSourceFps > 0.01) detail << tr("源 %1 fps").arg(s.nominalSourceFps, 0, 'f', 2);
        if(active&&f.rateWindowReady&&rate.targetFps>0)detail<<tr("有效目标 %1 fps").arg(rate.targetFps,0,'f',1);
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

    const bool want = autoWindowsHdrDesiredState(
        enabled, i.presentation.fullscreen, s.running, curSettings.forceSdrPreview,
        i.autoHdrLastSignal, recording(), i.autoHdrManaged, immediate);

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
