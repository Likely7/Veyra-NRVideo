#include "veyra/engine/PresetLibrary.h"
#include "veyra/engine/AmdVfgSettingsCodec.h"
#include "veyra/engine/NrCorrectionCodec.h"
#include "veyra/engine/NrEditingCodec.h"
#include "veyra/engine/ProtectionCodec.h"

#include <windows.h>

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>

namespace veyra::engine {
namespace {
// Six full grades per entry (plus the legacy first-grade field), up to 64
// entries. Never remove the file-size guard as LUT names are external input.
constexpr size_t kMaxPresetBytes = 2u * 1024u * 1024u;
// v30 and session v25 are the independent 2.2.3 residual stack format.
constexpr int kNrEditingPresetVersion = 31;
constexpr int kNrEditingSessionVersion = 26;
// v32 and session v27 add AMD-only DirectML VFG (FrameGenerationBackend::AmdVfg = 8).
constexpr int kAmdVfgPresetVersion = 32;
constexpr int kAmdVfgSessionVersion = 27;
// v33 and session v28 add explicit FSR SR provider version selection (fsrSrVersion)
// and Intel Arc FSR4 ML upscaling (kVideoSrFsr4 = 28).
constexpr int kFsrSrVersionPresetVersion = 33;
constexpr int kFsrSrVersionSessionVersion = 28;
// v34 and session v29 store per-layer HDR highlight protection.
constexpr int kHdrProtectionPresetVersion = 34;
constexpr int kHdrProtectionSessionVersion = 29;
// v35 / session v30 store the selected tier independently of the on/off switch.
constexpr int kNrTierPresetVersion = 35;
constexpr int kNrTierSessionVersion = 30;
constexpr int kVfgOptionsPresetVersion = 36;
constexpr int kVfgOptionsSessionVersion = 31;
constexpr int kTuningPresetVersion = 37;
constexpr int kSrOptionsSessionVersion = 32;

bool hasSrOptions(const ChainGlobalSettings& g) {
    return g.vsrStrength != 100 || g.nisSharpness != 25;
}

bool configurationHasSrOptions(const ChainConfiguration& c) {
    return hasSrOptions(c) || (c.editor && c.editor->globals && hasSrOptions(*c.editor->globals));
}

void writeSrOptions(std::ostream& out, const ChainGlobalSettings& g) {
    out << ' ' << g.vsrStrength << ' ' << g.nisSharpness;
}

bool readSrOptions(std::istream& in, ChainGlobalSettings& g) {
    return (in >> g.vsrStrength >> g.nisSharpness) && g.vsrStrength <= 100 && g.nisSharpness <= 100;
}

bool appliesSrOptions(const PresetEntry& e) {
    return e.globals && (e.contents & presetContentMask(PresetContent::Chain)) &&
           (e.tuning || hasSrOptions(*e.globals));
}

void writeTuning(std::ostream& out, const PresetTuning& t) {
    out << ' ' << int(t.nrReuse) << ' ' << t.amdFlowPyramid << ' ' << t.amdFlowObject
        << ' ' << t.fgMotionRefine << ' ' << t.fgBorderGuard << ' ' << t.fgAntiFlicker
        << ' ' << t.dlssgLite << ' ' << t.vfgAutoRegulate << ' ' << t.fgSmooth
        << ' ' << t.fgAdaptive << ' ' << t.pacingRepair << ' ' << int(t.hudProtect)
        << ' ' << t.hudAllEffects << ' ' << t.hudLock << ' ' << t.subtitleHold << ' ' << t.dynamicHud;
}

bool readTuning(std::istream& in, PresetTuning& t) {
    int reuse, protect;
    if (!(in >> reuse >> t.amdFlowPyramid >> t.amdFlowObject
             >> t.fgMotionRefine >> t.fgBorderGuard >> t.fgAntiFlicker
             >> t.dlssgLite >> t.vfgAutoRegulate >> t.fgSmooth
             >> t.fgAdaptive >> t.pacingRepair >> protect
             >> t.hudAllEffects >> t.hudLock >> t.subtitleHold >> t.dynamicHud) ||
        reuse < 0 || reuse > int(NrReuseMode::Quarter) || protect < 0 || protect > int(HudProtectMode::Regions))
        return false;
    t.nrReuse = NrReuseMode(reuse);
    t.hudProtect = HudProtectMode(protect);
    return true;
}

bool hasVfgOptions(const ChainGlobalSettings& g) {
    return g.fgBackend == FrameGenerationBackend::Vfg ||
           g.vfgFlowResolution != kDefaultVfgFlowResolution ||
           g.vfgHighFlowResolution != kDefaultVfgFlowResolution || !g.vfgPerfOptimized;
}

bool configurationHasVfgOptions(const ChainConfiguration& c) {
    return hasVfgOptions(c) || (c.editor && c.editor->globals && hasVfgOptions(*c.editor->globals));
}

void writeVfgOptions(std::ostream& out, const ChainGlobalSettings& g) {
    out << ' ' << g.vfgFlowResolution << ' ' << g.vfgHighFlowResolution << ' ' << g.vfgPerfOptimized;
}

bool readVfgOptions(std::istream& in, ChainGlobalSettings& g) {
    return (in >> g.vfgFlowResolution >> g.vfgHighFlowResolution >> g.vfgPerfOptimized) &&
           validVfgMediumFlowResolution(g.vfgFlowResolution) && validVfgHighFlowResolution(g.vfgHighFlowResolution);
}

bool appliesVfgOptions(const PresetEntry& e) {
    return e.globals && !e.inheritVfgOptions && e.fg.backend == FrameGenerationBackend::Vfg &&
           (e.contents & presetContentMask(PresetContent::FrameGeneration));
}

bool hasNrTier(const EffectChain& chain) {
    return std::any_of(chain.nodes.begin(), chain.nodes.begin() + chain.nodeCount, [](const auto& node) {
        return node.type == EffectType::NrEnhance && node.nr.antiFlicker != NrAntiFlicker::Flow;
    });
}

bool configurationHasNrTier(const ChainConfiguration& config) {
    return hasNrTier(config.chain) || (config.editor && hasNrTier(config.editor->nodes));
}

bool hasHdrProtection(const EffectChain& chain) {
    return std::any_of(chain.nodes.begin(), chain.nodes.begin() + chain.nodeCount, [](const auto& node) {
        return node.type == EffectType::NrEnhance && node.nr.model.hdrHighlightProtection;
    });
}

bool configurationHasHdrProtection(const ChainConfiguration& config) {
    return hasHdrProtection(config.chain) || (config.editor && hasHdrProtection(config.editor->nodes));
}

bool hasNrLayerEditing(const EffectChain& chain) {
    return std::any_of(chain.nodes.begin(), chain.nodes.begin()+chain.nodeCount, [](const auto& node) {
        const auto& nr=node.nr;
        return (node.type==EffectType::Color&&node.color.afterNr)||
            (node.type==EffectType::NrEnhance && (nr.residual.fineTune!=NrFineTuneSettings{}||
                nr.residualStack||nr.stackStrength!=1||nr.stackLimit!=0||nr.stackDetail!=0));
    });
}
bool hasNrEditingGlobals(const ChainGlobalSettings& config) {
    return config.nrModelLab != NrModelLabSettings{} || config.nvidiaFlowGrid != kDefaultNvidiaFlowGrid ||
        deblurVideoSr(config.videoSrQuality) || deblurVideoSr(config.dualSrQuality);
}
bool hasNrEditing(const ChainConfiguration& config) {
    return hasNrEditingGlobals(config) || hasNrLayerEditing(config.chain) ||
        (config.editor && (hasNrLayerEditing(config.editor->nodes) ||
            (config.editor->globals && hasNrEditingGlobals(*config.editor->globals))));
}

void writeRendering(std::ostream& out,const ChainGlobalSettings& g,bool vfg=false,bool tuning=false,bool dlss=false,bool srStage=false,bool dual=false,bool rcas=false,bool smart=false,bool nrEditing=false,bool amdVfg=false,bool fsrSrVer=false){out<<' '<<int(g.hdrOutputMode)<<' '<<int(g.fgMotion)<<' '<<int(g.srMotion)<<' '<<int(g.nrMotion);if(vfg)out<<' '<<g.vfgQuality;
    // Static HDR output tuning: library v11 / session v6.
    // Older mainline versions keep their original NR/Flow layout.
    if(tuning)out<<' '<<g.hdrCurve.shadowLiftEv100<<' '<<g.hdrCurve.shadowRangeNits<<' '<<g.hdrCurve.midGrayNits<<' '
        <<g.hdrCurve.highlightStartNits<<' '<<g.hdrCurve.rollOffPercent<<' '<<g.hdrCurve.peakCapNits<<' '
        <<g.hdrCurve.enabled<<' '<<(g.hdrMetadata.enabled?1:0)<<' '<<g.hdrMetadata.masteringPeakNits<<' '
        <<g.hdrMetadata.maxCllNits<<' '<<g.hdrMetadata.maxFallNits<<' '<<g.hdrMetadata.masteringMinNitsX10000
        <<' '<<g.hdrCurve.strengthPercent<<' '<<g.hdrCurve.displayPeakNits;
    if(dlss)out<<' '<<g.dlssSrModel;
    // Three-step SR prescale / output: library v16, session v11.
    if(srStage)out<<' '<<uint32_t(g.srPrescale)<<' '<<uint32_t(g.srOutput);
    if(dual)out<<' '<<g.dualSrEnabled<<' '<<uint32_t(g.dualSrTarget)<<' '<<g.dualSrQuality;
    if(rcas)out<<' '<<g.fsrSrSharpness;
    if(smart)out<<' '<<g.smartSr;
    if(nrEditing)writeNrEditingGlobals(out,g.nrModelLab,g.nvidiaFlowGrid);
    if (amdVfg) writeAmdVfgFlowResolution(out, g.amdVfgFlowResolution);
    if (fsrSrVer) out << ' ' << uint32_t(g.fsrSrVersion);
}
bool readRendering(std::istream& in,ChainGlobalSettings& g,bool vfg=false,bool tuning=false,bool dlss=false,bool srStage=false,bool dual=false,bool rcas=false,bool smart=false,bool nrEditing=false,bool amdVfg=false,bool fsrSrVer=false){
    int hdr,fg,sr,nr;
    if(!(in>>hdr>>fg>>sr>>nr))return false;
    g.hdrOutputMode=HdrOutputMode(hdr);g.fgMotion=MotionSource(fg);g.srMotion=MotionSource(sr);g.nrMotion=MotionSource(nr);
    if(vfg&&!(in>>g.vfgQuality))return false;
    if(tuning){
        int lift,range,mid,start,roll,cap,curveOn,metaOn,mpeak,mcll,mfall,mmin;
        unsigned strength,displayPeak;
        if(!(in>>lift>>range>>mid>>start>>roll>>cap>>curveOn>>metaOn>>mpeak>>mcll>>mfall>>mmin>>strength>>displayPeak)||
           curveOn<0||curveOn>1||metaOn<0||metaOn>1||mmin<0)return false;
        g.hdrCurve={curveOn!=0,lift,unsigned(range),unsigned(mid),unsigned(start),unsigned(roll),unsigned(cap),strength,displayPeak};
        g.hdrMetadata={metaOn!=0,unsigned(mpeak),unsigned(mcll),unsigned(mfall),unsigned(mmin)};
        if(!g.hdrCurve.valid()||!g.hdrMetadata.valid())return false;
    }
    if(dlss&&(!(in>>g.dlssSrModel)||g.dlssSrModel>=kDlssSrModelCount))return false;
    if(srStage){uint32_t prescale=0,output=0;if(!(in>>prescale>>output))return false;g.srPrescale=pipeline::SrPrescale(prescale);g.srOutput=pipeline::SrOutput(output);}
    if(dual){int enabled=0;uint32_t target=0;if(!(in>>enabled>>target>>g.dualSrQuality)||enabled<0||enabled>1)return false;g.dualSrEnabled=enabled!=0;g.dualSrTarget=pipeline::SrTarget(target);}
    if(rcas&&!(in>>g.fsrSrSharpness))return false;
    if(smart){int enabled=0;if(!(in>>enabled)||enabled<0||enabled>1)return false;g.smartSr=enabled!=0;}
    if(nrEditing&&!readNrEditingGlobals(in,g.nrModelLab,g.nvidiaFlowGrid))return false;
    if (amdVfg && !readAmdVfgFlowResolution(in, g.amdVfgFlowResolution)) return false;
    if (fsrSrVer) {
        uint32_t ver = 0;
        if (!(in >> ver) || ver >= kFsrSrVersionCount) return false;
        g.fsrSrVersion = static_cast<FsrSrVersion>(ver);
    }
    EnhancementSettings s;g.apply(s);return s.validate().empty();
}
void applyRenderingPreset(const PresetEntry& e,EnhancementSettings& s){
    if(!e.globals)return;
    const auto strength=s.vsrStrength, sharpness=s.nisSharpness;
    const auto fg=s.frameGenerationBackend;const auto fgMotion=s.fgMotion;const auto quality=s.vfgQuality;
    const auto amdFlow = s.amdVfgFlowResolution;
    const auto nvidiaFlow = s.vfgFlowResolution;
    const auto nvidiaHighFlow = s.vfgHighFlowResolution;
    const auto perfOptimized = s.vfgPerfOptimized;
    const bool includesFg = (e.contents & presetContentMask(PresetContent::FrameGeneration)) != 0;
    if(e.contents&presetContentMask(PresetContent::Chain))e.globals->apply(s);
    if (!appliesSrOptions(e)) { s.vsrStrength = strength; s.nisSharpness = sharpness; }
    if (includesFg) s.fgMotion = e.globals->fgMotion;
    else{
        s.frameGenerationBackend=fg;s.fgMotion=fgMotion;s.vfgQuality=quality;
    }
    // FG-only presets do not apply the entire globals block. Conversely a
    // chain-only preset must not acquire the saved VFG settings from that block.
    const bool useVfg = appliesVfgOptions(e);
    s.vfgFlowResolution = useVfg ? e.globals->vfgFlowResolution : nvidiaFlow;
    s.vfgHighFlowResolution = useVfg ? e.globals->vfgHighFlowResolution : nvidiaHighFlow;
    s.vfgPerfOptimized = useVfg ? e.globals->vfgPerfOptimized : perfOptimized;
    if (includesFg && e.fg.backend == FrameGenerationBackend::AmdVfg) {
        s.amdVfgFlowResolution = e.globals->amdVfgFlowResolution;
        s.vfgQuality = quality;
    } else {
        s.amdVfgFlowResolution = amdFlow;
    }
}
bool hasOutputControls(const EffectChain& chain) {
    return chain.countOf(EffectType::Exclusion)||chain.countOf(EffectType::NrStabilizer);
}
std::string utf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string r(n > 0 ? size_t(n) : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), int(s.size()), r.data(), n, nullptr, nullptr);
    return r;
}
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0);
    std::wstring r(n > 0 ? size_t(n) : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), r.data(), n);
    return r;
}
bool nameOk(const std::wstring& s) {
    return !s.empty() && s.size() <= 48 && s.front() != L' ' && s.back() != L' ' &&
        std::none_of(s.begin(), s.end(), [](wchar_t c) { return c < 32; });
}
} // namespace

PresetTuning PresetTuning::capture(const EnhancementSettings& s) {
    return {s.nrReuse, s.amdFlowPyramid, s.amdFlowObject,
            s.fgMotionRefine, s.fgBorderGuard, s.fgAntiFlicker, s.dlssgLite, s.vfgAutoRegulate,
            s.fgSmooth, s.fgAdaptive, s.pacingRepair, s.hudProtect, s.hudAllEffects, s.hudLock,
            s.subtitleHold, s.dynamicHud};
}

void PresetTuning::apply(EnhancementSettings& s, uint32_t contents) const {
    if (contents & presetContentMask(PresetContent::Chain)) s.nrReuse = nrReuse;
    if (contents & presetContentMask(PresetContent::Flow)) {
        s.amdFlowPyramid = amdFlowPyramid;
        s.amdFlowObject = amdFlowObject;
    }
    if (contents & presetContentMask(PresetContent::FrameGeneration)) {
        s.fgMotionRefine = fgMotionRefine;
        s.fgBorderGuard = fgBorderGuard;
        s.fgAntiFlicker = fgAntiFlicker;
        s.dlssgLite = dlssgLite;
        s.vfgAutoRegulate = vfgAutoRegulate;
        // A partial FG preset may not change the unchecked source cadence.
        s.fgSmooth = fgSmooth && s.content == ContentRate::Capture60To30;
        s.fgAdaptive = fgAdaptive;
        s.pacingRepair = pacingRepair;
        s.hudProtect = hudProtect;
        s.hudAllEffects = hudAllEffects;
        s.hudLock = hudLock;
        s.subtitleHold = subtitleHold;
        s.dynamicHud = dynamicHud;
    }
}

void PresetLibrary::addBuiltins() {
    if (!includeBuiltins_) return;
    auto add = [this](const wchar_t* name, const wchar_t* note, ChainMode kind, bool nr, bool sr,
                      uint32_t multiplier, bool hdr, bool color,
                      pipeline::SrTarget srTarget = pipeline::SrTarget::Uhd4K) {
        PresetEntry entry;
        entry.name = name; entry.note = note; entry.kind = kind; entry.builtin = true;
        EnhancementSettings s;
        s.nr = nr; s.sr = sr; s.srTarget = srTarget; s.multiplier = multiplier;
        s.videoHdr.enabled = hdr; s.color.enabled = color;
        entry.chain = toChain(s);
        entry.color = s.color;
        entry.fg = {s.multiplier, FrameGenerationBackend::Dlss};
        entries_.push_back(std::move(entry));
    };
    if (!entries_.empty()) return;
    // Built-ins are the same in both modes: the chain differs only by order,
    // and a list preset describes the product order by construction.
    add(L"原画", L"所有增强关闭", ChainMode::List, false, false, 1, false, false);
    add(L"流畅", L"超分 2K · 补帧 2X", ChainMode::List, false, true, 2, false, false, pipeline::SrTarget::Qhd);
    add(L"均衡", L"超分 4K · NR 1 层 · 补帧 2X", ChainMode::List, true, true, 2, false, false);
    add(L"极致", L"超分 4K · NR 1 层 · HDR · 补帧 2X", ChainMode::List, true, true, 2, true, false);
}

static bool hasExclusionModes(const EffectChain& chain) {
    return std::any_of(chain.nodes.begin(),chain.nodes.begin()+chain.nodeCount,[](const auto& n){
        return n.type==EffectType::Exclusion&&exclusionModes(n.protection)!=0;
    });
}

static bool hasVideoDenoise(const ChainConfiguration& config) {
    return config.chain.firstOf(EffectType::VideoDenoise) ||
        (config.editor && config.editor->nodes.firstOf(EffectType::VideoDenoise));
}

static bool hasXessSr(const ChainGlobalSettings& settings) {
    return settings.videoSrQuality==kVideoSrXess||settings.dualSrQuality==kVideoSrXess;
}

static bool configurationHasXessSr(const ChainConfiguration& config) {
    return hasXessSr(config)||(config.editor&&config.editor->globals&&hasXessSr(*config.editor->globals));
}

static bool configurationHasRcas(const ChainConfiguration& config) {
    return config.fsrSrSharpness!=0||
        (config.editor&&config.editor->globals&&config.editor->globals->fsrSrSharpness!=0);
}

static bool configurationHasSmartSr(const ChainConfiguration& config) {
    return config.smartSr||(config.editor&&config.editor->globals&&config.editor->globals->smartSr);
}

static bool hasFsr4Sr(const ChainGlobalSettings& settings) {
    return settings.videoSrQuality==kVideoSrFsr4||settings.dualSrQuality==kVideoSrFsr4;
}

static bool hasFsrSrVersion(const ChainGlobalSettings& settings) {
    return settings.fsrSrVersion!=FsrSrVersion::Auto||hasFsr4Sr(settings);
}

static bool configurationHasFsrSrVersion(const ChainConfiguration& config) {
    return hasFsrSrVersion(config)||(config.editor&&config.editor->globals&&hasFsrSrVersion(*config.editor->globals));
}

static std::filesystem::path vfgOptionsSidecar(const std::filesystem::path& base) {
    return std::filesystem::path(base).concat(L".vfg2");
}

static std::filesystem::path tuningSidecar(const std::filesystem::path& base) {
    return std::filesystem::path(base).concat(L".cfg");
}

// Shorter than .compact. Leave even a compact pre-tier file readable on rollback.
static std::filesystem::path nrTierSidecar(const std::filesystem::path& base) {
    return std::filesystem::path(base).concat(L".nr-af");
}

static std::filesystem::path hdrProtectionSidecar(const std::filesystem::path& base) {
    return std::filesystem::path(base).concat(L".hdr-highlight-protection");
}

static std::filesystem::path fsrSrVerSidecar(const std::filesystem::path& base) {
    return std::filesystem::path(base).concat(L".fsr-sr-ver");
}

// Each format upgrade appends a tag so an older build keeps its own file; after
// many upgrades the name alone nears NTFS's 255-character limit and the path
// MAX_PATH. Past that the library and session continue in one short file beside
// the original. The newer .nr-af also uses a fixed name relative to the original.
static std::filesystem::path compactSidecar(const std::filesystem::path& base) {
    return std::filesystem::path(base).concat(L".compact");
}
static bool sidecarTooLong(const std::filesystem::path& p) {
    return p.filename().native().size() > 200 || p.native().size() + 5 >= MAX_PATH;
}

PresetLibrary::PresetLibrary(std::filesystem::path path)
    : path_(std::move(path)), base_(path_),
      xessSrPath_(std::filesystem::path(path_).concat(L".xess-sr")),
      fsrRcasPath_(std::filesystem::path(path_).concat(L".fsr-rcas")),
      smartSrPath_(std::filesystem::path(path_).concat(L".smart-sr")),
      nrEditingPath_(std::filesystem::path(path_).concat(L".nr-lab")),
      legacyNrStackPath_(std::filesystem::path(path_).concat(L".nr-residual-stack")),
      amdVfgPath_(std::filesystem::path(path_).concat(L".amd-vfg")) {}

bool PresetLibrary::load() {
    error_.clear();
    addBuiltins();
    const auto directDenoise=std::filesystem::path(path_).concat(L".video-denoise");
    const auto directModes=std::filesystem::path(path_).concat(L".exclusion-modes");
    const auto directHalfRate=std::filesystem::path(path_).concat(L".half-rate-variants");
    const auto directFrameOptions=std::filesystem::path(path_).concat(L".fg-options");
    const auto directControls=std::filesystem::path(path_).concat(L".output-controls");
    const auto directDlaa=std::filesystem::path(path_).concat(L".dlaa");
    const auto directAnySr=std::filesystem::path(path_).concat(L".dual-sr-any");
    const auto directVideoAi=std::filesystem::path(path_).concat(L".video-ai");
    const auto directAutoFg=std::filesystem::path(path_).concat(L".auto-fg");
    const auto directDual=std::filesystem::path(path_).concat(L".dual-sr");
    const auto directSrStage=std::filesystem::path(path_).concat(L".sr-stage");
    const auto directBeauty=std::filesystem::path(path_).concat(L".beauty");
    const auto directEffects=std::filesystem::path(path_).concat(L".effects");
    const auto directNr=std::filesystem::path(path_).concat(L".nr-model");
    const auto directDlss=std::filesystem::path(path_).concat(L".dlss-sr");
    const auto directHdr=std::filesystem::path(path_).concat(L".hdr-output");
    const auto directFlow=std::filesystem::path(path_).concat(L".flow");
    const auto rootVfg=std::filesystem::path(path_).concat(L".vfg");
    if(std::filesystem::exists(rootVfg))path_=rootVfg;
    const auto rootRendering=std::filesystem::path(path_).concat(L".field-render");
    if(std::filesystem::exists(rootRendering))path_=rootRendering;
    const auto migratedPath = std::filesystem::path(path_).concat(L".p3-node");
    if (std::filesystem::exists(migratedPath)) path_ = migratedPath;
    const auto editorPath = std::filesystem::path(path_).concat(L".p3-editor");
    if (std::filesystem::exists(editorPath) ||
        std::filesystem::exists(std::filesystem::path(editorPath).concat(L".p3-globals"))) path_ = editorPath;
    const auto globalsPath = std::filesystem::path(path_).concat(L".p3-globals");
    if (std::filesystem::exists(globalsPath)) path_ = globalsPath;
    const auto renderingPath=std::filesystem::path(path_).concat(L".field-render");
    if(std::filesystem::exists(renderingPath))path_=renderingPath;
    const auto vfgPath=std::filesystem::path(path_).concat(L".vfg");
    if(std::filesystem::exists(vfgPath))path_=vfgPath;
    const auto flowPath=std::filesystem::path(path_).concat(L".flow");
    if(std::filesystem::exists(directFlow))path_=directFlow;
    else if(std::filesystem::exists(flowPath))path_=flowPath;
    const auto hdrPath=std::filesystem::path(path_).concat(L".hdr-output");
    if(std::filesystem::exists(directHdr))path_=directHdr;
    else if(std::filesystem::exists(hdrPath))path_=hdrPath;
    const auto dlssPath=std::filesystem::path(path_).concat(L".dlss-sr");
    if(std::filesystem::exists(directDlss))path_=directDlss;
    else if(std::filesystem::exists(dlssPath))path_=dlssPath;
    const auto nrPath=std::filesystem::path(path_).concat(L".nr-model");
    if(std::filesystem::exists(directNr))path_=directNr;
    else if(std::filesystem::exists(nrPath))path_=nrPath;
    const auto effectsPath=std::filesystem::path(path_).concat(L".effects");
    if(std::filesystem::exists(directEffects))path_=directEffects;
    else if(std::filesystem::exists(effectsPath))path_=effectsPath;
    const auto beautyPath=std::filesystem::path(path_).concat(L".beauty");
    if(std::filesystem::exists(directBeauty))path_=directBeauty;
    else if(std::filesystem::exists(beautyPath))path_=beautyPath;
    const auto srStagePath=std::filesystem::path(path_).concat(L".sr-stage");
    if(std::filesystem::exists(directSrStage))path_=directSrStage;
    else if(std::filesystem::exists(srStagePath))path_=srStagePath;
    const auto dualPath=std::filesystem::path(path_).concat(L".dual-sr");
    if(std::filesystem::exists(directDual))path_=directDual;else if(std::filesystem::exists(dualPath))path_=dualPath;
    const auto videoAiPath=std::filesystem::path(path_).concat(L".video-ai");
    if(std::filesystem::exists(directVideoAi))path_=directVideoAi;else if(std::filesystem::exists(videoAiPath))path_=videoAiPath;
    // DLSS SR / FSR as the second double SR pass (library v19, session v14).
    const auto anySrPath=std::filesystem::path(path_).concat(L".dual-sr-any");
    if(std::filesystem::exists(directAnySr))path_=directAnySr;else if(std::filesystem::exists(anySrPath))path_=anySrPath;
    // DLAA anti-aliasing nodes (library v20, session v15).
    const auto dlaaPath=std::filesystem::path(path_).concat(L".dlaa");
    if(std::filesystem::exists(directDlaa))path_=directDlaa;else if(std::filesystem::exists(dlaaPath))path_=dlaaPath;
    // v22: 「自动」倍率标记（本地功能；上游的 v21 已是 output-controls）。
    const auto autoFgPath=std::filesystem::path(path_).concat(L".auto-fg");
    const auto controlsPath=std::filesystem::path(path_).concat(L".output-controls");
    if(std::filesystem::exists(directAutoFg))path_=directAutoFg;
    else if(std::filesystem::exists(directControls))path_=directControls;
    else if(std::filesystem::exists(autoFgPath))path_=autoFgPath;
    else if(std::filesystem::exists(controlsPath))path_=controlsPath;
    // An .output-controls file later saved with the 「自动」 flag continues as its own .auto-fg sidecar.
    if(path_.wstring().ends_with(L".output-controls")){
        const auto upgradedControls=std::filesystem::path(path_).concat(L".auto-fg");
        if(std::filesystem::exists(upgradedControls))path_=upgradedControls;
    }
    const auto modesPath=std::filesystem::path(path_).concat(L".exclusion-modes");
    if(std::filesystem::exists(directModes))path_=directModes;
    else if(std::filesystem::exists(modesPath))path_=modesPath;
    const auto halfRatePath=std::filesystem::path(path_).concat(L".half-rate-variants");
    if(std::filesystem::exists(directHalfRate))path_=directHalfRate;
    else if(std::filesystem::exists(halfRatePath))path_=halfRatePath;
    const auto optionsPath=std::filesystem::path(path_).concat(L".fg-options");
    if(std::filesystem::exists(directFrameOptions))path_=directFrameOptions;
    else if(std::filesystem::exists(optionsPath))path_=optionsPath;
    const auto denoisePath=std::filesystem::path(path_).concat(L".video-denoise");
    if(std::filesystem::exists(directDenoise))path_=directDenoise;
    else if(std::filesystem::exists(denoisePath))path_=denoisePath;
    if(std::filesystem::exists(xessSrPath_))path_=xessSrPath_;
    if(std::filesystem::exists(fsrRcasPath_))path_=fsrRcasPath_;
    if(std::filesystem::exists(smartSrPath_))path_=smartSrPath_;
    if(std::filesystem::exists(legacyNrStackPath_))path_=legacyNrStackPath_;
    if(std::filesystem::exists(nrEditingPath_))path_=nrEditingPath_;
    if(std::filesystem::exists(amdVfgPath_))path_=amdVfgPath_;
    if(const auto fsrSrVer=fsrSrVerSidecar(base_);std::filesystem::exists(fsrSrVer))path_=fsrSrVer;
    if(const auto hdr=hdrProtectionSidecar(base_);std::filesystem::exists(hdr))path_=hdr;
    if(const auto compact=compactSidecar(base_);std::filesystem::exists(compact))path_=compact;
    if(const auto tiers=nrTierSidecar(base_);std::filesystem::exists(tiers))path_=tiers;
    if(const auto vfg=vfgOptionsSidecar(base_);std::filesystem::exists(vfg))path_=vfg;
    if(const auto cfg=tuningSidecar(base_);std::filesystem::exists(cfg))path_=cfg;
    if (!std::filesystem::exists(path_)) return true;
    std::error_code ec;
    const auto size = std::filesystem::file_size(path_, ec);
    if (ec || size > kMaxPresetBytes) { corrupt_ = true; error_ = L"预设库文件过大，原文件保留"; return false; }
    std::ifstream f(path_, std::ios::binary);
    if (!f) { corrupt_ = true; error_ = L"预设库无法读取，原文件保留"; return false; }
    const std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<PresetEntry> loaded;
    std::wstring def, parseError;
    if (!parse(data, loaded, def, parseError)) {
        corrupt_ = true;
        error_ = parseError.empty() ? L"预设库损坏或版本不支持；原文件已保留，禁止覆盖" : parseError;
        return false;
    }
    // The file's own presets replace the built-ins; built-ins are re-added so a
    // user who deleted nothing always sees them.
    entries_ = std::move(loaded);
    defaultName_ = def;
    addBuiltins();
    for (auto& entry : entries_) entry.builtin = entry.builtin || (entry.name == L"原画" || entry.name == L"流畅" || entry.name == L"均衡" || entry.name == L"极致");
    if (!includeBuiltins_) {
        const bool defaultWasBuiltin = std::any_of(entries_.begin(), entries_.end(), [this](const auto& e) {
            return e.builtin && e.name == defaultName_;
        });
        std::erase_if(entries_, [](const auto& e) { return e.builtin; });
        if (defaultWasBuiltin) defaultName_.clear();
    }
    return true;
}

bool PresetLibrary::exportEntry(size_t index, const std::filesystem::path& target) {
    error_.clear();
    if (index >= entries_.size()) { error_ = L"预设不存在"; return false; }
    auto entry = entries_[index];
    entry.builtin = false;
    const auto data = encodeEntries({entry}, L"");
    std::vector<PresetEntry> checked;
    std::wstring def;
    if (!parse(data, checked, def, error_) || checked.size() != 1) {
        if (error_.empty()) error_ = L"预设无法编码";
        return false;
    }
    std::error_code ec;
    const auto temp = std::filesystem::path(target).concat(L".tmp");
    {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        if (!f || !(f << data) || !f.flush()) { error_ = L"导出文件无法写入"; return false; }
    }
    std::filesystem::rename(temp, target, ec);
    if (ec) { std::filesystem::remove(temp, ec); error_ = L"导出文件无法替换"; return false; }
    return true;
}

bool PresetLibrary::importFile(const std::filesystem::path& source, std::wstring& nameOut) {
    error_.clear();
    if (corrupt_) { error_ = L"预设库损坏，已拒绝导入"; return false; }
    std::error_code ec;
    const auto size = std::filesystem::file_size(source, ec);
    if (ec || size == 0 || size > kMaxPresetBytes) { error_ = L"预设文件为空或过大"; return false; }
    std::ifstream f(source, std::ios::binary);
    if (!f) { error_ = L"预设文件无法读取"; return false; }
    const std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<PresetEntry> loaded;
    std::wstring def, parseError;
    if (!parse(data, loaded, def, parseError) || loaded.empty()) {
        error_ = parseError.empty() ? L"不是 Veyra 预设文件" : parseError;
        return false;
    }
    auto entry = loaded.front();
    entry.builtin = false;
    const std::wstring base = entry.name.empty() ? std::wstring(L"导入的预设") : entry.name;
    auto taken = [this](const std::wstring& n) {
        return std::any_of(entries_.begin(), entries_.end(), [&n](const auto& e) { return e.name == n; });
    };
    entry.name = base;
    for (int n = 2; taken(entry.name) && n < 1000; ++n) entry.name = base.substr(0, 40) + L" " + std::to_wstring(n);
    if (!put(entry, false)) return false;
    nameOut = entry.name;
    return true;
}

bool PresetLibrary::save() {
    if (corrupt_) { error_ = L"预设库损坏，已拒绝覆盖原文件"; return false; }
    const auto data = serialize();
    std::vector<PresetEntry> checked;
    std::wstring checkedDefault;
    // Match PresetStore: never replace a valid file with one our reader rejects.
    if (!parse(data, checked, checkedDefault, error_)) return false;
    // Opting into a new model must leave the older build's library intact.
    // v14 (anti-aliasing nodes, chains past 16 nodes) and v15 (beauty nodes) get their own files too.
    // v16 (three-step SR) as well.
    // v22 (「自动」倍率标记, local) gets its own file; v21 is upstream's output-controls.
    // Stay on the newest sidecar even after removing its last preset.
    const auto fsrSrVerPath = fsrSrVerSidecar(base_);
    const bool tuningFile=path_==tuningSidecar(base_)||data.starts_with("VEYRA_PRESET_LIBRARY 37\n");
    const bool vfgFile=path_==vfgOptionsSidecar(base_)||data.starts_with("VEYRA_PRESET_LIBRARY 36\n");
    const bool tierFile=path_==nrTierSidecar(base_)||data.starts_with("VEYRA_PRESET_LIBRARY 35\n");
    const bool compactFile=tuningFile||vfgFile||tierFile||path_==compactSidecar(base_);
    const bool hdrSidecar=path_==hdrProtectionSidecar(base_);
    const bool fsrSrVerSidecarActive=hdrSidecar||path_==fsrSrVerPath;
    const bool amdVfgSidecar=fsrSrVerSidecarActive||path_==amdVfgPath_;
    const bool nrEditingSidecar=amdVfgSidecar||path_==nrEditingPath_;
    const bool smartSidecar=nrEditingSidecar||path_==smartSrPath_;
    const bool upgradeHdr=!compactFile&&!hdrSidecar&&data.starts_with("VEYRA_PRESET_LIBRARY 34\n");
    const bool upgradeFsrSrVer=!compactFile&&!fsrSrVerSidecarActive&&data.starts_with("VEYRA_PRESET_LIBRARY 33\n");
    const bool upgradeAmdVfg=!compactFile&&!amdVfgSidecar&&data.starts_with("VEYRA_PRESET_LIBRARY 32\n");
    const bool upgradeNrEditing=!compactFile&&!nrEditingSidecar&&data.starts_with("VEYRA_PRESET_LIBRARY 31\n");
    const bool upgradeSmart=!compactFile&&!smartSidecar&&data.starts_with("VEYRA_PRESET_LIBRARY 29\n");
    const bool rcasSidecar=smartSidecar||path_==fsrRcasPath_;
    const bool srSidecar=rcasSidecar||path_==xessSrPath_;
    const bool upgradeRcas=!compactFile&&!rcasSidecar&&data.starts_with("VEYRA_PRESET_LIBRARY 28\n");
    const bool upgradeXessSr=!compactFile&&!srSidecar&&data.starts_with("VEYRA_PRESET_LIBRARY 27\n");
    const bool denoiseSidecar=path_.wstring().ends_with(L".video-denoise");
    const bool upgradeDenoise=!compactFile&&!srSidecar&&!denoiseSidecar&&data.starts_with("VEYRA_PRESET_LIBRARY 26\n");
    const bool separate=srSidecar||denoiseSidecar||path_.wstring().ends_with(L".fg-options");
    const bool upgrade=!compactFile&&!separate&&data.starts_with("VEYRA_PRESET_LIBRARY 25\n");
    if(!compactFile&&!separate&&!upgradeHdr&&!upgradeFsrSrVer&&!upgradeAmdVfg&&!upgradeNrEditing&&!upgradeSmart&&!upgrade&&!upgradeDenoise&&!upgradeXessSr&&!upgradeRcas&&!path_.wstring().ends_with(L".exclusion-modes")&&
       !path_.wstring().ends_with(L".half-rate-variants")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 22")&&!path_.wstring().ends_with(L".auto-fg"))path_=std::filesystem::path(path_).concat(L".auto-fg");
    if(data.starts_with("VEYRA_PRESET_LIBRARY 21")&&!path_.wstring().ends_with(L".output-controls"))path_=std::filesystem::path(path_).concat(L".output-controls");
    if(!path_.wstring().ends_with(L".auto-fg")&&!path_.wstring().ends_with(L".output-controls")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 20")&&!path_.wstring().ends_with(L".dlaa"))path_=std::filesystem::path(path_).concat(L".dlaa");
    if(!path_.wstring().ends_with(L".dlaa")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 19")&&!path_.wstring().ends_with(L".dual-sr-any"))path_=std::filesystem::path(path_).concat(L".dual-sr-any");
    if(!path_.wstring().ends_with(L".dual-sr-any")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 18")&&!path_.wstring().ends_with(L".video-ai"))path_=std::filesystem::path(path_).concat(L".video-ai");
    if(!path_.wstring().ends_with(L".video-ai")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 17")&&!path_.wstring().ends_with(L".dual-sr"))path_=std::filesystem::path(path_).concat(L".dual-sr");
    if(!path_.wstring().ends_with(L".dual-sr")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 16")&&!path_.wstring().ends_with(L".sr-stage"))path_=std::filesystem::path(path_).concat(L".sr-stage");
    if(!path_.wstring().ends_with(L".sr-stage")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 15")&&!path_.wstring().ends_with(L".beauty"))path_=std::filesystem::path(path_).concat(L".beauty");
    if(!path_.wstring().ends_with(L".beauty")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 14")&&!path_.wstring().ends_with(L".effects"))path_=std::filesystem::path(path_).concat(L".effects");
    if(!path_.wstring().ends_with(L".effects")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 13")&&!path_.wstring().ends_with(L".nr-model"))path_=std::filesystem::path(path_).concat(L".nr-model");
    if(!path_.wstring().ends_with(L".nr-model")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 12")&&!path_.wstring().ends_with(L".dlss-sr"))path_=std::filesystem::path(path_).concat(L".dlss-sr");
    if(!path_.wstring().ends_with(L".dlss-sr")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 11")&&!path_.wstring().ends_with(L".hdr-output"))path_=std::filesystem::path(path_).concat(L".hdr-output");
    if(!path_.wstring().ends_with(L".hdr-output")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 10")&&!path_.wstring().ends_with(L".flow"))path_=std::filesystem::path(path_).concat(L".flow");
    if(data.starts_with("VEYRA_PRESET_LIBRARY 7")&&!path_.wstring().ends_with(L".vfg")&&!path_.wstring().ends_with(L".flow"))path_=std::filesystem::path(path_).concat(L".vfg");
    if(!path_.wstring().ends_with(L".vfg")&&!path_.wstring().ends_with(L".flow")){
    if(data.starts_with("VEYRA_PRESET_LIBRARY 6")&&!path_.wstring().ends_with(L".field-render"))path_=std::filesystem::path(path_).concat(L".field-render");
    if (std::any_of(entries_.begin(), entries_.end(), [](const auto& e) { return e.nodeConfiguration.has_value(); }) &&
        !path_.wstring().ends_with(L".field-render")&&!path_.wstring().ends_with(L".p3-editor") && !path_.wstring().ends_with(L".p3-globals"))
        path_ = std::filesystem::path(path_).concat(L".p3-editor");
    if (std::any_of(entries_.begin(), entries_.end(), [](const auto& e) {
            return e.nodeConfiguration && e.nodeConfiguration->editor && e.nodeConfiguration->editor->globals;
        }) && !path_.wstring().ends_with(L".field-render")&&!path_.wstring().ends_with(L".p3-globals"))
        path_ = std::filesystem::path(path_).concat(L".p3-globals");
    }
    }
    }
    }
    }
    }
    }
    }
    }
    }
    }
    } // .auto-fg / .output-controls own subsequent edits.
    }
    auto destination=tuningFile?tuningSidecar(base_):vfgFile?vfgOptionsSidecar(base_):tierFile?nrTierSidecar(base_):path_;
    if(!compactFile){
        if(upgradeHdr)destination=hdrProtectionSidecar(base_);
        else if(upgradeFsrSrVer)destination=fsrSrVerPath;
        else if(upgradeAmdVfg)destination=amdVfgPath_;
        else if(upgradeNrEditing)destination=nrEditingPath_;
        else if(upgradeSmart)destination=smartSrPath_;
        else if(upgradeRcas)destination=fsrRcasPath_;
        else if(upgradeXessSr)destination=xessSrPath_;
        else if(upgradeDenoise)destination+=L".video-denoise";
        else if(upgrade)destination+=L".fg-options";
        if(sidecarTooLong(destination))destination=compactSidecar(base_);
    }
    std::error_code ec;
    std::filesystem::create_directories(destination.parent_path(), ec);
    const auto temporary=std::filesystem::path(destination).concat(L".tmp");
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) { error_ = L"预设库写入失败"; return false; }
    DWORD written = 0;
    const bool ok = WriteFile(file, data.data(), DWORD(data.size()), &written, nullptr) && written == data.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok || !MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(temporary, ec);
        error_ = ok ? L"预设库替换失败" : L"预设库写入失败";
        return false;
    }
    path_=std::move(destination);
    return true;
}

bool PresetLibrary::put(const PresetEntry& entry, bool replace) {
    if (!nameOk(entry.name)) { error_ = L"预设名称非法"; return false; }
    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const PresetEntry& e) { return e.name == entry.name; });
    if (found != entries_.end()) {
        if (!replace) { error_ = L"同名预设已存在"; return false; }
        if (found->builtin) { error_ = L"内置预设不能覆盖，请换一个名称"; return false; }
        const auto before = *found; *found = entry;
        if (save()) return true;
        *found = before; return false;
    }
    if (entries_.size() >= 64) { error_ = L"预设数量已达上限"; return false; }
    entries_.push_back(entry);
    if (save()) return true;
    entries_.pop_back(); return false;
}

bool PresetLibrary::rename(size_t index, std::wstring name) {
    if (index >= entries_.size() || entries_[index].builtin) { error_ = L"内置预设不能改名"; return false; }
    if (!nameOk(name)) { error_ = L"预设名称非法"; return false; }
    if (std::any_of(entries_.begin(), entries_.end(), [&](const PresetEntry& e) { return e.name == name; })) { error_ = L"同名预设已存在"; return false; }
    const auto oldDefault = defaultName_;
    const auto oldName = entries_[index].name;
    if (defaultName_ == oldName) defaultName_ = name;
    entries_[index].name = std::move(name);
    if (save()) return true;
    entries_[index].name = oldName;
    defaultName_ = oldDefault;
    return false;
}

bool PresetLibrary::duplicate(size_t index) {
    if (index >= entries_.size()) return false;
    if (entries_.size() >= 64) { error_ = L"预设数量已达上限"; return false; }
    PresetEntry copy = entries_[index];
    copy.builtin = false;
    for (int n = 2; n < 100; ++n) {
        std::wstring candidate = copy.name + L" " + std::to_wstring(n);
        if (std::none_of(entries_.begin(), entries_.end(), [&](const PresetEntry& e) { return e.name == candidate; })) { copy.name = std::move(candidate); break; }
    }
    entries_.insert(entries_.begin() + std::ptrdiff_t(index) + 1, std::move(copy));
    if (save()) return true;
    entries_.erase(entries_.begin() + std::ptrdiff_t(index) + 1);
    return false;
}

bool PresetLibrary::erase(size_t index) {
    if (index >= entries_.size()) return false;
    if (entries_[index].builtin) { error_ = L"内置预设不能删除；可以复制后修改"; return false; }
    const auto oldDefault = defaultName_;
    const auto removed = entries_[index];
    if (defaultName_ == entries_[index].name) defaultName_.clear();
    entries_.erase(entries_.begin() + std::ptrdiff_t(index));
    if (save()) return true;
    entries_.insert(entries_.begin() + std::ptrdiff_t(index), removed);
    defaultName_ = oldDefault;
    return false;
}

bool PresetLibrary::setDefault(size_t index) {
    if (index >= entries_.size()) return false;
    const auto oldDefault = defaultName_;
    defaultName_ = entries_[index].name;
    if (save()) return true;
    defaultName_ = oldDefault;
    return false;
}

bool PresetLibrary::clearDefault() {
    const auto oldDefault = defaultName_;
    defaultName_.clear();
    if (save()) return true;
    defaultName_ = oldDefault;
    return false;
}

const std::optional<size_t> PresetLibrary::defaultIndex() const {
    if (defaultName_.empty()) return std::nullopt;
    for (size_t i = 0; i < entries_.size(); ++i) if (entries_[i].name == defaultName_) return i;
    return std::nullopt;
}

void PresetLibrary::apply(const PresetEntry& entry, EnhancementSettings& settings) {
    const auto keepFlow = PresetFlowSettings::capture(settings);
    // fromChain() rewrites every stage field, including the ones this preset
    // does not claim (a colour grade travels inside the chain because the
    // colour stage is part of it). Keep the unclaimed parts exactly as the
    // caller had them, so "chain only" never silently resets a colour look.
    const auto keepColor = settings.color;
    const auto keepAdditionalColors = settings.additionalColors;
    const auto keepAdditionalColorCount = settings.additionalColorCount;
    const auto keepMultiplier = settings.multiplier;
    const auto keepStrict = settings.fgStrictAdmission;
    const auto keepBackend = settings.frameGenerationBackend;
    const auto keepQuality = settings.vfgQuality;
    applyRenderingPreset(entry,settings);
    const auto keepAudioSync = settings.audioSync;
    const auto keepAudioOffset = settings.audioOffsetMs;
    if (entry.contents & presetContentMask(PresetContent::Chain)) {
        if (entry.tuning && !entry.chain.firstOf(EffectType::NrStabilizer)) settings.nrHoldStrength = 0;
        fromChain(entry.chain, settings);
        if (entry.builtin && !entry.globals) {
            if (entry.name == L"流畅") settings.srTarget = pipeline::SrTarget::Qhd;
            else if (entry.name == L"均衡" || entry.name == L"极致") settings.srTarget = pipeline::SrTarget::Uhd4K;
        }
    }
    if (entry.contents & presetContentMask(PresetContent::Color)) {
        auto colors = settings;
        fromChain(entry.chain, colors);
        settings.color = entry.color; // legacy single-grade compatibility field
        settings.additionalColors = colors.additionalColors;
        settings.additionalColorCount = colors.additionalColorCount;
    } else {
        settings.color = keepColor;
        settings.additionalColors = keepAdditionalColors;
        settings.additionalColorCount = keepAdditionalColorCount;
    }
    if (entry.contents & presetContentMask(PresetContent::FrameGeneration)) {
        settings.fgStrictAdmission = entry.chain.fgStrictAdmission;
        settings.multiplier = std::max(1u, entry.fg.multiplier);
        settings.frameGenerationBackend = entry.fg.backend;
        settings.vfgQuality = entry.fg.backend == FrameGenerationBackend::AmdVfg ? keepQuality : entry.fg.vfgQuality;
    } else {
        settings.fgStrictAdmission = keepStrict;
        settings.multiplier = keepMultiplier;
        settings.frameGenerationBackend = keepBackend;
        settings.vfgQuality = keepQuality;
    }
    if (entry.contents & presetContentMask(PresetContent::Audio)) {
        settings.audioSync = entry.audioSync;
        settings.audioOffsetMs = entry.audioOffsetMs;
    } else {
        settings.audioSync = keepAudioSync;
        settings.audioOffsetMs = keepAudioOffset;
    }
    if (entry.flow) {
        if (entry.contents & presetContentMask(PresetContent::Flow)) entry.flow->apply(settings);
        else keepFlow.apply(settings);
    } else settings.nvidiaFlowGrid = keepFlow.nvidiaGrid;
    if (entry.tuning) entry.tuning->apply(settings, entry.contents);
}

bool PresetLibrary::matchesChain(const EffectChain& saved,const EffectChain& current) {
    if(saved.mode!=current.mode||saved.nodeCount>kMaxChainNodes||current.nodeCount>kMaxChainNodes)return false;
    const auto enabledFg=[](const auto& chain){
        const auto* node=chain.firstOf(EffectType::FrameGeneration);
        return node&&node->enabled;
    };
    const bool compareFg = enabledFg(saved) || enabledFg(current);
    if (saved.overflow != current.overflow || saved.beautyDetection != current.beautyDetection) return false;
    if (compareFg && (saved.fgMultiplier != current.fgMultiplier ||
                      saved.fgStrictAdmission != current.fgStrictAdmission)) return false;
    // The node page can separate overlapping cards just after loading. Their
    // canvas coordinates are saved, but have no effect on the preset name.
    const auto sameNode = [](const ChainNode& left, const ChainNode& right) {
        if (left.viewX == right.viewX && left.viewY == right.viewY) return left == right;
        auto aligned = left;
        aligned.viewX = right.viewX; aligned.viewY = right.viewY;
        return aligned == right;
    };
    // An inactive FG node can be absent or retained for the next toggle.
    // Its remembered multiplier/admission flags do not describe rendered output.
    const auto skipFg=[](const auto& chain,uint32_t& i){
        while(i<chain.nodeCount&&chain.nodes[i].type==EffectType::FrameGeneration)++i;
    };
    uint32_t a=0,b=0;
    while(true){
        if (!compareFg) { skipFg(saved,a); skipFg(current,b); }
        if(a==saved.nodeCount||b==current.nodeCount)return a==saved.nodeCount&&b==current.nodeCount;
        if (!sameNode(saved.nodes[a++], current.nodes[b++])) return false;
    }
}
ChainValidation PresetLibrary::applyToChain(const PresetEntry& entry, EffectChain& chain,
                                           EnhancementSettings& settings) {
    if (entry.kind != chain.mode) return {false, "预设编辑模式不匹配"};
    if (entry.contents & ~kPresetAllContent) return {false, "预设内容类型无效"};
    if (const auto v = validateChain(chain); !v.accepted) return v;
    if (const auto v = validateChain(entry.chain); !v.accepted) return v;
    const bool hasChain = (entry.contents & presetContentMask(PresetContent::Chain)) != 0;
    const bool hasColor = (entry.contents & presetContentMask(PresetContent::Color)) != 0;
    const bool hasFg = (entry.contents & presetContentMask(PresetContent::FrameGeneration)) != 0;
    auto nextSettings = settings;
    apply(entry, nextSettings);
    auto next = hasChain ? entry.chain : chain;
    next.mode = chain.mode;
    next.fgStrictAdmission = hasFg ? entry.chain.fgStrictAdmission : chain.fgStrictAdmission;

    if (hasChain || hasColor) {
        // Do not round-trip through toChain(): that canonicalises node order
        // and erases positions, even for presets that only carry audio.
        const auto& source = hasColor ? entry.chain : chain;
        std::vector<ChainNode> colors;
        for (uint32_t i = 0; i < source.nodeCount; ++i)
            if (source.nodes[i].type == EffectType::Color) colors.push_back(source.nodes[i]);
        if (hasColor) {
            // Legacy colour-only entries can carry the grade outside the chain.
            if (colors.empty() && (!hasChain || entry.color.enabled)) {
                ChainNode color; color.type = EffectType::Color; colors.push_back(color);
            }
            if (!colors.empty()) {
                colors.front().color = entry.color;
                colors.front().enabled = entry.color.enabled;
            }
        }
        const auto needed = next.nodeCount - next.countOf(EffectType::Color) + colors.size();
        if (needed > kMaxChainNodes) return {false, "合并后的节点数量超出上限"};
        auto arranged = next;
        arranged.nodes = {}; arranged.nodeCount = 0;
        size_t colorIndex = 0;
        uint32_t insertAt = 0;
        for (uint32_t i = 0; i < next.nodeCount; ++i) {
            auto node = next.nodes[i];
            if (node.type == EffectType::Color) {
                if (colorIndex == colors.size()) continue;
                node.color = colors[colorIndex].color;
                node.enabled = colors[colorIndex++].enabled;
                arranged.nodes[arranged.nodeCount++] = node;
                insertAt = arranged.nodeCount;
            } else arranged.nodes[arranged.nodeCount++] = node;
        }
        // New instances have the saved positions; existing slots keep theirs.
        while (colorIndex < colors.size()) {
            for (uint32_t i = arranged.nodeCount; i > insertAt; --i)
                arranged.nodes[i] = arranged.nodes[i - 1];
            arranged.nodes[insertAt++] = colors[colorIndex++];
            ++arranged.nodeCount;
        }
        next = arranged;
    }
    if (hasChain || hasFg) {
        auto* fg = next.firstOf(EffectType::FrameGeneration);
        // A saved disabled node is an explicit off state even when the
        // preset omits the optional frame generation settings.
        if (hasFg || !fg || fg->enabled) {
            if (!hasFg) next.fgMultiplier = chain.fgMultiplier;
            if (!fg && nextSettings.multiplier > 1) {
                if (next.nodeCount == kMaxChainNodes) return {false, "合并后无法添加补帧节点"};
                fg = &next.nodes[next.nodeCount++];
                *fg = {}; fg->type = EffectType::FrameGeneration;
            }
            if (fg) fg->enabled = nextSettings.multiplier > 1;
            if (nextSettings.multiplier > 1) next.fgMultiplier = nextSettings.multiplier;
        }
    }
    if (const auto v = validateChain(next); !v.accepted) return v;
    if (hasChain || hasColor) fromChain(next, nextSettings);
    if (!nextSettings.validate().empty()) return {false, "预设参数无效"};
    chain = next; settings = nextSettings;
    return {};
}

ChainValidation PresetLibrary::applyToEditor(const PresetEntry& entry, NodeEditorDocument& document,
                                            EnhancementSettings& settings) {
    if (entry.kind != ChainMode::Node || document.nodes.mode != ChainMode::Node)
        return {false, "预设编辑模式不匹配"};
    if (entry.contents & ~kPresetAllContent) return {false, "预设内容类型无效"};
    if (auto v = document.layout.validate(document.nodes); !v.accepted) return v;
    if (auto v = validateChain(entry.chain); !v.accepted) return v;
    if (entry.nodeConfiguration && (!entry.nodeConfiguration->valid() || entry.nodeConfiguration->chain != entry.chain))
        return {false, "预设编辑快照无效"};
    auto next = std::make_unique<NodeEditorDocument>(document);
    auto& nodes = next->nodes; auto& layout = next->layout;
    auto values = settings;
    if (document.globals) document.globals->apply(values);
    const auto strength = values.vsrStrength, sharpness = values.nisSharpness;
    const auto keepFlow = PresetFlowSettings::capture(values);
    const auto keepFgBackend = values.frameGenerationBackend;
    const auto keepVfgQuality = values.vfgQuality;
    const auto keepAmdVfgFlow = values.amdVfgFlowResolution;
    const auto keepVfgFlow = values.vfgFlowResolution;
    const auto keepVfgHighFlow = values.vfgHighFlowResolution;
    const auto keepVfgPerf = values.vfgPerfOptimized;
    if ((entry.contents & presetContentMask(PresetContent::Chain)) && entry.nodeConfiguration) {
        const auto& saved = *entry.nodeConfiguration;
        if (saved.editor) *next = *saved.editor;
        else { nodes = saved.chain; if (auto v = layout.initialize(nodes); !v.accepted) return v; }
        saved.apply(values);
        if (saved.editor && saved.editor->globals) saved.editor->globals->apply(values);
        if (!(entry.contents & presetContentMask(PresetContent::Color))) {
            PresetEntry keep; keep.kind = ChainMode::Node; keep.chain.mode = ChainMode::Node;
            keep.contents = presetContentMask(PresetContent::Color);
            for (uint32_t i = 0; i < document.nodes.nodeCount; ++i)
                if (document.nodes.nodes[i].type == EffectType::Color)
                    keep.chain.nodes[keep.chain.nodeCount++] = document.nodes.nodes[i];
            if (keep.chain.nodeCount) {
                keep.color = keep.chain.nodes[0].color; keep.color.enabled = keep.chain.nodes[0].enabled;
                if (auto v = applyToEditor(keep, *next, values); !v.accepted) return v;
            } else {
                for (uint32_t i = nodes.nodeCount; i > 0; --i)
                    if (nodes.nodes[i-1].type == EffectType::Color)
                        if (auto v = layout.remove(nodes, layout.ids[i-1]); !v.accepted) return v;
            }
        }
        if (!(entry.contents & presetContentMask(PresetContent::FrameGeneration))) {
            const auto* savedFg = nodes.firstOf(EffectType::FrameGeneration);
            if (!savedFg || savedFg->enabled) {
                PresetEntry keep; keep.kind = ChainMode::Node; keep.chain.mode = ChainMode::Node;
                keep.contents = presetContentMask(PresetContent::FrameGeneration);
                const auto* old = document.nodes.firstOf(EffectType::FrameGeneration);
                keep.fg = {old && old->enabled ? document.nodes.fgMultiplier : 1, keepFgBackend, keepVfgQuality};
                if (auto v = applyToEditor(keep, *next, values); !v.accepted) return v;
            } else {
                values.frameGenerationBackend = keepFgBackend;
                values.vfgQuality = keepVfgQuality;
            }
            nodes.fgStrictAdmission = document.nodes.fgStrictAdmission;
        }
        if (entry.contents & presetContentMask(PresetContent::Audio)) {
            values.audioSync = entry.audioSync; values.audioOffsetMs = entry.audioOffsetMs;
        }
    } else if (entry.contents & presetContentMask(PresetContent::Chain)) {
        // Whole-chain replacement discards the old order, not saved colours.
        // Sort only the helper INPUT, so detached tail nodes do not reject it.
        const auto rank = [](const ChainNode& n) {
            switch (n.type) {
            case EffectType::VideoDenoise: return -1;
            case EffectType::Color: return 0;
            case EffectType::AntiAliasing: return 1;
            case EffectType::SuperResolution: return 2;
            case EffectType::NrEnhance: return 3;
            case EffectType::Protection: return 4;
            case EffectType::NrStabilizer: return 5;
            case EffectType::Beauty: return 6;
            case EffectType::VideoHdr: return 7;
            case EffectType::Exclusion: return 8;
            default: return 9;
            }
        };
        std::stable_sort(nodes.nodes.begin(), nodes.nodes.begin() + nodes.nodeCount,
                         [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
        if (auto v = applyToChain(entry, nodes, values); !v.accepted) return v;
        if (auto v = layout.initialize(nodes); !v.accepted) return v;
    } else {
        const auto append = [&](ChainNode node, uint32_t after, bool attach) -> ChainValidation {
            if (nodes.nodeCount >= kMaxChainNodes || layout.nextId == (std::numeric_limits<uint32_t>::max)())
                return {false, "节点容量或标识已耗尽"};
            const uint32_t index = nodes.nodeCount++, id = layout.nextId++;
            // New slots are placed below existing cards, not on top of them.
            for (uint32_t i = 0; i < index; ++i)
                node.viewY = (std::max)(node.viewY, nodes.nodes[i].viewY + 300);
            nodes.nodes[index] = node; layout.ids[index] = id; layout.next[index] = 0;
            if (attach) {
                auto& edge = after == NodeGraphLayout::Input ? layout.inputNext :
                    layout.next[size_t(layout.indexOf(nodes, after))];
                layout.next[index] = edge; edge = id;
            }
            return layout.validate(nodes);
        };
        if (entry.contents & presetContentMask(PresetContent::Color)) {
            std::vector<ChainNode> incoming; std::vector<uint32_t> existing;
            const auto& source = entry.nodeConfiguration && entry.nodeConfiguration->editor ?
                entry.nodeConfiguration->editor->nodes : entry.chain;
            for (uint32_t i = 0; i < source.nodeCount; ++i)
                if (source.nodes[i].type == EffectType::Color) incoming.push_back(source.nodes[i]);
            if (incoming.empty()) { ChainNode n; n.type = EffectType::Color; incoming.push_back(n); }
            incoming.front().color = entry.color; incoming.front().enabled = entry.color.enabled;
            for (uint32_t i = 0; i < nodes.nodeCount; ++i)
                if (nodes.nodes[i].type == EffectType::Color) existing.push_back(layout.ids[i]);
            const size_t kept = (std::min)(incoming.size(), existing.size());
            for (size_t i = 0; i < kept; ++i) {
                auto& node = nodes.nodes[size_t(layout.indexOf(nodes, existing[i]))];
                node.color = incoming[i].color; node.enabled = incoming[i].enabled;
            }
            for (size_t i = existing.size(); i > kept; --i)
                if (auto v = layout.remove(nodes, existing[i - 1]); !v.accepted) return v;
            uint32_t after = kept ? existing[kept - 1] : NodeGraphLayout::Input;
            for (size_t i = kept; i < incoming.size(); ++i) {
                if (auto v = append(incoming[i], after, true); !v.accepted) return v;
                after = layout.ids[nodes.nodeCount - 1];
            }
        }
        if (entry.contents & presetContentMask(PresetContent::FrameGeneration)) {
            auto* node = nodes.firstOf(EffectType::FrameGeneration);
            if (!node && entry.fg.multiplier > 1) {
                uint32_t after = NodeGraphLayout::Input, end = layout.inputNext;
                while (end > NodeGraphLayout::Output) {
                    after = end; end = layout.next[size_t(layout.indexOf(nodes, end))];
                }
                ChainNode added; added.type = EffectType::FrameGeneration;
                if (auto v = append(added, after, end == NodeGraphLayout::Output); !v.accepted) return v;
                node = nodes.firstOf(EffectType::FrameGeneration);
            }
            if (node) node->enabled = entry.fg.multiplier > 1;
            nodes.fgStrictAdmission = entry.nodeConfiguration && entry.nodeConfiguration->editor ?
                entry.nodeConfiguration->editor->nodes.fgStrictAdmission : entry.chain.fgStrictAdmission;
            if (entry.fg.multiplier > 1) nodes.fgMultiplier = entry.fg.multiplier;
            values.frameGenerationBackend = entry.fg.backend;
            values.vfgQuality = entry.fg.vfgQuality;
        }
        if (entry.contents & presetContentMask(PresetContent::Audio)) {
            values.audioSync = entry.audioSync; values.audioOffsetMs = entry.audioOffsetMs;
        }
    }
    if (auto v = layout.validate(nodes); !v.accepted) return v;
    auto runtime = std::make_unique<EffectChain>(); runtime->mode = ChainMode::Node;
    const auto projected = layout.project(nodes, *runtime);
    if (projected.accepted) fromChain(*runtime, values);
    else {
        uint32_t end = layout.inputNext;
        while (end > NodeGraphLayout::Output) end = layout.next[size_t(layout.indexOf(nodes, end))];
        if (end != NodeGraphLayout::Input) return projected;
    }
    values.amdVfgFlowResolution = keepAmdVfgFlow;
    // Applying the saved editor globals can already have overwritten these
    // values before applyRenderingPreset sees a chain-only preset (#521).
    if (!(entry.contents & presetContentMask(PresetContent::FrameGeneration)) ||
        entry.fg.backend == FrameGenerationBackend::AmdVfg) {
        values.vfgQuality = keepVfgQuality;
    }
    if (!appliesVfgOptions(entry)) {
        values.vfgFlowResolution = keepVfgFlow;
        values.vfgHighFlowResolution = keepVfgHighFlow;
        values.vfgPerfOptimized = keepVfgPerf;
    }
    if (!appliesSrOptions(entry)) { values.vsrStrength = strength; values.nisSharpness = sharpness; }
    applyRenderingPreset(entry,values);
    if (entry.flow) {
        if (entry.contents & presetContentMask(PresetContent::Flow)) entry.flow->apply(values);
        else keepFlow.apply(values);
    } else values.nvidiaFlowGrid = keepFlow.nvidiaGrid;
    if (entry.tuning) entry.tuning->apply(values, entry.contents);
    if (next->globals || ChainGlobalSettings::capture(values) != ChainGlobalSettings::capture(settings))
        next->globals = ChainGlobalSettings::capture(values);
    auto contract = std::make_unique<ChainConfiguration>(ChainConfiguration::capture(*runtime, values));
    contract->editor = std::make_shared<NodeEditorDocument>(*next);
    // An incomplete draft may choose XeSS 2X while the accepted runtime is
    // still DLSS 6X. Never validate that accidental flat-settings combination.
    // The document contract checks every detached node against draft globals.
    auto projectedValues = values; fromChain(*runtime, projectedValues);
    if (!contract->valid() || !projectedValues.validate().empty()) return {false, "预设节点参数无效"};
    document = *next; settings = values; return {};
}

bool PresetLibrary::importLegacy(const std::vector<PresetEntry>& incoming) {
    bool changed = false;
    for (const auto& entry : incoming) {
        if (!nameOk(entry.name)) continue;
        const bool duplicateName = std::any_of(entries_.begin(), entries_.end(), [&](const PresetEntry& e) { return e.name == entry.name; });
        if (duplicateName) continue;   // never overwrite what the user already has
        if (entries_.size() >= 64) break;
        entries_.push_back(entry);
        changed = true;
    }
    return changed ? save() : true;
}

std::string PresetLibrary::serialize() const {
    const auto fsrSrVerPath = fsrSrVerSidecar(base_);
    const bool hasNrSidecar=path_==legacyNrStackPath_||path_==nrEditingPath_;
    const int minimumVersion = path_ == hdrProtectionSidecar(base_) ? kHdrProtectionPresetVersion
        : path_ == fsrSrVerPath ? kFsrSrVersionPresetVersion
        : path_ == amdVfgPath_ ? kAmdVfgPresetVersion
        : hasNrSidecar ? kNrEditingPresetVersion : 1;
    return encodeEntries(entries_, defaultName_, minimumVersion);
}

std::string PresetLibrary::encodeEntries(const std::vector<PresetEntry>& entries_, const std::wstring& defaultName_, int minimumVersion) {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(std::numeric_limits<float>::max_digits10);
    const bool multi = std::any_of(entries_.begin(), entries_.end(), [](const auto& e) {
        return std::count_if(e.chain.nodes.begin(), e.chain.nodes.begin() + e.chain.nodeCount,
                            [](const auto& n) { return n.type == EffectType::Color; }) > 1;
    });
    const bool layerSizes=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return std::any_of(e.chain.nodes.begin(),e.chain.nodes.begin()+e.chain.nodeCount,[](const auto& n){
            return n.type==EffectType::NrEnhance&&n.nr.sizePolicy!=pipeline::NrSizePolicy::Realtime;
        });
    });
    const bool editor = std::any_of(entries_.begin(), entries_.end(), [](const auto& e) { return e.nodeConfiguration.has_value(); });
    const bool globals = std::any_of(entries_.begin(), entries_.end(), [](const auto& e) {
        return e.nodeConfiguration && e.nodeConfiguration->editor && e.nodeConfiguration->editor->globals;
    });
    const bool rendering=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){return e.globals.has_value();});
    const bool vfg=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        if((e.fg.backend==FrameGenerationBackend::Vfg||e.fg.backend==FrameGenerationBackend::Anr||e.fg.backend==FrameGenerationBackend::AmdFrc||e.fg.backend==FrameGenerationBackend::Rife||e.fg.backend==FrameGenerationBackend::AmdVfg)||e.fg.vfgQuality!=1||
           (e.globals&&((e.globals->fgBackend==FrameGenerationBackend::Vfg||e.globals->fgBackend==FrameGenerationBackend::Anr||e.globals->fgBackend==FrameGenerationBackend::AmdFrc||e.globals->fgBackend==FrameGenerationBackend::Rife||e.globals->fgBackend==FrameGenerationBackend::AmdVfg)||e.globals->vfgQuality!=1)))return true;
        if(!e.nodeConfiguration)return false;const auto& c=*e.nodeConfiguration;
        return (c.fgBackend==FrameGenerationBackend::Vfg||c.fgBackend==FrameGenerationBackend::Anr||c.fgBackend==FrameGenerationBackend::AmdFrc||c.fgBackend==FrameGenerationBackend::Rife||c.fgBackend==FrameGenerationBackend::AmdVfg)||c.vfgQuality!=1||
            (c.editor&&c.editor->globals&&((c.editor->globals->fgBackend==FrameGenerationBackend::Vfg||c.editor->globals->fgBackend==FrameGenerationBackend::Anr||c.editor->globals->fgBackend==FrameGenerationBackend::AmdFrc||c.editor->globals->fgBackend==FrameGenerationBackend::Rife||c.editor->globals->fgBackend==FrameGenerationBackend::AmdVfg)||c.editor->globals->vfgQuality!=1));
    });
    const bool correction=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        for(unsigned i=0;i<e.chain.nodeCount;++i)if(e.chain.nodes[i].nr.residual.extendedSchema())return true;
        return false;});
    const bool correctionExtended=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        for(unsigned i=0;i<e.chain.nodeCount;++i)if(e.chain.nodes[i].nr.residual.correction.extendedControls())return true;
        return false;});
    const bool flow=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){return e.flow.has_value()||(e.contents&presetContentMask(PresetContent::Flow));});
    const auto tuningOf=[](const PresetEntry& e)->bool{
        if(e.globals&&(e.globals->hdrCurve!=HdrCurveSettings{}||e.globals->hdrMetadata!=HdrMetadataSettings{}))return true;
        if(e.nodeConfiguration&&(e.nodeConfiguration->hdrCurve!=HdrCurveSettings{}||e.nodeConfiguration->hdrMetadata!=HdrMetadataSettings{}))return true;
        if(e.nodeConfiguration&&e.nodeConfiguration->editor&&e.nodeConfiguration->editor->globals){
            const auto& g=*e.nodeConfiguration->editor->globals;
            return g.hdrCurve!=HdrCurveSettings{}||g.hdrMetadata!=HdrMetadataSettings{};}
        return false;};
    const bool tuning=std::any_of(entries_.begin(),entries_.end(),tuningOf);
    const bool dlss=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        if(e.globals&&e.globals->dlssSrModel!=0)return true;
        if(!e.nodeConfiguration)return false;
        const auto& c=*e.nodeConfiguration;
        return c.dlssSrModel!=0||(c.editor&&c.editor->globals&&c.editor->globals->dlssSrModel!=0);
    });
    const auto oldModel=[](const EffectChain& chain){
        return std::any_of(chain.nodes.begin(),chain.nodes.begin()+chain.nodeCount,[](const auto& n){
            return n.type==EffectType::NrEnhance&&!n.nr.model.performance;});};
    const bool nrModel=std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){
        return oldModel(e.chain)||(e.nodeConfiguration&&(oldModel(e.nodeConfiguration->chain)||
            (e.nodeConfiguration->editor&&oldModel(e.nodeConfiguration->editor->nodes))));});
    // v14: anti-aliasing / beauty nodes, or a chain longer than the old 16 nodes.
    const auto effectNodes=[](const EffectChain& chain){
        return chain.nodeCount>16||std::any_of(chain.nodes.begin(),chain.nodes.begin()+chain.nodeCount,[](const auto& n){
            return n.type==EffectType::AntiAliasing||n.type==EffectType::Beauty;});};
    const bool effects=std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){
        return effectNodes(e.chain)||(e.nodeConfiguration&&(effectNodes(e.nodeConfiguration->chain)||
            (e.nodeConfiguration->editor&&effectNodes(e.nodeConfiguration->editor->nodes))));});
    // v15: beauty nodes, or the chain's shared face detection values.
    const auto beautyChain=[](const EffectChain& chain){
        return chain.beautyDetection!=BeautyDetection{}||std::any_of(chain.nodes.begin(),chain.nodes.begin()+chain.nodeCount,[](const auto& n){
            return n.type==EffectType::Beauty;});};
    const bool beauty=std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){
        return beautyChain(e.chain)||(e.nodeConfiguration&&(beautyChain(e.nodeConfiguration->chain)||
            (e.nodeConfiguration->editor&&beautyChain(e.nodeConfiguration->editor->nodes))));});
    // v16: three-step SR prescale / output in any stored globals.
    const auto srStageOf=[](const ChainGlobalSettings& g){return g.dualSrEnabled||g.dualSrTarget!=pipeline::SrTarget::Uhd4K||g.dualSrQuality!=kDefaultVideoSrQuality||g.srPrescale!=pipeline::SrPrescale::Off||g.srOutput!=pipeline::SrOutput::Target;};
    const bool srStage=std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){
        if(e.globals&&srStageOf(*e.globals))return true;
        if(!e.nodeConfiguration)return false;
        const auto& c=*e.nodeConfiguration;
        return srStageOf(c)||(c.editor&&c.editor->globals&&srStageOf(*c.editor->globals));
    });
    const auto dualOf=[](const ChainGlobalSettings& g){return g.dualSrEnabled||g.dualSrTarget!=pipeline::SrTarget::Uhd4K||g.dualSrQuality!=kDefaultVideoSrQuality;};
    const bool dual=std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){return (e.globals&&dualOf(*e.globals))||(e.nodeConfiguration&&(dualOf(*e.nodeConfiguration)||(e.nodeConfiguration->editor&&e.nodeConfiguration->editor->globals&&dualOf(*e.nodeConfiguration->editor->globals))));});
    // RTX Video SR high bitrate / streaming values (16..23, base or second pass)
    // are rejected by older readers: own version and file (v18, upstream's own).
    const auto videoAiOf=[](const ChainGlobalSettings& g){return vfxVideoSr(g.videoSrQuality)||vfxVideoSr(g.dualSrQuality);};
    const bool videoAi=std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){return (e.globals&&videoAiOf(*e.globals))||(e.nodeConfiguration&&(videoAiOf(*e.nodeConfiguration)||(e.nodeConfiguration->editor&&e.nodeConfiguration->editor->globals&&videoAiOf(*e.nodeConfiguration->editor->globals))));});
    // DLSS SR / FSR as the second double SR pass (2026-11-08): readers up to v18
    // reject a second value outside RTX Video SR, so it has its own version and file.
    const auto anySrOf=[](const ChainGlobalSettings& g){return !rtxVideoSr(g.dualSrQuality);};
    const bool anySr=std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){return (e.globals&&anySrOf(*e.globals))||(e.nodeConfiguration&&(anySrOf(*e.nodeConfiguration)||(e.nodeConfiguration->editor&&e.nodeConfiguration->editor->globals&&anySrOf(*e.nodeConfiguration->editor->globals))));});
    // DLAA anti-aliasing nodes (2026-11-08): readers up to v19 / session v14 refuse
    // method 3, so a library holding one has its own version and file.
    const auto dlaaChain=[](const EffectChain& chain){
        return std::any_of(chain.nodes.begin(),chain.nodes.begin()+chain.nodeCount,[](const auto& n){
            return n.type==EffectType::AntiAliasing&&n.aa.method==AntiAliasMethod::Dlaa;});};
    const bool dlaa=std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){
        return dlaaChain(e.chain)||(e.nodeConfiguration&&(dlaaChain(e.nodeConfiguration->chain)||
            (e.nodeConfiguration->editor&&dlaaChain(e.nodeConfiguration->editor->nodes))));});
    const bool outputControls=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return hasOutputControls(e.chain)||(e.nodeConfiguration&&(hasOutputControls(e.nodeConfiguration->chain)||
            (e.nodeConfiguration->editor&&hasOutputControls(e.nodeConfiguration->editor->nodes))));
    });
    const bool individualModes=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return hasExclusionModes(e.chain)||(e.nodeConfiguration&&
            (hasExclusionModes(e.nodeConfiguration->chain)||(e.nodeConfiguration->editor&&
             hasExclusionModes(e.nodeConfiguration->editor->nodes))));
    });
    const bool originalHalfRate=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return e.flow&&e.flow->content==ContentRate::Capture60To30Original;
    });
    const bool rife=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        const auto usesRife=[](const auto& config){return config.fgBackend==FrameGenerationBackend::Rife;};
        return e.fg.backend==FrameGenerationBackend::Rife||(e.globals&&usesRife(*e.globals))||
            (e.nodeConfiguration&&(usesRife(*e.nodeConfiguration)||(e.nodeConfiguration->editor&&
                e.nodeConfiguration->editor->globals&&usesRife(*e.nodeConfiguration->editor->globals))));
    });
    const bool denoise=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return e.chain.firstOf(EffectType::VideoDenoise) ||
            (e.nodeConfiguration && hasVideoDenoise(*e.nodeConfiguration));
    });
    const bool xessSr=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return (e.globals&&hasXessSr(*e.globals))||(e.nodeConfiguration&&configurationHasXessSr(*e.nodeConfiguration));
    });
    const bool rcas=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return (e.globals&&e.globals->fsrSrSharpness!=0)||(e.nodeConfiguration&&configurationHasRcas(*e.nodeConfiguration));
    });
    const bool smart=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return (e.globals&&e.globals->smartSr)||(e.nodeConfiguration&&configurationHasSmartSr(*e.nodeConfiguration));
    });
    const bool fsrSrVer=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return (e.globals&&hasFsrSrVersion(*e.globals))||(e.nodeConfiguration&&configurationHasFsrSrVersion(*e.nodeConfiguration));
    });
    const bool amdVfg=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        const auto usesAmdVfg=[](const auto& config) {
            return config.fgBackend == FrameGenerationBackend::AmdVfg ||
                config.amdVfgFlowResolution != kDefaultVfgFlowResolution;
        };
        return e.fg.backend==FrameGenerationBackend::AmdVfg||(e.globals&&usesAmdVfg(*e.globals))||
            (e.nodeConfiguration&&(usesAmdVfg(*e.nodeConfiguration)||(e.nodeConfiguration->editor&&
                e.nodeConfiguration->editor->globals&&usesAmdVfg(*e.nodeConfiguration->editor->globals))));
    });
    const bool nrEditing=std::any_of(entries_.begin(),entries_.end(),[](const auto& entry){
        return entry.color.afterNr||hasNrLayerEditing(entry.chain)||(entry.globals&&hasNrEditingGlobals(*entry.globals))||
            (entry.flow&&entry.flow->nvidiaGrid!=kDefaultNvidiaFlowGrid)||
            (entry.nodeConfiguration&&hasNrEditing(*entry.nodeConfiguration));
    });
    const bool nrTier=std::any_of(entries_.begin(),entries_.end(),[](const auto& entry){
        return hasNrTier(entry.chain)||(entry.nodeConfiguration&&configurationHasNrTier(*entry.nodeConfiguration));
    });
    const bool hdrProtection=std::any_of(entries_.begin(),entries_.end(),[](const auto& entry){
        return hasHdrProtection(entry.chain)||(entry.nodeConfiguration&&configurationHasHdrProtection(*entry.nodeConfiguration));
    });
    const bool vfgOptions=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return appliesVfgOptions(e) || (e.globals && !e.inheritVfgOptions && hasVfgOptions(*e.globals)) ||
               (e.nodeConfiguration && configurationHasVfgOptions(*e.nodeConfiguration));
    });
    const bool extended=std::any_of(entries_.begin(),entries_.end(),[](const auto& e){
        return e.tuning || (e.globals && hasSrOptions(*e.globals)) ||
               (e.nodeConfiguration && configurationHasSrOptions(*e.nodeConfiguration));
    });
    const int version=std::max(minimumVersion, extended?kTuningPresetVersion:vfgOptions?kVfgOptionsPresetVersion:
        nrTier?kNrTierPresetVersion:hdrProtection?kHdrProtectionPresetVersion:fsrSrVer?kFsrSrVersionPresetVersion:amdVfg?kAmdVfgPresetVersion:nrEditing?kNrEditingPresetVersion:smart?29:rcas?28:xessSr?27:denoise?26:(individualModes||originalHalfRate||rife)?25:outputControls?21:dlaa?20:anySr?19:videoAi?18:dual?17:srStage?16:beauty?15:effects?14:nrModel?13:dlss?12:tuning?11:flow?10:correctionExtended?9:correction?8:vfg?7:rendering?6:globals?5:editor?4:layerSizes?3:multi?2:1);
    o << "VEYRA_PRESET_LIBRARY " << version << '\n' << std::quoted(utf8(defaultName_)) << ' ' << entries_.size() << '\n';
    for (const auto& e : entries_) {
        o << std::quoted(utf8(e.name)) << ' ' << std::quoted(utf8(e.note)) << ' '
          << int(e.kind) << ' ' << (e.builtin ? 1 : 0) << ' ' << e.contents << ' '
          << e.fg.multiplier << ' ' << int(e.fg.backend) << ' ' << int(e.audioSync) << ' ' << e.audioOffsetMs << ' '
          << e.chain.nodeCount << ' ' << int(e.chain.mode) << ' ' << e.chain.fgMultiplier << ' '
          << (e.chain.fgStrictAdmission ? 1 : 0) << ' ';
        if(version>=22)o<<0 /* retired automatic multiplier slot */<<' ';
        if(version>=7)o<<e.fg.vfgQuality<<' ';
        for (uint32_t i = 0; i < e.chain.nodeCount; ++i) {
            const auto& n = e.chain.nodes[i];
            o << int(n.type) << ' ' << (n.enabled ? 1 : 0) << ' ' << n.viewX << ' ' << n.viewY << ' '
              << n.nr.model.intensity << ' ' << n.nr.model.tone << ' ' << n.nr.model.structure << ' '
              << n.nr.model.skin << ' ' << n.nr.model.style << ' ' << n.nr.model.autoMask << ' ' << n.nr.model.uiCorrection << ' '
              << n.nr.residual.total << ' ' << n.nr.residual.darken << ' ' << n.nr.residual.brighten << ' '
              << n.nr.residual.color << ' ' << n.nr.residual.luminance << ' '
              << int(n.nr.runtime) << ' ' << (n.nr.temporal ? 1 : 0) << ' ' << (n.nr.lowLatencyPairing ? 1 : 0) << ' '
              << (n.protection.enabled ? 1 : 0) << ' ' << n.protection.featherPixels;
            // An ellipse is stored with left and right swapped (no format change;
            // earlier files never hold an inverted box).
            for (const auto& r : n.protection.regions)
                o << ' ' << (r.ellipse ? r.right : r.left) << ' ' << r.top << ' ' << (r.ellipse ? r.left : r.right) << ' ' << r.bottom;
            if(version==23||version>=25)o<<' '<<exclusionModes(n.protection);
            o << ' ' << (n.videoHdr.enabled ? 1 : 0) << ' ' << n.videoHdr.contrast << ' ' << n.videoHdr.saturation << ' '
              << n.videoHdr.middleGray << ' ' << n.videoHdr.peakNits << ' ';
            if(version>=3)o<<int(n.nr.sizePolicy)<<' ';
            if(version>=8){writeNrCorrection(o,n.nr.residual.correction,version>=9);o<<' ';}
            if(version>=13)o<<n.nr.model.performance<<' ';
            if(version>=kNrEditingPresetVersion&&n.type==EffectType::NrEnhance){
                writeNrFineTune(o,n.nr.residual.fineTune);
                o<<' '<<n.nr.residualStack<<' '<<n.nr.stackStrength<<' '<<n.nr.stackLimit<<' '<<n.nr.stackDetail<<' ';
                if(version>=kHdrProtectionPresetVersion)o<<n.nr.model.hdrHighlightProtection<<' ';
                if(version>=kNrTierPresetVersion)o<<int(n.nr.antiFlicker)<<' ';
            }
            if (version>=2 && n.type == EffectType::Color) {
                writeColorSettings(o, n.color, utf8(n.color.lutNameString()), version>=kNrEditingPresetVersion);
                o << ' ';
            }
            if (version>=14 && n.type == EffectType::AntiAliasing) {
                writeAntiAlias(o, n.aa);
                o << ' ';
            }
            if(n.type==EffectType::NrStabilizer)o<<n.holdStrength<<' '<<n.holdTolerance<<' ';
            if (version>=26 && n.type == EffectType::VideoDenoise)
                o << n.videoDenoise.luma << ' ' << n.videoDenoise.chroma << ' ';
            if (version>=15 && n.type == EffectType::Beauty) {
                writeBeauty(o, n.beauty);
                o << ' ';
            }
        }
        if (version >= 15) { writeBeautyDetection(o, e.chain.beautyDetection); o << ' '; }
        o << ' ';
        writeColorSettings(o, e.color, utf8(e.color.lutNameString()), version>=kNrEditingPresetVersion);
        if (version >= 4) {
            o << ' ' << e.nodeConfiguration.has_value();
            if (e.nodeConfiguration) {
                auto session = std::make_unique<ChainSession>(ChainSession::initial({}));
                session->active = ChainMode::Node; session->initialized[1] = true;
                session->configurations[1] = *e.nodeConfiguration;
                o << ' ' << std::quoted(ChainSessionStore::encode(*session));
            }
        }
        if(version>=6){
            o<<' '<<e.globals.has_value();
            if(e.globals){const auto& g=*e.globals;o<<' '<<int(g.srTarget)<<' '<<g.videoSrQuality<<' '<<int(g.fgBackend)<<' '<<int(g.flow)<<' '<<int(g.opticalFlowBackend)<<' '<<g.amdFlowHalfResolution<<' '<<int(g.nrPolicy);writeRendering(o,g,version>=7,version>=11,version>=12,version>=16,version>=17,version>=28,version>=29,version>=kNrEditingPresetVersion,version>=kAmdVfgPresetVersion,version>=kFsrSrVersionPresetVersion);}
        }
        if(version>=10){
            o<<' '<<e.flow.has_value();
            if(e.flow){
                const auto& f=*e.flow;
                o<<' '<<int(f.backend)<<' '<<int(f.quality)<<' '<<f.amdHalfResolution<<' '<<int(f.content);
                if(f.nvidiaGrid!=kDefaultNvidiaFlowGrid)o<<" @nvof-grid "<<f.nvidiaGrid;
            }
        }
        if(version>=kVfgOptionsPresetVersion && e.globals) {
            o << ' ' << e.inheritVfgOptions;
            if (!e.inheritVfgOptions) writeVfgOptions(o, *e.globals);
        }
        if (version >= kTuningPresetVersion) {
            if (e.globals) writeSrOptions(o, *e.globals);
            o << ' ' << e.tuning.has_value();
            if (e.tuning) writeTuning(o, *e.tuning);
        }
        o << '\n';
    }
    return o.str();
}

bool PresetLibrary::parse(const std::string& data, std::vector<PresetEntry>& out, std::wstring& def, std::wstring& error,
                          bool* migrated, bool preserveLegacy, int maxVersion) {
    if (migrated) *migrated = false;
    if (data.size() > kMaxPresetBytes) { error = L"预设库超过 2 MiB"; return false; }
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    std::string magic, quoted;
    int version = 0;
    size_t count = 0;
    // v23 adds region modes and the standalone v24 adds cadence value 6.
    // v25 combines both layouts and adds RIFE as a provider.
    const int allowedVersion=maxVersion>0?std::min(maxVersion,kTuningPresetVersion):kTuningPresetVersion;
    if (!(in >> magic >> version) || magic != "VEYRA_PRESET_LIBRARY" || version < 1 || version > allowedVersion) {
        error = L"预设库格式或版本不支持"; return false;
    }
    if (!(in >> std::quoted(quoted) >> count) || count > 64) { error = L"预设库条目数非法"; return false; }
    def = wide(quoted);
    for (size_t i = 0; i < count; ++i) {
        PresetEntry e;
        std::string name, note;
        int kind = 0, builtin = 0, fgBackend = 0, audioSync = 0, chainMode = 0, strict = 0;
        uint32_t nodeCount = 0;
        if (!(in >> std::quoted(name) >> std::quoted(note) >> kind >> builtin >> e.contents >> e.fg.multiplier >> fgBackend >> audioSync >> e.audioOffsetMs >> nodeCount >> chainMode >> e.chain.fgMultiplier >> strict)) { error = L"预设库头部字段损坏"; return false; }
        if (kind < 0 || kind > 1 || chainMode < 0 || chainMode > 1 || strict < 0 || strict > 1 ||
            (e.contents & ~(version>=10?kPresetAllContent:kPresetLegacyContent)) ||
            nodeCount > kMaxChainNodes || e.fg.multiplier < 1 || e.fg.multiplier > (version>=7?8u:6u)) { error = L"预设库字段超出范围"; return false; }
        if(version>=22){
            int autoFg=0;
            if(!(in>>autoFg)||autoFg<0||autoFg>1){error=L"预设库自动倍率字段损坏";return false;}
        }
        if(version>=7&&!(in>>e.fg.vfgQuality)){error=L"预设库 VFG 质量字段损坏";return false;}
        if(fgBackend<0||fgBackend>(version>=kAmdVfgPresetVersion?8:version>=25?7:version>=7?6:3)){error=L"预设库补帧后端无效";return false;}
        e.name = wide(name);
        e.note = wide(note);
        e.kind = static_cast<ChainMode>(kind);
        e.builtin = builtin != 0;
        e.fg.backend = static_cast<FrameGenerationBackend>(fgBackend);
        EnhancementSettings fgContract;
        fgContract.multiplier=e.fg.multiplier;fgContract.frameGenerationBackend=e.fg.backend;fgContract.vfgQuality=e.fg.vfgQuality;
        if(!fgContract.validate().empty()){error=L"预设库补帧后端或倍率无效";return false;}
        e.audioSync = static_cast<AudioSyncMode>(audioSync);
        e.chain.nodeCount = nodeCount;
        e.chain.mode = static_cast<ChainMode>(chainMode);
        e.chain.fgStrictAdmission = strict != 0;
        if (!nameOk(e.name)) { error = L"预设库里的名称非法"; return false; }
        if (e.audioOffsetMs < -250 || e.audioOffsetMs > 250) { error = L"预设库音频偏移超出范围"; return false; }
        for (uint32_t n = 0; n < nodeCount; ++n) {
            ChainNode& node = e.chain.nodes[n];
            int type = 0, enabled = 0, runtime = 0, temporal = 0, lowLatency = 0, protEnabled = 0, hdrEnabled = 0;
            if (!(in >> type >> enabled >> node.viewX >> node.viewY
                  >> node.nr.model.intensity >> node.nr.model.tone >> node.nr.model.structure >> node.nr.model.skin
                  >> node.nr.model.style >> node.nr.model.autoMask >> node.nr.model.uiCorrection
                  >> node.nr.residual.total >> node.nr.residual.darken >> node.nr.residual.brighten
                  >> node.nr.residual.color >> node.nr.residual.luminance
                  >> runtime >> temporal >> lowLatency >> protEnabled >> node.protection.featherPixels)) { error = L"预设库节点字段损坏"; return false; }
            for (auto& r : node.protection.regions) {
                if (!(in >> r.left >> r.top >> r.right >> r.bottom)) { error = L"预设库保护区域损坏"; return false; }
                if (r.left > r.right) { std::swap(r.left, r.right); r.ellipse = true; }
            }
            if((version==23||version>=25)&&!readExclusionModes(in,node.protection)){error=L"预设库保护区域损坏";return false;}
            if (!(in >> hdrEnabled >> node.videoHdr.contrast >> node.videoHdr.saturation >> node.videoHdr.middleGray >> node.videoHdr.peakNits)) { error = L"预设库 HDR 字段损坏"; return false; }
            if (type < 0 || type >= int(EffectType::Count) || (version < 14 && type >= int(EffectType::AntiAliasing)) ||
                (version < 21 && type >= int(EffectType::NrStabilizer)) ||
                (version < 26 && type == int(EffectType::VideoDenoise)) ||
                enabled < 0 || enabled > 1 || !validNrRuntime(static_cast<NrRuntime>(runtime)) ||
                temporal < 0 || temporal > 1 || lowLatency < 0 || lowLatency > 1 || protEnabled < 0 || protEnabled > 1 || hdrEnabled < 0 || hdrEnabled > 1) {
                error = L"预设库节点取值超出范围"; return false;
            }
            node.type = static_cast<EffectType>(type);
            node.enabled = enabled != 0;
            node.nr.runtime = currentNrRuntime(static_cast<NrRuntime>(runtime));
            node.nr.temporal = temporal != 0;
            node.nr.lowLatencyPairing = lowLatency != 0;
            node.protection.enabled = protEnabled != 0;
            node.videoHdr.enabled = hdrEnabled != 0;
            if(version>=3){int size;
                if(!(in>>size)||!pipeline::validNrSizePolicy(static_cast<pipeline::NrSizePolicy>(size))){error=L"预设库 NR 分辨率非法";return false;}
                node.nr.sizePolicy=static_cast<pipeline::NrSizePolicy>(size);
            }
            if(version>=8&&!readNrCorrection(in,node.nr.residual.correction,version>=9)){error=L"预设库 NR 调控参数损坏";return false;}
            if(version>=13){int performance=0;
                if(!(in>>performance)||performance<0||performance>1){error=L"预设库 NR 模型字段损坏";return false;}
                node.nr.model.performance=performance!=0;}
            if (version>=30&&node.type==EffectType::NrEnhance){
                auto& nr=node.nr;
                int stack=0;
                if(version==30){
                    float color=1,brighten=1,darken=1;
                    if(!(in>>stack>>nr.stackStrength>>color>>brighten>>darken>>nr.stackLimit>>nr.stackDetail)||
                       !(color>=0&&color<=2&&brighten>=0&&brighten<=2&&darken>=0&&darken<=2)){
                        error=L"预设库旧版 NR 残差层参数损坏";return false;
                    }
                    if(stack){nr.residual.color=color;nr.residual.brighten=brighten;nr.residual.darken=darken;}
                }else if(!readNrFineTune(in,nr.residual.fineTune)||
                         !(in>>stack>>nr.stackStrength>>nr.stackLimit>>nr.stackDetail)){
                    error=L"预设库 NR 精细调节参数损坏";return false;
                }
                if(stack<0||stack>1||!validNrStack(nr.stackStrength,nr.stackLimit,nr.stackDetail)){
                    error=L"预设库 NR 残差层参数损坏";return false;
                }
                nr.residualStack=stack!=0;
                if(version>=kHdrProtectionPresetVersion && !(in>>nr.model.hdrHighlightProtection)){
                    error=L"预设库 HDR 高光保护字段损坏";return false;
                }
                if(version>=kNrTierPresetVersion){
                    int tier;
                    if(!(in>>tier)||tier<int(NrAntiFlicker::Off)||tier>int(NrAntiFlicker::LowFrequency)){
                        error=L"预设库 NR 防闪烁策略无效";return false;
                    }
                    nr.antiFlicker=static_cast<NrAntiFlicker>(tier);
                }
            }
            if (version >= 2 && node.type == EffectType::Color) {
                std::string lut;
                if (!readColorSettings(in, node.color, lut, 19, version>=kNrEditingPresetVersion) ||
                    (!lut.empty() && !node.color.setLutName(wide(lut))) || !node.color.validate().empty()) {
                    error = L"预设库节点调色参数损坏"; return false;
                }
            }
            if (version >= 14 && node.type == EffectType::AntiAliasing && !readAntiAlias(in, node.aa)) {
                error = L"预设库节点抗锯齿参数损坏"; return false;
            }
            // DLAA exists from v20 on: an older header cannot carry it.
            if (version < 20 && node.type == EffectType::AntiAliasing && node.aa.usesDlaa()) {
                error = L"预设库版本不支持 DLAA 抗锯齿"; return false;
            }
            if(node.type==EffectType::NrStabilizer&&!(in>>node.holdStrength>>node.holdTolerance)){
                error=L"预设库稳定器字段损坏";return false;
            }
            if (node.type == EffectType::VideoDenoise &&
                (!(in >> node.videoDenoise.luma >> node.videoDenoise.chroma) || !node.videoDenoise.valid())) {
                error = L"预设库视频降噪参数损坏"; return false;
            }
            if (version >= 15 && node.type == EffectType::Beauty && !readBeauty(in, node.beauty)) {
                error = L"预设库节点美颜参数损坏"; return false;
            }
        }
        if (version >= 15 && !readBeautyDetection(in, e.chain.beautyDetection)) { error = L"预设库美颜人脸识别字段损坏"; return false; }
        in >> std::ws;
        std::string lut;
        // 19 is the current colour-block schema: it includes the per-section
        // bypass mask that the writer always emits.
        if (!readColorSettings(in, e.color, lut, 19, version>=kNrEditingPresetVersion)) { error = L"预设库调色字段损坏"; return false; }
        if (!lut.empty() && !e.color.setLutName(wide(lut))) { error = L"预设库 LUT 名称非法"; return false; }
        if (auto problem = e.color.validate(); !problem.empty()) { error = L"预设库调色参数超出范围"; return false; }
        // v1 stores its only grade after the chain, not in the Color node.
        // Restore that payload before a node-mode caller uses the chain itself.
        if (version == 1) {
            if (auto* color = e.chain.firstOf(EffectType::Color)) color->color = e.color;
        }
        auto compatible = e.chain;
        if (auto verdict = validateChain(compatible); !verdict.accepted) { error = L"预设库链路违反顺序规则"; return false; }
        if (!preserveLegacy) e.chain = compatible;
        if (version >= 4) {
            int hasEditor = 0;
            if (!(in >> hasEditor) || hasEditor < 0 || hasEditor > 1) return false;
            if (hasEditor) {
                std::string body; auto session = std::make_unique<ChainSession>();
                if (!(in >> std::quoted(body)) || e.kind != ChainMode::Node ||
                    !ChainSessionStore::decode(body, *session) || !session->valid() ||
                    session->active != ChainMode::Node || session->configurations[1].chain != e.chain) {
                    error = L"预设编辑文档无效，原状态保留"; return false;
                }
                e.nodeConfiguration = session->configurations[1];
            }
        }
        if(version>=6){
            int present;if(!(in>>present)||present<0||present>1)return false;
            if(present){ChainGlobalSettings g;int target,backend,flow,optical,half,policy;
                if(!(in>>target>>g.videoSrQuality>>backend>>flow>>optical>>half>>policy)||half<0||half>1)return false;
                g.srTarget=pipeline::SrTarget(target);g.fgBackend=FrameGenerationBackend(backend);g.flow=FlowQuality(flow);g.opticalFlowBackend=OpticalFlowBackend(optical);g.amdFlowHalfResolution=half!=0;g.nrPolicy=pipeline::NrSizePolicy(policy);
                if(!readRendering(in,g,version>=7,version>=11,version>=12,version>=16,version>=17,version>=28,version>=29,version>=kNrEditingPresetVersion,version>=kAmdVfgPresetVersion,version>=kFsrSrVersionPresetVersion))return false;e.globals=g;
            }
        }
        if(version>=10){
            int present=0;
            if(!(in>>present)||present<0||present>1){error=L"预设光流字段损坏";return false;}
            if(present){
                int backend,quality,half,content;
                if(!(in>>backend>>quality>>half>>content)||half<0||half>1){error=L"预设光流字段损坏";return false;}
                if(!validContentRate(ContentRate(content))||
                   (version<24&&ContentRate(content)==ContentRate::Capture60To30Original)){
                    error=L"预设去除重复帧档位与文件版本不匹配"; return false;
                }
                PresetFlowSettings f{OpticalFlowBackend(backend),FlowQuality(quality),half!=0,ContentRate(content)};
                if(version>=kNrEditingPresetVersion){
                    in>>std::ws;
                    if(in.peek()=='@'){
                        std::string field;
                        if(!(in>>field>>f.nvidiaGrid)||field!="@nvof-grid")return false;
                    }
                }
                EnhancementSettings contract;f.apply(contract);
                if(!contract.validate().empty()){error=L"预设光流或去除重复帧设置无效";return false;}
                e.flow=f;
            }
        }
        if (version >= kVfgOptionsPresetVersion && e.globals) {
            if (!(in >> e.inheritVfgOptions) || (!e.inheritVfgOptions && !readVfgOptions(in,*e.globals))) {
                error=L"预设 VFG 分辨率或性能优化设置无效"; return false;
            }
        } else if (appliesVfgOptions(e)) {
            e.inheritVfgOptions = true;
        }
        if (version >= kTuningPresetVersion) {
            bool present;
            if ((e.globals && !readSrOptions(in, *e.globals)) || !(in >> present) ||
                (present && !readTuning(in, e.tuning.emplace()))) {
                error=L"预设增强参数无效"; return false;
            }
        }
        if(version<27&&((e.globals&&hasXessSr(*e.globals))||(e.nodeConfiguration&&configurationHasXessSr(*e.nodeConfiguration)))){
            error=L"预设库格式或版本不支持";return false;
        }
        if(version<kFsrSrVersionPresetVersion&&((e.globals&&hasFsrSrVersion(*e.globals))||(e.nodeConfiguration&&configurationHasFsrSrVersion(*e.nodeConfiguration)))){
            error=L"预设库格式或版本不支持";return false;
        }
        out.push_back(std::move(e));
    }
    in >> std::ws;
    if (!in.eof()) { error = L"预设库尾部有多余数据"; return false; }
    return true;
}

std::string ChainSessionStore::encode(const ChainSession& session, bool forceNrEditing, bool forceHdrProtection,
                                      StoredOptions force) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    const auto& editor = session.configurations[1].editor;
    const auto extended=[](const ChainGlobalSettings& g){return g.srTarget>pipeline::SrTarget::Uhd8K||g.hdrOutputMode!=HdrOutputMode::Hdr10||g.fgMotion!=MotionSource::Automatic||g.srMotion!=MotionSource::OpticalFlow||g.nrMotion!=MotionSource::OpticalFlow;};
    const bool rendering=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){return extended(c)||(c.editor&&c.editor->globals&&extended(*c.editor->globals));});
    const auto usesVfg=[](const ChainGlobalSettings& g){return (g.fgBackend==FrameGenerationBackend::Vfg||g.fgBackend==FrameGenerationBackend::Anr||g.fgBackend==FrameGenerationBackend::AmdFrc||g.fgBackend==FrameGenerationBackend::Rife||g.fgBackend==FrameGenerationBackend::AmdVfg)||g.vfgQuality!=1;};
    const bool vfg=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){return usesVfg(c)||(c.editor&&c.editor->globals&&usesVfg(*c.editor->globals));});
    // Session v6 carries the static HDR output tuning (curve + metadata).
    const auto tuningCustom=[](const ChainConfiguration& c){
        return c.hdrCurve!=HdrCurveSettings{} || c.hdrMetadata!=HdrMetadataSettings{} ||
            (c.editor&&c.editor->globals&&(c.editor->globals->hdrCurve!=HdrCurveSettings{}||c.editor->globals->hdrMetadata!=HdrMetadataSettings{}));};
    const bool tuning=std::any_of(session.configurations.begin(),session.configurations.end(),tuningCustom);
    const bool dlss=std::any_of(session.configurations.begin(),session.configurations.end(),[](const auto& c){
        return c.dlssSrModel!=0||(c.editor&&c.editor->globals&&c.editor->globals->dlssSrModel!=0);
    });
    const auto oldModel=[](const EffectChain& chain){
        return std::any_of(chain.nodes.begin(),chain.nodes.begin()+chain.nodeCount,[](const auto& n){
            return n.type==EffectType::NrEnhance&&!n.nr.model.performance;});};
    const bool nrModel=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){
        return oldModel(c.chain)||(c.editor&&oldModel(c.editor->nodes));});
    const auto effectNodes=[](const EffectChain& chain){
        return chain.nodeCount>16||std::any_of(chain.nodes.begin(),chain.nodes.begin()+chain.nodeCount,[](const auto& n){
            return n.type==EffectType::AntiAliasing||n.type==EffectType::Beauty;});};
    const bool effects=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){
        return effectNodes(c.chain)||(c.editor&&effectNodes(c.editor->nodes));});
    const auto beautyChain=[](const EffectChain& chain){
        return chain.beautyDetection!=BeautyDetection{}||std::any_of(chain.nodes.begin(),chain.nodes.begin()+chain.nodeCount,[](const auto& n){
            return n.type==EffectType::Beauty;});};
    const bool beauty=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){
        return beautyChain(c.chain)||(c.editor&&beautyChain(c.editor->nodes));});
    const auto srStageOf=[](const ChainGlobalSettings& g){return g.dualSrEnabled||g.dualSrTarget!=pipeline::SrTarget::Uhd4K||g.dualSrQuality!=kDefaultVideoSrQuality||g.srPrescale!=pipeline::SrPrescale::Off||g.srOutput!=pipeline::SrOutput::Target;};
    const bool srStage=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){
        return srStageOf(c)||(c.editor&&c.editor->globals&&srStageOf(*c.editor->globals));});
    const auto dualOf=[](const ChainGlobalSettings& g){return g.dualSrEnabled||g.dualSrTarget!=pipeline::SrTarget::Uhd4K||g.dualSrQuality!=kDefaultVideoSrQuality;};
    const bool dual=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){return dualOf(c)||(c.editor&&c.editor->globals&&dualOf(*c.editor->globals));});
    const auto videoAiOf=[](const ChainGlobalSettings& g){return vfxVideoSr(g.videoSrQuality)||vfxVideoSr(g.dualSrQuality);};
    const bool videoAi=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){return videoAiOf(c)||(c.editor&&c.editor->globals&&videoAiOf(*c.editor->globals));});
    const auto anySrOf=[](const ChainGlobalSettings& g){return !rtxVideoSr(g.dualSrQuality);};
    const bool anySr=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){return anySrOf(c)||(c.editor&&c.editor->globals&&anySrOf(*c.editor->globals));});
    // DLAA anti-aliasing nodes (2026-11-08): readers up to v19 / session v14 refuse
    // method 3, so a library holding one has its own version and file.
    const auto dlaaChain=[](const EffectChain& chain){
        return std::any_of(chain.nodes.begin(),chain.nodes.begin()+chain.nodeCount,[](const auto& n){
            return n.type==EffectType::AntiAliasing&&n.aa.method==AntiAliasMethod::Dlaa;});};
    const bool dlaa=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){
        return dlaaChain(c.chain)||(c.editor&&dlaaChain(c.editor->nodes));});
    const bool outputControls=std::any_of(session.configurations.begin(),session.configurations.end(),[](const auto& c){
        return hasOutputControls(c.chain)||(c.editor&&hasOutputControls(c.editor->nodes));
    });
    const bool individualModes=std::any_of(session.configurations.begin(),session.configurations.end(),[](const auto& c){
        return hasExclusionModes(c.chain)||(c.editor&&hasExclusionModes(c.editor->nodes));
    });
    const auto usesRife=[](const auto& g){return g.fgBackend==FrameGenerationBackend::Rife;};
    const bool rife=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){
        return usesRife(c)||(c.editor&&c.editor->globals&&usesRife(*c.editor->globals));
    });
    const bool denoise=std::any_of(session.configurations.begin(),session.configurations.end(),hasVideoDenoise);
    const bool xessSr=std::any_of(session.configurations.begin(),session.configurations.end(),configurationHasXessSr);
    const bool rcas=std::any_of(session.configurations.begin(),session.configurations.end(),configurationHasRcas);
    const bool smart=std::any_of(session.configurations.begin(),session.configurations.end(),configurationHasSmartSr);
    const bool fsrSrVer=std::any_of(session.configurations.begin(),session.configurations.end(),configurationHasFsrSrVersion);
    const auto usesAmdVfg=[](const auto& g) {
        return g.fgBackend == FrameGenerationBackend::AmdVfg ||
            g.amdVfgFlowResolution != kDefaultVfgFlowResolution;
    };
    const bool amdVfg=std::any_of(session.configurations.begin(),session.configurations.end(),[&](const auto& c){
        return usesAmdVfg(c)||(c.editor&&c.editor->globals&&usesAmdVfg(*c.editor->globals));
    });
    const bool nrEditing=forceNrEditing||std::any_of(session.configurations.begin(),session.configurations.end(),hasNrEditing);
    const bool hdrProtection=forceHdrProtection||std::any_of(session.configurations.begin(),session.configurations.end(),configurationHasHdrProtection);
    const bool nrTier=std::any_of(session.configurations.begin(),session.configurations.end(),configurationHasNrTier);
    const bool srOptions=force.sr||std::any_of(session.configurations.begin(),session.configurations.end(),configurationHasSrOptions);
    const bool vfgOptions=force.vfg||std::any_of(session.configurations.begin(),session.configurations.end(),configurationHasVfgOptions);
    const int version = srOptions?kSrOptionsSessionVersion:vfgOptions?kVfgOptionsSessionVersion:
        nrTier?kNrTierSessionVersion:hdrProtection?kHdrProtectionSessionVersion:fsrSrVer?kFsrSrVersionSessionVersion:amdVfg?kAmdVfgSessionVersion:nrEditing?kNrEditingSessionVersion:smart?24:rcas?23:xessSr?22:denoise?21:(individualModes||session.originalHalfRate||rife)?20:outputControls?16:dlaa?15:anySr?14:videoAi?13:dual?12:srStage?11:beauty?10:effects?9:nrModel?8:dlss?7:tuning?6:vfg?5:rendering?4:editor ? (editor->globals ? 3 : 2) : 1;
    out << "VEYRA_CHAIN_SESSION " << version << '\n' << int(session.active) << ' ' << session.initialized[0] << ' ' << session.initialized[1];
    if(version>=4)out<<' '<<bool(editor);
    if(version>=20)out<<' '<<session.originalHalfRate;
    out<<'\n';
    std::vector<PresetEntry> entries;
    for (size_t i = 0; i < session.configurations.size(); ++i) {
        const auto& c = session.configurations[i];
        out << int(c.srTarget) << ' ' << c.videoSrQuality << ' ' << int(c.fgBackend) << ' '
            << int(c.flow) << ' ' << int(c.opticalFlowBackend) << ' ' << c.amdFlowHalfResolution << ' '
            << int(c.nrPolicy) << ' ' << c.selectedNr << ' ' << c.selectedColour;
        if(version>=4)writeRendering(out,c,version>=5,version>=6,version>=7,version>=11,version>=12,version>=23,version>=24,version>=kNrEditingSessionVersion,version>=kAmdVfgSessionVersion,version>=kFsrSrVersionSessionVersion);
        if(version>=kVfgOptionsSessionVersion)writeVfgOptions(out,c);
        if(srOptions)writeSrOptions(out,c);
        out<<'\n';
        PresetEntry entry;
        entry.name = i == 0 ? L"list" : L"node";
        entry.kind = ChainMode(i); entry.chain = c.chain;
        entry.fg = {c.chain.fgMultiplier, c.fgBackend, c.vfgQuality};
        if (const auto color = c.chain.firstOf(EffectType::Color)) entry.color = color->color;
        entries.push_back(std::move(entry));
    }
    // v3 always carries full per-node colours, even with just one Color node.
    out << std::quoted(PresetLibrary::encodeEntries(entries, {}, 3)) << '\n';
    if (editor) {
        const auto& document = *session.configurations[1].editor;
        const auto& graph = document.layout;
        if(version>=4)out<<bool(document.globals)<<'\n';
        if (version>=3&&document.globals) {
            const auto& g = *document.globals;
            out << int(g.srTarget) << ' ' << g.videoSrQuality << ' ' << int(g.fgBackend) << ' '
                << int(g.flow) << ' ' << int(g.opticalFlowBackend) << ' ' << g.amdFlowHalfResolution << ' '
                << int(g.nrPolicy);if(version>=4)writeRendering(out,g,version>=5,version>=6,version>=7,version>=11,version>=12,version>=23,version>=24,version>=kNrEditingSessionVersion,version>=kAmdVfgSessionVersion,version>=kFsrSrVersionSessionVersion);
            if(version>=kVfgOptionsSessionVersion)writeVfgOptions(out,g);
            if(srOptions)writeSrOptions(out,g);
            out<<'\n';
        }
        out << graph.nextId << ' ' << graph.inputNext << ' ' << document.nodes.nodeCount << '\n';
        // The ordinary preset codec validates a linear runtime chain. Use a
        // disabled envelope for the editor-only unordered payload, with the
        // exact enabled flags stored alongside IDs/edges and restored below.
        // This does not weaken ordinary preset import or runtime validation.
        auto entry = std::make_unique<PresetEntry>();
        entry->name = L"editor"; entry->kind = ChainMode::Node; entry->chain = document.nodes;
        const auto& editorGlobals=document.globals?*document.globals:static_cast<const ChainGlobalSettings&>(session.configurations[1]);
        entry->fg = {document.nodes.fgMultiplier, editorGlobals.fgBackend, editorGlobals.vfgQuality};
        for (uint32_t i = 0; i < document.nodes.nodeCount; ++i) {
            out << graph.ids[i] << ' ' << graph.next[i] << ' ' << document.nodes.nodes[i].enabled << '\n';
            entry->chain.nodes[i].enabled = false;
        }
        std::vector<PresetEntry> payload; payload.push_back(std::move(*entry));
        out << std::quoted(PresetLibrary::encodeEntries(payload, {}, 3)) << '\n';
    }
    return out.str();
}

bool ChainSessionStore::decode(const std::string& data, ChainSession& session, StoredOptions* stored) {
    if (data.size() > kMaxPresetBytes) return false;
    std::istringstream in(data); in.imbue(std::locale::classic());
    std::string magic, body; int version = 0, active = 0, list = 0, node = 0;
    if (!(in >> magic >> version >> active >> list >> node) || magic != "VEYRA_CHAIN_SESSION" ||
        (version < 1 || version > kSrOptionsSessionVersion) || active < 0 || active > 1 || list != 1 || node < 0 || node > 1) return false;
    int hasEditor=version>=2?1:0;
    if(version>=4&&(!(in>>hasEditor)||hasEditor<0||hasEditor>1))return false;
    ChainSession parsed; parsed.active = ChainMode(active); parsed.initialized = {true, node != 0};
    int original=version==19;
    if(version>=20&&(!(in>>original)||original<0||original>1))return false;
    parsed.originalHalfRate=original!=0;
    const int presetVersion=version>=kNrTierSessionVersion?kNrTierPresetVersion:version>=kHdrProtectionSessionVersion?kHdrProtectionPresetVersion:version>=kFsrSrVersionSessionVersion?kFsrSrVersionPresetVersion:version>=kAmdVfgSessionVersion?kAmdVfgPresetVersion:version>=kNrEditingSessionVersion?kNrEditingPresetVersion:version==25?30:version>=24?29:version>=23?28:version>=22?27:version>=21?26:version>=20?25:version==18?23:version>=17?22:
        version>=16?21:version>=15?20:version>=13?18:version>=10?15:version>=9?14:version>=8?13:11;
    for (auto& c : parsed.configurations) {
        int target, backend, flow, optical, half, policy;
        if (!(in >> target >> c.videoSrQuality >> backend >> flow >> optical >> half >> policy >> c.selectedNr >> c.selectedColour) ||
            half < 0 || half > 1) return false;
        c.srTarget = pipeline::SrTarget(target); c.fgBackend = FrameGenerationBackend(backend);
        c.flow = FlowQuality(flow); c.opticalFlowBackend = OpticalFlowBackend(optical);
        c.amdFlowHalfResolution = half != 0; c.nrPolicy = pipeline::NrSizePolicy(policy);
        if(version>=4&&!readRendering(in,c,version>=5,version>=6,version>=7,version>=11,version>=12,version>=23,version>=24,version>=kNrEditingSessionVersion,version>=kAmdVfgSessionVersion,version>=kFsrSrVersionSessionVersion))return false;
        if(version>=kVfgOptionsSessionVersion&&!readVfgOptions(in,c))return false;
        if(version>=kSrOptionsSessionVersion&&!readSrOptions(in,c))return false;
        if(version<22&&hasXessSr(c))return false;
        if(version<kFsrSrVersionSessionVersion&&hasFsr4Sr(c))return false;
    }
    if (!(in >> std::quoted(body))) return false;
    std::vector<PresetEntry> entries; std::wstring def, error;
    if (!PresetLibrary::parse(body, entries, def, error, nullptr, true, presetVersion) || entries.size() != 2 || !def.empty()) return false;

    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].kind != ChainMode(i)) return false;
        parsed.configurations[i].chain = entries[i].chain;
    }
    if (hasEditor) {
        if (!parsed.initialized[1]) return false;
        auto editor = std::make_shared<NodeEditorDocument>();
        int hasGlobals=version>=3?1:0;
        if(version>=4&&(!(in>>hasGlobals)||hasGlobals<0||hasGlobals>1))return false;
        if (hasGlobals) {
            ChainGlobalSettings g;
            int target, backend, flow, optical, half, policy;
            if (!(in >> target >> g.videoSrQuality >> backend >> flow >> optical >> half >> policy) ||
                half < 0 || half > 1) return false;
            g.srTarget = pipeline::SrTarget(target); g.fgBackend = FrameGenerationBackend(backend);
            g.flow = FlowQuality(flow); g.opticalFlowBackend = OpticalFlowBackend(optical);
            g.amdFlowHalfResolution = half != 0; g.nrPolicy = pipeline::NrSizePolicy(policy);
            if(version>=4&&!readRendering(in,g,version>=5,version>=6,version>=7,version>=11,version>=12,version>=23,version>=24,version>=kNrEditingSessionVersion,version>=kAmdVfgSessionVersion,version>=kFsrSrVersionSessionVersion))return false;
            if(version>=kVfgOptionsSessionVersion&&!readVfgOptions(in,g))return false;
            if(version>=kSrOptionsSessionVersion&&!readSrOptions(in,g))return false;
            if(version<22&&hasXessSr(g))return false;
            if(version<kFsrSrVersionSessionVersion&&hasFsr4Sr(g))return false;
            editor->globals = g;
        }
        uint32_t count = 0;
        if (!(in >> editor->layout.nextId >> editor->layout.inputNext >> count) || count > kMaxChainNodes) return false;
        std::array<bool, kMaxChainNodes> enabled{};
        for (uint32_t i = 0; i < count; ++i) {
            int flag = 0;
            if (!(in >> editor->layout.ids[i] >> editor->layout.next[i] >> flag) || flag < 0 || flag > 1) return false;
            enabled[i] = flag != 0;
        }
        if (!(in >> std::quoted(body))) return false;
        entries.clear(); def.clear(); error.clear();
        if (!PresetLibrary::parse(body, entries, def, error, nullptr, true, presetVersion) || entries.size() != 1 ||

            !def.empty() || entries[0].kind != ChainMode::Node || entries[0].chain.nodeCount != count) return false;
        editor->nodes = std::move(entries[0].chain);
        for (uint32_t i = 0; i < count; ++i) {
            if (editor->nodes.nodes[i].enabled) return false;
            editor->nodes.nodes[i].enabled = enabled[i];
        }
        if (!editor->layout.validate(editor->nodes).accepted) return false;
        parsed.configurations[1].editor = std::move(editor);
    }
    in >> std::ws; if (!in.eof()) return false;
    if (!parsed.valid()) return false;
    session = std::move(parsed);
    if (stored) *stored = {version >= kVfgOptionsSessionVersion, version >= kSrOptionsSessionVersion};
    return true;
}

ChainSessionStore::ChainSessionStore(std::filesystem::path path)
    : path_(std::move(path)), base_(path_),
      xessSrPath_(std::filesystem::path(path_).concat(L".xess-sr")),
      fsrRcasPath_(std::filesystem::path(path_).concat(L".fsr-rcas")),
      smartSrPath_(std::filesystem::path(path_).concat(L".smart-sr")),
      nrEditingPath_(std::filesystem::path(path_).concat(L".nr-lab")),
      legacyNrStackPath_(std::filesystem::path(path_).concat(L".nr-residual-stack")),
      amdVfgPath_(std::filesystem::path(path_).concat(L".amd-vfg")) {}

bool ChainSessionStore::load(ChainSession& session, StoredOptions* stored) {
    if (stored) *stored = {};
    const auto directDenoise=std::filesystem::path(path_).concat(L".video-denoise");
    const auto directModes=std::filesystem::path(path_).concat(L".exclusion-modes");
    const auto directHalfRate=std::filesystem::path(path_).concat(L".half-rate-variants");
    const auto directFrameOptions=std::filesystem::path(path_).concat(L".fg-options");
    const auto directControls=std::filesystem::path(path_).concat(L".output-controls");
    const auto directDlaa=std::filesystem::path(path_).concat(L".dlaa");
    const auto directAnySr=std::filesystem::path(path_).concat(L".dual-sr-any");
    const auto directVideoAi=std::filesystem::path(path_).concat(L".video-ai");
    const auto directAutoFg=std::filesystem::path(path_).concat(L".auto-fg");
    const auto directDual=std::filesystem::path(path_).concat(L".dual-sr");
    const auto directSrStage=std::filesystem::path(path_).concat(L".sr-stage");
    const auto directBeauty=std::filesystem::path(path_).concat(L".beauty");
    const auto directEffects=std::filesystem::path(path_).concat(L".effects");
    const auto directNr=std::filesystem::path(path_).concat(L".nr-model");
    const auto directDlss=std::filesystem::path(path_).concat(L".dlss-sr");
    error_.clear();
    std::error_code ec;
    const auto directHdr=std::filesystem::path(path_).concat(L".hdr-output");
    const auto rootVfg=std::filesystem::path(path_).concat(L".vfg");
    if(std::filesystem::exists(rootVfg,ec))path_=rootVfg;
    const auto rootRendering=std::filesystem::path(path_).concat(L".field-render");
    if(std::filesystem::exists(rootRendering,ec))path_=rootRendering;
    const auto migratedPath = std::filesystem::path(path_).concat(L".p3-node");
    if (std::filesystem::exists(migratedPath, ec)) path_ = migratedPath;
    const auto editorPath = std::filesystem::path(path_).concat(L".p3-editor");
    if (std::filesystem::exists(editorPath, ec) ||
        std::filesystem::exists(std::filesystem::path(editorPath).concat(L".p3-globals"), ec)) path_ = editorPath;
    const auto globalsPath = std::filesystem::path(path_).concat(L".p3-globals");
    if (std::filesystem::exists(globalsPath, ec)) path_ = globalsPath;
    const auto renderingPath=std::filesystem::path(path_).concat(L".field-render");
    if(std::filesystem::exists(renderingPath,ec))path_=renderingPath;
    const auto vfgPath=std::filesystem::path(path_).concat(L".vfg");
    if(std::filesystem::exists(vfgPath,ec))path_=vfgPath;
    const auto hdrPath=std::filesystem::path(path_).concat(L".hdr-output");
    if(std::filesystem::exists(directHdr,ec))path_=directHdr;
    else if(std::filesystem::exists(hdrPath,ec))path_=hdrPath;
    const auto dlssPath=std::filesystem::path(path_).concat(L".dlss-sr");
    if(std::filesystem::exists(directDlss,ec))path_=directDlss;
    else if(std::filesystem::exists(dlssPath,ec))path_=dlssPath;
    const auto nrPath=std::filesystem::path(path_).concat(L".nr-model");
    if(std::filesystem::exists(directNr,ec))path_=directNr;
    else if(std::filesystem::exists(nrPath,ec))path_=nrPath;
    const auto effectsPath=std::filesystem::path(path_).concat(L".effects");
    if(std::filesystem::exists(directEffects,ec))path_=directEffects;
    else if(std::filesystem::exists(effectsPath,ec))path_=effectsPath;
    const auto beautyPath=std::filesystem::path(path_).concat(L".beauty");
    if(std::filesystem::exists(directBeauty,ec))path_=directBeauty;
    else if(std::filesystem::exists(beautyPath,ec))path_=beautyPath;
    const auto srStagePath=std::filesystem::path(path_).concat(L".sr-stage");
    if(std::filesystem::exists(directSrStage,ec))path_=directSrStage;
    else if(std::filesystem::exists(srStagePath,ec))path_=srStagePath;
    const auto dualPath=std::filesystem::path(path_).concat(L".dual-sr");
    if(std::filesystem::exists(directDual))path_=directDual;else if(std::filesystem::exists(dualPath))path_=dualPath;
    const auto videoAiPath=std::filesystem::path(path_).concat(L".video-ai");
    if(std::filesystem::exists(directVideoAi))path_=directVideoAi;else if(std::filesystem::exists(videoAiPath))path_=videoAiPath;
    // DLSS SR / FSR as the second double SR pass (library v19, session v14).
    const auto anySrPath=std::filesystem::path(path_).concat(L".dual-sr-any");
    if(std::filesystem::exists(directAnySr))path_=directAnySr;else if(std::filesystem::exists(anySrPath))path_=anySrPath;
    // DLAA anti-aliasing nodes (library v20, session v15).
    const auto dlaaPath=std::filesystem::path(path_).concat(L".dlaa");
    if(std::filesystem::exists(directDlaa))path_=directDlaa;else if(std::filesystem::exists(dlaaPath))path_=dlaaPath;
    // v22: 「自动」倍率标记（本地功能；上游的 v21 已是 output-controls）。
    const auto autoFgPath=std::filesystem::path(path_).concat(L".auto-fg");
    const auto controlsPath=std::filesystem::path(path_).concat(L".output-controls");
    if(std::filesystem::exists(directAutoFg))path_=directAutoFg;
    else if(std::filesystem::exists(directControls))path_=directControls;
    else if(std::filesystem::exists(autoFgPath))path_=autoFgPath;
    else if(std::filesystem::exists(controlsPath))path_=controlsPath;
    // An .output-controls file later saved with the 「自动」 flag continues as its own .auto-fg sidecar.
    if(path_.wstring().ends_with(L".output-controls")){
        const auto upgradedControls=std::filesystem::path(path_).concat(L".auto-fg");
        if(std::filesystem::exists(upgradedControls))path_=upgradedControls;
    }
    const auto modesPath=std::filesystem::path(path_).concat(L".exclusion-modes");
    if(std::filesystem::exists(directModes))path_=directModes;
    else if(std::filesystem::exists(modesPath))path_=modesPath;
    const auto halfRatePath=std::filesystem::path(path_).concat(L".half-rate-variants");
    if(std::filesystem::exists(directHalfRate,ec))path_=directHalfRate;
    else if(std::filesystem::exists(halfRatePath,ec))path_=halfRatePath;
    const auto optionsPath=std::filesystem::path(path_).concat(L".fg-options");
    if(std::filesystem::exists(directFrameOptions,ec))path_=directFrameOptions;
    else if(std::filesystem::exists(optionsPath,ec))path_=optionsPath;
    const auto denoisePath=std::filesystem::path(path_).concat(L".video-denoise");
    if(std::filesystem::exists(directDenoise,ec))path_=directDenoise;
    else if(std::filesystem::exists(denoisePath,ec))path_=denoisePath;
    if(std::filesystem::exists(xessSrPath_,ec))path_=xessSrPath_;
    if(std::filesystem::exists(fsrRcasPath_,ec))path_=fsrRcasPath_;
    if(std::filesystem::exists(smartSrPath_,ec))path_=smartSrPath_;
    if(std::filesystem::exists(legacyNrStackPath_,ec))path_=legacyNrStackPath_;
    if(std::filesystem::exists(nrEditingPath_,ec))path_=nrEditingPath_;
    if(std::filesystem::exists(amdVfgPath_,ec))path_=amdVfgPath_;
    if(const auto fsrSrVer=fsrSrVerSidecar(base_);std::filesystem::exists(fsrSrVer,ec))path_=fsrSrVer;
    if(const auto hdr=hdrProtectionSidecar(base_);std::filesystem::exists(hdr,ec))path_=hdr;
    if(const auto compact=compactSidecar(base_);std::filesystem::exists(compact,ec))path_=compact;
    if(const auto tiers=nrTierSidecar(base_);std::filesystem::exists(tiers,ec))path_=tiers;
    if(const auto vfg=vfgOptionsSidecar(base_);std::filesystem::exists(vfg,ec))path_=vfg;
    if(const auto cfg=tuningSidecar(base_);std::filesystem::exists(cfg,ec))path_=cfg;
    const bool exists = std::filesystem::exists(path_, ec);
    if (!exists && !ec) return true;
    const auto size = std::filesystem::file_size(path_, ec);
    if (!ec && size <= kMaxPresetBytes) {
        std::ifstream file(path_, std::ios::binary);
        if (file) {
            const std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            if (!file.bad() && decode(data, session, stored)) {
                return true;
            }
        }
    }
    corrupt_ = true;
    error_ = L"模式会话损坏、无法读取或版本不支持；原文件保留，禁止覆盖";
    return false;
}

bool ChainSessionStore::save(const ChainSession& session) {
    error_.clear();
    if (corrupt_) { error_ = L"模式会话损坏，已拒绝覆盖原文件"; return false; }
    if (!session.valid()) { error_ = L"模式会话包含无效链或参数，未保存"; return false; }
    const auto fsrSrVerPath = fsrSrVerSidecar(base_);
    const auto data = encode(session,path_==legacyNrStackPath_||path_==nrEditingPath_||path_==amdVfgPath_||path_==fsrSrVerPath,
        path_==hdrProtectionSidecar(base_),{path_==vfgOptionsSidecar(base_),path_==tuningSidecar(base_)});
    ChainSession checked;
    if (!decode(data, checked)) { error_ = L"模式会话编码校验失败，未保存"; return false; }
    // Keep older session files available for rollback.
    const bool tuningFile=data.starts_with("VEYRA_CHAIN_SESSION 32\n");
    const bool vfgFile=data.starts_with("VEYRA_CHAIN_SESSION 31\n");
    const bool tierFile=path_==nrTierSidecar(base_)||data.starts_with("VEYRA_CHAIN_SESSION 30\n");
    const bool compactFile=tuningFile||vfgFile||tierFile||path_==compactSidecar(base_);
    const bool hdrSidecar=path_==hdrProtectionSidecar(base_);
    const bool fsrSrVerSidecarActive=hdrSidecar||path_==fsrSrVerPath;
    const bool amdVfgSidecar=fsrSrVerSidecarActive||path_==amdVfgPath_;
    const bool nrEditingSidecar=amdVfgSidecar||path_==nrEditingPath_;
    const bool smartSidecar=nrEditingSidecar||path_==smartSrPath_;
    const bool upgradeHdr=!compactFile&&!hdrSidecar&&data.starts_with("VEYRA_CHAIN_SESSION 29\n");
    const bool upgradeFsrSrVer=!compactFile&&!fsrSrVerSidecarActive&&data.starts_with("VEYRA_CHAIN_SESSION 28\n");
    const bool upgradeAmdVfg=!compactFile&&!amdVfgSidecar&&data.starts_with("VEYRA_CHAIN_SESSION 27\n");
    const bool upgradeNrEditing=!compactFile&&!nrEditingSidecar&&data.starts_with("VEYRA_CHAIN_SESSION 26\n");
    const bool upgradeSmart=!compactFile&&!smartSidecar&&data.starts_with("VEYRA_CHAIN_SESSION 24\n");
    const bool rcasSidecar=smartSidecar||path_==fsrRcasPath_;
    const bool srSidecar=rcasSidecar||path_==xessSrPath_;
    const bool upgradeRcas=!compactFile&&!rcasSidecar&&data.starts_with("VEYRA_CHAIN_SESSION 23\n");
    const bool upgradeXessSr=!compactFile&&!srSidecar&&data.starts_with("VEYRA_CHAIN_SESSION 22\n");
    const bool denoiseSidecar=path_.wstring().ends_with(L".video-denoise");
    const bool upgradeDenoise=!compactFile&&!srSidecar&&!denoiseSidecar&&data.starts_with("VEYRA_CHAIN_SESSION 21\n");
    const bool separate=srSidecar||denoiseSidecar||path_.wstring().ends_with(L".fg-options");
    const bool upgrade=!compactFile&&!separate&&data.starts_with("VEYRA_CHAIN_SESSION 20\n");
    if(!compactFile&&!separate&&!upgradeHdr&&!upgradeFsrSrVer&&!upgradeAmdVfg&&!upgradeNrEditing&&!upgradeSmart&&!upgrade&&!upgradeDenoise&&!upgradeXessSr&&!upgradeRcas&&!path_.wstring().ends_with(L".exclusion-modes")&&
       !path_.wstring().ends_with(L".half-rate-variants")){
    // v17 (「自动」倍率标记) gets its own file like library v22, so a v16 build
    // never finds a version it cannot read in its .output-controls session.
    if(data.starts_with("VEYRA_CHAIN_SESSION 17")&&!path_.wstring().ends_with(L".auto-fg"))path_=std::filesystem::path(path_).concat(L".auto-fg");
    if(data.starts_with("VEYRA_CHAIN_SESSION 16")&&!path_.wstring().ends_with(L".output-controls"))path_=std::filesystem::path(path_).concat(L".output-controls");
    if(!path_.wstring().ends_with(L".auto-fg")&&!path_.wstring().ends_with(L".output-controls")){

    if(data.starts_with("VEYRA_CHAIN_SESSION 15")&&!path_.wstring().ends_with(L".dlaa"))path_=std::filesystem::path(path_).concat(L".dlaa");
    if(!path_.wstring().ends_with(L".dlaa")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 14")&&!path_.wstring().ends_with(L".dual-sr-any"))path_=std::filesystem::path(path_).concat(L".dual-sr-any");
    if(!path_.wstring().ends_with(L".dual-sr-any")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 13")&&!path_.wstring().ends_with(L".video-ai"))path_=std::filesystem::path(path_).concat(L".video-ai");
    if(!path_.wstring().ends_with(L".video-ai")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 12")&&!path_.wstring().ends_with(L".dual-sr"))path_=std::filesystem::path(path_).concat(L".dual-sr");
    if(!path_.wstring().ends_with(L".dual-sr")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 11")&&!path_.wstring().ends_with(L".sr-stage"))path_=std::filesystem::path(path_).concat(L".sr-stage");
    if(!path_.wstring().ends_with(L".sr-stage")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 10")&&!path_.wstring().ends_with(L".beauty"))path_=std::filesystem::path(path_).concat(L".beauty");
    if(!path_.wstring().ends_with(L".beauty")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 9")&&!path_.wstring().ends_with(L".effects"))path_=std::filesystem::path(path_).concat(L".effects");
    if(!path_.wstring().ends_with(L".effects")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 8")&&!path_.wstring().ends_with(L".nr-model"))path_=std::filesystem::path(path_).concat(L".nr-model");
    if(!path_.wstring().ends_with(L".nr-model")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 7")&&!path_.wstring().ends_with(L".dlss-sr"))path_=std::filesystem::path(path_).concat(L".dlss-sr");
    if(!path_.wstring().ends_with(L".dlss-sr")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 6")&&!path_.wstring().ends_with(L".hdr-output"))path_=std::filesystem::path(path_).concat(L".hdr-output");
    if(!path_.wstring().ends_with(L".hdr-output")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 5")&&!path_.wstring().ends_with(L".vfg"))path_=std::filesystem::path(path_).concat(L".vfg");
    if(!path_.wstring().ends_with(L".vfg")){
    if(data.starts_with("VEYRA_CHAIN_SESSION 4")&&!path_.wstring().ends_with(L".field-render"))path_=std::filesystem::path(path_).concat(L".field-render");
    // A v1 reader must never reinterpret or overwrite the new editor graph.
    // Preserve the original session as a rollback point during this opt-in.
    if (session.configurations[1].editor && !path_.wstring().ends_with(L".field-render")&&!path_.wstring().ends_with(L".p3-editor") &&
        !path_.wstring().ends_with(L".field-render")&&!path_.wstring().ends_with(L".p3-globals"))
        path_ = std::filesystem::path(path_).concat(L".p3-editor");
    if (session.configurations[1].editor && session.configurations[1].editor->globals &&
        !path_.wstring().ends_with(L".field-render")&&!path_.wstring().ends_with(L".p3-globals"))
        path_ = std::filesystem::path(path_).concat(L".p3-globals");
    }
    }
    }
    }
    }
    }
    }
    }
    }
    }
    }
    } // Keep upgraded sessions in their own sidecar after disabling/removing controls.
    }

    auto destination=tuningFile?tuningSidecar(base_):vfgFile?vfgOptionsSidecar(base_):tierFile?nrTierSidecar(base_):path_;
    if(!compactFile){
        if(upgradeHdr)destination=hdrProtectionSidecar(base_);
        else if(upgradeFsrSrVer)destination=fsrSrVerPath;
        else if(upgradeAmdVfg)destination=amdVfgPath_;
        else if(upgradeNrEditing)destination=nrEditingPath_;
        else if(upgradeSmart)destination=smartSrPath_;
        else if(upgradeRcas)destination=fsrRcasPath_;
        else if(upgradeXessSr)destination=xessSrPath_;
        else if(upgradeDenoise)destination+=L".video-denoise";
        else if(upgrade)destination+=L".fg-options";
        if(sidecarTooLong(destination))destination=compactSidecar(base_);
    }
    std::error_code ec;
    if (!destination.parent_path().empty()) std::filesystem::create_directories(destination.parent_path(), ec);
    if (ec) {
        // Put the path and the OS reason into the message that already reaches the
        // log: "cannot create directory" alone gives nobody anything to act on.
        const std::string reason = ec.message();
        error_ = std::format(L"模式会话目录无法创建: {} ({}）", destination.wstring(),
            std::wstring(reason.begin(), reason.end()));
        return false;
    }
    const auto temporary=std::filesystem::path(destination).concat(L".tmp");
    bool written = false;
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (file) { file << data; file.flush(); written = bool(file); file.close(); written = written && !file.fail(); }
    }
    if (!written || !MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(temporary, ec);
        error_ = L"模式会话写入或替换失败，原存档保留"; return false;
    }
    path_=std::move(destination);
    return true;
}
}
