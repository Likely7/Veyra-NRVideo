// QML bridge: Colour responsibilities.
#include "veyra/engine/EnhancementSettings.h"
#include "../QmlPlayerBridge_p.h"

namespace veyra::ui {
// --- colour ------------------------------------------------------------------
double QmlPlayerBridge::colorExposure() const { return selectedColourSettings().exposure; }
void QmlPlayerBridge::setColorExposure(double v) {
    setColourParameter(QStringLiteral("exposure"),v);
}
double QmlPlayerBridge::colorContrast() const { return selectedColourSettings().contrast; }
void QmlPlayerBridge::setColorContrast(double v) {
    setColourParameter(QStringLiteral("contrast"),v);
}
double QmlPlayerBridge::colorSaturation() const { return selectedColourSettings().saturation; }
void QmlPlayerBridge::setColorSaturation(double v) {
    setColourParameter(QStringLiteral("saturation"),v);
}
double QmlPlayerBridge::colorTemperature() const { return selectedColourSettings().temperature; }
void QmlPlayerBridge::setColorTemperature(double v) {
    setColourParameter(QStringLiteral("temperature"),v);
}

void QmlPlayerBridge::resetCurrentPage() {
    // Reset only the enhancement settings this page edits. Presets, recent files,
    // the capture session and the export selection are deliberately untouched.
    auto s = settings();
    s.nr = false; s.sr = false; s.multiplier = 1;
    s.lowLatency = false; s.nrTemporal = false;
    s.nrLayers = {}; s.nrLayerCount = 0;
    s.model = engine::NrSettings{};
    s.residual = engine::ResidualSettings{};
    s.protection = engine::ProtectionSettings{};
    s.exclusion = engine::ProtectionSettings{};
    s.nrHoldStrength=0;
    s.color = engine::ColorSettings{};
    s.additionalColors = {}; s.additionalColorCount = 0;
    s.antiAlias = engine::AntiAliasSettings{}; s.additionalAntiAlias = {}; s.additionalAntiAliasCount = 0;
    s.beauty = engine::BeautySettings{}; s.additionalBeauty = {}; s.additionalBeautyCount = 0; s.beautyDetection = {};
    s.videoHdr = engine::VideoHdrSettings{};
    const auto before=impl_->chain; const auto selected=impl_->selectedNr;
    const auto oldLayout = impl_->layout;
    const auto selectedColour=impl_->selectedColour;
    impl_->chain=engine::toChain(s); impl_->selectedNr=-1; impl_->selectedColour=-1;
    impl_->chain.mode = before.mode;
    if (before.mode == engine::ChainMode::Node) {
        const auto initialized = impl_->layout.initialize(impl_->chain);
        if (!initialized.accepted) {
            impl_->chain = before; impl_->layout = oldLayout;
            impl_->selectedNr = selected; impl_->selectedColour = selectedColour;
            emit notice(uiText(initialized.message), true); return;
        }
        impl_->initializeDefaultNodePositions();
    }
    if(!impl_->revalidate(true)){
        const auto error=impl_->validation.message;
        impl_->chain=before;impl_->layout=oldLayout;impl_->selectedNr=selected;impl_->selectedColour=selectedColour;impl_->revalidate();
        emit notice(uiText(error),true);
    }
    emit settingsChanged();
    emitChainChanged();
}


// --- colour page -------------------------------------------------------------
// One table of the parameters the engine actually carries, so a control can only
// exist for a real field, and the UI can build itself from this catalogue.
namespace {
struct ColourParam {
    const char* name;
    const char* label;
    const char* group;
    float minimum, maximum, step;
};
// Names match ColorSettings' own members; the mixer bands are indexed.
const ColourParam kColourParams[] = {
    {"exposure",      "Exposure (EV)",    "Light",       -5,     5,   0.05f},
    {"contrast",      "Contrast",        "Light",      -100,   100,   1},
    {"highlights",    "Highlights",          "Light",      -100,   100,   1},
    {"shadows",       "Shadows",          "Light",      -100,   100,   1},
    {"whites",        "White",          "Light",      -100,   100,   1},
    {"blacks",        "Blacks",          "Light",      -100,   100,   1},
    {"texture",       "Texture",          "Effects",    -100,   100,   1},
    {"clarity",       "Clarity",        "Effects",    -100,   100,   1},
    {"dehaze",        "Dehaze",        "Effects",    -100,   100,   1},
    {"temperature",   "Temperature (relative)",  "Color",    -100,   100,   1},
    {"tint",          "Tint",          "Color",    -100,   100,   1},
    {"vibrance",      "Vibrance",    "Color",    -100,   100,   1},
    {"saturation",    "Saturation",        "Color",    -100,   100,   1},
    {"paramHighlights","Parametric highlights",   "Curves",    -100,   100,   1},
    {"paramLights",   "Parametric lights",    "Curves",    -100,   100,   1},
    {"paramDarks",    "Parametric darks",    "Curves",    -100,   100,   1},
    {"paramShadows",  "Parametric shadows",    "Curves",    -100,   100,   1},
    {"splitHighlights","Split highlights",     "Curves", -100,  100,   1},
    {"splitMidtones", "Split midtones",    "Curves", -100,  100,   1},
    {"splitShadows",  "Split shadows",      "Curves", -100,  100,   1},
    {"gradingBlending","Blending",         "Color grading",   0,   100,   1},
    {"gradingBalance","Balance",          "Color grading", -100,   100,   1},
    {"calibrationShadowTint","Shadow tint","Calibrate",    -100,   100,   1},
    {"lutStrength",   "LUT strength",      "LUT",        0,   100,   1},
};

float* colourScalar(engine::ColorSettings& c, const char* name) {
    const std::string_view n{name};
    if (n == "exposure") return &c.exposure;
    if (n == "contrast") return &c.contrast;
    if (n == "highlights") return &c.highlights;
    if (n == "shadows") return &c.shadows;
    if (n == "whites") return &c.whites;
    if (n == "blacks") return &c.blacks;
    if (n == "texture") return &c.texture;
    if (n == "clarity") return &c.clarity;
    if (n == "dehaze") return &c.dehaze;
    if (n == "temperature") return &c.temperature;
    if (n == "tint") return &c.tint;
    if (n == "vibrance") return &c.vibrance;
    if (n == "saturation") return &c.saturation;
    if (n == "paramHighlights") return &c.paramHighlights;
    if (n == "paramLights") return &c.paramLights;
    if (n == "paramDarks") return &c.paramDarks;
    if (n == "paramShadows") return &c.paramShadows;
    if (n == "splitHighlights") return &c.splitHighlights;
    if (n == "splitMidtones") return &c.splitMidtones;
    if (n == "splitShadows") return &c.splitShadows;
    if (n == "gradingBlending") return &c.gradingBlending;
    if (n == "gradingBalance") return &c.gradingBalance;
    if (n == "calibrationShadowTint") return &c.calibrationShadowTint;
    if (n == "lutStrength") return &c.lutStrength;
    // Array parameters retain the existing engine units; no UI-only mirrors.
    const auto parts=QString::fromUtf8(name).split('.');
    bool ok=false;
    const int index=parts.size()>=2?parts[1].toInt(&ok):-1;
    if(!ok||index<0)return nullptr;
    if(parts.size()==2){
        if(index<engine::kColorMixerBands){
            if(parts[0]=="mixerHue")return &c.mixerHue[index];
            if(parts[0]=="mixerSaturation")return &c.mixerSaturation[index];
            if(parts[0]=="mixerLuminance")return &c.mixerLuminance[index];
            if(parts[0]=="blackWhiteMix")return &c.blackWhiteMix[index];
        }
        if(index<3){
            if(parts[0]=="calibrationHue")return &c.calibrationHue[index];
            if(parts[0]=="calibrationSaturation")return &c.calibrationSaturation[index];
        }
    }
    if(parts.size()==3&&parts[0]=="grading"&&index<engine::kColorGradingZones){
        if(parts[2]=="hue")return &c.grading[index].hue;
        if(parts[2]=="saturation")return &c.grading[index].saturation;
        if(parts[2]=="luminance")return &c.grading[index].luminance;
    }
    return nullptr;
}
} // namespace

QVariantList QmlPlayerBridge::colourParameters() const {
    QVariantList out;
    engine::ColorSettings defaults;
    for (const auto& p : kColourParams) {
        QVariantMap item;
        item["name"] = QString::fromUtf8(p.name);
        item["label"] = uiText(std::string_view(p.label));
        item["group"] = uiText(std::string_view(p.group));
        item["min"] = double(p.minimum);
        item["max"] = double(p.maximum);
        item["step"] = double(p.step);
        if (const auto* value = colourScalar(defaults, p.name)) item["defaultValue"] = double(*value);
        // Centred controls read their fill from the middle, as the design's sliders
        // do for anything that can go either way.
        item["center"] = p.minimum < 0 && p.maximum > 0;
        out << item;
    }
    return out;
}

QVariantList QmlPlayerBridge::colourGroups() const {
    // Grouped in catalogue order, so the sections appear in the design's order
    // rather than in whatever order a hash would produce.
    QVariantList groups;
    QStringList order;
    QHash<QString, QVariantList> buckets;
    for (const auto& p : kColourParams) {
        const QString group = uiText(std::string_view(p.group));
        if (!buckets.contains(group)) order << group;
        QVariantMap item;
        item["name"] = QString::fromUtf8(p.name);
        item["label"] = uiText(std::string_view(p.label));
        item["min"] = double(p.minimum);
        item["max"] = double(p.maximum);
        item["center"] = p.minimum < 0 && p.maximum > 0;
        buckets[group] << item;
    }
    for (const auto& group : order) {
        QVariantMap entry;
        entry["group"] = group;
        entry["items"] = buckets.value(group);
        groups << entry;
    }
    return groups;
}

double QmlPlayerBridge::colourParameter(const QString& name) const {
    auto c = selectedColourSettings();
    const auto utf8 = name.toUtf8();
    if (float* field = colourScalar(c, utf8.constData())) return double(*field);
    return 0.0;
}

bool QmlPlayerBridge::setColourParameter(const QString& name, double value) {
    if(!std::isfinite(value)){emit notice(tr("Color values must be finite numbers"),true);return false;}
    auto c = selectedColourSettings();
    const auto utf8 = name.toUtf8();
    float* field = colourScalar(c, utf8.constData());
    if (field == nullptr) return false;
    const float next = float(value);
    if (*field == next) return true;
    *field = next;
    return commitColour(c);
}

bool QmlPlayerBridge::resetColourParameter(const QString& name) {
    engine::ColorSettings defaults;
    const auto utf8 = name.toUtf8();
    float* field = colourScalar(defaults, utf8.constData());
    if (field == nullptr) return false;
    return setColourParameter(name,*field);
}

int QmlPlayerBridge::selectedColourLayer() const {return impl_->colourIndex();}
void QmlPlayerBridge::setSelectedColourLayer(int index){
    if(index<0||uint32_t(index)>=impl_->chain.nodeCount||
       impl_->chain.nodes[index].type!=engine::EffectType::Color||impl_->selectedColour==index)return;
    impl_->selectedColour=index;emit settingsChanged();
}
engine::ColorSettings QmlPlayerBridge::selectedColourSettings() const {
    const int index=impl_->colourIndex();
    if(index<0)return {};
    auto colour=impl_->chain.nodes[index].color;
    colour.enabled=impl_->chain.nodes[index].enabled;
    return colour;
}
bool QmlPlayerBridge::commitColour(const engine::ColorSettings& colour){
    const int index=impl_->colourIndex();
    if(index<0){emit notice(tr("The chain has no color node; settings unchanged"),true);return false;}
    if(const auto error=colour.validate();!error.empty()){
        emit notice(tr("Color settings rejected: %1").arg(uiText(error)),true);return false;
    }
    auto& node=impl_->chain.nodes[index];
    if(node.color==colour&&node.enabled==colour.enabled)return true;
    const auto previous=node;const bool wasValid=chainValid();
    node.color=colour;node.enabled=colour.enabled;
    if(!impl_->revalidate(true)){
        const auto error=impl_->validation.message;node=previous;impl_->revalidate();
        emit notice(uiText(error),true);emit settingsChanged();return false;
    }
    if(!impl_->colourReplaying){
        const qint64 now=QDateTime::currentMSecsSinceEpoch();
        const bool sameDrag=index==impl_->colourLastIndex&&now-impl_->colourLastPushMs<600&&!impl_->colourUndo.empty();
        if(!sameDrag){
            auto before=previous.color;before.enabled=previous.enabled;
            impl_->colourUndo.push_back({index,before});
            if(impl_->colourUndo.size()>64)impl_->colourUndo.erase(impl_->colourUndo.begin());
        }
        impl_->colourLastPushMs=now;impl_->colourLastIndex=index;impl_->colourRedo.clear();
    }
    emit settingsChanged();
    if(previous.enabled!=node.enabled||previous.color.afterNr!=node.color.afterNr)emitChainChanged();else emitParameterChanged(&QmlPlayerBridge::colourParamsChanged,wasValid);
    return true;
}
QVariantMap QmlPlayerBridge::colourState() const { return colourStateAt(impl_->colourIndex()); }
bool QmlPlayerBridge::setColourAfterNr(bool after) {
    if (impl_->chain.mode != engine::ChainMode::List) return false;
    auto color = selectedColourSettings();
    color.afterNr = after;
    return commitColour(color);
}
// Any colour node's full state, so several node cards can show their own
// values at once; edits still go through the selected-layer setters.
QVariantMap QmlPlayerBridge::colourStateAt(int index) const {
    engine::ColorSettings c{};
    if(index>=0&&uint32_t(index)<impl_->chain.nodeCount&&impl_->chain.nodes[index].type==engine::EffectType::Color){
        c=impl_->chain.nodes[index].color;c.enabled=impl_->chain.nodes[index].enabled;
    }else index=-1;
    QVariantMap out;
    out["index"]=index;out["enabled"]=c.enabled;
    out["afterNr"]=c.afterNr;
    out["blackWhite"]=c.blackWhite;out["groupBypassMask"]=int(c.groupBypassMask);
    for(const auto& p:kColourParams)out[QString::fromUtf8(p.name)]=double(*colourScalar(c,p.name));
    const auto list=[](const auto& values){QVariantList out;for(const auto v:values)out<<double(v);return out;};
    out["mixerHue"]=list(c.mixerHue);out["mixerSaturation"]=list(c.mixerSaturation);
    out["mixerLuminance"]=list(c.mixerLuminance);out["blackWhiteMix"]=list(c.blackWhiteMix);
    out["calibrationHue"]=list(c.calibrationHue);out["calibrationSaturation"]=list(c.calibrationSaturation);
    QVariantList curves,wheels,samples;
    for(const auto& curve:c.curves){
        QVariantList points;
        for(int i=0;i<curve.count;++i)points<<QVariantMap{{"x",double(curve.points[i].x)},{"y",double(curve.points[i].y)}};
        curves<<QVariant(points);
        QVariantList values;
        for(int i=0;i<=128;++i)values<<double(pipeline::ColorGradeTables::curveValue(curve,float(i)/128.0f));
        samples<<QVariant(values);
    }
    for(const auto& wheel:c.grading)wheels<<QVariantMap{{"hue",double(wheel.hue)},
        {"saturation",double(wheel.saturation)},{"luminance",double(wheel.luminance)}};
    out["curves"]=curves;out["curveSamples"]=samples;out["grading"]=wheels;
    out["lutName"]=QString::fromStdWString(c.lutNameString());out["lutInputSpace"]=c.lutInputSpace;
    return out;
}
bool QmlPlayerBridge::setColourCurve(int channel,const QVariantList& points){
    if(channel<0||channel>=4||points.size()<2||points.size()>engine::kColorCurvePoints)return false;
    auto c=selectedColourSettings();auto& curve=c.curves[channel];curve.reset();curve.count=int(points.size());
    for(int i=0;i<curve.count;++i){
        const auto point=points[i].toMap();bool xok=false,yok=false;
        const double x=point.value("x").toDouble(&xok),y=point.value("y").toDouble(&yok);
        if(!xok||!yok||!std::isfinite(x)||!std::isfinite(y))return false;
        curve.points[i]={float(x),float(y)};
    }
    return commitColour(c);
}
bool QmlPlayerBridge::setColourOption(const QString& name,int value){
    auto c=selectedColourSettings();
    if(name=="blackWhite"&&(value==0||value==1))c.blackWhite=value!=0;
    else if(name=="groupBypassMask"&&value>=0&&value<128)c.groupBypassMask=uint32_t(value);
    else if(name=="lutInputSpace"&&value>=0&&value<=2)c.lutInputSpace=value;
    else return false;
    return commitColour(c);
}
bool QmlPlayerBridge::setColourWheel(int zone,double hue,double saturation,double luminance){
    if(zone<0||zone>=engine::kColorGradingZones||!std::isfinite(hue)||
       !std::isfinite(saturation)||!std::isfinite(luminance))return false;
    auto c=selectedColourSettings();c.grading[zone]={float(hue),float(saturation),float(luminance)};
    return commitColour(c);
}
bool QmlPlayerBridge::resetColourGroup(int group){
    auto c=selectedColourSettings();const engine::ColorSettings d;
    switch(group){
    case -1:{const bool enabled=c.enabled;c=d;c.enabled=enabled;break;}
    case 0:c.exposure=c.contrast=c.highlights=c.shadows=c.whites=c.blacks=0;break;
    case 1:c.temperature=c.tint=c.vibrance=c.saturation=0;break;
    case 2:c.paramHighlights=c.paramLights=c.paramDarks=c.paramShadows=0;c.curves=d.curves;
        c.splitHighlights=c.splitMidtones=c.splitShadows=0;break;
    case 3:c.mixerHue=d.mixerHue;c.mixerSaturation=d.mixerSaturation;c.mixerLuminance=d.mixerLuminance;
        c.blackWhite=d.blackWhite;c.blackWhiteMix=d.blackWhiteMix;break;
    case 4:c.grading=d.grading;c.gradingBlending=d.gradingBlending;c.gradingBalance=0;break;
    case 5:c.calibrationShadowTint=0;c.calibrationHue=d.calibrationHue;c.calibrationSaturation=d.calibrationSaturation;break;
    case 6:c.clearLut();c.lutStrength=d.lutStrength;c.lutInputSpace=d.lutInputSpace;break;
    case 7:c.texture=c.clarity=c.dehaze=0;break;
    default:return false;
    }
    if(group>=0&&group<7)c.groupBypassMask&=~(1u<<group);
    return commitColour(c);
}

// --- LUT library and colour looks (P4-g) ------------------------------------
// LUTs go to the folder the engine and the export worker resolve by name
// (runtime_local/luts); looks are user data beside the presets.
QVariantList QmlPlayerBridge::lutLibrary() const {
    QVariantList out;
    const engine::ColorLutStore store(runtime::userDataDirectory());
    for (const auto& name : store.list()) out << QString::fromStdWString(name);
    return out;
}
QVariantList QmlPlayerBridge::colourLooks() const {
    engine::ColorLookStore store(impl_->dataDir);
    QVariantList out;
    if (!store.load()) return out;
    for (size_t i = 0; i < store.entries().size(); ++i) {
        const auto& look = store.entries()[i];
        out << QVariantMap{{"index", int(i)}, {"name", QString::fromStdWString(look.name)},
                           {"lut", QString::fromStdWString(look.color.lutNameString())}};
    }
    return out;
}
void QmlPlayerBridge::importLutDialog() {
    const QString path = QFileDialog::getOpenFileName(nullptr, tr("Import .cube LUT"), QString(),
                                                      tr("Cube LUT (*.cube);;All files (*.*)"));
    if (!path.isEmpty()) importLut(path);
}
bool QmlPlayerBridge::importLut(const QString& path) {
    if (impl_->colourIndex() < 0) { emit notice(tr("The chain has no color node, so a LUT cannot be used"), true); return false; }
    const engine::ColorLutStore store(runtime::userDataDirectory());
    std::wstring name; std::string error;
    if (!store.importFile(std::filesystem::path(path.toStdWString()), name, error) || name.empty()) {
        veyra::log::warn("ui-colour", std::format("lut import rejected path={} error={}", path.toStdString(), error));
        emit notice(tr("LUT import failed: %1").arg(uiText(std::string_view(error))), true);
        return false;
    }
    veyra::log::info("ui-colour", std::format("lut imported name={}", QString::fromStdWString(name).toStdString()));
    emit colourLibraryChanged();
    const bool applied = setColourLut(QString::fromStdWString(name));
    if (applied) emit notice(tr("LUT imported and in use: %1").arg(QString::fromStdWString(name)), false);
    return applied;
}
bool QmlPlayerBridge::setColourLut(const QString& name) {
    auto c = selectedColourSettings();
    if (name.isEmpty()) { c.clearLut(); return commitColour(c); }
    const engine::ColorLutStore store(runtime::userDataDirectory());
    engine::ColorLutData data;
    if (!store.validName(name.toStdWString()) || !store.resolve(name.toStdWString(), data) || !data.valid()) {
        emit notice(tr("LUT unavailable: %1").arg(name), true);
        return false;
    }
    if (!c.setLutName(name.toStdWString())) { emit notice(tr("LUT name is too long"), true); return false; }
    if (c.lutStrength <= 0.0f) c.lutStrength = 100.0f;
    c.enabled = true;
    return commitColour(c);
}
bool QmlPlayerBridge::saveColourLook(const QString& name, bool replace) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 48) { emit notice(tr("Color preset names must be 1–48 characters"), true); return false; }
    if (impl_->colourIndex() < 0) { emit notice(tr("The chain has no color node"), true); return false; }
    engine::ColorLookStore store(impl_->dataDir);
    if (!store.load()) { emit notice(tr("The color preset library cannot be read: %1").arg(veyra::ui::i18n::text(store.error())), true); return false; }
    const bool exists = std::any_of(store.entries().begin(), store.entries().end(),
                                    [&](const auto& e) { return e.name == trimmed.toStdWString(); });
    if (exists && !replace) { emit notice(tr("A color preset with this name already exists"), true); return false; }
    auto colour = selectedColourSettings(); colour.enabled = true;
    if (!store.put(trimmed.toStdWString(), colour, replace) || !store.save()) {
        emit notice(tr("Could not save the color preset: %1").arg(veyra::ui::i18n::text(store.error())), true); return false;
    }
    veyra::log::info("ui-colour", std::format("look saved name={} layer={}", trimmed.toStdString(), impl_->colourIndex()));
    emit colourLibraryChanged();
    emit notice(tr("Color preset saved: %1").arg(trimmed), false);
    return true;
}
bool QmlPlayerBridge::applyColourLook(int index) {
    engine::ColorLookStore store(impl_->dataDir);
    if (!store.load() || index < 0 || size_t(index) >= store.entries().size()) {
        emit notice(tr("The color preset does not exist"), true); return false;
    }
    auto colour = store.entries()[size_t(index)].color; colour.enabled = true;
    colour.afterNr = selectedColourSettings().afterNr;
    if (colour.hasLut()) {
        const engine::ColorLutStore luts(runtime::userDataDirectory());
        engine::ColorLutData data;
        if (!luts.resolve(colour.lutNameString(), data)) {
            emit notice(tr("The LUT the preset refers to does not exist: %1; not applied").arg(QString::fromStdWString(colour.lutNameString())), true);
            return false;
        }
    }
    const bool ok = commitColour(colour);
    veyra::log::info("ui-colour", std::format("look applied index={} layer={} ok={}", index, impl_->colourIndex(), ok));
    return ok;
}
bool QmlPlayerBridge::deleteColourLook(int index) {
    engine::ColorLookStore store(impl_->dataDir);
    if (!store.load() || index < 0 || !store.erase(size_t(index)) || !store.save()) {
        emit notice(tr("Could not delete the color preset"), true); return false;
    }
    emit colourLibraryChanged();
    return true;
}
void QmlPlayerBridge::importColourLookDialog() {
    const QString path = QFileDialog::getOpenFileName(nullptr, tr("Import color preset"), QString(),
                                                      tr("Veyra color preset (*.vpcolor);;All files (*.*)"));
    if (!path.isEmpty()) importColourLook(path);
}
bool QmlPlayerBridge::importColourLook(const QString& path) {
    engine::ColorLookStore store(impl_->dataDir);
    std::wstring name;
    if (!store.load() || !store.importFile(std::filesystem::path(path.toStdWString()), name)) {
        emit notice(tr("Could not import the color preset: %1").arg(veyra::ui::i18n::text(store.error())), true); return false;
    }
    emit colourLibraryChanged();
    emit notice(tr("Color preset imported: %1").arg(QString::fromStdWString(name)), false);
    return true;
}
void QmlPlayerBridge::exportColourLookDialog(int index) {
    const QString path = QFileDialog::getSaveFileName(nullptr, tr("Export color preset"), QString(),
                                                      tr("Veyra color preset (*.vpcolor)"));
    if (!path.isEmpty()) exportColourLook(index, path);
}
bool QmlPlayerBridge::exportColourLook(int index, const QString& path) {
    engine::ColorLookStore store(impl_->dataDir);
    if (!store.load() || index < 0 || !store.exportFile(size_t(index), std::filesystem::path(path.toStdWString()))) {
        emit notice(tr("Could not export the color preset: %1").arg(veyra::ui::i18n::text(store.error())), true); return false;
    }
    emit notice(tr("Color preset exported"), false);
    return true;
}


bool QmlPlayerBridge::doviFollow()const{return settings().doviFollow;}

void QmlPlayerBridge::setDoviFollow(bool on){
    auto s=settings();if(s.doviFollow==on)return;s.doviFollow=on;
    // The shell preference is the global fallback: it re-applies at the next start
    // even for a source that has no stored per-film profile yet.
    auto& i=*impl_;
    i.prefs[QStringLiteral("doviFollow")]=on;
    if(!i.savePrefs())veyra::log::warn("ui-prefs","dolby vision follow flag not saved");
    commitHdrTuning(std::move(s));
}

bool QmlPlayerBridge::doviP7Compose()const{return settings().doviP7Compose;}

void QmlPlayerBridge::setDoviP7Compose(bool on){
    auto s=settings();if(s.doviP7Compose==on)return;s.doviP7Compose=on;
    // Lives with the shell preference like the Level 1 follow flag, so it survives
    // a restart and applies before the next file is opened.
    auto& i=*impl_;
    i.prefs[QStringLiteral("doviP7Compose")]=on;
    if(!i.savePrefs())veyra::log::warn("ui-prefs","dolby vision p7 compose flag not saved");
    commitHdrTuning(std::move(s));
    // Custom: the enhancement layer is enabled when the source opens (the
    // descriptor is fixed then), so toggling during playback cannot change the
    // picture. Say that explicitly instead of leaving the viewer to wonder why
    // the switch did nothing.
    if (i.snapshot.running) {
        emit notice(on ? tr("Enhancement layer enabled; reopen the current file to apply")
                       : tr("Enhancement layer disabled; reopen the current file to apply"), false);
    }
}

bool QmlPlayerBridge::doviFollowAverage()const{return settings().doviFollowAverage;}

void QmlPlayerBridge::setDoviFollowAverage(bool on){
    auto s=settings();if(s.doviFollowAverage==on)return;s.doviFollowAverage=on;
    // A viewing preference beside the follow flag: kept across restarts the same way.
    auto& i=*impl_;
    i.prefs[QStringLiteral("doviFollowAverage")]=on;
    if(!i.savePrefs())veyra::log::warn("ui-prefs","dolby vision follow-average flag not saved");
    commitHdrTuning(std::move(s));}
// Danmaku rides the same per-frame tick as the subtitle overlay: it reads the
// engine's own position, so pause, seek and speed changes need no extra wiring.

} // namespace veyra::ui
