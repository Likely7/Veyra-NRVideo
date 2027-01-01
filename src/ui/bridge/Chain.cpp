// QML bridge: Chain responsibilities.
#include "../QmlPlayerBridge_p.h"
#include "veyra/engine/NrLabRecipe.h"

namespace veyra::ui {
namespace {
struct FineTuneControl {
    const char* key;
    float engine::NrFineTuneSettings::*member;
};
constexpr FineTuneControl kFineTuneControls[] = {
    {"maxBrighten", &engine::NrFineTuneSettings::maxBrighten}, {"maxDarken", &engine::NrFineTuneSettings::maxDarken},
    {"hue", &engine::NrFineTuneSettings::hue}, {"maxChroma", &engine::NrFineTuneSettings::maxChroma},
    {"shadows", &engine::NrFineTuneSettings::shadows}, {"midtones", &engine::NrFineTuneSettings::midtones},
    {"highlights", &engine::NrFineTuneSettings::highlights}, {"tone", &engine::NrFineTuneSettings::tone},
    {"texture", &engine::NrFineTuneSettings::texture}, {"clarity", &engine::NrFineTuneSettings::clarity},
    {"radius", &engine::NrFineTuneSettings::radius},
    {"darkHalo", &engine::NrFineTuneSettings::darkHalo}, {"brightHalo", &engine::NrFineTuneSettings::brightHalo},
};
// A real NR layer that an enabled residual layer still needs: without it that
// residual layer has no earlier real NR layer, which validateChain refuses. The
// UI refuses such a removal up front instead of fading out a card that stays.
bool nrStackDependsOn(const engine::EffectChain& chain,int index){
    const auto& target=chain.nodes[index];
    if(target.type!=engine::EffectType::NrEnhance||!target.enabled||target.nr.residualStack)return false;
    bool real=false;
    for(uint32_t i=0;i<chain.nodeCount;++i){
        const auto& node=chain.nodes[i];
        if(int(i)==index||node.type!=engine::EffectType::NrEnhance||!node.enabled)continue;
        if(!node.nr.residualStack)real=true;
        else if(!real)return true;
    }
    return false;
}
}
// --- chain ------------------------------------------------------------------
// The settings the UI is showing: the facade's pending copy, which the engine
// has been asked to apply. One accessor so every property reads the same value.
engine::EnhancementSettings QmlPlayerBridge::settings() const {
    auto result = impl_->facade.pendingSettings();
    if (impl_->chain.mode == engine::ChainMode::Node) impl_->draftGlobals.apply(result);
    return result;
}

QVariantList QmlPlayerBridge::chain() const {
    QVariantList out;
    int nrOrdinal=0;
    const auto& c = impl_->chain;
    for (uint32_t i = 0; i < c.nodeCount; ++i) {
        const auto& node = c.nodes[i];
        const auto& info = engine::effectInfo(node.type);
        QVariantMap item;
        item["index"] = int(i);
        item["id"] = c.mode == engine::ChainMode::Node ? impl_->layout.ids[i] : i + 2;
        item["type"] = utf8Of(info.id);
        item["label"] = uiText(info.label);
        if(node.type==engine::EffectType::FrameGeneration)
            for(const auto& choice:fgBackendChoices()){
                const auto option=choice.toMap();
                if(option.value("id").toString()==fgBackendName())item["label"]=option.value("label");
            }
        if(node.type==engine::EffectType::NrEnhance)
            item["label"]=(node.nr.residualStack?tr("NR 残差层 %1"):tr("NR 画面增强 · 第 %1 层")).arg(++nrOrdinal);
        item["enabled"] = node.enabled;
        item["x"] = double(node.viewX);
        item["y"] = double(node.viewY);
        item["mustBeLast"] = info.mustBeLast;
        item["justBeforeLast"] = info.justBeforeLast;
        item["experimental"] = info.experimental;
        item["changesResolution"] = info.changesResolution;
        out << item;
    }
    return out;
}

QVariantList QmlPlayerBridge::nrLayers() const {
    QVariantList out;
    const auto lab = settings().nrModelLab;
    const auto& chain=impl_->chain;
    const bool nodeMode=chain.mode==engine::ChainMode::Node;
    struct StackAvailability { bool earlierReal=false,segmentHasReal=false; };
    std::array<StackAvailability,engine::kMaxChainNodes> availability{};
    bool earlierReal=false, segmentHasReal=false;
    const auto visit=[&](uint32_t i){
        const auto& node=chain.nodes[i];
        if(node.type!=engine::EffectType::NrEnhance){
            if(node.enabled&&nodeMode)segmentHasReal=false;
            return;
        }
        availability[i]={earlierReal,segmentHasReal};
        if(node.enabled&&!node.nr.residualStack)earlierReal=segmentHasReal=true;
    };
    if(nodeMode){
        // Editor insertion order may differ from the path connected to the output.
        const auto& layout=impl_->layout;
        uint32_t id=layout.inputNext;
        for(uint32_t count=0;id>engine::NodeGraphLayout::Output&&count<chain.nodeCount;++count){
            const int index=layout.indexOf(chain,id);
            if(index<0)break;
            visit(uint32_t(index));
            id=layout.next[size_t(index)];
        }
        if(id!=engine::NodeGraphLayout::Output)availability={};
    }else{
        for(uint32_t i=0;i<chain.nodeCount;++i)visit(i);
    }
    for(uint32_t i=0;i<chain.nodeCount;++i){
        const auto& node=chain.nodes[i];
        if(node.type!=engine::EffectType::NrEnhance)continue;
        const auto& n=node.nr;
        const auto model = n.residualStack?std::nullopt:engine::nrLabModel(n.runtime, n.model);
        QVariantMap fine{{"enabled", n.residual.fineTune.enabled}};
        for (const auto& control : kFineTuneControls)
            fine.insert(QLatin1String(control.key), n.residual.fineTune.*(control.member));
        out<<QVariantMap{{"index",int(i)},{"id",impl_->chain.mode==engine::ChainMode::Node?impl_->layout.ids[i]:i+2},
            {"enabled",node.enabled},{"sizePolicy",int(n.sizePolicy)},{"runtime",int(engine::currentNrRuntime(n.runtime))},
            {"residualStack",n.residualStack},{"stackAvailable",availability[i].earlierReal},{"stackHasBase",availability[i].segmentHasReal},
            {"stackStrength",n.stackStrength},{"stackLimit",n.stackLimit},{"stackDetail",n.stackDetail},
            {"stackRequired",nrStackDependsOn(chain,int(i))},
            {"fineTune",fine},{"labModel",model ? int(*model) : 0},{"labEnabled",model && lab.enabled(*model)},
            {"labCanUndo",model && impl_->previousNrLab[size_t(int(*model)-1)].has_value()},
            {"manualSize",pipeline::manualNrSizePolicy(n.sizePolicy)},{"sizePercent",int(pipeline::nrSizePercent(n.sizePolicy))},
            {"intensity",n.model.intensity},{"tone",n.model.tone},{"structure",n.model.structure},
            {"skin",n.model.skin},{"style",n.model.style},{"autoMask",bool(n.model.autoMask)},
            {"uiCorrection",bool(n.model.uiCorrection)},{"performance",n.model.performance},
            {"hdrHighlightProtection",n.model.hdrHighlightProtection},{"total",n.residual.total},
            {"darken",n.residual.darken},{"brighten",n.residual.brighten},
            {"color",n.residual.color},{"luminance",n.residual.luminance},{"temporal",n.temporal},
            {"antiFlicker",int(n.antiFlicker)},
            {"correctionEnabled",n.residual.correction.enabled},{"correctionAuto",n.residual.correction.automatic},
            {"hueProtection",n.residual.correction.hue},{"chromaProtection",n.residual.correction.chroma},
            {"highlightProtection",n.residual.correction.highlight},{"localCompression",n.residual.correction.compression},
            {"temporalStability",n.residual.correction.stability},
            {"neutralProtection",n.residual.correction.neutral},{"colorRetention",n.residual.correction.colorKeep},
            {"luminanceRetention",n.residual.correction.lumaKeep},{"shadowProtection",n.residual.correction.shadow},
            {"correctionAmount",n.residual.correction.autoAmount}};
    }
    return out;
}

std::optional<ngx::NrWeightModel> QmlPlayerBridge::nrLabModelAt(int index, int expectedModel) const {
    if (index < 0 || uint32_t(index) >= impl_->chain.nodeCount) return {};
    const auto& node = impl_->chain.nodes[size_t(index)];
    if (node.type != engine::EffectType::NrEnhance || node.nr.residualStack) return {};
    const auto model = engine::nrLabModel(node.nr.runtime, node.nr.model);
    return model && int(*model) == expectedModel ? model : std::nullopt;
}

namespace {
int extractNrBlockIndex(std::string_view label) {
    if (!label.starts_with("Block ")) return -1;
    size_t pos = 6;
    if (pos >= label.size() || label[pos] < '0' || label[pos] > '9') return -1;
    int value = 0;
    while (pos < label.size() && label[pos] >= '0' && label[pos] <= '9') {
        value = value * 10 + (label[pos] - '0');
        ++pos;
    }
    return value;
}

QString localizeNrAxisLabel(const ngx::NrWeightAxisSpec& axis) {
    const std::string_view raw = axis.label;
    if (const int block = extractNrBlockIndex(raw); block >= 0) {
        if (raw.ends_with(" strength")) return QmlPlayerBridge::tr("神经块 #%1 · 响应强度").arg(block);
        if (raw.ends_with(" position bias")) return QmlPlayerBridge::tr("神经块 #%1 · 空间位置权重").arg(block);
        if (raw.ends_with(" temperature")) return QmlPlayerBridge::tr("神经块 #%1 · 活跃温度").arg(block);
    }
    if (raw == "Style conditioning offset") return QmlPlayerBridge::tr("风格基调偏移");
    if (raw == "Tone conditioning offset") return QmlPlayerBridge::tr("影调反差偏移");
    if (raw == "Structure conditioning offset") return QmlPlayerBridge::tr("结构纹理偏移");
    if (raw == "Chroma direction") return QmlPlayerBridge::tr("色度倾向矢量");
    if (raw == "Luma direction") return QmlPlayerBridge::tr("亮度倾向矢量");
    if (raw == "Noise direction") return QmlPlayerBridge::tr("颗粒质感倾向");
    if (raw == "Mid attention gain") return QmlPlayerBridge::tr("中层全局聚焦权重");
    if (raw == "Late attention gain") return QmlPlayerBridge::tr("深层语义聚焦权重");
    if (raw == "Decoder skip gain") return QmlPlayerBridge::tr("解码跳跃连接总增益");
    if (raw == "RGB output gain") return QmlPlayerBridge::tr("色彩输出主增益");
    if (raw == "Style sensitivity") return QmlPlayerBridge::tr("风格响应灵敏度");
    if (raw == "Tone sensitivity") return QmlPlayerBridge::tr("影调响应灵敏度");
    if (raw == "Structure sensitivity") return QmlPlayerBridge::tr("结构响应灵敏度");
    if (raw == "Skin sensitivity") return QmlPlayerBridge::tr("人像肤质灵敏度");
    if (raw == "Mask sensitivity") return QmlPlayerBridge::tr("智能遮罩灵敏度");
    if (raw == "Encoder shallow Q gain") return QmlPlayerBridge::tr("编码浅层纹理聚焦");
    if (raw == "Encoder deep Q gain") return QmlPlayerBridge::tr("编码深层轮廓聚焦");
    if (raw == "Global attention Q gain") return QmlPlayerBridge::tr("全画面光影协同聚焦");
    if (raw == "Decoder broad Q gain") return QmlPlayerBridge::tr("解码大面光影聚焦");
    if (raw == "Decoder medium Q gain") return QmlPlayerBridge::tr("解码中频体块聚焦");
    if (raw == "Decoder entry Q gain") return QmlPlayerBridge::tr("解码入口特征聚焦");
    if (raw == "Decoder fine Q gain") return QmlPlayerBridge::tr("解码细微材质聚焦");
    if (raw == "Skip 512 gain") return QmlPlayerBridge::tr("深层 512 通道直通");
    if (raw == "Skip 256 gain") return QmlPlayerBridge::tr("中深 256 通道直通");
    if (raw == "Skip 128 gain") return QmlPlayerBridge::tr("中浅 128 通道直通");
    if (raw == "Skip 64 gain") return QmlPlayerBridge::tr("浅层 64 通道直通");
    if (raw == "Full-resolution low-band gain") return QmlPlayerBridge::tr("全分辨率低频光影增益");
    if (raw == "Full-resolution source gain") return QmlPlayerBridge::tr("全分辨率原画直通增益");
    if (raw == "History output gain") return QmlPlayerBridge::tr("历史帧回写增益");
    if (raw == "ViT FFN residual gain") return QmlPlayerBridge::tr("深层前馈网络增益");
    if (raw == "ViT attention residual gain") return QmlPlayerBridge::tr("深层注意力残差增益");
    if (raw == "Noise input gain") return QmlPlayerBridge::tr("噪声特征输入权重");
    if (raw == "Source input gain") return QmlPlayerBridge::tr("原画信号输入权重");
    if (raw == "History input gain") return QmlPlayerBridge::tr("时域历史输入权重");
    if (raw == "Keep-cap conditioning") return QmlPlayerBridge::tr("保真上限约束");
    return QString::fromUtf8(raw.data(), qsizetype(raw.size()));
}

QString localizeNrLabRecipeError(const std::string& raw) {
    const std::string_view sv(raw);
    if (sv.starts_with("Duplicate Model Lab axis "))
        return QmlPlayerBridge::tr("配方中存在重复权重项：%1").arg(QString::fromUtf8(sv.substr(25).data(), qsizetype(sv.size() - 25)));
    if (sv.starts_with("Invalid value for Model Lab axis "))
        return QmlPlayerBridge::tr("权重项数值无效或超出范围：%1").arg(QString::fromUtf8(sv.substr(33).data(), qsizetype(sv.size() - 33)));
    if (sv == "Model Lab recipe has a duplicate or different model") return QmlPlayerBridge::tr("配方的模型型号不匹配或重复声明");
    if (sv == "Invalid or repeated Model Lab enable state") return QmlPlayerBridge::tr("配方的启用状态无效或重复");
    if (sv == "Invalid or repeated Model Lab axis count") return QmlPlayerBridge::tr("配方的参数数量字段无效或重复");
    if (sv == "Model Lab recipe contains an unknown or different-model axis") return QmlPlayerBridge::tr("配方包含未知参数或属于其他模型型号的参数");
    if (sv == "Incomplete Model Lab recipe") return QmlPlayerBridge::tr("权重配方内容不完整");
    if (sv == "Invalid or repeated legacy Model Lab slot marker") return QmlPlayerBridge::tr("旧版配置槽位标记无效或重复");
    if (sv == "Invalid or repeated legacy Model Lab enable state") return QmlPlayerBridge::tr("旧版配置的启用标记无效或重复");
    if (sv == "The selected legacy Model Lab slot is empty") return QmlPlayerBridge::tr("所选旧版配置槽位为空");
    if (sv == "No supported legacy Model Lab axes were found") return QmlPlayerBridge::tr("未找到受支持的旧版权重参数");
    if (sv == "Unknown Model Lab model") return QmlPlayerBridge::tr("不支持的 NR 模型型号");
    if (sv == "Model Lab recipe is oversized or contains invalid text") return QmlPlayerBridge::tr("权重配方过大或包含非法字符");
    if (sv == "Invalid legacy Model Lab slot") return QmlPlayerBridge::tr("无效的旧版配置槽位编号");
    if (sv == "Model Lab recipe is empty") return QmlPlayerBridge::tr("剪贴板或配方内容为空");
    if (sv == "Unsupported Model Lab recipe version") return QmlPlayerBridge::tr("不支持的权重配方版本");
    if (sv == "Select the current recipe to import Veyra Model Lab text") return QmlPlayerBridge::tr("导入 Veyra 权重配方请选择当前槽位");
    if (sv == "Legacy Model Lab recipes require model A") return QmlPlayerBridge::tr("旧版配置仅支持模型 A（关闭性能优先模型）");
    return QString::fromUtf8(raw.data(), qsizetype(raw.size()));
}
} // namespace

QVariantList QmlPlayerBridge::nrModelLabAxes(int index, int expectedModel) const {
    const auto model = nrLabModelAt(index, expectedModel);
    if (!model) return {};
    const auto lab = settings().nrModelLab;
    const auto saved = lab.stored(*model);
    auto value = saved.begin();
    QVariantList result;
    for (const auto& axis : ngx::nrWeightAxes(*model)) {
        while (value != saved.end() && value->id < axis.id) ++value;
        const bool edited = value != saved.end() && value->id == axis.id;
        result.append(QVariantMap{{"id", int(axis.id)}, {"key", utf8Of(axis.key)}, {"label", localizeNrAxisLabel(axis)},
            {"rawLabel", utf8Of(axis.label)}, {"blockIndex", extractNrBlockIndex(axis.label)},
            {"group", int(axis.group)}, {"minimum", axis.minimum}, {"maximum", axis.maximum},
            {"neutral", axis.neutral}, {"value", edited ? value->value : axis.neutral},
            {"supported", axis.supported}, {"edited", edited}});
    }
    return result;
}

bool QmlPlayerBridge::commitNrModelLab(const engine::NrModelLabSettings& lab, ngx::NrWeightModel model, bool undo, bool preview) {
    auto current = settings();
    const size_t slot = size_t(int(model) - 1);
    if (current.nrModelLab == lab) {
        if (!preview) impl_->nrLabPreviewUndoCaptured[slot] = false;
        return true;
    }
    const auto previous = current.nrModelLab;
    current.nrModelLab = lab;
    if (!impl_->commit(current)) return false;
    auto& saved = impl_->previousNrLab[slot];
    if (undo) {
        saved.reset();
        impl_->nrLabPreviewUndoCaptured[slot] = false;
    } else if (preview) {
        if (!impl_->nrLabPreviewUndoCaptured[slot]) {
            saved = previous;
            impl_->nrLabPreviewUndoCaptured[slot] = true;
        }
    } else {
        if (!impl_->nrLabPreviewUndoCaptured[slot]) saved = previous;
        impl_->nrLabPreviewUndoCaptured[slot] = false;
    }
    emit settingsChanged();
    emit nrLayersChanged();
    return true;
}

bool QmlPlayerBridge::setNrModelLabEnabled(int index, int expectedModel, bool enabled) {
    const auto model = nrLabModelAt(index, expectedModel);
    if (!model) return false;
    auto lab = settings().nrModelLab;
    lab.setEnabled(*model, enabled);
    return commitNrModelLab(lab, *model);
}

bool QmlPlayerBridge::setNrModelLabAxis(int index, int expectedModel, int id, double value) {
    const auto model = nrLabModelAt(index, expectedModel);
    if (!model || !std::isfinite(value)) return false;
    const auto specs = ngx::nrWeightAxes(*model);
    const auto axis = std::ranges::find(specs, id, &ngx::NrWeightAxisSpec::id);
    if (axis == specs.end() || !axis->supported || value < axis->minimum || value > axis->maximum) return false;
    auto lab = settings().nrModelLab;
    return lab.set(axis->id, float(value), axis->neutral) && commitNrModelLab(lab, *model);
}

bool QmlPlayerBridge::setNrModelLabAxesBatch(int index, int expectedModel, const QVariantList& edits, bool preview) {
    const auto model = nrLabModelAt(index, expectedModel);
    if (!model || edits.isEmpty()) return false;
    const auto specs = ngx::nrWeightAxes(*model);
    auto lab = settings().nrModelLab;
    bool touched = false;
    for (const auto& item : edits) {
        const auto map = item.toMap();
        const int id = map.value(QStringLiteral("id"), -1).toInt();
        const double value = map.value(QStringLiteral("value"), 0.0).toDouble();
        if (!std::isfinite(value)) continue;
        const auto axis = std::ranges::find(specs, id, &ngx::NrWeightAxisSpec::id);
        if (axis == specs.end() || !axis->supported) continue;
        const float clamped = std::clamp(float(value), axis->minimum, axis->maximum);
        if (lab.set(axis->id, clamped, axis->neutral)) touched = true;
    }
    if (!touched && !preview) {
        impl_->nrLabPreviewUndoCaptured[size_t(int(*model) - 1)] = false;
        return true;
    }
    return touched ? commitNrModelLab(lab, *model, false, preview) : true;
}

bool QmlPlayerBridge::resetNrModelLab(int index, int expectedModel, int group) {
    const auto model = nrLabModelAt(index, expectedModel);
    if (!model || group < -1 || group > int(ngx::NrWeightGroup::BlockTemperature)) return false;
    auto lab = settings().nrModelLab;
    for (const auto& axis : ngx::nrWeightAxes(*model))
        if (group == -1 || group == int(axis.group)) lab.set(axis.id, axis.neutral, axis.neutral);
    return commitNrModelLab(lab, *model);
}

bool QmlPlayerBridge::undoNrModelLab(int index, int expectedModel) {
    const auto model = nrLabModelAt(index, expectedModel);
    if (!model) return false;
    const auto& previous = impl_->previousNrLab[size_t(int(*model) - 1)];
    if (!previous) return false;
    auto lab = settings().nrModelLab;
    lab.replaceModel(*model, *previous);
    return commitNrModelLab(lab, *model, true);
}

bool QmlPlayerBridge::copyNrModelLabRecipe(int index, int expectedModel) {
    const auto model = nrLabModelAt(index, expectedModel);
    if (!model) return false;
    const auto text = engine::encodeNrLabRecipe(*model, settings().nrModelLab);
    if (text.empty()) return false;
    QGuiApplication::clipboard()->setText(utf8Of(text));
    emit notice(tr("已复制此模型的权重配方"), false);
    return true;
}

bool QmlPlayerBridge::pasteNrModelLabRecipe(int index, int expectedModel, int legacySlot) {
    const auto model = nrLabModelAt(index, expectedModel);
    if (!model) return false;
    const auto text = QGuiApplication::clipboard()->text().toUtf8();
    const auto decoded = engine::decodeNrLabRecipe({text.constData(), size_t(text.size())}, *model, legacySlot);
    if (!decoded.error.empty()) {
        emit notice(tr("权重配方导入失败：%1").arg(localizeNrLabRecipeError(decoded.error)), true);
        return false;
    }
    auto lab = settings().nrModelLab;
    lab.replaceModel(*model, decoded.settings);
    return commitNrModelLab(lab, *model);
}

int QmlPlayerBridge::nrLabPreviewMode() const { return impl_->nrPreviewMode; }

bool QmlPlayerBridge::restoreNrLabPreview(uint64_t* revision) {
    if (revision) *revision = 0;
    if (!impl_->nrPreviewMode) return true;
    if (impl_->snapshot.sessionId==impl_->nrPreviewSession && impl_->snapshot.running &&
        !impl_->engine.requestSettings(impl_->facade.pendingSettings(), engine::runtimeOrder(impl_->activeRuntime()), revision)) return false;
    if (impl_->nrPreviewMode==3) holdOriginal(false);
    impl_->nrPreviewMode=0;
    impl_->nrPreviewRevision=0;
    emit nrLabPreviewChanged();
    return true;
}

bool QmlPlayerBridge::setNrLabPreviewMode(int mode, int index, int expectedModel) {
    if (mode == 0) return restoreNrLabPreview();
    using T=engine::TransportState;
    const auto& snapshot=impl_->snapshot;
    const auto model=nrLabModelAt(index,expectedModel);
    if (!model || !snapshot.running || snapshot.capture || screenshotBusy() ||
        (!snapshot.image && snapshot.transport!=T::Paused)) return false;
    if (mode==3) {
        if (!restoreNrLabPreview()) return false;
        holdOriginal(true);
        impl_->nrPreviewMode=mode;
        impl_->nrPreviewSession=snapshot.sessionId;
        emit nrLabPreviewChanged();
        return true;
    }
    if (impl_->nrPreviewMode==3 && !restoreNrLabPreview()) return false;
    auto preview=impl_->facade.pendingSettings();
    if (mode==1) {
        if (preview.activeNrLayerCount()<2) return false;
        auto runtime=std::make_unique<engine::EffectChain>(impl_->activeRuntime());
        uint32_t selected=uint32_t(index);
        if (impl_->chain.mode==engine::ChainMode::Node) {
            if (!impl_->validation.accepted) return false;
            const auto& layout=impl_->layout;
            uint32_t id=layout.inputNext;
            for (selected=0;selected<runtime->nodeCount;++selected) {
                const int editorIndex=layout.indexOf(impl_->chain,id);
                if (editorIndex<0) return false;
                if (editorIndex==index) break;
                id=layout.next[size_t(editorIndex)];
            }
        }
        if (selected>=runtime->nodeCount || !runtime->nodes[selected].enabled) return false;
        for (uint32_t i=0;i<runtime->nodeCount;++i) {
            auto& node=runtime->nodes[i];
            if (i!=selected && node.type==engine::EffectType::NrEnhance) node.enabled=false;
        }
        engine::fromChain(*runtime,preview);
    } else if (mode==2) {
        const auto& previous=impl_->previousNrLab[size_t(expectedModel-1)];
        if (!previous) return false;
        preview.nrModelLab.replaceModel(*model,*previous);
    } else return false;
    uint64_t revision=0;
    if (!impl_->engine.requestSettings(preview,engine::runtimeOrder(impl_->activeRuntime()),&revision)) return false;
    impl_->nrPreviewMode=mode;
    impl_->nrPreviewSession=snapshot.sessionId;
    impl_->nrPreviewRevision=revision;
    emit nrLabPreviewChanged();
    return true;
}

QString QmlPlayerBridge::nrModelLabStatus(int modelNumber) const {
    if (modelNumber != 1 && modelNumber != 2) return {};
    const auto model = static_cast<ngx::NrWeightModel>(modelNumber);
    const auto current = settings();
    const auto& snapshot = impl_->snapshot;
    if (impl_->nrPreviewRevision && snapshot.applied.revision!=impl_->nrPreviewRevision)
        return tr("正在准备对比画面");
    if (impl_->nrPreviewMode==1) return tr("快速预览：一层 NR");
    if (impl_->nrPreviewMode==2) return tr("正在对比上次权重配方");
    if (impl_->nrPreviewMode==3) return tr("正在对比原画");
    if (current.nrModelLab.active(model).empty()) return tr("使用原权重");
    if (!snapshot.running || !(current.selectedNrLabModels() & modelNumber)) return tr("配方已保存，等待此模型运行");
    if ((snapshot.nrModelLabModels & modelNumber) && engine::NrModelLabSettings::sameValues(
            snapshot.applied.nrModelLab.active(model), current.nrModelLab.active(model))) return tr("已使用这套权重推理");
    if (!snapshot.applying && !snapshot.backendWarning.empty()) return uiText(snapshot.backendWarning);
    return tr("等待新权重生效");
}

QString QmlPlayerBridge::nrAutoSelectionReason(int index) const {
    const auto cap=effectCapabilities().value("nrAuto").toMap();
    if(!cap.value("available").toBool())return cap.value("reason").toString();
    const auto& s=settings();const auto& snapshot=impl_->snapshot;
    int first=-1;unsigned count=0;bool temporal=false,otherAuto=false;
    for(uint32_t i=0;i<impl_->chain.nodeCount;++i){const auto& node=impl_->chain.nodes[i];
        if(node.type!=engine::EffectType::NrEnhance||node.nr.residualStack)continue;
        if(first<0)first=int(i);
        ++count;temporal|=node.enabled&&(node.nr.residual.correction.enabled?
            node.nr.residual.correction.usesHistory():node.nr.temporal);
        otherAuto|=int(i)!=index&&node.enabled&&node.nr.sizePolicy==pipeline::NrSizePolicy::Auto;
    }
    if(first!=index||count>2||otherAuto)return tr("自动 NR 仅支持一至两层列表的第一层");
    if(impl_->chain.mode!=engine::ChainMode::List||engine::currentNrRuntime(s.nrRuntime)!=engine::NrRuntime::Ampere||s.sr||s.multiplier>1||temporal||
       s.nrHoldStrength>0||s.color.enabled||s.additionalColorCount||s.videoDenoiseEnabled||s.antiAlias.enabled||s.additionalAntiAliasCount||s.beautyEnabled()||s.videoHdr.enabled||
       s.opticalFlowBackend!=engine::OpticalFlowBackend::Nvidia||s.nrMotion!=engine::MotionSource::OpticalFlow||snapshot.capture||snapshot.image||snapshot.sourceHdr||
       (snapshot.sourceWidth&& (snapshot.sourceWidth!=1920||snapshot.sourceHeight!=1080)))
        return tr("需 1080p SDR 文件、SF 和 NVIDIA 光流；关闭超分、补帧、抗闪烁、调色、美颜及 HDR");
    return {};
}

bool QmlPlayerBridge::setNrLayerParameter(int index,const QString& key,double value){
    if(index<0||uint32_t(index)>=impl_->chain.nodeCount||
       impl_->chain.nodes[index].type!=engine::EffectType::NrEnhance||!std::isfinite(value))return false;
    if(key=="runtime") {
        if(value!=0&&value!=1&&value!=2&&value!=3&&value!=4)return false;
        value=int(engine::currentNrRuntime(static_cast<engine::NrRuntime>(int(value))));
        const auto cap = effectCapabilities().value("nr" + QString::number(int(value))).toMap();
        if (!cap.value("available").toBool()) { emit notice(cap.value("reason").toString(), true); return false; }
        const auto before=impl_->chain;
        for(uint32_t i=0;i<impl_->chain.nodeCount;++i)
            if(impl_->chain.nodes[i].type==engine::EffectType::NrEnhance)
                impl_->chain.nodes[i].nr.runtime=static_cast<engine::NrRuntime>(int(value));
        const bool accepted=impl_->revalidate(true);
        if(!accepted){const auto error=impl_->validation.message;impl_->chain=before;impl_->revalidate();emit notice(uiText(error),true);}
        emit settingsChanged();emitChainChanged();return accepted;
    }
    auto& node=impl_->chain.nodes[index];const auto before=node;auto& n=node.nr;const bool wasValid=chainValid();
    // A residual layer resets its own controls and stays a residual layer.
    if(key=="resetStack"&&value==1&&n.residualStack){n.stackStrength=1;n.stackLimit=0;n.stackDetail=0;n.residual={};}
    else if(key.startsWith(QLatin1String("fine."))) {
        auto& fine = n.residual.fineTune;
        const auto name = key.mid(5);
        if (name == QLatin1String("enabled") && (value == 0 || value == 1)) fine.enabled = value != 0;
        else if (name == QLatin1String("reset") && value == 1) fine = {};
        else {
            const auto field = std::ranges::find_if(kFineTuneControls, [&](const auto& f) { return name == QLatin1String(f.key); });
            if (field == std::end(kFineTuneControls)) return false;
            fine.*(field->member) = float(value);
        }
        if (!fine.valid()) { node = before; return false; }
    }
    else if(key=="residualStack"&&(value==0||value==1))n.residualStack=value!=0;
    else if(key=="stackStrength"&&value>=0&&value<=1)n.stackStrength=float(value);
    else if(key=="stackLimit"&&value>=0&&value<=1)n.stackLimit=float(value);
    else if(key=="stackDetail"&&value>=0&&value<=1)n.stackDetail=float(value);
    else if(key=="intensity")n.model.intensity=float(value);
    else if(key=="tone")n.model.tone=float(value);
    else if(key=="structure")n.model.structure=float(value);
    else if(key=="skin")n.model.skin=float(value);
    else if(key=="total")n.residual.total=float(value);
    else if(key=="darken")n.residual.darken=float(value);
    else if(key=="brighten")n.residual.brighten=float(value);
    else if(key=="color")n.residual.color=float(value);
    else if(key=="luminance")n.residual.luminance=float(value);
    else if(key=="hueProtection")n.residual.correction.hue=float(value);
    else if(key=="chromaProtection")n.residual.correction.chroma=float(value);
    else if(key=="highlightProtection")n.residual.correction.highlight=float(value);
    else if(key=="localCompression")n.residual.correction.compression=float(value);
    else if(key=="temporalStability")n.residual.correction.stability=float(value);
    else if(key=="neutralProtection")n.residual.correction.neutral=float(value);
    else if(key=="colorRetention")n.residual.correction.colorKeep=float(value);
    else if(key=="luminanceRetention")n.residual.correction.lumaKeep=float(value);
    else if(key=="shadowProtection")n.residual.correction.shadow=float(value);
    else if(key=="correctionAmount")n.residual.correction.autoAmount=float(value);
    else if(key=="sizePercent"){
        if(value!=std::floor(value)||value<pipeline::kNrMinimumPercent||value>pipeline::kNrMaximumPercent)return false;
        n.sizePolicy=pipeline::nrSizePolicyForPercent(unsigned(value));
    }
    else if(key=="sizePolicy"){
        if(value!=std::floor(value)||value<0||value>int(pipeline::NrSizePolicy::Manual))return false;
        const auto policy=static_cast<pipeline::NrSizePolicy>(int(value));
        if(!pipeline::validNrSizePolicy(policy))return false;
        if(policy==pipeline::NrSizePolicy::Auto){const auto reason=nrAutoSelectionReason(index);if(!reason.isEmpty()){emit notice(reason,true);return false;}}
        n.sizePolicy=policy;
    }
    else {
        if(value!=std::floor(value)||value<0||value>6)return false;
        if(key=="style"&&value<=2)n.model.style=int(value);
        else if(key=="autoMask"&&value<=1)n.model.autoMask=int(value);
        else if(key=="uiCorrection"&&value<=1)n.model.uiCorrection=int(value);
        else if(key=="performance"&&value<=1&&engine::nrUsesPerformanceModel(n.runtime))n.model.performance=value!=0;
        else if(key=="hdrHighlightProtection" && value<=1 && !n.residualStack && n.runtime!=engine::NrRuntime::LmxxfAmd)
            n.model.hdrHighlightProtection=value!=0;
        else if(key=="temporal"&&value<=1)n.temporal=value!=0;
        else if(key=="correctionEnabled"&&value<=1)n.residual.correction.enabled=value!=0;
        else if(key=="correctionAuto"&&value<=1)n.residual.correction.automatic=value!=0;
        else if(key=="correctionUseAuto"&&value==1)n.residual.correction.useAutomaticValues(n.model.style);
        else if(key=="antiFlicker"&&validNrAntiFlicker(engine::NrAntiFlicker(int(value))))n.antiFlicker=static_cast<engine::NrAntiFlicker>(int(value));
        else return false;
    }
    if(node==before)return true;
    const bool accepted=impl_->revalidate(true);
    if(!accepted){const auto error=impl_->validation.message;node=before;impl_->revalidate();emit notice(uiText(error),true);}
    emit settingsChanged();emitParameterChanged(&QmlPlayerBridge::nrLayersChanged,wasValid);return accepted;
}

QVariantMap QmlPlayerBridge::nrStabilizerState() const {
    const auto* node=impl_->chain.firstOf(engine::EffectType::NrStabilizer);
    return {{"enabled",node&&node->enabled},{"strength",node?node->holdStrength:.8f},
        {"tolerance",node?node->holdTolerance:.02f}};
}
bool QmlPlayerBridge::setStabilizerParameter(int index,const QString& key,double value) {
    if(index<0||uint32_t(index)>=impl_->chain.nodeCount||!std::isfinite(value)||value<0||value>1)return false;
    auto& node=impl_->chain.nodes[uint32_t(index)];
    if(node.type!=engine::EffectType::NrStabilizer)return false;
    const auto previous=node;
    const bool wasValid=chainValid();
    if(key==QLatin1String("strength"))node.holdStrength=float(value);
    else if(key==QLatin1String("tolerance"))node.holdTolerance=float(value);
    else return false;
    if(node==previous)return true;
    if(!impl_->revalidate(true)){
        const auto error=impl_->validation.message;node=previous;impl_->revalidate();
        emit notice(uiText(error),true);return false;
    }
    emit settingsChanged();emitParameterChanged(&QmlPlayerBridge::nrStabilizerChanged,wasValid);return true;
}

QVariantList QmlPlayerBridge::effectCatalog() const {
    QVariantList out;
    for (const auto& info : engine::effectCatalog()) {
        if (info.hidden||(impl_->chain.mode==engine::ChainMode::List&&info.type==engine::EffectType::NrStabilizer))continue;
        if (impl_->chain.mode == engine::ChainMode::Node && info.type == engine::EffectType::FrameGeneration) {
            for(const auto& choice : fgBackendChoices()) {
                const auto option=choice.toMap();const auto backend=option.value("id").toString();
                QVariantMap fg;
                fg["id"]=backend+QStringLiteral("-fg");
                fg["label"]=option.value("label");
                fg["maxInstances"]=1;fg["repeatable"]=false;fg["mustBeLast"]=true;
                fg["justBeforeLast"]=false;fg["experimental"]=backend!=QLatin1String("dlss");
                fg["disabled"]=option.value("disabled");fg["note"]=option.value("note");
                out<<fg;
            }
            continue;
        }
        QVariantMap item;
        item["id"] = utf8Of(info.id);
        item["label"] = uiText(info.label);
        item["maxInstances"] = int(info.maxInstances);
        item["repeatable"] = info.repeatable;
        item["mustBeLast"] = info.mustBeLast;
        item["justBeforeLast"] = info.justBeforeLast;
        item["experimental"] = info.experimental;
        auto cap = effectAvailability(utf8Of(info.id));
        if(info.type==engine::EffectType::FrameGeneration)
            for(const auto& choice:fgBackendChoices())if(!choice.toMap().value("disabled").toBool()){
                cap=QVariantMap{{"available",true},{"reason",QString{}}};break;
            }
        if(info.type==engine::EffectType::SuperResolution && !cap.value("available").toBool())
            for(const auto& choice:srBackendChoices())if(!choice.toMap().value("disabled").toBool()){
                cap=QVariantMap{{"available",true},{"reason",QString{}}};break;
            }
        item["disabled"] = !cap.value("available").toBool();
        item["note"] = cap.value("reason");
        out << item;
    }
    return out;
}

QString QmlPlayerBridge::chainError() const { return uiText(impl_->validation.message); }
void QmlPlayerBridge::emitChainChanged() {
    // A pending drawing belongs to the old document. A mode/preset change or
    // node deletion must not commit it into another mask or recreate that node.
    if(!impl_->protDraw.isEmpty())beginProtectionDraw(QString{});
    endExclusionMove(false);
    impl_->exclusionSelected=-1;
    emit chainChanged(); emit nrLayersChanged(); emit videoHdrParamsChanged();
    emit videoDenoiseChanged(); emit antiAliasChanged(); emit beautyChanged(); emit colourParamsChanged(); emit protectionChanged();
    emit nrStabilizerChanged();
}
// Every chainChanged re-evaluated all chain-bound bindings on every page (the pro
// and node pages stay loaded) and repainted the node wires: 65-80 ms of interface
// thread per 40 ms slider step with six effects (audit 2026-10-15).
void QmlPlayerBridge::emitParameterChanged(void (QmlPlayerBridge::*group)(), bool wasValid) {
    if (chainValid() != wasValid) { emitChainChanged(); return; }
    (this->*group)();
}
bool QmlPlayerBridge::chainValid() const { return impl_->validation.accepted; }
int QmlPlayerBridge::nodeMode() const { return impl_->chain.mode == engine::ChainMode::Node ? 1 : 0; }
void QmlPlayerBridge::setNodeMode(int mode) {
    if (mode < 0 || mode > 1) { emit notice(tr("无效编辑模式"), true); return; }
    const auto want = mode ? engine::ChainMode::Node : engine::ChainMode::List;
    if (impl_->chain.mode == want) return;
    const auto previousSession = impl_->currentSession();
    auto candidate = previousSession;
    const bool freshNode = want == engine::ChainMode::Node && !candidate.initialized[size_t(want)];
    if (!candidate.select(want)) { emit notice(tr("模式配置无效，未切换"), true); return; }
    if (freshNode) {
        // The first visit to the node editor starts from an empty graph (input
        // straight to output), not a copy of the list's effects.
        auto& fresh = candidate.configurations[size_t(want)];
        auto empty = std::make_unique<engine::EffectChain>();
        empty->mode = engine::ChainMode::Node;
        empty->fgMultiplier = fresh.chain.fgMultiplier;
        fresh.chain = *empty;
        fresh.editor.reset();
        fresh.selectedNr = fresh.selectedColour = -1;
    }
    const auto previousSettings = impl_->facade.pendingSettings();
    auto next = previousSettings;
    auto& configuration = candidate.configurations[size_t(want)];
    disableUnavailableEffects(configuration);
    configuration.apply(next);
    if (!next.validate().empty()) { emit notice(tr("模式参数无效，未切换"), true); return; }
    // Save before changing the live mode; an unwritable/corrupt file cannot
    // silently discard the configuration the user is about to leave.
    if (!impl_->facade.saveChainSession(candidate)) { emit notice(uiText(impl_->facade.error()), true); return; }
    if (!impl_->facade.applySettings(next,engine::runtimeOrder(configuration.chain))) {
        impl_->facade.setPending(previousSettings);
        if (!impl_->facade.saveChainSession(previousSession))
            emit notice(tr("引擎拒绝切换，存档回退失败：") + uiText(impl_->facade.error()), true);
        emit notice(tr("引擎未接受模式设置，当前配置不变"), true); return;
    }
    impl_->session = impl_->savedSession = candidate;
    impl_->restoreConfiguration(configuration);
    impl_->revalidate();
    impl_->options = engine::PlayerOptions::from(next,engine::runtimeOrder(impl_->activeRuntime()));
    emitChainChanged();
    emit settingsChanged();
}

QVariantList QmlPlayerBridge::recentFiles() const {
    QVariantList out;
    for (const auto& entry : impl_->facade.recentFiles()) {
        QVariantMap item;
        const QString path = utf8Of(entry.path);
        item["path"] = path;
        item["label"] = entry.isNetwork() ? PlaylistModel::networkLabel(path) : utf8Of(entry.label);
        item["network"] = entry.isNetwork();
        item["exists"] = entry.exists;
        out << item;
    }
    return out;
}

QVariantList QmlPlayerBridge::presets() const {
    QVariantList out;
    const auto& entries = impl_->facade.presets().entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        QVariantMap item;
        item["index"] = int(i);
        item["name"] = utf8Of(e.name);
        item["note"] = uiText(e.note);
        item["builtin"] = e.builtin;
        item["nodeMode"] = e.kind == engine::ChainMode::Node;
        item["contents"] = int(e.contents);
        out << item;
    }
    return out;
}

QString QmlPlayerBridge::currentPresetName() const {
    const auto& entries = impl_->facade.presets().entries();
    if (entries.empty()) return tr("自定义");
    const auto current = settings();
    const auto match=[&](const engine::PresetEntry& entry){
        if(entry.kind!=impl_->chain.mode)return false;
        const auto includes = [&](engine::PresetContent part) { return entry.contents & engine::presetContentMask(part); };
        if (includes(engine::PresetContent::Audio) &&
            (current.audioSync != entry.audioSync || current.audioOffsetMs != entry.audioOffsetMs)) return false;
        if (includes(engine::PresetContent::Flow) && entry.flow &&
            engine::PresetFlowSettings::capture(current) != *entry.flow) return false;
        if (entry.tuning) {
            if (includes(engine::PresetContent::Chain) && entry.globals &&
                (current.vsrStrength != entry.globals->vsrStrength || current.nisSharpness != entry.globals->nisSharpness))
                return false;
            auto applied = current;
            entry.tuning->apply(applied, entry.contents);
            if (engine::PresetTuning::capture(current) != engine::PresetTuning::capture(applied)) return false;
        }
        // Two VFG presets can have identical nodes and multipliers.
        if ((entry.contents & engine::presetContentMask(engine::PresetContent::FrameGeneration)) &&
            entry.fg.backend == engine::FrameGenerationBackend::Vfg && entry.fg.multiplier > 1) {
            if (current.frameGenerationBackend != entry.fg.backend || current.vfgQuality != entry.fg.vfgQuality)
                return false;
            if (entry.globals && !entry.inheritVfgOptions &&
                (current.vfgFlowResolution != entry.globals->vfgFlowResolution ||
                 current.vfgHighFlowResolution != entry.globals->vfgHighFlowResolution ||
                 (!vfgPerfOptimizedLocked() && current.vfgPerfOptimized != entry.globals->vfgPerfOptimized)))
                return false;
        }
        if(entry.nodeConfiguration&&entry.nodeConfiguration->editor){
            const auto& document=*entry.nodeConfiguration->editor;
            if(document.layout!=impl_->layout)return false;
            return engine::PresetLibrary::matchesChain(document.nodes,impl_->chain);
        }
        return engine::PresetLibrary::matchesChain(entry.chain,impl_->chain);
    };
    const auto preferred=std::find_if(entries.begin(),entries.end(),[&](const auto& e){
        return e.name==impl_->lastAppliedPresetName&&match(e);
    });
    if(preferred!=entries.end())return utf8Of(preferred->name);
    const auto exact=std::find_if(entries.begin(),entries.end(),[&](const auto& e){
        // A legacy preset accepts any resolution. Prefer an explicit match.
        if (e.inheritVfgOptions) return false;
        const auto& chain=e.nodeConfiguration&&e.nodeConfiguration->editor?e.nodeConfiguration->editor->nodes:e.chain;
        return chain==impl_->chain&&match(e);
    });
    if(exact!=entries.end())return utf8Of(exact->name);
    for(const auto& e:entries)if(match(e))return utf8Of(e.name);
    return tr("自定义");
}

QVariantList QmlPlayerBridge::audioTracks() const {
    QVariantList out;
    for (const auto& track : impl_->snapshot.audioTracks) {
        // The track struct carries raw fields; the UI shows the ones that are
        // actually present rather than a synthesized name.
        QStringList parts;
        if (!track.language.empty()) parts << utf8Of(track.language);
        if (!track.title.empty()) parts << utf8Of(track.title);
        if (!track.codec.empty()) parts << utf8Of(track.codec);
        QVariantMap item;
        item["index"] = track.streamIndex;
        item["label"] = parts.isEmpty() ? tr("音轨 %1").arg(track.streamIndex) : parts.join(QStringLiteral(" · "));
        item["channels"] = int(track.channels);
        out << item;
    }
    return out;
}
int QmlPlayerBridge::selectedAudioTrack() const { return impl_->snapshot.selectedAudioTrack; }
void QmlPlayerBridge::setSelectedAudioTrack(int index) {
    impl_->engine.selectAudioTrack(impl_->snapshot.sessionId, index);
}
bool QmlPlayerBridge::hasCaptureSession() const { return impl_->facade.hasCaptureSession(); }

QString QmlPlayerBridge::captureSessionSummary() const {
    // Built from the recorded session only: the device, the format and the preset
    // that were actually used. A summary assembled from defaults would read as a
    // history that never happened.
    const auto& session = impl_->facade.lastCaptureSession();
    QStringList parts;
    // The device's friendly name (stored when the session started); the moniker
    // path itself is not something a person can read.
    const QString name = impl_->prefString("captureDeviceName");
    if (!name.isEmpty()) parts << name;
    else if (!session.devicePath.empty()) parts << QFileInfo(utf8Of(session.devicePath)).fileName();
    const QString formatLabel = impl_->prefString("captureFormatLabel");
    if (!formatLabel.isEmpty()) parts << formatLabel.section(QStringLiteral(" · "), 0, 1);
    else if (!session.formatKey.empty()) parts << utf8Of(session.formatKey);
    if (formatLabel.isEmpty() && session.fps > 0.01) parts << QStringLiteral("%1 fps").arg(session.fps, 0, 'f', 2);
    if (!session.presetName.empty()) parts << tr("预设「%1」").arg(utf8Of(session.presetName));
    return parts.join(QStringLiteral(" · "));
}

void QmlPlayerBridge::resumeCaptureSession() { resumeCaptureSession(false); }

void QmlPlayerBridge::resumeCaptureSession(bool startupFullscreen) {
    if (!acceptSourceRequest(startupFullscreen)) return;
    // "Continue": the remembered device, format, audio and colour, re-checked
    // against what the machine reports now; nothing else is picked for the user.
    impl_->capturePrefs = ui::CapturePreferenceStore(impl_->dataDir).load();
    if (impl_->capturePrefs.videoPath.empty()) { emit notice(tr("还没有采集记录"), true); return; }
    impl_->captureDevice = impl_->capturePrefs.videoPath;
    impl_->captureColor = impl_->capturePrefs.colorForDevice(impl_->captureDevice);
    queryCapture(2, impl_->captureDevice, startupFullscreen);
}

QString QmlPlayerBridge::colorStatus() const { return uiText(impl_->snapshot.colorStatus); }
QString QmlPlayerBridge::videoHdrStatus() const { return uiText(impl_->snapshot.videoHdrStatus); }

// --- chain editing ----------------------------------------------------------
// The validator is the authority: an edit that would put frame generation or
// RTX Video HDR where the pipeline cannot honour them is refused with a reason,
// not silently dropped.
int QmlPlayerBridge::addEffect(const QString& type, bool residualStack) {
    // The generic list entry means "add an available FG stage". A saved,
    // disabled NVIDIA choice must not make FSR/XeSS impossible to add on AMD.
    if(type==QLatin1String("frame-generation")&&
       !effectAvailability(type).value("available").toBool()){
        for(const auto& choice:fgBackendChoices()){
            const auto row=choice.toMap();if(row.value("disabled").toBool()||row.value("download").toBool())continue;
            return addEffect(row.value("id").toString()+QStringLiteral("-fg"));
        }
    }
    // Mirror effectCatalog(): when adding SR and the current videoSrQuality is
    // unavailable (e.g. RTX VSR on a non-RTX card), fall back to an available SR backend (#637).
    if (type == QLatin1String("sr") && !effectAvailability(type).value("available").toBool()) {
        const auto caps = effectCapabilities();
        const auto srRuns = [&](uint32_t quality) {
            return caps.value("sr" + QString::number(quality)).toMap().value("available").toBool();
        };
        const engine::VideoSrAvailability srAvailable{
            srRuns(engine::kDefaultVideoSrQuality), srRuns(engine::kVideoSrFsr),
            srRuns(engine::kVideoSrNis), srRuns(engine::kVideoSrAmf10),
            srRuns(engine::kVideoSrXess), srRuns(engine::kVideoSrFsr4), srRuns(0)};
        const auto gpu = effectGpu();
        const uint32_t savedSr = settings().videoSrQuality;
        const uint32_t nextSr = engine::restoredVideoSrQuality(savedSr, false, srAvailable, gpu.vendor, gpu.rtx);
        if (nextSr != savedSr && srRuns(nextSr)) {
            auto next = settings();
            next.videoSrQuality = nextSr;
            if (impl_->chain.mode == engine::ChainMode::Node) impl_->draftGlobals.videoSrQuality = nextSr;
            impl_->commit(std::move(next));
            emit settingsChanged();
        }
    }
    const auto cap = effectAvailability(type);
    if (!cap.value("available").toBool()) {
        if (type == QLatin1String("rife-fg") && effectCapabilities().value(QStringLiteral("rife")).toMap().value("downloadable").toBool()) {
            downloadRife();
            return -1;
        }
        if (type == QLatin1String("anr-fg") && effectCapabilities().value(QStringLiteral("anr")).toMap().value("downloadable").toBool()) {
            downloadAnr();
            return -1;
        }
        emit notice(cap.value("reason").toString(), true);
        return -1;
    }
    const bool fgType=type==QLatin1String("dlss-fg")||type==QLatin1String("xess-fg")||
        type==QLatin1String("fsr3-fg")||type==QLatin1String("fsr4-fg")||type==QLatin1String("vfg-fg")||type==QLatin1String("amdvfg-fg")||type==QLatin1String("anr-fg")||type==QLatin1String("amdfrc-fg")||type==QLatin1String("rife-fg");
    const auto fgBackend=type==QLatin1String("rife-fg")?engine::FrameGenerationBackend::Rife:type==QLatin1String("amdfrc-fg")?engine::FrameGenerationBackend::AmdFrc:type==QLatin1String("anr-fg")?engine::FrameGenerationBackend::Anr:(type==QLatin1String("vfg-fg")||type==QLatin1String("amdvfg-fg"))?engine::FrameGenerationBackend::Vfg:type==QLatin1String("fsr4-fg")?engine::FrameGenerationBackend::Fsr4:
        type==QLatin1String("fsr3-fg")?engine::FrameGenerationBackend::Fsr:
        type==QLatin1String("xess-fg")?engine::FrameGenerationBackend::XeSS:engine::FrameGenerationBackend::Dlss;
    const auto fgCeiling=engine::twoXFrameGeneration(fgBackend)?2u:fgBackend==engine::FrameGenerationBackend::Rife?3u:
        fgBackend==engine::FrameGenerationBackend::XeSS?uint32_t(xessCeiling(impl_->snapshot)):(fgBackend==engine::FrameGenerationBackend::Vfg||fgBackend==engine::FrameGenerationBackend::AmdVfg)?8u:6u;
    if (impl_->chain.mode == engine::ChainMode::Node) {
        const bool fg = fgType;
        const engine::EffectInfo* info = nullptr;
        for (const auto& item : engine::effectCatalog())
            if ((fg && item.type == engine::EffectType::FrameGeneration) || utf8Of(item.id) == type) info = &item;
        if (!info || info->hidden) {
            emit notice(tr("节点模式不支持该效果类型"), true); return -1;
        }
        auto& c = impl_->chain;
        auto before = std::make_unique<engine::EffectChain>(c);
        const auto oldLayout = impl_->layout; const auto previous = impl_->facade.pendingSettings();
        const auto oldGlobals = impl_->draftGlobals;
        auto pending = settings();
        if (fg){
            pending.frameGenerationBackend=fgBackend;
            if (fgBackend == engine::FrameGenerationBackend::Vfg && primaryGpuVendor() == 0x1002u) {
                pending.vfgPerfOptimized = true;
                if (pending.vfgQuality != 1u && pending.vfgQuality != 2u)
                    pending.vfgQuality = 2u;
            }
            c.fgMultiplier=normalizeFgMultiplier(c.fgMultiplier,fgBackend,fgCeiling);
        }
        int index = -1;
        if (fg) for (uint32_t i = 0; i < c.nodeCount; ++i)
            if (c.nodes[i].type == engine::EffectType::FrameGeneration) index = int(i);
        if (index < 0) {
            if (c.nodeCount >= engine::kMaxChainNodes || c.countOf(info->type) >= info->maxInstances ||
                impl_->layout.nextId == std::numeric_limits<uint32_t>::max()) {
                emit notice(tr("该类型节点已达上限（含禁用和未连接节点）"), true); return -1;
            }
            index = int(c.nodeCount++);
            auto& node = c.nodes[index]; node = engine::ChainNode{}; node.type = info->type;
            node.enabled = info->type != engine::EffectType::Beauty;   // beauty starts switched off
            node.viewX = float(index % 4) * 260; node.viewY = float(index / 4) * 300;
            if (info->type == engine::EffectType::NrEnhance) {
                node.nr.runtime = previous.nrRuntime; node.nr.lowLatencyPairing = previous.lowLatency;
                node.nr.residualStack = residualStack;
            }
            const uint32_t id = impl_->layout.nextId++; impl_->layout.ids[index] = id; impl_->layout.next[index] = 0;
            auto projected = std::make_unique<engine::EffectChain>();
            if (oldLayout.project(*before, *projected).accepted) {
                uint32_t predecessor = 0, next = impl_->layout.inputNext;
                while (next > 1 && info->type!=engine::EffectType::VideoDenoise) {
                    const int at = impl_->layout.indexOf(c, next);
                    const auto t = c.nodes[at].type;
                    if (t == engine::EffectType::FrameGeneration ||
                        (info->type==engine::EffectType::NrEnhance&&
                         (t==engine::EffectType::Protection||t==engine::EffectType::NrStabilizer))||
                        (info->type!=engine::EffectType::FrameGeneration&&info->type!=engine::EffectType::Exclusion&&
                         (t==engine::EffectType::VideoHdr||t==engine::EffectType::Exclusion)))break;
                    predecessor = next; next = impl_->layout.next[at];
                }
                if(info->type==engine::EffectType::NrStabilizer||info->type==engine::EffectType::Protection){
                    uint32_t current=impl_->layout.inputNext;
                    while(current>1){
                        const auto at=impl_->layout.indexOf(c,current);
                        const auto type=c.nodes[size_t(at)].type;
                        if(type==engine::EffectType::NrEnhance||
                           (info->type==engine::EffectType::NrStabilizer&&type==engine::EffectType::Protection)){
                            predecessor=current;next=impl_->layout.next[size_t(at)];
                        }
                        current=impl_->layout.next[size_t(at)];
                    }
                }
                if (predecessor == 0) impl_->layout.inputNext = id;
                else impl_->layout.next[size_t(impl_->layout.indexOf(c, predecessor))] = id;
                impl_->layout.next[index] = next;
            }
        } else c.nodes[index].enabled = true;
        impl_->draftGlobals = engine::ChainGlobalSettings::capture(pending);
        if (!impl_->revalidate(true, &previous)) {
            const auto error = impl_->validation.message; c = *before; impl_->layout = oldLayout;
            impl_->draftGlobals = oldGlobals;
            impl_->facade.setPending(previous); impl_->revalidate(); emit notice(uiText(error), true); return -1;
        }
        if (info->type == engine::EffectType::NrEnhance) impl_->selectedNr = index;
        if (info->type == engine::EffectType::Color) impl_->selectedColour = index;
        emitChainChanged(); emit settingsChanged(); return index;
    }
    if(fgType) {
        const auto before=impl_->chain;const auto previous=settings();
        auto& c=impl_->chain;
        int slot=-1;
        for(uint32_t i=0;i<c.nodeCount;++i)if(c.nodes[i].type==engine::EffectType::FrameGeneration)slot=int(i);
        if(slot<0) {
            if(c.nodeCount>=engine::kMaxChainNodes){emit notice(tr("效果链已满"),true);return -1;}
            slot=int(c.nodeCount++);c.nodes[slot]={};c.nodes[slot].type=engine::EffectType::FrameGeneration;
            c.nodes[slot].viewX=float(slot%4)*260;c.nodes[slot].viewY=float(slot/4)*300;
        }
        c.nodes[slot].enabled=true;
        c.fgMultiplier=normalizeFgMultiplier(c.fgMultiplier,fgBackend,fgCeiling);
        auto next=previous;engine::fromChain(c,next);
        next.frameGenerationBackend=fgBackend;
        if (fgBackend == engine::FrameGenerationBackend::Vfg && primaryGpuVendor() == 0x1002u) {
            next.vfgPerfOptimized = true;
            if (next.vfgQuality != 1u && next.vfgQuality != 2u)
                next.vfgQuality = 2u;
        }
        impl_->validation=engine::validateChain(c);
        if(!impl_->validation.accepted||!next.validate().empty()||
           !unavailableEffects(next).isEmpty()||
           !impl_->facade.applySettings(next,engine::runtimeOrder(c))) {
            c=before;impl_->facade.setPending(previous);impl_->validation=engine::validateChain(c);
            emit notice(tr("补帧选择未被接受，保留原设置；请检查倍率和后端能力"),true);return -1;
        }
        impl_->options=engine::PlayerOptions::from(next,engine::runtimeOrder(c));
        emit settingsChanged();emitChainChanged();return slot;
    }
    engine::EffectType wanted = engine::EffectType::NrEnhance;
    bool found = false;
    for (const auto& info : engine::effectCatalog()) {
        if (!info.hidden && utf8Of(info.id) == type) {
            wanted = info.type;
            found = true;
            break;
        }
    }
    if (!found) { emit notice(tr("未知的效果: %1").arg(type), true); return -1; }

    auto& c = impl_->chain;
    if (c.nodeCount >= engine::kMaxChainNodes) { emit notice(tr("效果链已满"), true); return -1; }
    const auto& info = engine::effectInfo(wanted);
    if (c.countOf(wanted) >= info.maxInstances) {
        emit notice(tr("%1 最多 %2 个").arg(uiText(info.label)).arg(info.maxInstances), true);
        return -1;
    }

    const auto before=c; const int selected=impl_->selectedNr,colourSelected=impl_->selectedColour;
    // Insert before a pinned tail so the validator never has to undo the edit:
    // frame generation stays last and RTX Video HDR stays in front of it.
    uint32_t insertAt = c.nodeCount;
    if (wanted != engine::EffectType::FrameGeneration) {
        for (uint32_t i = 0; i < c.nodeCount; ++i) {
            const auto& nodeInfo = engine::effectInfo(c.nodes[i].type);
            if (nodeInfo.mustBeLast||(wanted!=engine::EffectType::Exclusion&&c.nodes[i].type==engine::EffectType::Exclusion)||((wanted==engine::EffectType::Color||wanted==engine::EffectType::Beauty)&&c.nodes[i].type==engine::EffectType::VideoHdr)||
                (wanted==engine::EffectType::NrEnhance&&
                (c.nodes[i].type==engine::EffectType::Protection||c.nodes[i].type==engine::EffectType::NrStabilizer||c.nodes[i].type==engine::EffectType::VideoHdr))) { insertAt = i; break; }
        }
    }
    if(wanted==engine::EffectType::VideoDenoise)insertAt=0;
    if(wanted==engine::EffectType::NrStabilizer)
        for(uint32_t i=0;i<c.nodeCount;++i)
            if(c.nodes[i].type==engine::EffectType::NrEnhance||c.nodes[i].type==engine::EffectType::Protection)insertAt=i+1;
    for (uint32_t i = c.nodeCount; i > insertAt; --i) c.nodes[i] = c.nodes[i - 1];
    if(impl_->selectedNr>=int(insertAt))++impl_->selectedNr;
    if(impl_->selectedColour>=int(insertAt))++impl_->selectedColour;
    c.nodes[insertAt] = engine::ChainNode{};
    c.nodes[insertAt].type = wanted;
    // A new list-mode NR layer arrives switched off: adding a layer must not
    // change the picture until the user turns it on.
    c.nodes[insertAt].enabled = !(wanted == engine::EffectType::NrEnhance && c.mode == engine::ChainMode::List);
    // A beauty layer arrives with its switch and both sub-functions off: adding one
    // never changes the picture (its presets turn it on).
    if (wanted == engine::EffectType::Beauty) c.nodes[insertAt].enabled = false;
    if(wanted==engine::EffectType::Color)impl_->selectedColour=int(insertAt);
    if(wanted==engine::EffectType::NrEnhance){
        c.nodes[insertAt].nr.runtime=settings().nrRuntime;
        c.nodes[insertAt].nr.lowLatencyPairing=settings().lowLatency;
        c.nodes[insertAt].nr.residualStack=residualStack;
        impl_->selectedNr=int(insertAt);
    }
    // A new node lands below the others in node mode, in a stable column.
    c.nodes[insertAt].viewX = 40.0f + float(insertAt % 4) * 260.0f;
    c.nodes[insertAt].viewY = 40.0f + float(insertAt / 4) * 200.0f;
    ++c.nodeCount;

    const bool live=c.mode==engine::ChainMode::Node||wanted==engine::EffectType::NrEnhance||
        wanted==engine::EffectType::Color||wanted==engine::EffectType::VideoDenoise;
    if(!impl_->revalidate(live)){
        const auto error=impl_->validation.message;c=before;impl_->selectedNr=selected;
        impl_->selectedColour=colourSelected;
        impl_->revalidate();emit notice(uiText(error),true);return -1;
    }
    emitChainChanged();
    if (!impl_->validation.accepted) {
        emit notice(uiText(impl_->validation.message), true);
    } else {
        emit settingsChanged();
    }
    return int(insertAt);
}

QVariantList QmlPlayerBridge::nodeConnections() const {
    QVariantList out;
    if (impl_->chain.mode != engine::ChainMode::Node) return out;
    const auto add = [&](uint32_t from, uint32_t to) {
        if (to != engine::NodeGraphLayout::Input)
            out << QVariantMap{{"from", from}, {"to", to}};
    };
    add(0, impl_->layout.inputNext);
    for (uint32_t i = 0; i < impl_->chain.nodeCount; ++i)
        add(impl_->layout.ids[i], impl_->layout.next[i]);
    return out;
}

int QmlPlayerBridge::nodeIndexForId(uint id) const {
    return impl_->chain.mode == engine::ChainMode::Node ? impl_->layout.indexOf(impl_->chain, id) : -1;
}

int QmlPlayerBridge::duplicateNode(uint id) {
    if (impl_->chain.mode != engine::ChainMode::Node) return -1;
    auto before = std::make_unique<engine::EffectChain>(impl_->chain);
    const auto layout = impl_->layout;
    uint32_t created = 0;
    const auto result = impl_->layout.duplicate(impl_->chain, id, created);
    if (!result.accepted) { emit notice(uiText(result.message), true); return -1; }
    if (!impl_->revalidate(true)) {
        const auto error = impl_->validation.message;
        impl_->chain = *before; impl_->layout = layout; impl_->revalidate();
        emit notice(uiText(error), true); return -1;
    }
    const int index = nodeIndexForId(created);
    if (impl_->chain.nodes[index].type == engine::EffectType::NrEnhance) impl_->selectedNr = index;
    if (impl_->chain.nodes[index].type == engine::EffectType::Color) impl_->selectedColour = index;
    emitChainChanged(); emit settingsChanged(); return index;
}

bool QmlPlayerBridge::resetNode(uint id) {
    const int index = nodeIndexForId(id);
    if (index < 0) return false;
    auto& node = impl_->chain.nodes[index];
    if(node.type==engine::EffectType::NrEnhance&&node.nr.residualStack)return setNrLayerParameter(index,"resetStack",1);
    const auto before = node; const auto multiplier = impl_->chain.fgMultiplier;
    const auto strict = impl_->chain.fgStrictAdmission;
    const auto previous = impl_->facade.pendingSettings();
    const auto oldGlobals = impl_->draftGlobals;
    node = engine::ChainNode{};
    node.type = before.type; node.enabled = before.enabled;
    node.viewX = before.viewX; node.viewY = before.viewY;
    if (node.type == engine::EffectType::FrameGeneration) {
        impl_->chain.fgMultiplier = 2; impl_->chain.fgStrictAdmission = false;
    }
    if (node.type == engine::EffectType::SuperResolution) {
        const engine::EnhancementSettings defaults;
        impl_->draftGlobals.srTarget = defaults.srTarget;
        impl_->draftGlobals.videoSrQuality = defaults.videoSrQuality;
        impl_->draftGlobals.dlssSrModel = defaults.dlssSrModel;
        impl_->draftGlobals.fsrSrSharpness=defaults.fsrSrSharpness;
        impl_->draftGlobals.fsrSrVersion=defaults.fsrSrVersion;
        impl_->draftGlobals.vsrStrength=defaults.vsrStrength;
        impl_->draftGlobals.nisSharpness=defaults.nisSharpness;
        impl_->draftGlobals.srPrescale = defaults.srPrescale;
        impl_->draftGlobals.srOutput = defaults.srOutput;
        impl_->draftGlobals.smartSr = defaults.smartSr;
        impl_->draftGlobals.dualSrEnabled=false;impl_->draftGlobals.dualSrTarget=defaults.dualSrTarget;impl_->draftGlobals.dualSrQuality=defaults.dualSrQuality;
        if (previous.srSourceHeight) {  // of the open file, so not one of the globals
            auto s = previous; s.srSourceHeight = 0;
            impl_->facade.setPending(s);
        }
    }
    if (!impl_->revalidate(true, &previous)) {
        const auto error = impl_->validation.message; node = before;
        impl_->draftGlobals = oldGlobals;
        impl_->facade.setPending(previous);
        impl_->chain.fgMultiplier = multiplier; impl_->chain.fgStrictAdmission = strict; impl_->revalidate();
        emit notice(uiText(error), true); return false;
    }
    if (settings().srSourceHeight != previous.srSourceHeight) impl_->keepSrSource();
    emitChainChanged(); emit settingsChanged(); return true;
}

bool QmlPlayerBridge::connectNodes(uint from, uint to) {
    if (impl_->chain.mode != engine::ChainMode::Node) return false;
    const auto before = impl_->layout;
    const auto result = impl_->layout.connect(impl_->chain, from, to);
    if (!result.accepted) { emit notice(uiText(result.message), true); return false; }
    if (!impl_->revalidate(true)) {
        const auto error = impl_->validation.message; impl_->layout = before; impl_->revalidate();
        emit notice(uiText(error), true); return false;
    }
    emitChainChanged(); emit settingsChanged(); return true;
}

bool QmlPlayerBridge::disconnectNode(uint from) {
    if (impl_->chain.mode != engine::ChainMode::Node) return false;
    const auto before = impl_->layout;
    const auto result = impl_->layout.disconnect(impl_->chain, from);
    if (!result.accepted) { emit notice(uiText(result.message), true); return false; }
    if (!impl_->revalidate(true)) {
        const auto error = impl_->validation.message; impl_->layout = before; impl_->revalidate();
        emit notice(uiText(error), true); return false;
    }
    emitChainChanged(); emit settingsChanged(); return true;
}

bool QmlPlayerBridge::insertNodeAfter(uint id, uint after) {
    if (impl_->chain.mode != engine::ChainMode::Node) return false;
    const auto before = impl_->layout;
    const auto result = impl_->layout.insertAfter(impl_->chain, id, after);
    if (!result.accepted) { emit notice(uiText(result.message), true); return false; }
    if (!impl_->revalidate(true)) {
        const auto error = impl_->validation.message; impl_->layout = before; impl_->revalidate();
        emit notice(uiText(error), true); return false;
    }
    emitChainChanged(); emit settingsChanged(); return true;
}

int QmlPlayerBridge::duplicateNrLayer(int index){
    if (impl_->chain.mode == engine::ChainMode::Node)
        return index >= 0 && uint32_t(index) < impl_->chain.nodeCount ? duplicateNode(impl_->layout.ids[index]) : -1;
    auto& c=impl_->chain;
    if(index<0||uint32_t(index)>=c.nodeCount||c.nodes[index].type!=engine::EffectType::NrEnhance||
       c.countOf(engine::EffectType::NrEnhance)>=engine::kMaxNrInstances||c.nodeCount>=engine::kMaxChainNodes)return -1;
    const auto before=c; const int selected=impl_->selectedNr,colourSelected=impl_->selectedColour;
    const auto original=c.nodes[index];
    for(uint32_t i=c.nodeCount;i>uint32_t(index+1);--i)c.nodes[i]=c.nodes[i-1];
    c.nodes[index+1]=original;++c.nodeCount;impl_->selectedNr=index+1;
    if(impl_->selectedColour>index)++impl_->selectedColour;
    if(!impl_->revalidate(true)){
        const auto error=impl_->validation.message;c=before;impl_->selectedNr=selected;
        impl_->selectedColour=colourSelected;
        impl_->revalidate();emit notice(uiText(error),true);return -1;
    }
    emitChainChanged();emit settingsChanged();return index+1;
}

bool QmlPlayerBridge::removeEffect(int index) {
    auto& c = impl_->chain;
    if (index < 0 || uint32_t(index) >= c.nodeCount) return false;
    if(nrStackDependsOn(c,index)){
        emit notice(uiText("残差层前需要已启用的真实 NR 层"),true);return false;
    }
    const auto& info = engine::effectInfo(c.nodes[index].type);
    if (info.mustBeLast) { emit notice(tr("补帧固定为最后一步，不能删除"), true); return false; }
    const auto before=c; const int selected=impl_->selectedNr,colourSelected=impl_->selectedColour;
    const auto previousLayout = impl_->layout;
    if (c.mode == engine::ChainMode::Node) {
        const auto result = impl_->layout.remove(c, impl_->layout.ids[index]);
        if (!result.accepted) { emit notice(uiText(result.message), true); return false; }
    } else {
        for (uint32_t i = uint32_t(index); i + 1 < c.nodeCount; ++i) c.nodes[i] = c.nodes[i + 1];
        --c.nodeCount;
    }
    if(impl_->selectedNr==index)impl_->selectedNr=-1;
    else if(impl_->selectedNr>index)--impl_->selectedNr;
    if(impl_->selectedColour==index)impl_->selectedColour=-1;
    else if(impl_->selectedColour>index)--impl_->selectedColour;
    // All removals must update the running graph, including list-mode beauty.
    if(!impl_->revalidate(true)){
        const auto error=impl_->validation.message;c=before;impl_->layout=previousLayout;impl_->selectedNr=selected;
        impl_->selectedColour=colourSelected;
        impl_->revalidate();emit notice(uiText(error),true);return false;
    }
    emitChainChanged();
    emit settingsChanged();
    return true;
}

bool QmlPlayerBridge::moveEffect(int from, int to) {
    auto& c = impl_->chain;
    if (from < 0 || to < 0 || uint32_t(from) >= c.nodeCount || uint32_t(to) >= c.nodeCount) return false;
    if (c.mode == engine::ChainMode::Node) {
        if (from == to) return true;
        return insertNodeAfter(impl_->layout.ids[from], impl_->layout.ids[to]);
    }
    // The two pinned stages cannot be dragged; the UI greys them, and the
    // engine refuses them too so a script cannot route around the UI.
    if (engine::effectInfo(c.nodes[from].type).mustBeLast ||
        engine::effectInfo(c.nodes[to].type).mustBeLast) {
        emit notice(tr("补帧固定为最后一步，不能拖动"), true);
        return false;
    }
    const auto before = c;
    const auto moving = c.nodes[from];
    if (from < to) for (int i = from; i < to; ++i) c.nodes[i] = c.nodes[i + 1];
    else for (int i = from; i > to; --i) c.nodes[i] = c.nodes[i - 1];
    c.nodes[to] = moving;

    impl_->revalidate(true);
    if (!impl_->validation.accepted) {
        const auto error=impl_->validation.message;
        impl_->chain = before;
        impl_->revalidate();
        emit notice(uiText(error), true);
        return false;
    }
    const auto remap=[&](int i){
        if(i==from)return to;
        if(from<to&&i>from&&i<=to)return i-1;
        if(from>to&&i>=to&&i<from)return i+1;
        return i;
    };
    impl_->selectedNr=remap(impl_->selectedNr);
    impl_->selectedColour=remap(impl_->selectedColour);
    emitChainChanged();
    emit settingsChanged();
    return true;
}

bool QmlPlayerBridge::setEffectEnabled(int index, bool enabled) {
    auto& c = impl_->chain;
    if (index < 0 || uint32_t(index) >= c.nodeCount) return false;
    if (c.nodes[index].enabled == enabled) return true;
    if(!enabled&&nrStackDependsOn(c,index)){
        emit notice(uiText("残差层前需要已启用的真实 NR 层"),true);return false;
    }
    c.nodes[index].enabled = enabled;
    if(!impl_->revalidate(true)){
        const auto error=impl_->validation.message;c.nodes[index].enabled=!enabled;
        impl_->revalidate();emit notice(uiText(error),true);return false;
    }
    emitChainChanged();
    emit settingsChanged();
    return true;
}

bool QmlPlayerBridge::videoDenoiseEnabled() const {
    const auto* node=impl_->chain.firstOf(engine::EffectType::VideoDenoise);
    return node&&node->enabled;
}

void QmlPlayerBridge::setVideoDenoiseEnabled(bool enabled) {
    auto& chain=impl_->chain;
    if(const auto* node=chain.firstOf(engine::EffectType::VideoDenoise))
        setEffectEnabled(int(node-chain.nodes.data()),enabled);
    else if(enabled)
        addEffect(QStringLiteral("video-denoise"));
}

QVariantMap QmlPlayerBridge::videoDenoiseParams() const {
    const auto* node=impl_->chain.firstOf(engine::EffectType::VideoDenoise);
    const auto defaults=engine::VideoDenoiseSettings{};
    const auto& values=node?node->videoDenoise:defaults;
    return {{"luma",values.luma},{"chroma",values.chroma}};
}

bool QmlPlayerBridge::setVideoDenoiseStrength(const QString& channel,double value) {
    auto* node=impl_->chain.firstOf(engine::EffectType::VideoDenoise);
    if(!node||!std::isfinite(value)||value<0||value>1)return false;
    auto& controls=node->videoDenoise;
    const auto before=controls;
    if(channel==QLatin1String("luma"))controls.luma=float(value);
    else if(channel==QLatin1String("chroma"))controls.chroma=float(value);
    else return false;
    if(controls==before)return true;
    const bool wasValid=chainValid();
    if(!impl_->revalidate(true)){
        const auto error=impl_->validation.message;
        controls=before;
        impl_->revalidate();
        emit notice(uiText(error),true);
        return false;
    }
    emit settingsChanged();
    emitParameterChanged(&QmlPlayerBridge::videoDenoiseChanged,wasValid);
    return true;
}

bool QmlPlayerBridge::nrAnyEnabled() const {
    const auto& c=impl_->chain;
    for(uint32_t i=0;i<c.nodeCount;++i)if(c.nodes[i].type==engine::EffectType::NrEnhance&&c.nodes[i].enabled)return true;
    return false;
}
bool QmlPlayerBridge::setAllNrEnabled(bool enabled) {
    auto& c=impl_->chain;const auto before=c;
    std::vector<uint32_t> layers;
    for(uint32_t i=0;i<c.nodeCount;++i)if(c.nodes[i].type==engine::EffectType::NrEnhance)layers.push_back(i);
    if(layers.empty())return false;
    auto& restore=impl_->nrMasterRestore;
    if(!enabled){
        restore.clear();
        for(const auto i:layers){restore.push_back(c.nodes[i].enabled);c.nodes[i].enabled=false;}
    }else{
        // Layers added or removed since the switch went off: no faithful restore,
        // so every layer comes back on. Same when nothing was on to begin with.
        const bool faithful=restore.size()==layers.size()&&std::find(restore.begin(),restore.end(),true)!=restore.end();
        for(size_t k=0;k<layers.size();++k)c.nodes[layers[k]].enabled=faithful?bool(restore[k]):true;
    }
    if(!impl_->revalidate(true)){
        const auto error=impl_->validation.message;c=before;impl_->revalidate();
        emit notice(uiText(error),true);emitChainChanged();return false;
    }
    veyra::log::info("ui-nr",std::format("master switch {} layers={}",enabled?"on":"off",layers.size()));
    emitChainChanged();emit settingsChanged();
    return true;
}

QVariantMap QmlPlayerBridge::nodeAnchors() const { return impl_->anchors; }
bool QmlPlayerBridge::setNodeAnchor(const QString& key, double x, double y) {
    if ((key != QLatin1String("input") && key != QLatin1String("flow") && key != QLatin1String("output")) ||
        !std::isfinite(x) || !std::isfinite(y) || std::abs(x) > 1000000 || std::abs(y) > 1000000) return false;
    impl_->anchors[key] = QVariantMap{{"x", x}, {"y", y}};
    if (!impl_->anchorsFile.empty()) {
        QFile file(QString::fromStdWString(impl_->anchorsFile.wstring()));
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            file.write(QJsonDocument(QJsonObject::fromVariantMap(impl_->anchors)).toJson(QJsonDocument::Compact));
        else veyra::log::warn("ui-node", "node anchor positions not saved");
    }
    emit nodeAnchorsChanged();
    return true;
}
bool QmlPlayerBridge::setEffectPosition(int index, double x, double y) {
    auto& c = impl_->chain;
    if (index < 0 || uint32_t(index) >= c.nodeCount || !std::isfinite(x) || !std::isfinite(y) ||
        std::abs(x) > 1000000 || std::abs(y) > 1000000) return false;
    c.nodes[index].viewX = float(x);
    c.nodes[index].viewY = float(y);
    // Positions never affect the picture, so this deliberately does not
    // revalidate or touch the engine: dragging a node must not cost a rebuild.
    emitChainChanged();
    return true;
}

QVariantMap QmlPlayerBridge::effectDescriptor(const QString& type) const {
    for (const auto& info : engine::effectCatalog()) {
        if (utf8Of(info.id) != type) continue;
        QVariantMap out;
        out["id"] = utf8Of(info.id);
        out["label"] = uiText(info.label);
        out["maxInstances"] = int(info.maxInstances);
        out["repeatable"] = info.repeatable;
        out["mustBeLast"] = info.mustBeLast;
        out["justBeforeLast"] = info.justBeforeLast;
        out["changesResolution"] = info.changesResolution;
        out["experimental"] = info.experimental;
        return out;
    }
    return {};
}

// --- presets ----------------------------------------------------------------
bool QmlPlayerBridge::applyPresetIndex(int index) {
    if (index < 0 || size_t(index) >= impl_->facade.presets().entries().size()) return false;
    const auto mode = impl_->chain.mode;
    const auto& entry = impl_->facade.presets().entries()[size_t(index)];
    if (entry.kind != mode) { emit notice(tr("请先切换到预设对应的编辑模式"), true); return false; }
    const auto previous = impl_->facade.pendingSettings();
    const auto oldGlobals = impl_->draftGlobals;
    auto nextGlobals = oldGlobals;
    auto settings = previous;
    auto candidate = impl_->chain;
    const auto oldLayout = impl_->layout;
    auto nextLayout = oldLayout;
    engine::ChainValidation validation;
    if (mode == engine::ChainMode::Node) {
        auto document = std::make_unique<engine::NodeEditorDocument>();
        document->nodes = candidate; document->layout = nextLayout; document->globals = oldGlobals;
        validation = engine::PresetLibrary::applyToEditor(entry, *document, settings);
        if (validation.accepted)
            engine::moveLegacyExclusionToFrameGeneration(document->nodes, &document->layout);
        candidate = document->nodes; nextLayout = document->layout;
        nextGlobals = document->globals.value_or(engine::ChainGlobalSettings::capture(settings));
        // Keep the facade on accepted values until revalidate projects the new
        // document. Audio/non-chain preset fields are retained in this copy.
        engine::fromChain(impl_->activeRuntime(), settings);
        // Custom: the static HDR output tuning rides in the globals block this call
        // re-derives, so preserve the values this commit is carrying.
        const auto keepCurve = settings.hdrCurve;
        const auto keepMetadata = settings.hdrMetadata;
        engine::ChainGlobalSettings::capture(previous).apply(settings);
        settings.hdrCurve = keepCurve; settings.hdrMetadata = keepMetadata;
    } else {
        validation = engine::PresetLibrary::applyToChain(entry, candidate, settings);
        if (validation.accepted && engine::moveLegacyExclusionToFrameGeneration(candidate))
            engine::fromChain(candidate, settings);
    }
    if (!validation.accepted) { emit notice(uiText(validation.message), true); return false; }
    if (vfgPerfOptimizedLocked()) {
        settings.vfgPerfOptimized = true;
        nextGlobals.vfgPerfOptimized = true;
    }
    if (const auto error = settings.validate(); !error.empty()) {
        veyra::log::error("qml-preset", error);
        emit notice(tr("预设参数无效，已保留原状态"), true); return false;
    }
    // Partial presets do not change the current editing target. Colour-only
    // insertion/removal can shift NR indices, so retain the instance ordinal.
    const auto remapSelection = [&](int selected, engine::EffectType type) {
        if (entry.contents & engine::presetContentMask(engine::PresetContent::Chain)) return -1;
        if (selected < 0) return -1;
        uint32_t ordinal = 0;
        for (int i = 0; i < selected; ++i) if (impl_->chain.nodes[i].type == type) ++ordinal;
        for (uint32_t i = 0; i < candidate.nodeCount; ++i) {
            if (candidate.nodes[i].type != type) continue;
            if (ordinal == 0) return int(i);
            --ordinal;
        }
        return -1;
    };
    const int selectedNr = remapSelection(impl_->nrIndex(), engine::EffectType::NrEnhance);
    const int selectedColour = remapSelection(impl_->colourIndex(), engine::EffectType::Color);
    auto oldChain = std::make_unique<engine::EffectChain>(impl_->chain);
    impl_->chain = candidate;
    impl_->layout = nextLayout;
    if (mode == engine::ChainMode::Node) {
        impl_->draftGlobals = nextGlobals;
        engine::ChainGlobalSettings::capture(previous).apply(settings);
    }
    const bool clearSmooth = settings.fgSmooth && settings.content != engine::ContentRate::Capture60To30;
    if (clearSmooth) settings.fgSmooth = false;
    impl_->facade.setPending(settings);
    if (!impl_->revalidate(true, &previous)) {
        const auto error = impl_->validation.message; impl_->chain = *oldChain; impl_->layout = oldLayout;
        impl_->draftGlobals = oldGlobals;
        impl_->facade.setPending(previous); impl_->revalidate();
        emit notice(uiText(error), true); return false;
    }
    impl_->selectedNr = selectedNr;
    impl_->selectedColour = selectedColour;
    impl_->lastAppliedPresetName=entry.name;
    impl_->rememberPresetPreferences(entry, this->settings(), clearSmooth);
    if (!impl_->restoringSourcePreset && impl_->prefBool("sourcePresetMemory", false)) {
        const QString kind = sourceKind();
        if (!kind.isEmpty()) {
            auto map = impl_->prefs.value(QStringLiteral("sourcePresets")).toMap();
            map[kind] = QStringLiteral("preset:") + utf8Of(entry.name);
            impl_->prefs[QStringLiteral("sourcePresets")] = map;
            impl_->prefsSaveTimer->start();
        }
    }
    emit settingsChanged();
    emitChainChanged();
    return true;
}

QVariantList QmlPlayerBridge::scenarioPresets() const {
    return {
        QVariantMap{{"id", "pure"}, {"label", tr("纯净原画")}, {"note", tr("零处理直通，最低延迟，适合核对原画基准")}},
        QVariantMap{{"id", "console30"}, {"label", tr("主机 30 帧 → 流畅 60 帧")}, {"note", tr("PS5 / Switch / Xbox 推荐：固定 60→30 去重 + 2X 补帧 + GTA6 准心/HUD 保护")}},
        QVariantMap{{"id", "consoleRemaster"}, {"label", tr("主机高清重制")}, {"note", tr("画质与流畅兼顾：4K 超分 + 1 层性能 NR + 2X 补帧")}},
        QVariantMap{{"id", "cinema"}, {"label", tr("电影 / 番剧质感增强")}, {"note", tr("适合 24/30 帧影视：4K 超分 + 1 层 NR + 柔和防闪烁")}},
        QVariantMap{{"id", "esports"}, {"label", tr("低延迟竞技采集")}, {"note", tr("无补帧零拖影：轻度超分 + 低延迟队列，极致跟手")}},
        QVariantMap{{"id", "efficient"}, {"label", tr("中端显卡 / 笔记本省性能")}, {"note", tr("2K 轻载超分 + 性能模型 + 2X 省载补帧 + 省性能送显")}}
    };
}

bool QmlPlayerBridge::applyScenarioPreset(const QString& id) {
    if (impl_->chain.mode == engine::ChainMode::Node) setNodeMode(0);
    const auto caps = effectCapabilities();
    const auto capOk = [&](const char* key) { return caps.value(QLatin1String(key)).toMap().value(QStringLiteral("available")).toBool(); };
    const auto bestFg = [&]() -> std::optional<engine::FrameGenerationBackend> {
        if (capOk("vfg")) return engine::FrameGenerationBackend::Vfg;
        if (capOk("dlss")) return engine::FrameGenerationBackend::Dlss;
        if (capOk("fsr4")) return engine::FrameGenerationBackend::Fsr4;
        if (capOk("fsr3")) return engine::FrameGenerationBackend::Fsr;
        if (capOk("amdfrc")) return engine::FrameGenerationBackend::AmdFrc;
        if (capOk("xess")) return engine::FrameGenerationBackend::XeSS;
        return std::nullopt;
    };
    const auto bestNr = [&]() -> std::optional<engine::NrRuntime> {
        if (capOk("nr2")) return engine::NrRuntime::Ampere;
        if (capOk("nr3")) return engine::NrRuntime::NvidiaOriginal;
        if (capOk("nr4")) return engine::NrRuntime::LmxxfAmd;
        return std::nullopt;
    };
    const auto srOk = [&](uint32_t q) {
        return caps.value("sr" + QString::number(q)).toMap().value(QStringLiteral("available")).toBool();
    };
    const auto bestSr = [&]() -> std::optional<uint32_t> {
        const auto gpu = effectGpu();
        if (gpu.vendor == 0x10de && gpu.rtx && srOk(engine::kDefaultVideoSrQuality))
            return engine::kDefaultVideoSrQuality;
        const engine::VideoSrAvailability srAvail{
            srOk(engine::kDefaultVideoSrQuality), srOk(engine::kVideoSrFsr),
            srOk(engine::kVideoSrNis), srOk(engine::kVideoSrAmf10),
            srOk(engine::kVideoSrXess), srOk(engine::kVideoSrFsr4), srOk(0)};
        const uint32_t picked = engine::restoredVideoSrQuality(
            engine::kDefaultVideoSrQuality, false, srAvail, gpu.vendor, gpu.rtx);
        return srOk(picked) ? std::optional<uint32_t>(picked) : std::nullopt;
    }();
    const auto previous = impl_->facade.pendingSettings();
    auto s = previous;
    s.nr = false; s.sr = false; s.multiplier = 1;
    s.videoHdr.enabled = false; s.color.enabled = false;
    s.videoDenoiseEnabled = false; s.antiAlias.enabled = false;
    s.nrLayerCount = 0; s.nrHoldStrength = 0.0f; s.nrReuse = engine::NrReuseMode::Off;
    s.lowLatency = false; s.smartSr = false; s.dualSrEnabled = false;
    s.srTarget = pipeline::SrTarget::Uhd4K;
    if (bestSr) s.videoSrQuality = *bestSr;
    s.hudProtect = engine::HudProtectMode::Off;
    s.content = engine::ContentRate::Transport;

    QString title;
    bool nrPerf = true;
    engine::NrAntiFlicker nrFlicker = engine::NrAntiFlicker::Off;
    bool wantLowQueue = false;
    bool wantFastPresent = false;

    if (id == QLatin1String("pure")) {
        title = tr("纯净原画");
    } else if (id == QLatin1String("console30")) {
        title = tr("主机 30 帧 → 流畅 60 帧");
        s.content = engine::ContentRate::Capture60To30Original;
        s.hudProtect = engine::HudProtectMode::Center;
        if (const auto fg = bestFg()) {
            s.frameGenerationBackend = *fg;
            s.multiplier = 2;
            if (*fg == engine::FrameGenerationBackend::Vfg) s.vfgQuality = 2;
        }
    } else if (id == QLatin1String("consoleRemaster")) {
        title = tr("主机高清重制");
        s.sr = bestSr.has_value();
        if (const auto nr = bestNr()) { s.nr = true; s.nrRuntime = *nr; nrPerf = true; }
        if (const auto fg = bestFg()) {
            s.frameGenerationBackend = *fg;
            s.multiplier = 2;
            if (*fg == engine::FrameGenerationBackend::Vfg) s.vfgQuality = 1;
        }
    } else if (id == QLatin1String("cinema")) {
        title = tr("电影 / 番剧质感增强");
        s.sr = bestSr.has_value();
        if (const auto nr = bestNr()) { s.nr = true; s.nrRuntime = *nr; nrPerf = false; nrFlicker = engine::NrAntiFlicker::Flow; }
    } else if (id == QLatin1String("esports")) {
        title = tr("低延迟竞技采集");
        s.sr = bestSr.has_value();
        s.lowLatency = true;
        wantLowQueue = true;
    } else if (id == QLatin1String("efficient")) {
        title = tr("中端显卡 / 笔记本省性能");
        s.sr = bestSr.has_value();
        s.srTarget = pipeline::SrTarget::Qhd;
        if (const auto nr = bestNr()) { s.nr = true; s.nrRuntime = *nr; nrPerf = true; }
        if (const auto fg = bestFg()) {
            s.frameGenerationBackend = *fg;
            s.multiplier = 2;
            if (*fg == engine::FrameGenerationBackend::Vfg) s.vfgQuality = 0;
        }
        s.amdFlowHalfResolution = true;
        wantFastPresent = true;
    } else {
        return false;
    }

    auto candidate = engine::toChain(s);
    for (uint32_t i = 0; i < candidate.nodeCount; ++i) {
        if (candidate.nodes[i].type == engine::EffectType::NrEnhance) {
            candidate.nodes[i].nr.model.performance = nrPerf;
            candidate.nodes[i].nr.antiFlicker = nrFlicker;
            candidate.nodes[i].nr.temporal = nrFlicker != engine::NrAntiFlicker::Off;
        }
    }
    engine::fromChain(candidate, s);
    const bool clearSmooth = s.fgSmooth && s.content != engine::ContentRate::Capture60To30;
    if (clearSmooth) s.fgSmooth = false;
    auto oldChain = std::make_unique<engine::EffectChain>(impl_->chain);
    impl_->chain = candidate;
    impl_->facade.setPending(s);
    if (!impl_->revalidate(true, &previous)) {
        const auto error = impl_->validation.message;
        impl_->chain = *oldChain;
        impl_->facade.setPending(previous);
        impl_->revalidate();
        emit notice(uiText(error), true);
        return false;
    }
    impl_->selectedNr = -1;
    impl_->selectedColour = -1;
    impl_->lastAppliedPresetName = wideOf(title);
    impl_->prefs[QStringLiteral("contentRate")] = int(this->settings().content);
    impl_->prefs[QStringLiteral("nrHoldStrength")] = double(this->settings().nrHoldStrength);
    impl_->prefs[QStringLiteral("nrReuse")] = int(this->settings().nrReuse);
    if (clearSmooth) impl_->prefs[QStringLiteral("fgSmooth")] = false;
    impl_->prefs[QStringLiteral("hudProtect")] = int(this->settings().hudProtect);
    if (wantLowQueue) setFgLowQueue(true);
    if (wantFastPresent) setPreference(QStringLiteral("presentScaling"), QStringLiteral("fast"));
    if (!impl_->restoringSourcePreset && impl_->prefBool("sourcePresetMemory", false)) {
        const QString kind = sourceKind();
        if (!kind.isEmpty()) {
            auto map = impl_->prefs.value(QStringLiteral("sourcePresets")).toMap();
            map[kind] = QStringLiteral("scenario:") + id;
            impl_->prefs[QStringLiteral("sourcePresets")] = map;
        }
    }
    impl_->prefsSaveTimer->start();
    emit settingsChanged();
    emitChainChanged();
    emit notice(tr("已应用方案「%1」").arg(title), false);
    return true;
}

void QmlPlayerBridge::enqueueExportFile(const QString& input,const QString& output) {
    if(!QFileInfo(input).isFile()){emit notice(tr("队列输入文件不存在"),true);return;}
    impl_->exportQueue.addFile(input,output);emit exportChanged();
}
void QmlPlayerBridge::addExportFiles(const QStringList& paths) {
    for(const auto& path:paths){const auto url=QUrl(path);const QString file=url.isLocalFile()?url.toLocalFile():path;
        if(QFileInfo(file).isFile())impl_->exportQueue.addFile(file);
        else emit notice(tr("无法添加文件：%1").arg(file),true);
    }
    emit exportChanged();
}
void QmlPlayerBridge::addExportFilesDialog() {
    addExportFiles(QFileDialog::getOpenFileNames(nullptr,tr("加入导出队列"),QString(),
        tr("视频文件 (*.mp4 *.mkv *.mov *.avi *.webm *.ts *.m2ts);;所有文件 (*)")));
}
bool QmlPlayerBridge::selectExportPreset(int index) {
    if (index == -1) {
        impl_->exportPresetName.clear();
    } else {
        const auto& entries = impl_->facade.presets().entries();
        if (index < 0 || size_t(index) >= entries.size() || entries[size_t(index)].kind == engine::ChainMode::Node)
            return false;
        impl_->exportPresetName = entries[size_t(index)].name;
    }
    emit exportChanged();
    return true;
}

bool QmlPlayerBridge::savePresetAs(const QString& name, int contentsMask, bool nodeMode) {
    if (name.isEmpty()) { emit notice(tr("预设需要一个名字"), true); return false; }
    if (nodeMode != (impl_->chain.mode == engine::ChainMode::Node)) {
        emit notice(tr("请先切换到要保存的编辑模式"), true); return false;
    }
    engine::PresetEntry entry;
    entry.name = wideOf(name);
    entry.kind = nodeMode ? engine::ChainMode::Node : engine::ChainMode::List;
    entry.contents = uint32_t(contentsMask);
    entry.chain = impl_->chain;
    entry.globals=engine::ChainGlobalSettings::capture(impl_->facade.pendingSettings());
    entry.color = impl_->facade.pendingSettings().color;
    entry.fg.multiplier = impl_->facade.pendingSettings().multiplier;
    entry.fg.backend = impl_->facade.pendingSettings().frameGenerationBackend;
    entry.fg.vfgQuality = impl_->facade.pendingSettings().vfgQuality;
    entry.audioSync = impl_->facade.pendingSettings().audioSync;
    entry.audioOffsetMs = impl_->facade.pendingSettings().audioOffsetMs;
    if (nodeMode) {
        entry.nodeConfiguration = impl_->currentSession().configurations[1];
        entry.chain = entry.nodeConfiguration->chain;
        if (const auto* color = impl_->chain.firstOf(engine::EffectType::Color)) {
            entry.color = color->color; entry.color.enabled = color->enabled;
        }
        entry.fg.multiplier = uint32_t(fgMultiplier());
        entry.fg.backend = impl_->draftGlobals.fgBackend;
        entry.fg.vfgQuality = impl_->draftGlobals.vfgQuality;
        entry.globals=impl_->draftGlobals;
    }
    entry.flow = engine::PresetFlowSettings::capture(settings());
    if (entry.contents & (engine::presetContentMask(engine::PresetContent::Chain) |
                          engine::presetContentMask(engine::PresetContent::FrameGeneration) |
                          engine::presetContentMask(engine::PresetContent::Flow)))
        entry.tuning = engine::PresetTuning::capture(settings());
    const bool ok = impl_->facade.savePreset(entry, false);
    if (ok) emit presetsChanged();
    else emit notice(tr("保存预设失败: %1").arg(uiText(impl_->facade.error())), true);
    return ok;
}

bool QmlPlayerBridge::deletePreset(int index) {
    if (index < 0 || size_t(index) >= impl_->facade.presets().entries().size()) return false;
    const auto& entry = impl_->facade.presets().entries()[size_t(index)];
    if (entry.builtin) { emit notice(tr("内置预设不能删除，可以另存一份"), true); return false; }
    const bool selected = impl_->exportPresetName == entry.name;
    const bool ok = impl_->facade.presets().erase(size_t(index));
    if (ok) {
        if (selected) { impl_->exportPresetName.clear(); emit exportChanged(); }
        emit presetsChanged();
    }
    return ok;
}

bool QmlPlayerBridge::renamePreset(int index, const QString& name) {
    if (index < 0 || size_t(index) >= impl_->facade.presets().entries().size()) return false;
    const bool selected = impl_->exportPresetName == impl_->facade.presets().entries()[size_t(index)].name;
    const bool ok = impl_->facade.presets().rename(size_t(index), wideOf(name));
    if (ok) {
        if (selected) { impl_->exportPresetName = wideOf(name); emit exportChanged(); }
        emit presetsChanged();
    }
    return ok;
}

QVariantList QmlPlayerBridge::presetSaveParts() const {
    // What a preset would contain right now, part by part, so the save dialog can
    // list it before the user names anything. `meaningful` marks the parts that are
    // not at defaults, which is what makes "will be saved" honest.
    const auto s = settings();
    QVariantList out;
    auto add = [&](const char* id, const QString& label, const QString& summary, bool meaningful) {
        QVariantMap item;
        item["id"] = QString::fromUtf8(id);
        item["label"] = label;
        item["summary"] = summary;
        item["meaningful"] = meaningful;
        out << item;
    };
    QStringList chainParts;
    for (uint32_t i = 0; i < impl_->chain.nodeCount; ++i)
        chainParts << uiText(engine::effectInfo(impl_->chain.nodes[i].type).label);
    const bool tunedChain = s.vsrStrength != 100 || s.nisSharpness != 25 || s.nrReuse != engine::NrReuseMode::Off;
    add("chain", tr("效果链"),
        chainParts.isEmpty() ? (tunedChain ? tr("自定义") : tr("空")) : chainParts.join(QStringLiteral(" → ")),
        impl_->chain.nodeCount > 0 || tunedChain);
    add("color", tr("色彩"), s.color.enabled ? tr("已启用") : tr("未启用"), s.color.enabled);
    auto fg = engine::PresetTuning::capture(s);
    fg.nrReuse = engine::NrReuseMode::Off;
    fg.amdFlowObject = fg.amdFlowPyramid = false;
    add("fg", tr("补帧"),
        s.multiplier > 1 ? QStringLiteral("%1X").arg(s.multiplier) : tr("关闭", "off"),
        s.multiplier > 1 || s.fgStrictAdmission || fg != engine::PresetTuning{} ||
            s.vfgFlowResolution != engine::kDefaultVfgFlowResolution ||
            s.vfgHighFlowResolution != engine::kDefaultVfgFlowResolution || !s.vfgPerfOptimized);
    add("audio", tr("声音"),
        s.audioSync == engine::AudioSyncMode::Off ? tr("关闭", "off") :
        s.audioSync == engine::AudioSyncMode::Manual || s.audioOffsetMs != 0 ?
            tr("偏移 %1 ms").arg(s.audioOffsetMs) : tr("默认"),
        s.audioOffsetMs != 0 || s.audioSync != engine::AudioSyncMode::Automatic);
    const QStringList flowNames{QStringLiteral("NVIDIA NVOF"), tr("AMD 光流"), QStringLiteral("GPU DIS")};
    const QStringList qualityNames{tr("性能"), tr("平衡"), tr("质量")};
    const auto content=engine::currentContentRate(s.content);
    const auto cadenceName=content==engine::ContentRate::Transport?tr("去重关闭"):
        content==engine::ContentRate::Capture60To30?tr("60→30（兼容自动去重）"):
        engine::isCaptureHalfRate(content)?QStringLiteral("60→30"):tr("自动去除");
    QString flowSummary = flowNames.value(int(s.opticalFlowBackend)) + QStringLiteral(" · ") +
        qualityNames.value(int(s.flow)) + QStringLiteral(" · ") + cadenceName;
    if (s.opticalFlowBackend == engine::OpticalFlowBackend::AmdFidelityFx && s.amdFlowHalfResolution)
        flowSummary += QStringLiteral(" · ") + tr("半分辨率");
    add("flow", tr("光流与去除重复帧"), flowSummary,
        engine::PresetFlowSettings::capture(s) != engine::PresetFlowSettings{} || s.amdFlowPyramid || s.amdFlowObject);
    return out;
}

int QmlPlayerBridge::defaultPresetIndex() const {
    const auto index = impl_->facade.presets().defaultIndex();
    return index.has_value() ? int(*index) : -1;
}

bool QmlPlayerBridge::setDefaultPreset(int index) {
    if (index < -1 || (index >= 0 && size_t(index) >= impl_->facade.presets().entries().size())) return false;
    const bool ok = index == -1 ? impl_->facade.presets().clearDefault()
                                : impl_->facade.presets().setDefault(size_t(index));
    if (ok) emit presetsChanged();
    else emit notice(tr("默认预设保存失败：") + uiText(impl_->facade.presets().error()), true);
    return ok;
}

bool QmlPlayerBridge::duplicatePreset(int index) {
    if (index < 0 || size_t(index) >= impl_->facade.presets().entries().size()) return false;
    const bool ok = impl_->facade.presets().duplicate(size_t(index));
    if (ok) emit presetsChanged();
    return ok;
}

void QmlPlayerBridge::refreshRecentFiles() {
    impl_->facade.refreshRecentFiles();
    emit recentFilesChanged();
}
void QmlPlayerBridge::clearRecentFiles() {
    if (!impl_->facade.clearRecentFiles()) {
        emit notice(uiText(impl_->facade.error()), true);
        return;
    }
    emit recentFilesChanged();
}



} // namespace veyra::ui
