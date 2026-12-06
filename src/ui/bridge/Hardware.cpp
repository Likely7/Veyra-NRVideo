// QML bridge: Hardware responsibilities.
#include "../QmlPlayerBridge_p.h"
#include "veyra/pipeline/Rdna3NrBackend.h"
#include "veyra/pipeline/AmdNrProvider.h"
#include "veyra/pipeline/VfxSrBackend.h"
#include "veyra/pipeline/VfgAmdDmlBackend.h"
#include "veyra/ngx/AnrProvider.h"
#include "veyra/gfx/AmfFrcBackend.h"
#include "veyra/gfx/RifeDmlBackend.h"
#include "veyra/gfx/AmfVideoSrBackend.h"
#include "veyra/gfx/XessSrBackend.h"
#include "veyra/gfx/Fsr4SrBackend.h"

namespace veyra::ui {

// The first hardware adapter, the one the engine opens (gfx adapter[0]): 0x10DE NVIDIA,
// 0x1002 AMD, 0x8086 Intel, 0 unknown.
uint32_t primaryGpuVendor() {
    return effectGpu().vendor;
}
// FSR 4 ML frame generation needs an AMD RX 9000; on other GPUs the provider crashed the
// whole program (field report 2026-10-01). Known non-AMD adapters are refused up front.
bool fsr4Possible() { return currentEffectCapabilities().value("fsr4").toMap().value("available").toBool(); }
// The adapter the engine opens: the user's compute GPU when one is chosen
// (gfx::preferredAdapterLuid) and usable, else the first D3D12 hardware
// adapter in DXGI's high-performance order, as D3D12DeviceContext picks it.
// UI thread only; cached per preference.
const DXGI_ADAPTER_DESC1* engineAdapterDesc(){
    static uint64_t cachedFor=~0ull;static DXGI_ADAPTER_DESC1 cached{};static bool found=false;
    const uint64_t preferred=gfx::preferredAdapterLuid();
    if(cachedFor==preferred)return found?&cached:nullptr;
    cachedFor=preferred;found=false;
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
    if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))return nullptr;
    for(int pass=preferred?0:1;pass<2&&!found;++pass)
        for(UINT i=0;;++i){Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
            if(FAILED(factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter)))||!adapter)break;
            DXGI_ADAPTER_DESC1 d{};
            if(FAILED(adapter->GetDesc1(&d))||(d.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;
            const uint64_t luid=uint64_t(uint32_t(d.AdapterLuid.HighPart))<<32|d.AdapterLuid.LowPart;
            if(pass==0&&luid!=preferred)continue;
            if(FAILED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,__uuidof(ID3D12Device),nullptr)))continue;
            cached=d;found=true;break;
        }
    return found?&cached:nullptr;
}
// The menu checks the same adapter as the engine. The native backend then
// verifies CUDA compute capability and the exact adapter LUID.
bool vfgHardwarePossible(){
    return ui::hardwareSupports(ui::HardwareEffect::Vfg, effectGpu());
}
unsigned normalizeFgMultiplier(unsigned value,engine::FrameGenerationBackend backend,unsigned cap){
    value=std::clamp(value,2u,cap);
    return backend==engine::FrameGenerationBackend::Dlss&&value==5?4u:value;
}
bool QmlPlayerBridge::amdNrGpu() const { return primaryGpuVendor()==0x1002; }

static bool windows11OrNewer() {
    static const bool cached = [] {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        if (const auto ntdll = GetModuleHandleW(L"ntdll.dll")) {
            if (const auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))) {
                OSVERSIONINFOW info{};
                info.dwOSVersionInfoSize = sizeof(info);
                if (fn(&info) == 0)
                    return info.dwMajorVersion > 10 || (info.dwMajorVersion == 10 && info.dwBuildNumber >= 22000);
            }
        }
        return true;
    }();
    return cached;
}

static bool agilityRuntimeAvailable() {
    std::error_code ec;
    return std::filesystem::is_regular_file(runtime::applicationRoot() / L"agility" / L"D3D12Core.dll", ec);
}

ui::EffectGpu effectGpu() {
    ui::EffectGpu result;
    result.win11 = windows11OrNewer();
    result.fsr4Win10Unlocked = !result.win11 && gfx::win10Fsr4UnlockOptIn() && agilityRuntimeAvailable();
    const auto* d = engineAdapterDesc();
    if (!d) return result;
    const auto name = QString::fromWCharArray(d->Description);
    result.vendor = d->VendorId;
    result.deviceId = d->DeviceId;
    result.rtx = name.contains("RTX", Qt::CaseInsensitive);
    result.blackwell = name.contains("RTX 50", Qt::CaseInsensitive) || name.contains("Blackwell", Qt::CaseInsensitive);
    result.ada = name.contains("RTX 40", Qt::CaseInsensitive) || name.contains("Ada", Qt::CaseInsensitive);
    result.ampere = name.contains("GeForce RTX 30", Qt::CaseInsensitive);
    // PR #413: RDNA4 by PCI device id first (AI PRO R9700 and other names without
    // "RX 90"), the name rule as fallback.
    const auto amdProvider = pipeline::amdNrProvider(d->VendorId, d->DeviceId, d->Description);
    result.rx9000 = amdProvider == pipeline::AmdNrProvider::LmxxfRdna4;
    result.rx7000 = amdProvider == pipeline::AmdNrProvider::RedDukeRdna3;
    return result;
}

static QVariantMap scanEffectCapabilities() {
    using H = ui::HardwareEffect;
    const auto gpu = effectGpu();
    const auto nr = runtime::localRuntimeDirectory();
    const auto data = runtime::localDataDirectory();
    auto exists = [](const std::filesystem::path& path) { std::error_code ec; return std::filesystem::is_regular_file(path, ec); };
    const auto fsr = data / "amd/fidelityfx";
    const bool fsrLoader = exists(fsr / "amd_fidelityfx_loader_dx12.dll");
    QVariantMap out;
    auto add = [&](const QString& id, H hardware, bool files, const QString& requirement) {
        const bool supported = ui::hardwareSupports(hardware, gpu);
        out[id] = QVariantMap{{"available", supported && files}, {"reason", !supported ? requirement : !files ? QObject::tr("This package lacks the runtime components for this feature") : QString{}}};
    };
    add("nr2", H::NvidiaNrSf, exists(nr / "nr-ampere/nvngx_dlssnr.dll"), QObject::tr("Requires an NVIDIA RTX GPU"));
    out["nr0"]=out["nr2"]; // Retired preset ID; no retired runtime is loaded.
    out["nrAuto"]=QVariantMap{{"available",gpu.vendor==0x10DE&&gpu.deviceId==0x2f04&&out.value("nr0").toMap().value("available").toBool()},
        {"reason",gpu.deviceId!=0x2f04?QObject::tr("Auto NR is currently verified only on RTX 5070"):!out.value("nr0").toMap().value("available").toBool()?QObject::tr("This package lacks the runtime components for this feature"):QString{}}};
    add("nr3", H::NvidiaNr50, exists(nr / "nr-original/nvngx_dlssnr.dll"), QObject::tr("Requires NVIDIA RTX 50 / Blackwell"));
    const auto rdna3Directory=(nr/"../amd-nr-rdna3").lexically_normal();
    const bool nativeD3d12=gpu.rx7000&&pipeline::Rdna3NrBackend::nativeD3d12RuntimeAvailable(rdna3Directory);
    const bool amdNrFiles=gpu.rx7000?pipeline::Rdna3NrBackend::runtimeAvailable(rdna3Directory):exists(nr / "../amd-nr/LmxxfNrRuntime.dll");
    add("nr4", H::AmdNr, amdNrFiles, QObject::tr("Requires AMD RX 7000 / 9000"));
    if(gpu.rx7000&&!amdNrFiles){auto cap=out.value("nr4").toMap();cap["reason"]=QObject::tr("This package is missing the RX 7000 NR runtime components");out["nr4"]=cap;}
    wchar_t systemDir[MAX_PATH]{};
    const bool hipMissing=gpu.rx7000?(!nativeD3d12&&!pipeline::Rdna3NrBackend::hipRuntimeAvailable()):
        GetSystemDirectoryW(systemDir, MAX_PATH)&&!exists(std::filesystem::path(systemDir)/"amdhip64_7.dll")&&!GetModuleHandleW(L"amdhip64_7.dll");
    if (hipMissing) {
        auto cap = out.value("nr4").toMap();
        if (cap.value("available").toBool()) { cap["available"] = false; cap["reason"] = QObject::tr("Requires the AMD HIP 7 driver runtime"); out["nr4"] = cap; }
    }
    add("sr0", H::Nvidia, exists(nr / "nvngx_dlss.dll"), QObject::tr("Requires an NVIDIA RTX GPU"));
    const auto vfgDir = pipeline::VfgBackend::runtimeDirectory(nr.wstring());
    const bool vsr183 = !vfgDir.empty() && exists(std::filesystem::path(vfgDir) / "nvngx_vsr.dll");
    for (int i = 1; i <= 4; ++i) add("sr" + QString::number(i), H::Nvidia, exists(nr / "nvngx_vsr.dll") || vsr183, QObject::tr("Requires an NVIDIA RTX GPU"));
    // RTX Video SR 1:1 AI Deblur (12..15): native D3D12 NGX v1.8.3.0 (Turing / RTX 20+).
    for (int q : {12, 13, 14, 15}) add("sr" + QString::number(q), H::Nvidia, vsr183, QObject::tr("Requires an NVIDIA RTX GPU"));
    // RTX Video SR high bitrate / streaming: native D3D12 NGX v1.8.3.0 (or legacy Video Effects fallback).
    const bool vfxSr = vsr183 || pipeline::VfxSrBackend::runtimeAvailable(nr.wstring());
    for (int q : {16, 17, 18, 19}) add("sr" + QString::number(q), H::Nvidia, vfxSr, QObject::tr("Requires an NVIDIA RTX GPU"));
    for (int q : {21, 23}) add("sr" + QString::number(q), H::NvidiaAmpere, vfxSr, QObject::tr("Requires an NVIDIA RTX 30-series or newer GPU"));
    add("sr5", H::CrossVendor, fsrLoader && exists(fsr / "amd_fidelityfx_upscaler_dx12.dll"), QObject::tr("Requires a hardware GPU with DirectX 12 support"));
    const auto srId = [](uint32_t id) { return "sr" + QString::number(id); };
    const auto shaders = runtime::shaderDirectory();
    add(srId(engine::kVideoSrXess), H::CrossVendor, gfx::XessSrBackend::runtimeAvailable(),
        QObject::tr("Requires a hardware GPU with DirectX 12 support"));
    // FSR4 ML upscaling via user-supplied driver DLL: Intel Arc (0x8086) only,
    // amdxcffx64.dll beside the signed FFX SDK loader (never redistributed).
    {
        const bool intelGpu = gpu.vendor == 0x8086;
        const bool fsr4SrFiles = gfx::Fsr4SrBackend::runtimeAvailable();
        QString reason;
        if (!intelGpu) {
            reason = QObject::tr("Intel Arc GPUs only");
        } else if (!fsr4SrFiles) {
            reason = QObject::tr("Missing amdxcffx64.dll or FidelityFX components (place amdxcffx64.dll in runtime_local/amd/fidelityfx)");
        }
        out[srId(engine::kVideoSrFsr4)] = QVariantMap{{"available", intelGpu && fsr4SrFiles}, {"reason", reason}};
    }
    add(srId(engine::kVideoSrNis), H::CrossVendor, exists(shaders / "NisSdr.dxil") && exists(shaders / "NisHdr.dxil"),
        QObject::tr("Requires a hardware GPU with DirectX 12 support"));
    add(srId(engine::kVideoSrAmf10), H::AmdFrc, gfx::AmfVideoSrBackend::available(),
        QObject::tr("Requires an AMD GPU (AMF runtime from the AMD driver)"));
    const bool anrInstalled = ngx::AnrProvider::available(nr.wstring());
    add("anr", H::CrossVendor, anrInstalled, QObject::tr("Requires a hardware GPU with DirectX 12 support"));
    auto anr = out.value("anr").toMap();
    const bool anrSupported = ui::hardwareSupports(H::CrossVendor, gpu);
    anr["downloadable"] = !anrInstalled && anrSupported;
    anr["updateAvailable"] = anrSupported && ngx::AnrProvider::downloadUpdateAvailable();
    out["anr"] = anr;
    add("dlss", H::Nvidia, exists(nr / "nvngx_dlssg.dll"), QObject::tr("Requires an NVIDIA RTX GPU"));
    {
        // Unified VFG: NVIDIA RTX 30/40/50 (DirectML+HLSL "performance optimized version" default ON, toggleable to native CUDA)
        // and AMD DX12 GPUs (DirectML+HLSL "Performance Optimized Edition" locked ON).
        const bool vfgHw = ui::hardwareSupports(H::Vfg, gpu);
        const bool isAmd = gpu.vendor == 0x1002;
        const bool dmlCompiled = pipeline::VfgAmdDmlBackend::compiledIn();
        const bool dmlRt = pipeline::VfgAmdDmlBackend::dmlRuntimeAvailable();
        const bool dmlModel = pipeline::VfgAmdDmlBackend::modelDllAvailable(nr.wstring());
        const bool dmlShaders = pipeline::VfgAmdDmlBackend::shadersAvailable()
            && pipeline::VfgAmdDmlBackend::mediumShadersAvailable();
        const bool dmlReady = vfgHw && dmlCompiled && dmlRt && dmlModel && dmlShaders;
        const bool cudaReady = gpu.vendor == 0x10DE && vfgHw && pipeline::VfgBackend::runtimeAvailable(nr.wstring());
        const bool vfgReady = isAmd ? dmlReady : (cudaReady || dmlReady);
        QString reason;
        if (!vfgHw) {
            reason = QObject::tr("Requires NVIDIA RTX 30 / 40 / 50 or AMD GPU");
        } else if (isAmd && !dmlReady) {
            if (!dmlCompiled) reason = QObject::tr("This build does not include ONNX Runtime DirectML support");
            else if (!dmlRt) reason = QObject::tr("Missing DirectML / ONNX Runtime DLLs (download RIFE runtime first or place them in runtime/amd-vfg)");
            else if (!dmlModel) reason = QObject::tr("Missing nvVFXVideoFrameGeneration.dll (place it in runtime/amd-vfg or runtime/nvidia-vfg)");
            else reason = QObject::tr("Shader files for this feature are missing from the current package");
        } else if (!isAmd && !vfgReady) {
            reason = QObject::tr("This package lacks the runtime components for this feature");
        }
        QString perfReason;
        if (vfgHw && !dmlReady) {
            if (!dmlCompiled) perfReason = QObject::tr("This build does not include ONNX Runtime DirectML support");
            else if (!dmlRt) perfReason = QObject::tr("Missing DirectML / ONNX Runtime components (download RIFE components or place them in runtime/vfg-dml or runtime/amd-vfg)");
            else if (!dmlModel) perfReason = QObject::tr("Missing nvVFXVideoFrameGeneration.dll (place it in runtime/vfg-dml, runtime/amd-vfg, or runtime/nvidia-vfg)");
            else perfReason = QObject::tr("Shader files for this feature are missing from the current package");
        }
        const QVariantMap vfgCap{
            {"available", vfgReady},
            {"reason", reason},
            {"perfAvailable", dmlReady},
            {"perfLocked", isAmd},
            {"perfReason", perfReason}
        };
        out["vfg"] = vfgCap;
        out["amdvfg"] = isAmd ? vfgCap : QVariantMap{{"available", false}, {"reason", QObject::tr("Merged into the unified VFG option")}};
    }
    add("xess", H::CrossVendor, exists(data / "intel/experimental/libxess_fg.dll") && exists(data / "intel/experimental/libxell.dll"), QObject::tr("Requires a hardware GPU with DirectX 12 support"));
    add("fsr3", H::CrossVendor, fsrLoader && exists(fsr / "amd_fidelityfx_framegeneration_dx12.dll"), QObject::tr("Requires a hardware GPU with DirectX 12 support"));
    {
        const bool agilityPresent = agilityRuntimeAvailable();
        const bool win10Eligible = !gpu.win11 && gpu.vendor == 0x1002 && gpu.rx9000;
        QString fsr4Requirement = QObject::tr("Requires AMD RX 9000");
        if (win10Eligible) {
            if (!gfx::win10Fsr4UnlockOptIn()) {
                fsr4Requirement = QObject::tr("Requires Windows 11 (or enable the Win10 experimental unlock in Settings → Compatibility and place agility\\D3D12Core.dll)");
            } else if (!agilityPresent) {
                fsr4Requirement = QObject::tr("Missing agility\\D3D12Core.dll (DirectX 12 Agility SDK, Shader Model 6.6)");
            }
        }
        add("fsr4", H::Fsr4, fsrLoader && exists(fsr / "amd_fidelityfx_framegeneration_dx12.dll"), fsr4Requirement);
        auto fsr4Cap = out.value("fsr4").toMap();
        fsr4Cap["win10Eligible"] = win10Eligible;
        fsr4Cap["agilityPresent"] = agilityPresent;
        out["fsr4"] = fsr4Cap;
    }
    // AMD FRC uses the AMF runtime the AMD driver installs; nothing ships with Veyra.
    add("amdfrc", H::AmdFrc, gfx::AmfFrcBackend::runtimeInstalled(), QObject::tr("Requires an AMD GPU (AMF runtime from the AMD driver)"));
    const bool rifeHardware = ui::hardwareSupports(H::CrossVendor, gpu);
    const bool rifeRuntime = gfx::RifeDmlBackend::runtimeInstalled();
    const bool rifeDownloadable = !rifeRuntime && rifeHardware && gfx::RifeDmlBackend::compiledIn();
    out["rife"] = QVariantMap{{"available", rifeHardware && rifeRuntime},
        {"downloadable", rifeDownloadable},
        {"reason", !rifeHardware ? QObject::tr("Requires a hardware GPU with DirectX 12 support") :
                   !gfx::RifeDmlBackend::compiledIn() ? QObject::tr("This build does not include ONNX Runtime DirectML support") :
                   !rifeRuntime ? QObject::tr("Click to auto-download ONNX Runtime DirectML and RIFE models") : QString{}}};
    add("hdr", H::Nvidia, exists(nr / "nvngx_truehdr.dll"), QObject::tr("Requires an NVIDIA RTX GPU"));
    add("flow0", H::Nvidia, true, QObject::tr("Requires an NVIDIA RTX GPU and the NVOF driver"));
    add("flow1", H::CrossVendor, true, QObject::tr("Requires a hardware GPU with DirectX 12 support"));
    return out;
}
// All callers are on the bridge/UI thread. Snapshot reads must not perform
// filesystem probes or rebuild capability maps. Refresh on actions, language
// changes and a slow timer so user-replaced runtime files remain discoverable.
QVariantMap currentEffectCapabilities(bool refresh) {
    static QVariantMap cached;
    static QString language;
    const auto currentLanguage=i18n::current();
    if(refresh||cached.isEmpty()||language!=currentLanguage){
        cached=scanEffectCapabilities();language=currentLanguage;
    }
    return cached;
}
QString fgEffectId(engine::FrameGenerationBackend backend) {
    switch (backend) {
    case engine::FrameGenerationBackend::Dlss: return "dlss";
    case engine::FrameGenerationBackend::XeSS: return "xess";
    case engine::FrameGenerationBackend::Fsr: return "fsr3";
    case engine::FrameGenerationBackend::Fsr4: return "fsr4";
    case engine::FrameGenerationBackend::Vfg: return "vfg";
    case engine::FrameGenerationBackend::Anr: return "anr";
    case engine::FrameGenerationBackend::AmdFrc: return "amdfrc";
    case engine::FrameGenerationBackend::Rife: return "rife";
    case engine::FrameGenerationBackend::AmdVfg: return "amdvfg";
    }
    return {};
}
QString unavailableEffects(const engine::EnhancementSettings& settings) {
    // Use cached effect capabilities on the hot commit/revalidate path instead of
    // re-statting ~30 runtime files on every slider drag tick.
    const auto caps = currentEffectCapabilities(false);
    QStringList requested;
    if (settings.nr) requested << "nr" + QString::number(int(engine::currentNrRuntime(settings.nrRuntime)));
    if (settings.sr) requested << "sr" + QString::number(settings.videoSrQuality);
    // Double SR runs a second pass with its own backend (any SR algorithm).
    if (settings.sr && settings.dualSrEnabled) requested << "sr" + QString::number(settings.dualSrQuality);
    if (settings.multiplier > 1) requested << fgEffectId(settings.frameGenerationBackend);
    if (settings.videoHdr.enabled) requested << "hdr";
    for (const auto& id : requested) {
        const auto cap = caps.value(id).toMap();
        if (!cap.value("available").toBool()) return id + ": " + cap.value("reason").toString();
    }
    return {};
}
QString disableUnavailableEffects(engine::ChainConfiguration& configuration) {
    const auto caps = currentEffectCapabilities();
    const auto available = [&](const char* id) { return caps.value(id).toMap().value("available").toBool(); };
    const engine::FrameGenerationAvailability fgAvailable{
        available("dlss"),available("xess"),available("fsr3"),available("fsr4"),available("vfg"),available("anr"),available("amdfrc"),available("rife"),available("amdvfg")};
    QStringList reasons;
    const auto sanitize = [&](engine::EffectChain& chain, engine::ChainGlobalSettings& globals) {
        // Migrate legacy AmdVfg profiles to unified VFG + Perf Optimized (High).
        if (globals.fgBackend == engine::FrameGenerationBackend::AmdVfg) {
            globals.fgBackend = engine::FrameGenerationBackend::Vfg;
            globals.vfgPerfOptimized = true;
            globals.vfgQuality = 2;
            if (globals.amdVfgFlowResolution != engine::kDefaultVfgFlowResolution)
                globals.vfgHighFlowResolution = globals.amdVfgFlowResolution;
        }
        if (effectGpu().vendor == 0x1002u) {
            globals.vfgPerfOptimized = true;
            if (globals.fgBackend == engine::FrameGenerationBackend::Vfg &&
                globals.vfgQuality != 1 && globals.vfgQuality != 2)
                globals.vfgQuality = 2;
        }
        // Also migrate disabled stages: keeping an unavailable DLSS selection
        // left the AMD dropdown at DLSS even though a fresh profile chose FSR.
        const auto savedBackend = globals.fgBackend;
        globals.fgBackend = engine::restoredFrameGenerationBackend(savedBackend,fgAvailable);
        if (globals.fgBackend != savedBackend) {
            if (engine::twoXFrameGeneration(globals.fgBackend)) chain.fgMultiplier=2;
            else if (globals.fgBackend==engine::FrameGenerationBackend::XeSS)
                chain.fgMultiplier=normalizeFgMultiplier(chain.fgMultiplier,globals.fgBackend,2);
            else chain.fgMultiplier=normalizeFgMultiplier(chain.fgMultiplier,globals.fgBackend,6);
            veyra::log::warn("fg-default",std::format("unavailable saved backend={} selected={} rememberedMultiplier={} enabled flags preserved",
                engine::frameGenerationBackendName(savedBackend),engine::frameGenerationBackendName(globals.fgBackend),chain.fgMultiplier));
        }
        for (uint32_t i = 0; i < chain.nodeCount; ++i) {
            auto& node = chain.nodes[i];
            QString id;
            switch (node.type) {
            case engine::EffectType::NrEnhance: id = "nr" + QString::number(int(engine::currentNrRuntime(node.nr.runtime))); break;
            case engine::EffectType::SuperResolution: id = "sr" + QString::number(globals.videoSrQuality); break;
            case engine::EffectType::FrameGeneration: id = fgEffectId(globals.fgBackend); break;
            case engine::EffectType::VideoHdr: id = "hdr"; break;
            default: break;
            }
            if (id.isEmpty() || !node.enabled) continue;
            const auto cap = caps.value(id).toMap();
            if (!cap.value("available").toBool()) {
                node.enabled = false;
                reasons << id + ": " + cap.value("reason").toString();
            }
        }
        if (globals.opticalFlowBackend == engine::OpticalFlowBackend::Nvidia &&
            !caps.value("flow0").toMap().value("available").toBool())
            globals.opticalFlowBackend = engine::OpticalFlowBackend::AmdFidelityFx;
        // A double SR second algorithm this card cannot run (a profile moved from
        // an NVIDIA card) follows the base algorithm, or double SR turns off.
        const auto runs = [&](uint32_t quality) { return caps.value("sr" + QString::number(quality)).toMap().value("available").toBool(); };
        if (globals.dualSrEnabled && !runs(globals.dualSrQuality)) {
            const auto saved = globals.dualSrQuality;
            if (runs(globals.videoSrQuality)) globals.dualSrQuality = globals.videoSrQuality;
            else globals.dualSrEnabled = false;
            veyra::log::warn("effect-availability", std::format("double SR second quality={} unavailable; second={} enabled={}",
                saved, globals.dualSrQuality, globals.dualSrEnabled));
        }
    };
    engine::moveLegacyExclusionToFrameGeneration(configuration.chain, nullptr,
        configuration.editor ? nullptr : &configuration.selectedNr,
        configuration.editor ? nullptr : &configuration.selectedColour);
    sanitize(configuration.chain, configuration);
    if (configuration.editor) {
        auto editor = std::make_shared<engine::NodeEditorDocument>(*configuration.editor);
        auto globals = editor->globals.value_or(static_cast<const engine::ChainGlobalSettings&>(configuration));
        engine::moveLegacyExclusionToFrameGeneration(editor->nodes, &editor->layout,
            &configuration.selectedNr, &configuration.selectedColour);
        sanitize(editor->nodes, globals);
        editor->globals = globals;
        configuration.editor = std::move(editor);
    }
    reasons.removeDuplicates();
    return reasons.join("; ");
}
QVariantMap QmlPlayerBridge::effectCapabilities() const {
    auto caps=currentEffectCapabilities();
    const auto& s=impl_->snapshot;
    if(s.running&&!engine::videoSrAvailableForSource(engine::kVideoSrXess,s.image,s.capture))
        caps["sr"+QString::number(engine::kVideoSrXess)]=QVariantMap{
            {"available",false},{"reason",tr("Intel XeSS Super Resolution is currently available for video playback only")}};
    if (impl_->rifeHdrPreview(impl_->options.settings)) {
        auto rife = caps.value(QStringLiteral("rife")).toMap();
        rife["available"] = false;
        rife["downloadable"] = false;
        rife["hdrBlocked"] = true;
        rife["reason"] = Impl::rifeHdrReason();
        caps["rife"] = rife;
    }
    return caps;
}
QVariantMap QmlPlayerBridge::effectAvailability(const QString& id) const {
    const auto& s = settings();
    const QString key = id == "nr" ? "nr" + QString::number(int(engine::currentNrRuntime(s.nrRuntime))) :
        id == "sr" ? "sr" + QString::number(s.videoSrQuality) : id == "video-hdr" ? QString("hdr") :
        id == "frame-generation" ? fgEffectId(s.frameGenerationBackend) :
        id == "dlss-fg" ? QString("dlss") : id == "xess-fg" ? QString("xess") :
        id == "fsr3-fg" ? QString("fsr3") : id == "fsr4-fg" ? QString("fsr4") : id == "vfg-fg" ? QString("vfg") : id == "amdvfg-fg" ? QString("vfg") : id == "anr-fg" ? QString("anr") : id == "amdfrc-fg" ? QString("amdfrc") : id == "rife-fg" ? QString("rife") : id;
    const auto caps = effectCapabilities();
    return caps.contains(key) ? caps.value(key).toMap() : QVariantMap{{"available", true}, {"reason", QString{}}};
}
QVariantList QmlPlayerBridge::nrRuntimeChoices() const {
    QVariantList choices;
    const auto caps = effectCapabilities();
    for (const auto& entry : std::initializer_list<std::pair<int, QString>>{{2, "RTX 20–50 · SF 310.9.16"}, {3, tr("RTX 50 · NVIDIA original")}, {4, effectGpu().rx7000?tr("RX 7000 · RedDuke (experimental)"):tr("RX 9000 · lmxxf (experimental)")}}) {
        const auto cap = caps.value("nr" + QString::number(entry.first)).toMap();
        choices << QVariantMap{{"id", QString::number(entry.first)}, {"label", entry.second}, {"disabled", !cap.value("available").toBool()}, {"note", cap.value("reason")}};
    }
    return choices;
}
QVariantList QmlPlayerBridge::srBackendChoices() const {
    QVariantList choices;
    const auto caps = effectCapabilities();
    // RTX Video SR families take string ids (srAlgorithmOf); the tier is chosen
    // separately. Availability follows each family's runtime.
    // Appended one by one: MSVC 14.41 hits C1001 (internal compiler error) on
    // a std::initializer_list of this aggregate with QString members.
    const auto add = [&](const QString& id, int capability, const QString& label) {
        const auto cap = caps.value("sr" + QString::number(capability)).toMap();
        choices << QVariantMap{{"id", id}, {"label", label}, {"disabled", !cap.value("available").toBool()}, {"note", cap.value("reason")}};
    };
    add(QStringLiteral("0"), 0, QStringLiteral("DLSS SR"));
    add(QStringLiteral("rtx"), 4, tr("RTX Video SR · Standard"));
    add(QStringLiteral("rtx-hb"), 16, tr("RTX Video SR · High bitrate"));
    add(QStringLiteral("rtx-st"), 21, tr("RTX Video SR · Sharp (Streaming)"));
    add(QStringLiteral("rtx-db"), 13, tr("RTX Video SR · 1:1 AI Deblur"));
    add(QStringLiteral("5"), 5, effectGpu().vendor == 0x1002 ? tr("FSR 3.1 / 4 · Automatic compatibility") : QStringLiteral("FSR 3.1"));
    add(QString::number(engine::kVideoSrXess), engine::kVideoSrXess, tr("Intel XeSS Super Resolution · experimental"));
    add(QString::number(engine::kVideoSrFsr4), engine::kVideoSrFsr4, tr("FSR 4 ML (Intel Arc)"));
    add(QString::number(engine::kVideoSrNis), engine::kVideoSrNis, QStringLiteral("NVIDIA NIS"));
    add(QString::number(engine::kVideoSrAmf10), engine::kVideoSrAmf10, QStringLiteral("AMD VideoSR 1.0"));
    return choices;
}


} // namespace veyra::ui
