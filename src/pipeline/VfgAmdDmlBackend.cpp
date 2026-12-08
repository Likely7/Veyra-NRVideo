// SPDX-License-Identifier: GPL-3.0-only
// AMD-ONLY VFG DirectML + HLSL frame generation backend (VendorId == 0x1002).
// Strictly separated from NVIDIA native CUDA VfgBackend (VendorId == 0x10DE).
#include "veyra/pipeline/VfgAmdDmlBackend.h"
#include "veyra/pipeline/VfgBackend.h"
#include "veyra/pipeline/FrameBatch.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/core/SceneCadenceAnalyzer.h"
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"
#include "../gfx/FenceEventWait.h"
#include "VfgEma32OnnxBuilder.h"
#include "VfgMediumOnnxBuilder.h"
#include "VfgAmdMediumDmlGraphs.h"

#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>
#include <utility>

#ifdef VEYRA_HAS_VFG_AMD_DML
#include <DirectML.h>
#include <onnxruntime_c_api.h>
#include <dml_provider_factory.h>
#endif

namespace veyra::pipeline {
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kAmdVendorId = 0x1002u;
constexpr uint64_t kShotChangeBytes = 256u;
constexpr uint32_t kShotChangeConstants = 10u;

bool regularFile(const fs::path& path) {
    std::error_code ec;
    return !path.empty() && fs::is_regular_file(path, ec);
}

fs::path envOverrideDir(const wchar_t* name) {
    std::array<wchar_t, 32768> buf{};
    const DWORD n = GetEnvironmentVariableW(name, buf.data(), DWORD(buf.size()));
    if (!n || n >= buf.size()) return {};
    fs::path p(buf.data());
    if (!p.is_absolute()) return {};
    return p.lexically_normal();
}

fs::path findFirstFile(std::initializer_list<fs::path> candidates) {
    for (const auto& p : candidates) {
        if (regularFile(p)) return p.lexically_normal();
    }
    return {};
}

fs::path appVfgDmlDir() { return runtime::applicationRoot() / L"runtime" / L"vfg-dml"; }
fs::path appNvidiaVfgDir() { return runtime::applicationRoot() / L"runtime" / L"nvidia-vfg"; }
fs::path appAmdVfgDir() { return runtime::applicationRoot() / L"runtime" / L"amd-vfg"; }
fs::path userAmdVfgDir() { return runtime::userDataDirectory() / L"components" / L"amd-vfg"; }
fs::path userRifeDir() { return runtime::userDataDirectory() / L"components" / L"rife"; }
fs::path appRifeDir() { return runtime::applicationRoot() / L"runtime" / L"rife"; }

constexpr uint64_t alignUp(uint64_t v, uint64_t a) {
    return (v + a - 1u) & ~(a - 1u);
}

uint16_t floatToHalf(float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    const uint32_t sign = (bits >> 16) & 0x8000u;
    const int32_t exp = int32_t((bits >> 23) & 0xFFu) - 127 + 15;
    uint32_t mant = bits & 0x007FFFFFu;
    if (exp <= 0) {
        if (exp < -10) return uint16_t(sign);
        mant = (mant | 0x00800000u) >> (1 - exp);
        if (mant & 0x00001000u) mant += 0x00002000u;
        return uint16_t(sign | (mant >> 13));
    }
    if (exp >= 31) return uint16_t(sign | 0x7C00u);
    if (mant & 0x00001000u) {
        mant += 0x00002000u;
        if (mant & 0x00800000u) {
            mant = 0;
            if (exp + 1 >= 31) return uint16_t(sign | 0x7C00u);
            return uint16_t(sign | uint32_t(exp + 1) << 10);
        }
    }
    return uint16_t(sign | (uint32_t(exp) << 10) | (mant >> 13));
}

bool checkHr(HRESULT hr, const char* op) {
    if (SUCCEEDED(hr)) return true;
    log::error("amd-vfg", std::format("{} HRESULT=0x{:08X}", op, unsigned(hr)));
    return false;
}

bool supportsWave32Fp16(ID3D12Device* device) {
    D3D12_FEATURE_DATA_SHADER_MODEL shader{D3D_SHADER_MODEL_6_6};
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 wave{};
    D3D12_FEATURE_DATA_D3D12_OPTIONS4 fp16{};
    return device && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shader, sizeof(shader))) &&
        shader.HighestShaderModel >= D3D_SHADER_MODEL_6_6 &&
        SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &wave, sizeof(wave))) &&
        wave.WaveOps && wave.WaveLaneCountMin <= 32 && wave.WaveLaneCountMax >= 32 &&
        SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS4, &fp16, sizeof(fp16))) &&
        fp16.Native16BitShaderOpsSupported;
}

void transitionBarrier(D3D12_RESOURCE_BARRIER& b, ID3D12Resource* r,
                       D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
}

} // namespace

fs::path VfgAmdDmlBackend::findDirectMlDll() {
    const auto dmlOv = envOverrideDir(L"VEYRA_VFG_DML_RUNTIME");
    const auto ov = envOverrideDir(L"VEYRA_AMD_VFG_RUNTIME");
    const auto vfgDmlApp = appVfgDmlDir();
    const auto app = appAmdVfgDir();
    const auto nvVfgApp = appNvidiaVfgDir();
    const auto usr = userAmdVfgDir();
    const auto rifeUsr = userRifeDir();
    const auto rifeApp = appRifeDir();
    return findFirstFile({
        dmlOv.empty() ? fs::path{} : dmlOv / L"DirectML.dll",
        ov.empty() ? fs::path{} : ov / L"DirectML.dll",
        vfgDmlApp / L"DirectML.dll",
        app / L"DirectML.dll",
        nvVfgApp / L"DirectML.dll",
        usr / L"DirectML.dll",
        rifeUsr / L"dml-1.15.4" / L"DirectML.dll",
        rifeUsr / L"DirectML.dll",
        rifeApp / L"DirectML.dll",
    });
}

fs::path VfgAmdDmlBackend::findOrtDll() {
    const auto dmlOv = envOverrideDir(L"VEYRA_VFG_DML_RUNTIME");
    const auto ov = envOverrideDir(L"VEYRA_AMD_VFG_RUNTIME");
    const auto vfgDmlApp = appVfgDmlDir();
    const auto app = appAmdVfgDir();
    const auto nvVfgApp = appNvidiaVfgDir();
    const auto usr = userAmdVfgDir();
    const auto rifeUsr = userRifeDir();
    const auto rifeApp = appRifeDir();
    return findFirstFile({
        dmlOv.empty() ? fs::path{} : dmlOv / L"onnxruntime.dll",
        ov.empty() ? fs::path{} : ov / L"onnxruntime.dll",
        vfgDmlApp / L"onnxruntime.dll",
        app / L"onnxruntime.dll",
        nvVfgApp / L"onnxruntime.dll",
        usr / L"onnxruntime.dll",
        rifeUsr / L"ort-1.24.4" / L"onnxruntime.dll",
        rifeUsr / L"onnxruntime.dll",
        rifeApp / L"onnxruntime.dll",
    });
}

fs::path VfgAmdDmlBackend::findModelDll(const std::wstring& runtimeRoot) {
    const auto dmlOv = envOverrideDir(L"VEYRA_VFG_DML_RUNTIME");
    const auto ov = envOverrideDir(L"VEYRA_AMD_VFG_RUNTIME");
    const auto vfgOv = envOverrideDir(L"VEYRA_VFG_RUNTIME");
    const auto vfgDmlApp = appVfgDmlDir();
    const auto app = appAmdVfgDir();
    const auto nvVfgApp = appNvidiaVfgDir();
    const auto usr = userAmdVfgDir();
    const auto vfgDir = VfgBackend::runtimeDirectory(runtimeRoot);
    const fs::path rootPath = fs::path(runtimeRoot).is_absolute() ? fs::path(runtimeRoot) : fs::path{};
    return findFirstFile({
        dmlOv.empty() ? fs::path{} : dmlOv / L"nvVFXVideoFrameGeneration.dll",
        ov.empty() ? fs::path{} : ov / L"nvVFXVideoFrameGeneration.dll",
        vfgDmlApp / L"nvVFXVideoFrameGeneration.dll",
        app / L"nvVFXVideoFrameGeneration.dll",
        nvVfgApp / L"nvVFXVideoFrameGeneration.dll",
        usr / L"nvVFXVideoFrameGeneration.dll",
        vfgOv.empty() ? fs::path{} : vfgOv / L"nvVFXVideoFrameGeneration.dll",
        vfgDir.empty() ? fs::path{} : fs::path(vfgDir) / L"nvVFXVideoFrameGeneration.dll",
        rootPath.empty() ? fs::path{} : rootPath / L"vfg" / L"nvVFXVideoFrameGeneration.dll",
        rootPath.empty() ? fs::path{} : rootPath.parent_path() / L"nvidia-vfg" / L"nvVFXVideoFrameGeneration.dll",
    });
}

bool VfgAmdDmlBackend::dmlRuntimeAvailable() {
    return !findDirectMlDll().empty() && !findOrtDll().empty();
}

bool VfgAmdDmlBackend::modelDllAvailable(const std::wstring& runtimeRoot) {
    return !findModelDll(runtimeRoot).empty();
}

bool VfgAmdDmlBackend::shadersAvailable() {
    const auto dir = runtime::shaderDirectory();
    return regularFile(dir / L"VfgAmdPreprocess.dxil") &&
           regularFile(dir / L"VfgAmdWindowCrossAttn.dxil") &&
           regularFile(dir / L"VfgAmdFlowMidWarp.dxil") &&
           regularFile(dir / L"VfgAmdFinalMerge.dxil") &&
           regularFile(dir / L"VfgAmdShotChange.dxil");
}

bool VfgAmdDmlBackend::mediumShadersAvailable() {
    const auto dir = runtime::shaderDirectory();
    return regularFile(dir / L"VfgAmdMedPreprocess.dxil") &&
           regularFile(dir / L"VfgAmdMedWindowAttn.dxil") &&
           regularFile(dir / L"VfgAmdMedExactGelu.dxil") &&
           regularFile(dir / L"VfgAmdMedMidWarp.dxil") &&
           regularFile(dir / L"VfgAmdMedFinalWarp.dxil") &&
           regularFile(dir / L"VfgAmdShotChange.dxil");
}

bool VfgAmdDmlBackend::runtimeAvailable(const std::wstring& runtimeRoot) {
    return compiledIn() && dmlRuntimeAvailable() && modelDllAvailable(runtimeRoot) && shadersAvailable();
}

bool VfgAmdDmlBackend::mediumRuntimeAvailable(const std::wstring& runtimeRoot) {
    return compiledIn() && dmlRuntimeAvailable() && modelDllAvailable(runtimeRoot) && mediumShadersAvailable();
}

std::wstring VfgAmdDmlBackend::runtimeDirectory(const std::wstring& runtimeRoot) {
    const auto model = findModelDll(runtimeRoot);
    if (!model.empty()) return model.parent_path().wstring();
    const auto ort = findOrtDll();
    if (!ort.empty()) return ort.parent_path().wstring();
    return appAmdVfgDir().lexically_normal().wstring();
}

uint64_t VfgAmdDmlBackend::estimatedVramBytes(uint32_t width, uint32_t height, uint32_t flowResolution, uint32_t quality) {
    const uint64_t fullInputs = uint64_t(width) * height * 4u * 2u;
    if (quality == 1u) {
        const uint32_t target = engine::validVfgMediumFlowResolution(flowResolution) ? flowResolution : 540u;
        const auto geo = amd_vfg_detail::computeFgxMediumGeometry(std::max(width, 64u), std::max(height, 64u), target);
        const uint64_t padPixels = uint64_t(geo.padW) * geo.padH;
        // FGX_Medium FP16 weights (9 MiB) + DML workspace + intermediate activations (~160 MiB at 540p).
        return fullInputs + padPixels * 96u + (uint64_t(140) << 20);
    }
    const uint32_t target = engine::validVfgHighFlowResolution(flowResolution) ? flowResolution : 540u;
    const auto geo = amd_vfg_detail::computeFgxFlowGeometry(std::max(width, 64u), std::max(height, 64u), target);
    const uint64_t padPixels = uint64_t(geo.padW) * geo.padH;
    // FP16 weights + DML workspace + intermediate feature/attention/flow tensors (~380 MB at 540p).
    const uint64_t tensorAndWorkspace = padPixels * 160u + (uint64_t(320) << 20);
    return fullInputs + tensorAndWorkspace;
}

#ifdef VEYRA_HAS_VFG_AMD_DML

bool VfgAmdDmlBackend::compiledIn() { return true; }

namespace {

using PFN_DMLCreateDevice = HRESULT(WINAPI*)(ID3D12Device*, DML_CREATE_DEVICE_FLAGS, REFIID, void**);
using PFN_OrtGetApiBase   = const OrtApiBase*(ORT_API_CALL*)(void);

// Process-static DirectML + ONNX Runtime handles (matching RifeDmlBackend):
// DirectML.dll is loaded first by absolute path so System32's older inbox
// DirectML.dll is never bound, and OrtEnv stays alive across graph rebuilds.
struct SharedDmlRuntime {
    const OrtApi* ort = nullptr;
    const OrtDmlApi* dml = nullptr;
    OrtEnv* env = nullptr;
    PFN_DMLCreateDevice createDevice = nullptr;
    std::string error;
};

SharedDmlRuntime acquireSharedRuntime() {
    static SharedDmlRuntime rt;
    static std::mutex mutex;
    std::lock_guard lock(mutex);
    if (rt.ort) return rt;
    rt.error.clear();

    const auto dmlPath = VfgAmdDmlBackend::findDirectMlDll();
    const auto ortPath = VfgAmdDmlBackend::findOrtDll();
    if (dmlPath.empty() || ortPath.empty()) {
        rt.error = "DirectML.dll or onnxruntime.dll not found";
        return rt;
    }

    constexpr DWORD kFlags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
    HMODULE hDml = LoadLibraryExW(dmlPath.c_str(), nullptr, kFlags);
    HMODULE hOrt = hDml ? LoadLibraryExW(ortPath.c_str(), nullptr, kFlags) : nullptr;
    if (!hDml || !hOrt) {
        rt.error = std::format("failed loading DirectML/ORT DLLs win32={}", GetLastError());
        return rt;
    }

    rt.createDevice = reinterpret_cast<PFN_DMLCreateDevice>(GetProcAddress(hDml, "DMLCreateDevice"));
    auto pOrtBase = reinterpret_cast<PFN_OrtGetApiBase>(GetProcAddress(hOrt, "OrtGetApiBase"));
    if (!rt.createDevice || !pOrtBase) {
        rt.error = "missing DMLCreateDevice or OrtGetApiBase export";
        return rt;
    }
    const OrtApiBase* base = pOrtBase();
    if (!base) {
        rt.error = "OrtGetApiBase returned null";
        return rt;
    }

    uint32_t chosenVer = 0;
    for (uint32_t v = ORT_API_VERSION; v >= 18u; --v) {
        rt.ort = base->GetApi(v);
        if (rt.ort) { chosenVer = v; break; }
    }
    if (!rt.ort) {
        rt.error = "onnxruntime.dll does not support ORT API >= 18";
        return rt;
    }

    const void* rawDml = nullptr;
    OrtStatus* st = rt.ort->GetExecutionProviderApi("DML", chosenVer, &rawDml);
    if (st || !rawDml) {
        if (st) rt.ort->ReleaseStatus(st);
        st = rt.ort->GetExecutionProviderApi("DML", ORT_API_VERSION, &rawDml);
    }
    if (st || !rawDml) {
        rt.error = st ? std::string(rt.ort->GetErrorMessage(st)) : "DirectML Execution Provider unavailable";
        if (st) rt.ort->ReleaseStatus(st);
        rt.ort = nullptr;
        return rt;
    }
    rt.dml = static_cast<const OrtDmlApi*>(rawDml);

    if (OrtStatus* envSt = rt.ort->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "veyra-amd-vfg", &rt.env)) {
        rt.error = rt.ort->GetErrorMessage(envSt);
        rt.ort->ReleaseStatus(envSt);
        rt.ort = nullptr;
        rt.dml = nullptr;
        return rt;
    }

    log::info("amd-vfg", std::format("DirectML/ORT runtime loaded dml={} ort={} ver={}",
        runtime::pathUtf8(dmlPath), runtime::pathUtf8(ortPath), base->GetVersionString()));
    return rt;
}

struct StaticGpuBuf {
    ComPtr<ID3D12Resource> res;
    uint64_t alignedBytes = 0;
};

struct DmlTensorBuf {
    ComPtr<ID3D12Resource> res;
    void* dmlAlloc = nullptr;
    OrtValue* val = nullptr;
    uint64_t tensorBytes = 0;
    uint64_t alignedBytes = 0;
};

struct MergeSlotKey {
    ID3D12Resource* output = nullptr;
    uint32_t mode = 0; // parity (0/1) + (reset ? 2 : 0)
    bool operator==(const MergeSlotKey&) const = default;
};

struct MergeSlotKeyHash {
    size_t operator()(const MergeSlotKey& k) const noexcept {
        return std::hash<void*>{}(k.output) ^ (size_t(k.mode) * 0x9e3779b97f4a7c15ull);
    }
};

} // namespace

struct VfgAmdDmlBackend::Impl {
    SharedDmlRuntime rt;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    uint32_t width = 0, height = 0, maxMultiplier = 2, flowResolution = 540, quality = 2;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    amd_vfg_detail::FgxFlowGeometry geo{};
    bool profileMedium = false;

    ComPtr<IDMLDevice> dmlDevice;
    OrtMemoryInfo* dmlMemInfo = nullptr;
    OrtRunOptions* runOpts = nullptr;
    std::array<OrtSession*, 9> bbSegSess{};
    std::array<OrtIoBinding*, 9> bbSegBind{};
    bool imageOrder = false;
    bool fusedDepthwise = false;
    std::array<OrtSession*, 8> prefixSessions{};
    std::array<OrtIoBinding*, 8> prefixBindings{};
    std::array<StaticGpuBuf, 8> depthwiseFilters;
    struct DepthwiseScratch {
        DmlTensorBuf expanded, activated, residual, motion;
    };
    std::array<DepthwiseScratch, 2> depthwiseScratch;
    ComPtr<ID3D12RootSignature> depthwiseRootSig;
    ComPtr<ID3D12PipelineState> depthwisePso;
    OrtSession* stemSession = nullptr;
    std::array<OrtIoBinding*,2> stemBindings{};
    OrtIoBinding* reverseStemTail = nullptr;
    DmlTensorBuf stemInput;
    std::array<DmlTensorBuf,2> stemFeatures;
    std::array<bool,2> stemValid{};
    OrtSession* fb0Session = nullptr;
    OrtSession* fb1Session = nullptr;
    struct HighCoarsePrediction {
        ComPtr<ID3D12CommandQueue> queue;
        ComPtr<ID3D12Fence> fence;
        uint64_t value = 0;
        unsigned parity = 0, subframe = 0, multiplier = 0;
        bool needsSignal = false;
        OrtSession* session = nullptr;
        OrtRunOptions* options = nullptr;
        std::array<OrtIoBinding*, FrameBatch::Capacity> bindings{};
        std::array<DmlTensorBuf, FrameBatch::Capacity> times{};
        DmlTensorBuf field;
    } nextHighCoarse;
    OrtIoBinding* fb0Binding = nullptr;
    OrtIoBinding* fb1Binding = nullptr;

    // FGX_Medium (quality == 1) sessions & bindings
    struct MatrixPass {
        ComPtr<IDMLCompiledOperator> op;
        ComPtr<IDMLBindingTable> table;
        ComPtr<ID3D12DescriptorHeap> heap;
        StaticGpuBuf weights, bias;
        ComPtr<ID3D12Resource> scratch, persistent;
        ComPtr<IDMLOperatorInitializer> initializer;
    };
    std::array<std::array<MatrixPass, 4>, 8> matrixPass;
    std::array<std::array<MatrixPass, 2>, 2> endpointPasses;
    bool nativeEndpointStem = false;
    std::array<std::array<StaticGpuBuf, 2>, 8> scales;
    std::array<DmlTensorBuf, 2> normalized;
    ComPtr<IDMLCommandRecorder> matrixRecorder;
    ComPtr<ID3D12RootSignature> normSig;
    ComPtr<ID3D12PipelineState> normPso;
    bool nativeMediumBlocks = false;
    bool nativeMediumGraphs = false;
    bool mediumMatrixAttention = false;
    bool mediumMatrixMlp = false;
    bool shuffleMlp = false;
    std::array<ComPtr<ID3D12RootSignature>, 2> shuffleMlpSig;
    std::array<ComPtr<ID3D12PipelineState>, 2> shuffleMlpPso;
    ComPtr<ID3D12RootSignature> matrixProbeSig;
    ComPtr<ID3D12PipelineState> matrixProbePso;
    ComPtr<ID3D12Resource> matrixProbeReadback;
    std::array<StaticGpuBuf, 8> mlpParameters;
    std::array<ComPtr<ID3D12RootSignature>, 2> mlpRootSig;
    std::array<ComPtr<ID3D12PipelineState>, 2> mlpPso;
    bool fusedProjection = false;
    std::array<StaticGpuBuf, 8> projectionParameters;
    std::array<ComPtr<ID3D12RootSignature>, 2> projectionSig;
    std::array<ComPtr<ID3D12PipelineState>, 2> projectionPso;
    bool fusedResidualQkv = false;
    bool stageEntryQkv = false;
    bool mediumFusionPreset = false;
    bool bindMotionToStage = false;
    bool singleThreadOrtSessions = false;
    std::array<StaticGpuBuf, 8> qkvParameters;
    std::array<ComPtr<ID3D12RootSignature>, 2> residualQkvSig;
    std::array<ComPtr<ID3D12PipelineState>, 2> residualQkvPso;
    std::array<ComPtr<ID3D12RootSignature>, 2> entryQkvSig;
    std::array<ComPtr<ID3D12PipelineState>, 2> entryQkvPso;
    ComPtr<ID3D12Resource> warpInputFrames;
    ComPtr<ID3D12RootSignature> warpInputPackSig, sampledMidWarpSig;
    ComPtr<ID3D12PipelineState> warpInputPackPso, sampledMidWarpPso;
    MatrixPass medStem, medCoarseHead, medFineHead;
    static constexpr std::array<float, 5> headPhases{0.5f, 1.0f / 3.0f, 2.0f / 3.0f, 0.25f, 0.75f};
    StaticGpuBuf residentPhases;
    std::array<MatrixPass, headPhases.size()> coarsePhasePasses, finePhasePasses;
    struct CoarsePrediction {
        struct Phase {
            MatrixPass pass;
            ComPtr<ID3D12CommandAllocator> allocator;
            ComPtr<ID3D12GraphicsCommandList> list;
            uint64_t lastUse = 0;
        };
        ComPtr<ID3D12CommandQueue> queue;
        ComPtr<ID3D12Fence> fence;
        ComPtr<ID3D12Resource> output;
        std::array<Phase, headPhases.size()> phases;
        uint64_t value = 0;
        unsigned parity = 0, subframe = 0, multiplier = 0;
        bool needsSignal = false;
    };
    std::unique_ptr<CoarsePrediction> prediction;
    std::array<MatrixPass, 2> medTransitions;
    std::vector<StaticGpuBuf> medGraphParameters;
    bool medHlslGelu = false;
    std::vector<OrtSession*> medSegSess;
    std::vector<OrtIoBinding*> medSegBind;
    OrtSession* medS1Session = nullptr;
    OrtSession* medS2Session = nullptr;
    OrtIoBinding* medS1Binding = nullptr;
    OrtIoBinding* medS2Binding = nullptr;

    // Input pair textures & GPU shot-change predication buffer
    std::array<ComPtr<ID3D12Resource>, 2> inputs;
    bool graphInputHistory = false;
    std::array<ComPtr<ID3D12Resource>, 2> captureSources;
    std::array<D3D12_RESOURCE_STATES, 2> inputStates{D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON};
    ComPtr<ID3D12Resource> cutResults;
    D3D12_RESOURCE_STATES cutState = D3D12_RESOURCE_STATE_COMMON;

    // Zero-copy D3D12 <-> DirectML FP16 tensors (High FGXEMA32)
    DmlTensorBuf tImgsPad;
    DmlTensorBuf tB4Mot, tB4App, tB5Mot, tB5App;
    DmlTensorBuf tTimestep;
    DmlTensorBuf tB0Out, tB1Extra;
    DmlTensorBuf tFlow, tMask;

    // Zero-copy D3D12 <-> DirectML FP16 tensors (Medium FGX_Medium)
    DmlTensorBuf tMedImg1x, tMedImg2x, tMedImg4x;
    DmlTensorBuf tMedAttn1Ps, tMedAttn2Ps;
    DmlTensorBuf tMedStage1, tMedMidWarp, tMedStage2;
    std::array<DmlTensorBuf, 2> tMedA1X, tMedA2X;
    DmlTensorBuf tMedA1Qkv, tMedA1Attn, tMedA1Mlp;
    DmlTensorBuf tMedA2Qkv, tMedA2Attn, tMedA2Mlp;
    std::array<StaticGpuBuf, 4> medA1Rpb, medA2Rpb;

    uint32_t b4NW = 0, b5NW = 0;
    std::array<DmlTensorBuf, 2> tB4Xn1, tB5Xn1;
    DmlTensorBuf tB4Qkv, tB4AppWin, tB4MotDiff;
    DmlTensorBuf tB5Qkv, tB5AppWin, tB5MotDiff;
    std::array<DmlTensorBuf, 3> tB4MotAcc, tB5MotAcc;

    // Static Flash-LDS WindowCrossAttn lookup tables
    std::array<StaticGpuBuf, 2> b4MaskBuf, b5MaskBuf;
    std::array<StaticGpuBuf, 4> b4CorBuf, b5CorBuf;

    // Precompiled DXIL HLSL compute pipelines
    ComPtr<ID3D12RootSignature> preRootSig, attnRootSig, medGeluRootSig, midWarpRootSig, mergeRootSig, cutRootSig;
    ComPtr<ID3D12PipelineState> prePso, attnPso, medGeluPso, midWarpPso, mergePso, cutPso;
    ComPtr<ID3D12RootSignature> cachedPreRootSig;
    ComPtr<ID3D12PipelineState> cachedPrePso;
    bool packMediumFields = false;
    bool sampleHighFields = false;
    std::array<ComPtr<ID3D12Resource>, 2> packedFields;
    ComPtr<ID3D12RootSignature> packRootSig;
    ComPtr<ID3D12PipelineState> packPso;
    static constexpr DXGI_FORMAT kFieldFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

    // Fixed static shader-visible descriptor heap (ZERO per-frame overwrites!)
    // Layout (6 descriptors per slot):
    //   [0..3]   Preprocess (4 pair modes: (0,1), (1,0), (0,0), (1,1))
    //   [4..5]   ShotChange (parity 0: prev=1 curr=0; parity 1: prev=0 curr=1)
    //   [6..9]   WindowCrossAttn Stage 4 / MedWindowAttn Stage 1 (b=0..3)
    //   [10..13] WindowCrossAttn Stage 5 / MedWindowAttn Stage 2 (b=0..3)
    //   [14]     FlowMidWarp / MedMidWarp
    //   [15..16] MedExactGelu Stage 1 / Stage 2 (in-place UAV)
    //   [17..80] FinalMerge (up to 64 permanent (outputTex, pairMode) slots)
    static constexpr uint32_t kDescsPerSlot = 6u;
    static constexpr uint32_t kPreSlotBase = 0u;
    static constexpr uint32_t kCutSlotBase = 4u;
    static constexpr uint32_t kAttn4SlotBase = 6u;
    static constexpr uint32_t kAttn5SlotBase = 10u;
    static constexpr uint32_t kMidWarpSlot = 14u;
    static constexpr uint32_t kMedGeluA1Slot = 15u;
    static constexpr uint32_t kMedGeluA2Slot = 16u;
    static constexpr uint32_t kMergeSlotBase = 17u;
    static constexpr uint32_t kMaxMergeSlots = 64u;
    static constexpr uint32_t kDepthwiseSlotBase = kMergeSlotBase + kMaxMergeSlots;
    static constexpr uint32_t kPackSlot = kDepthwiseSlotBase; // Medium and High use distinct graphs.

    static constexpr uint32_t kMediumNormSlotBase = kPackSlot + 1u;
    ComPtr<ID3D12DescriptorHeap> descHeap;
    DescriptorStager stager;
    uint32_t descStride = 0;
    struct MergeSlot {
        uint32_t index;
        ComPtr<ID3D12Resource> output;
    };
    std::unordered_map<MergeSlotKey, MergeSlot, MergeSlotKeyHash> mergeSlots;

    // 128-slot internal command ring for WindowAttn, ExactGelu, MidWarp, and timestep uploads:
    // supports >4 full 8X frame pairs in flight simultaneously with ZERO CPU waits.
    static constexpr uint32_t kCmdRingSlots = 128u;
    std::array<ComPtr<ID3D12CommandAllocator>, kCmdRingSlots> miniAllocs;
    std::array<uint64_t, kCmdRingSlots> miniFences{};
    ComPtr<ID3D12GraphicsCommandList> miniList;
    ComPtr<ID3D12Resource> tUploadBuf;
    ComPtr<ID3D12Resource> staticUpload;
    uint8_t* tUploadMapped = nullptr;
    uint32_t miniCursor = 0;

    ComPtr<ID3D12Fence> fence;
    HANDLE fenceEvent = nullptr;
    uint64_t fenceVal = 0;
    uint64_t drainFence = 0;
    bool hasGpuWork = false;
    Impl* deferredNext = nullptr;

    bool ready = false;
    bool failed = false;
    bool haveFrame = false;
    bool havePair = false;
    bool backboneValid = false;
    unsigned lastPairParity = 2u;
    bool timestepUploaded = false;
    uint16_t lastTimestepHalf = 0u;

    bool checkOrt(OrtStatus* st, const char* what) const {
        if (!st) return true;
        log::error("amd-vfg", std::format("{} failed: {}", what, rt.ort ? rt.ort->GetErrorMessage(st) : "unknown"));
        if (rt.ort) rt.ort->ReleaseStatus(st);
        return false;
    }

    bool signalFence(uint64_t& target, const char* operation) {
        const uint64_t value = ++fenceVal;
        if (!checkHr(queue->Signal(fence.Get(), value), operation)) return false;
        target = value;
        return true;
    }

    bool waitForGpuFence(uint64_t target, const char* operation) {
        const auto completed = fence->GetCompletedValue();
        if (completed != UINT64_MAX && completed >= target) return true;
        DWORD wait = WAIT_FAILED;
        if (completed != UINT64_MAX) {
            if (!checkHr(fence->SetEventOnCompletion(target, fenceEvent), "SetEventOnCompletion")) return false;
            wait = gfx::detail::waitForFenceEvent(device.Get(), fence.Get(), fenceEvent, target, 10000);
            if (wait == WAIT_OBJECT_0) return true;
        }
        log::error("amd-vfg", std::format("{} fence={} completed={} wait={} removedReason=0x{:08X}",
            operation, target, fence->GetCompletedValue(), wait, unsigned(device->GetDeviceRemovedReason())));
        return false;
    }

    bool canReleaseGpuResources() const {
        if (!hasGpuWork) return true;
        const auto completed = fence->GetCompletedValue();
        if (completed == UINT64_MAX || FAILED(device->GetDeviceRemovedReason())) return true;
        if ((prediction && prediction->subframe) || nextHighCoarse.subframe) return false;
        return drainFence != 0 && completed >= drainFence;
    }

    bool drainGpu() {
        if (canReleaseGpuResources()) return true;
        if (!joinMediumPrediction() || !joinCoarsePrediction()) return false;
        if (!drainFence && !signalFence(drainFence, "Signal AMD VFG drain fence")) return false;
        return waitForGpuFence(drainFence, "AMD VFG drain") || canReleaseGpuResources();
    }

    // A live device can time out before reaching the queued drain fence. Keep
    // submitted work alive and reclaim it once the fence or device allows it.
    // Pending work also blocks new instances, so retries cannot accumulate it.
    static bool reapDeferred(Impl* pending = nullptr) {
        static std::mutex mutex;
        static Impl* head = nullptr;
        std::lock_guard lock(mutex);
        if (pending) {
            pending->deferredNext = head;
            head = pending;
        }
        for (auto** link = &head; *link;) {
            auto* item = *link;
            if (!item->canReleaseGpuResources() && !item->drainFence && item->joinMediumPrediction() && item->joinCoarsePrediction())
                (void)item->signalFence(item->drainFence, "Signal deferred AMD VFG drain fence");
            if (item->canReleaseGpuResources()) {
                *link = item->deferredNext;
                item->releaseResources();
                delete item;
            } else {
                link = &item->deferredNext;
            }
        }
        return head == nullptr;
    }

    void freeTensor(DmlTensorBuf& t) {
        if (t.val && rt.ort) { rt.ort->ReleaseValue(t.val); t.val = nullptr; }
        if (t.dmlAlloc && rt.dml) {
            if (OrtStatus* st = rt.dml->FreeGPUAllocation(t.dmlAlloc); st && rt.ort) rt.ort->ReleaseStatus(st);
            t.dmlAlloc = nullptr;
        }
        t.res.Reset();
        t.tensorBytes = 0;
        t.alignedBytes = 0;
    }

    void releaseResources() {
        prediction.reset();
        releaseHighPrediction();
        if (rt.ort) {
            for (auto& binding : prefixBindings) {
                if (binding) rt.ort->ReleaseIoBinding(binding);
                binding = nullptr;
            }
            for (auto& b : bbSegBind) { if (b) { rt.ort->ReleaseIoBinding(b); b = nullptr; } }
            for (auto& b : stemBindings) { if (b) { rt.ort->ReleaseIoBinding(b); b=nullptr; } }
            if (reverseStemTail) { rt.ort->ReleaseIoBinding(reverseStemTail); reverseStemTail=nullptr; }
            for (auto& b : medSegBind) { if (b) { rt.ort->ReleaseIoBinding(b); b = nullptr; } }
            medSegBind.clear();
            if (fb0Binding) { rt.ort->ReleaseIoBinding(fb0Binding); fb0Binding = nullptr; }
            if (fb1Binding) { rt.ort->ReleaseIoBinding(fb1Binding); fb1Binding = nullptr; }
            if (medS1Binding) { rt.ort->ReleaseIoBinding(medS1Binding); medS1Binding = nullptr; }
            if (medS2Binding) { rt.ort->ReleaseIoBinding(medS2Binding); medS2Binding = nullptr; }
            if (runOpts) { rt.ort->ReleaseRunOptions(runOpts); runOpts = nullptr; }
        }

        freeTensor(tImgsPad);
        freeTensor(stemInput);
        for (auto& scratch : depthwiseScratch) {
            freeTensor(scratch.expanded);
            freeTensor(scratch.activated);
            freeTensor(scratch.residual);
            freeTensor(scratch.motion);
        }
        for (auto& filter : depthwiseFilters) filter.res.Reset();
        for (auto& t : stemFeatures) freeTensor(t);
        freeTensor(tB4Mot); freeTensor(tB4App); freeTensor(tB5Mot); freeTensor(tB5App);
        freeTensor(tTimestep); freeTensor(tB0Out); freeTensor(tB1Extra);
        freeTensor(tFlow); freeTensor(tMask);
        for (auto& tensor : normalized) freeTensor(tensor);
        matrixPass = {};
        scales = {};
        matrixRecorder.Reset();
        normSig.Reset();
        normPso.Reset();
        freeTensor(tMedImg1x); freeTensor(tMedImg2x); freeTensor(tMedImg4x);
        freeTensor(tMedAttn1Ps); freeTensor(tMedAttn2Ps);
        freeTensor(tMedStage1); freeTensor(tMedMidWarp); freeTensor(tMedStage2);
        for (auto& t : tMedA1X) freeTensor(t);
        for (auto& t : tMedA2X) freeTensor(t);
        freeTensor(tMedA1Qkv); freeTensor(tMedA1Attn); freeTensor(tMedA1Mlp);
        freeTensor(tMedA2Qkv); freeTensor(tMedA2Attn); freeTensor(tMedA2Mlp);
        for (auto& s : medA1Rpb) s.res.Reset();
        for (auto& s : medA2Rpb) s.res.Reset();
        for (auto& t : tB4Xn1) freeTensor(t);
        freeTensor(tB4Qkv); freeTensor(tB4AppWin); freeTensor(tB4MotDiff);
        for (auto& t : tB4MotAcc) freeTensor(t);
        for (auto& t : tB5Xn1) freeTensor(t);
        freeTensor(tB5Qkv); freeTensor(tB5AppWin); freeTensor(tB5MotDiff);
        for (auto& t : tB5MotAcc) freeTensor(t);

        for (auto& s : b4MaskBuf) s.res.Reset();
        for (auto& s : b5MaskBuf) s.res.Reset();
        for (auto& s : b4CorBuf) s.res.Reset();
        for (auto& s : b5CorBuf) s.res.Reset();

        if (rt.ort) {
            for (auto& session : prefixSessions) {
                if (session) rt.ort->ReleaseSession(session);
                session = nullptr;
            }
            for (auto& s : bbSegSess) { if (s) { rt.ort->ReleaseSession(s); s = nullptr; } }
            if (stemSession) { rt.ort->ReleaseSession(stemSession); stemSession=nullptr; }
            for (auto& s : medSegSess) { if (s) { rt.ort->ReleaseSession(s); s = nullptr; } }
            medSegSess.clear();
            if (fb0Session) { rt.ort->ReleaseSession(fb0Session); fb0Session = nullptr; }
            if (fb1Session) { rt.ort->ReleaseSession(fb1Session); fb1Session = nullptr; }
            if (medS1Session) { rt.ort->ReleaseSession(medS1Session); medS1Session = nullptr; }
            if (medS2Session) { rt.ort->ReleaseSession(medS2Session); medS2Session = nullptr; }
            if (dmlMemInfo) { rt.ort->ReleaseMemoryInfo(dmlMemInfo); dmlMemInfo = nullptr; }
        }

        if (tUploadBuf && tUploadMapped) { tUploadBuf->Unmap(0, nullptr); tUploadMapped = nullptr; }
        tUploadBuf.Reset();
        staticUpload.Reset();
        miniList.Reset();
        for (auto& a : miniAllocs) a.Reset();
        mergeSlots.clear();
        descHeap.Reset();
        prePso.Reset(); preRootSig.Reset();
        cachedPrePso.Reset(); cachedPreRootSig.Reset();
        attnPso.Reset(); attnRootSig.Reset();
        medGeluPso.Reset(); medGeluRootSig.Reset();
        depthwisePso.Reset(); depthwiseRootSig.Reset();
        packPso.Reset(); packRootSig.Reset();
        for (auto& field : packedFields) field.Reset();
        midWarpPso.Reset(); midWarpRootSig.Reset();
        mergePso.Reset(); mergeRootSig.Reset();
        cutPso.Reset(); cutRootSig.Reset();
        for (auto& tex : inputs) tex.Reset();
        for (auto& source : captureSources) source.Reset();
        cutResults.Reset();
        fence.Reset();
        if (fenceEvent) { CloseHandle(fenceEvent); fenceEvent = nullptr; }
        dmlDevice.Reset();
        queue.Reset();
        device.Reset();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE slotCpu(uint32_t slot, uint32_t offset = 0) const {
        return {descHeap->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(slot * kDescsPerSlot + offset) * descStride};
    }

    D3D12_GPU_DESCRIPTOR_HANDLE slotGpu(uint32_t slot, uint32_t offset = 0) const {
        return {descHeap->GetGPUDescriptorHandleForHeapStart().ptr + UINT64(slot * kDescsPerSlot + offset) * descStride};
    }

    void stageTexSrv(ID3D12Resource* tex, uint32_t slot, uint32_t offset, DXGI_FORMAT viewFormat = DXGI_FORMAT_UNKNOWN) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = viewFormat == DXGI_FORMAT_UNKNOWN ? format : viewFormat;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        stager.stageSrv(tex, &srv, descHeap.Get(), slot * kDescsPerSlot + offset);
    }

    void stageRawBufSrv(ID3D12Resource* res, uint64_t alignedBytes, uint32_t slot, uint32_t offset) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_TYPELESS;
        srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Buffer.FirstElement = 0;
        srv.Buffer.NumElements = UINT(alignedBytes / 4u);
        srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
        stager.stageSrv(res, &srv, descHeap.Get(), slot * kDescsPerSlot + offset);
    }

    void createRawBufUav(ID3D12Resource* res, uint64_t alignedBytes, uint32_t slot, uint32_t offset) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = DXGI_FORMAT_R32_TYPELESS;
        uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        uav.Buffer.FirstElement = 0;
        uav.Buffer.NumElements = UINT(alignedBytes / 4u);
        uav.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
        device->CreateUnorderedAccessView(res, nullptr, &uav, slotCpu(slot, offset));
    }

    bool allocFp16Tensor(DmlTensorBuf& out, const std::vector<int64_t>& shape) {
        uint64_t elems = 1;
        for (int64_t d : shape) elems *= uint64_t(d);
        out.tensorBytes = elems * 2u;
        out.alignedBytes = alignUp(std::max<uint64_t>(out.tensorBytes, 4u), 256u);

        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = out.alignedBytes;
        rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
        rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

        if (!checkHr(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&out.res)), "CreateCommittedResource(DML tensor)"))
            return false;
        if (!checkOrt(rt.dml->CreateGPUAllocationFromD3DResource(out.res.Get(), &out.dmlAlloc), "CreateGPUAllocationFromD3DResource"))
            return false;
        return checkOrt(rt.ort->CreateTensorWithDataAsOrtValue(
            dmlMemInfo, out.dmlAlloc, size_t(out.tensorBytes), shape.data(), shape.size(),
            ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16, &out.val), "CreateTensorWithDataAsOrtValue");
    }

    bool createSessionFromBytes(const char* tag, const std::vector<uint8_t>& bytes, OrtSession*& outSession, bool enableGraphCapture = false,
                                ID3D12CommandQueue* executionQueue = nullptr) {
        auto tryCreate = [&](bool noFusion) -> bool {
            OrtSessionOptions* opts = nullptr;
            if (!checkOrt(rt.ort->CreateSessionOptions(&opts), "CreateSessionOptions")) return false;
            auto cleanup = [&]() { if (opts) rt.ort->ReleaseSessionOptions(opts); };
            if (!checkOrt(rt.ort->DisableMemPattern(opts), "DisableMemPattern") ||
                !checkOrt(rt.ort->SetSessionExecutionMode(opts, ORT_SEQUENTIAL), "SetSessionExecutionMode") ||
                !checkOrt(rt.ort->SetSessionGraphOptimizationLevel(opts, ORT_ENABLE_ALL), "SetSessionGraphOptimizationLevel")) {
                cleanup(); return false;
            }
            if (executionQueue && !checkOrt(rt.ort->AddSessionConfigEntry(opts, "session.disable_cpu_ep_fallback", "1"),
                                            "require DirectML for queued session")) {
                cleanup(); return false;
            }
            if (singleThreadOrtSessions &&
                (!checkOrt(rt.ort->SetIntraOpNumThreads(opts, 1), "SetIntraOpNumThreads") ||
                 !checkOrt(rt.ort->SetInterOpNumThreads(opts, 1), "SetInterOpNumThreads"))) {
                cleanup(); return false;
            }
            if (enableGraphCapture) {
                if (OrtStatus* st = rt.ort->AddSessionConfigEntry(opts, "ep.dml.enable_graph_capture", "1"))
                    rt.ort->ReleaseStatus(st);
            }
            if (noFusion) {
                if (OrtStatus* st = rt.ort->AddSessionConfigEntry(opts, "ep.dml.disable_graph_fusion", "1"))
                    rt.ort->ReleaseStatus(st);
            }
            if (!checkOrt(rt.dml->SessionOptionsAppendExecutionProvider_DML1(opts, dmlDevice.Get(), executionQueue ? executionQueue : queue.Get()),
                          "SessionOptionsAppendExecutionProvider_DML1")) {
                cleanup(); return false;
            }
            const std::string op = std::format("CreateSessionFromArray({})", tag);
            const bool ok = checkOrt(rt.ort->CreateSessionFromArray(rt.env, bytes.data(), bytes.size(), opts, &outSession), op.c_str());
            cleanup();
            return ok;
        };
        if (tryCreate(false)) return true;
        log::warn("amd-vfg", std::format("retrying session {} without DML graph fusion", tag));
        return tryCreate(true);
    }

    bool createPipelineFromDxil(const char* dxilName, uint32_t numConsts, uint32_t numSrvs, uint32_t numUavs,
                                bool linearSampler, ComPtr<ID3D12RootSignature>& outSig, ComPtr<ID3D12PipelineState>& outPso,
                                bool matrixInstructions = false) {
        std::vector<uint8_t> cs;
        if (!loadShaderBytes(dxilName, cs)) return false;

        D3D12_DESCRIPTOR_RANGE1 ranges[3]{};
        UINT numRanges = 0;
        if (numSrvs > 0u) {
            ranges[numRanges].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            ranges[numRanges].NumDescriptors = numSrvs;
            ranges[numRanges].BaseShaderRegister = 0;
            ranges[numRanges].OffsetInDescriptorsFromTableStart = 0;
            ranges[numRanges].Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
            ++numRanges;
        }
        if (numUavs > 0u) {
            ranges[numRanges].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
            ranges[numRanges].NumDescriptors = numUavs;
            ranges[numRanges].BaseShaderRegister = 0;
            ranges[numRanges].OffsetInDescriptorsFromTableStart = numSrvs;
            ranges[numRanges].Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
            ++numRanges;
        }

        if (matrixInstructions) {
            auto& range = ranges[numRanges++];
            range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
            range.NumDescriptors = 1;
            range.RegisterSpace = 0x7fff0adeu;
            range.OffsetInDescriptorsFromTableStart = numSrvs + numUavs;
            range.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
        }
        D3D12_ROOT_PARAMETER1 params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {0, 0, numConsts};
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {numRanges, ranges};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_STATIC_SAMPLER_DESC samp{};
        samp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samp.ShaderRegister = 0;
        samp.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_VERSIONED_ROOT_SIGNATURE_DESC rs{};
        rs.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        rs.Desc_1_1.NumParameters = 2;
        rs.Desc_1_1.pParameters = params;
        rs.Desc_1_1.NumStaticSamplers = linearSampler ? 1u : 0u;
        rs.Desc_1_1.pStaticSamplers = linearSampler ? &samp : nullptr;

        ComPtr<ID3DBlob> blob, err;
        if (!checkHr(D3D12SerializeVersionedRootSignature(&rs, &blob, &err), "D3D12SerializeVersionedRootSignature") ||
            !checkHr(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&outSig)), "CreateRootSignature"))
            return false;

        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = outSig.Get();
        pd.CS = {cs.data(), cs.size()};
        return checkHr(device->CreateComputePipelineState(&pd, IID_PPV_ARGS(&outPso)), dxilName);
    }

    bool uploadStaticBuffer(const void* data, uint64_t byteSize, StaticGpuBuf& out,
                            D3D12_RESOURCE_STATES finalState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) {
        out.alignedBytes = alignUp(std::max<uint64_t>(byteSize, 4u), 256u);
        D3D12_HEAP_PROPERTIES defHp{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = out.alignedBytes; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
        rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (finalState == D3D12_RESOURCE_STATE_UNORDERED_ACCESS)
            rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        if (!checkHr(device->CreateCommittedResource(&defHp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&out.res)), "CreateCommittedResource(static)"))
            return false;

        staticUpload = makeUploadBuffer(device.Get(), out.alignedBytes);
        if (!staticUpload) return false;
        void* mapped = nullptr;
        if (!checkHr(staticUpload->Map(0, nullptr, &mapped), "Map(static staging)")) return false;
        std::memcpy(mapped, data, size_t(byteSize));
        staticUpload->Unmap(0, nullptr);

        if (!waitForGpuFence(miniFences[0], "Static upload allocator")) return false;
        if (!checkHr(miniAllocs[0]->Reset(), "Reset alloc(static)") ||
            !checkHr(miniList->Reset(miniAllocs[0].Get(), nullptr), "Reset cmdList(static)"))
            return false;
        miniList->CopyBufferRegion(out.res.Get(), 0, staticUpload.Get(), 0, byteSize);
        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, out.res.Get(), D3D12_RESOURCE_STATE_COPY_DEST, finalState);
        miniList->ResourceBarrier(1, &b);
        if (!submitMiniSlot(0) || !waitForGpuFence(miniFences[0], "Static upload")) return false;
        staticUpload.Reset();
        return true;
    }

    bool acquireMiniSlot(uint32_t& outSlot) {
        const uint32_t slot = miniCursor;
        miniCursor = (miniCursor + 1u) % kCmdRingSlots;
        // 96 slots handles >4 full 8X pairs in flight; in steady state GetCompletedValue() >= miniFences[slot] already.
        if (!waitForGpuFence(miniFences[slot], "AMD VFG command allocator")) return false;
        if (!checkHr(miniAllocs[slot]->Reset(), "Reset miniAlloc") ||
            !checkHr(miniList->Reset(miniAllocs[slot].Get(), nullptr), "Reset miniList"))
            return false;
        outSlot = slot;
        return true;
    }

    bool submitMiniSlot(uint32_t slot) {
        if (!checkHr(miniList->Close(), "Close miniList")) return false;
        ID3D12CommandList* lists[] = {miniList.Get()};
        hasGpuWork = true;
        queue->ExecuteCommandLists(1, lists);
        return signalFence(miniFences[slot], "Signal AMD VFG command fence");
    }

    bool uploadTimestepToGpu(float timestep) {
        const uint16_t h = floatToHalf(timestep);
        if (timestepUploaded && h == lastTimestepHalf) return true;
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;

        const uint64_t srcOff = uint64_t(slot) * 256u;
        const uint32_t packed = uint32_t(h);
        std::memcpy(tUploadMapped + srcOff, &packed, sizeof(packed));

        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, tTimestep.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
        miniList->ResourceBarrier(1, &b);
        miniList->CopyBufferRegion(tTimestep.res.Get(), 0, tUploadBuf.Get(), srcOff, 4u);
        transitionBarrier(b, tTimestep.res.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        miniList->ResourceBarrier(1, &b);
        if (!submitMiniSlot(slot)) return false;
        timestepUploaded = true;
        lastTimestepHalf = h;
        return true;
    }

    // The convolutional stem is independent for A and B. Retain the new
    // endpoint until its parity slot is replaced by capture().
    bool computeStem(unsigned slotIndex, unsigned batchIndex) {
        if (stemValid[slotIndex]) return true;
        if (nativeEndpointStem) {
            if (!runMediumGraph(endpointPasses[slotIndex][batchIndex])) return false;
            stemValid[slotIndex] = true;
            return true;
        }
        uint32_t cmdSlot;
        if (!acquireMiniSlot(cmdSlot)) return false;
        D3D12_RESOURCE_BARRIER barriers[2]{};
        transitionBarrier(barriers[0],tImgsPad.res.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
        transitionBarrier(barriers[1],stemInput.res.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_DEST);
        miniList->ResourceBarrier(2,barriers);
        miniList->CopyBufferRegion(stemInput.res.Get(),0,tImgsPad.res.Get(),
            uint64_t(batchIndex)*stemInput.tensorBytes,stemInput.tensorBytes);
        for (auto& b : barriers) std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        miniList->ResourceBarrier(2,barriers);
        if (!submitMiniSlot(cmdSlot) ||
            !checkOrt(rt.ort->RunWithBinding(stemSession,runOpts,stemBindings[slotIndex]),"RunWithBinding(stem)")) return false;
        stemValid[slotIndex]=true;
        return true;
    }

    bool dispatchWindowCrossAttn(bool isStage5, uint32_t blockIdx) {
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;

        const DmlTensorBuf& qkvBuf = isStage5 ? tB5Qkv : tB4Qkv;
        const DmlTensorBuf& appBuf = isStage5 ? tB5AppWin : tB4AppWin;
        const DmlTensorBuf& motBuf = isStage5 ? tB5MotDiff : tB4MotDiff;
        const uint32_t nW       = isStage5 ? b5NW : b4NW;
        const uint32_t C        = isStage5 ? 512u : 256u;
        const uint32_t numHeads = isStage5 ? 16u  : 8u;
        const uint32_t md       = isStage5 ? 128u : 64u;
        const uint32_t descSlot = (isStage5 ? kAttn5SlotBase : kAttn4SlotBase) + blockIdx;

        D3D12_RESOURCE_BARRIER preB{};
        transitionBarrier(preB, qkvBuf.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->ResourceBarrier(1, &preB);

        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature(attnRootSig.Get());
        miniList->SetPipelineState(attnPso.Get());
        const uint32_t scale = isStage5 ? 16u : 8u;
        const uint32_t consts[] = {nW, C, numHeads, md, geo.padH / scale, geo.padW / scale,
                                   (blockIdx % 2u) * 3u};
        miniList->SetComputeRoot32BitConstants(0, imageOrder ? 7u : 4u, consts, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(descSlot));
        miniList->Dispatch(numHeads, nW, 2u);

        D3D12_RESOURCE_BARRIER postB[3]{};
        transitionBarrier(postB[0], qkvBuf.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[1].UAV.pResource = appBuf.res.Get();
        postB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[2].UAV.pResource = motBuf.res.Get();
        miniList->ResourceBarrier(3, postB);
        return submitMiniSlot(slot);
    }

    bool createHighPredictionSession(const std::vector<uint8_t>& coarseGraph) {
        auto& state = nextHighCoarse;
        D3D12_COMMAND_QUEUE_DESC desc{};
        desc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
        if (!checkHr(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&state.queue)), "create high coarse queue") ||
            !checkHr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&state.fence)), "create high coarse fence") ||
            !createSessionFromBytes("next_flow_b0", coarseGraph, state.session, false, state.queue.Get()) ||
            !checkOrt(rt.ort->CreateRunOptions(&state.options), "create high coarse run options") ||
            !checkOrt(rt.ort->AddRunConfigEntry(state.options, "disable_synchronize_execution_providers", "1"),
                      "configure high coarse queue submission")) return false;
        return true;
    }

    bool bindHighPredictionPhases() {
        auto& next = nextHighCoarse;
        if (!allocFp16Tensor(next.field, {1, 12, geo.padH / 4, geo.padW / 4})) return false;
        // A future phase must keep its timestep even as the current fine head reads tTimestep.
        const std::array<int64_t, 4> scalarShape{1, 1, 1, 1};
        for (unsigned sub = 2; sub < maxMultiplier; ++sub) {
            const std::array<uint16_t, 2> data{floatToHalf(float(sub) / float(maxMultiplier)), 0};
            StaticGpuBuf uploaded;
            const bool complete = uploadStaticBuffer(data.data(), sizeof(data), uploaded, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            auto& scalar = next.times[sub];
            // Even a failed wait may leave a submitted copy using its destination.
            scalar.res = std::move(uploaded.res);
            if (!complete) return false;
            scalar.alignedBytes = uploaded.alignedBytes;
            scalar.tensorBytes = sizeof(uint16_t);
            auto& bind = next.bindings[sub];
            if (!checkOrt(rt.dml->CreateGPUAllocationFromD3DResource(scalar.res.Get(), &scalar.dmlAlloc), "wrap next high timestep") ||
                !checkOrt(rt.ort->CreateTensorWithDataAsOrtValue(dmlMemInfo, scalar.dmlAlloc, size_t(scalar.tensorBytes),
                          scalarShape.data(), scalarShape.size(), ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16, &scalar.val), "create next high timestep") ||
                !checkOrt(rt.ort->CreateIoBinding(next.session, &bind), "create next high coarse binding") ||
                !checkOrt(rt.ort->BindInput(bind, "imgs_pad", tImgsPad.val), "bind next high images") ||
                !checkOrt(rt.ort->BindInput(bind, "b5_app_ps", tB5App.val), "bind next high appearance") ||
                !checkOrt(rt.ort->BindInput(bind, "b5_mot_ps", tB5Mot.val), "bind next high motion") ||
                !checkOrt(rt.ort->BindInput(bind, "timestep", scalar.val), "bind next high timestep") ||
                !checkOrt(rt.ort->BindOutput(bind, "b0_out", next.field.val), "bind next high coarse field")) return false;
        }
        return true;
    }

    bool predictHighCoarse(unsigned parity, unsigned subframe, unsigned multiplier) {
        if (!nextHighCoarse.session || multiplier != maxMultiplier || subframe + 1 >= multiplier) return true;
        auto& p = nextHighCoarse;
        // The mid-warp fence covers B5 inputs and the primary queue's last copy from field.
        if (!checkHr(p.queue->Wait(fence.Get(), fenceVal), "wait for high coarse inputs")) return false;
        p.parity = parity;
        p.subframe = subframe + 1;
        p.multiplier = multiplier;
        ++p.value;
        p.needsSignal = true;
        if (!checkOrt(rt.ort->RunWithBinding(p.session, p.options, p.bindings[p.subframe]),
                      "evaluate next high coarse field") ||
            !checkHr(p.queue->Signal(p.fence.Get(), p.value), "signal high coarse output")) return false;
        p.needsSignal = false;
        return true;
    }

    void releaseHighPrediction() {
        auto& next = nextHighCoarse;
        if (rt.ort) {
            for (auto*& bind : next.bindings) {
                if (bind) rt.ort->ReleaseIoBinding(std::exchange(bind, nullptr));
            }
            if (next.options) rt.ort->ReleaseRunOptions(std::exchange(next.options, nullptr));
            if (next.session) rt.ort->ReleaseSession(std::exchange(next.session, nullptr));
        }
        for (auto& scalar : next.times) freeTensor(scalar);
        freeTensor(next.field);
        next.queue.Reset();
        next.fence.Reset();
    }

    bool joinCoarsePrediction() {
        if (!nextHighCoarse.subframe) return true;
        auto& p = nextHighCoarse;
        // A failed signal after ExecuteCommandLists may leave live work. Retry
        // it during drain before allowing the auxiliary resources to be freed.
        if (p.needsSignal) {
            if (!checkHr(p.queue->Signal(p.fence.Get(), p.value), "signal coarse prediction")) return false;
            p.needsSignal = false;
        }
        if (!checkHr(queue->Wait(p.fence.Get(), p.value), "join coarse prediction")) return false;
        p.subframe = 0;
        return true;
    }

    void recordPredictedCoarse() {
        D3D12_RESOURCE_BARRIER barriers[2];
        transitionBarrier(barriers[0], nextHighCoarse.field.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        transitionBarrier(barriers[1], tB0Out.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
        miniList->ResourceBarrier(2, barriers);
        miniList->CopyBufferRegion(tB0Out.res.Get(), 0, nextHighCoarse.field.res.Get(), 0, tB0Out.tensorBytes);
        for (auto& b : barriers) std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        miniList->ResourceBarrier(2, barriers);
    }

    bool dispatchFlowMidWarp() {
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;

        D3D12_RESOURCE_BARRIER preB[2]{};
        transitionBarrier(preB[0], tImgsPad.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transitionBarrier(preB[1], tB0Out.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->ResourceBarrier(2, preB);

        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature(midWarpRootSig.Get());
        miniList->SetPipelineState(midWarpPso.Get());
        const uint32_t consts[2] = {geo.padW, geo.padH};
        miniList->SetComputeRoot32BitConstants(0, 2, consts, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(kMidWarpSlot));
        const uint32_t w2 = geo.padW / 2u;
        const uint32_t h2 = geo.padH / 2u;
        miniList->Dispatch(((w2 / 2u) + 15u) / 16u, (h2 + 15u) / 16u, 1u);

        D3D12_RESOURCE_BARRIER postB[3]{};
        transitionBarrier(postB[0], tImgsPad.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        transitionBarrier(postB[1], tB0Out.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[2].UAV.pResource = tB1Extra.res.Get();
        miniList->ResourceBarrier(3, postB);
        return submitMiniSlot(slot);
    }

    void recordMedWindowAttn(bool isA2, uint32_t blockIdx) {
        const DmlTensorBuf& qkvBuf  = isA2 ? tMedA2Qkv  : tMedA1Qkv;
        const DmlTensorBuf& attnBuf = isA2 ? tMedA2Attn : tMedA1Attn;
        const uint32_t H = isA2 ? (geo.padH / 16u) : (geo.padH / 8u);
        const uint32_t W = isA2 ? (geo.padW / 16u) : (geo.padW / 8u);
        const uint32_t C = isA2 ? 256u : 128u;
        const uint32_t numHeads = isA2 ? 8u : 4u;
        const uint32_t shift = (blockIdx & 1u) ? 4u : 0u;
        const uint32_t nWx = (W + shift + 7u) / 8u;
        const uint32_t nWy = (H + shift + 7u) / 8u;
        const uint32_t descSlot = (isA2 ? kAttn5SlotBase : kAttn4SlotBase) + blockIdx;

        D3D12_RESOURCE_BARRIER preB{};
        transitionBarrier(preB, qkvBuf.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->ResourceBarrier(1, &preB);

        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature(attnRootSig.Get());
        miniList->SetPipelineState(attnPso.Get());
        const uint32_t consts[6] = {H, W, C, numHeads, shift, nWx};
        miniList->SetComputeRoot32BitConstants(0, 6, consts, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(descSlot));
        miniList->Dispatch(numHeads, nWx, nWy);

        D3D12_RESOURCE_BARRIER postB[2]{};
        transitionBarrier(postB[0], qkvBuf.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[1].UAV.pResource = attnBuf.res.Get();
        miniList->ResourceBarrier(2, postB);
    }
    // The legacy AMD shader-intrinsic space has no D3D12 feature-level bit.
    // Verify one 16x16 product before using the matrix PSO. Nothing is read
    // back while processing video. Keep probe resources alive on fence failure.
    bool enableMatrixAttention() {
        const bool medium = quality == 1;
        const auto constants = medium ? 6u : 7u;
        const char* shader = medium ? "VfgAmdMedMatrixAttention.dxil" : "VfgAmdHighMatrixAttention.dxil";
        const bool cachedValues = medium && mediumFusionPreset &&
            createPipelineFromDxil("VfgAmdMedLdsAttention.dxil", constants, 2, 1, false, matrixProbeSig, matrixProbePso, true);
        if (!cachedValues && !createPipelineFromDxil(shader, constants, medium ? 2u : 3u, medium ? 1u : 2u, false, matrixProbeSig, matrixProbePso, true)) {
            log::warn("amd-vfg", "Matrix attention shader unavailable; retrying standard pipeline");
            return false;
        }
        if (cachedValues) log::info("amd-vfg", "Medium attention uses shared transposed V fragments");
        for (unsigned block = 0; block < 8; ++block)
            createRawBufUav(nullptr, 4, kAttn4SlotBase + block, medium ? 3u : 5u);
        constexpr size_t bytes = 16 * 16 * sizeof(float);
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        auto* output = medium ? tMedA1Attn.res.Get() : tB4AppWin.res.Get();
        auto* query = medium ? tMedA1Qkv.res.Get() : tB4Qkv.res.Get();
        auto desc = output->GetDesc();
        desc.Width = bytes;
        desc.Flags = D3D12_RESOURCE_FLAG_NONE;
        if (!checkHr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                     nullptr, IID_PPV_ARGS(&matrixProbeReadback)), "matrix probe buffer"))
            return false;

        uint32_t slot;
        if (!acquireMiniSlot(slot)) return false;
        D3D12_RESOURCE_BARRIER queryState{}, copyState{};
        transitionBarrier(queryState, query, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                          D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->ResourceBarrier(1, &queryState);
        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature(matrixProbeSig.Get());
        miniList->SetPipelineState(matrixProbePso.Get());
        const uint32_t probeShape[7]{};
        miniList->SetComputeRoot32BitConstants(0, constants, probeShape, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(kAttn4SlotBase));
        miniList->Dispatch(1, 1, 1);
        transitionBarrier(copyState, output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        miniList->ResourceBarrier(1, &copyState);
        miniList->CopyBufferRegion(matrixProbeReadback.Get(), 0, output, 0, bytes);
        std::swap(copyState.Transition.StateBefore, copyState.Transition.StateAfter);
        std::swap(queryState.Transition.StateBefore, queryState.Transition.StateAfter);
        D3D12_RESOURCE_BARRIER restore[] = {copyState, queryState};
        miniList->ResourceBarrier(2, restore);
        if (!submitMiniSlot(slot) || !waitForGpuFence(miniFences[slot], "verify matrix attention")) return false;

        void* mapped = nullptr;
        D3D12_RANGE read{0, bytes};
        if (!checkHr(matrixProbeReadback->Map(0, &read, &mapped), "map matrix verification")) return false;
        const auto* product = static_cast<const float*>(mapped);
        bool valid = true;
        for (unsigned i = 0; i < 256; ++i)
            valid &= product[i] == float((i / 16 + 1) * (i + 1));
        D3D12_RANGE written{};
        matrixProbeReadback->Unmap(0, &written);
        matrixProbeReadback.Reset();
        if (valid) {
            attnRootSig = std::move(matrixProbeSig);
            attnPso = std::move(matrixProbePso);
            mediumMatrixAttention = medium;
            log::info("amd-vfg", "RDNA4 matrix attention enabled (256/256 FP32 probe results exact)");
        } else {
            matrixProbePso.Reset();
            matrixProbeSig.Reset();
            log::warn("amd-vfg", "Matrix product or fragment layout differed; retrying standard pipeline");
        }
        return valid;
    }

    bool dispatchMedWindowAttn(bool isA2, uint32_t blockIdx) {
        uint32_t slot;
        if (!acquireMiniSlot(slot)) return false;
        recordMedWindowAttn(isA2, blockIdx);
        return submitMiniSlot(slot);
    }

    bool dispatchDepthwise(unsigned block) {
        const unsigned stage = block / 4;
        const uint32_t scale = stage == 0 ? 8u : 16u;
        const uint32_t shape[] = {geo.padW / scale, geo.padH / scale, stage == 0 ? 1024u : 2048u};
        const auto& scratch = depthwiseScratch[stage];
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;

        D3D12_RESOURCE_BARRIER before{};
        transitionBarrier(before, scratch.expanded.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                          D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->ResourceBarrier(1, &before);
        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature(depthwiseRootSig.Get());
        miniList->SetPipelineState(depthwisePso.Get());
        miniList->SetComputeRoot32BitConstants(0, 3, shape, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(kDepthwiseSlotBase + block));
        miniList->Dispatch(shape[2] / 512u, (shape[0] + 1u) / 2u, 2u * shape[1]);
        D3D12_RESOURCE_BARRIER after[2]{};
        transitionBarrier(after[0], scratch.expanded.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                          D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        after[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        after[1].UAV.pResource = scratch.activated.res.Get();
        miniList->ResourceBarrier(2, after);
        return submitMiniSlot(slot);
    }

    bool matrixBuffer(uint64_t bytes, ComPtr<ID3D12Resource>& res) {
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = alignUp(bytes, 256);
        rd.Height = 1;
        rd.MipLevels = 1;
        rd.DepthOrArraySize = 1;
        rd.SampleDesc.Count = 1;
        rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return checkHr(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                       D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                       IID_PPV_ARGS(&res)),
                       "native matrix buffer");
    }
    bool prepareBindingTable(MatrixPass& p) {
        auto& initializer = p.initializer;
        IDMLCompiledOperator* compiled[] = {p.op.Get()};
        if (!checkHr(dmlDevice->CreateOperatorInitializer(1, compiled, IID_PPV_ARGS(&initializer)),
                     "matrix initializer"))
            return false;
        const auto prep = initializer->GetBindingProperties(), exec = p.op->GetBindingProperties();
        const auto count = std::max(1u, std::max(prep.RequiredDescriptorCount, exec.RequiredDescriptorCount));
        D3D12_DESCRIPTOR_HEAP_DESC dh{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, count,
                                      D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        if (!checkHr(device->CreateDescriptorHeap(&dh, IID_PPV_ARGS(&p.heap)), "native descriptors"))
            return false;
        DML_BINDING_TABLE_DESC table{initializer.Get(), p.heap->GetCPUDescriptorHandleForHeapStart(),
                                     p.heap->GetGPUDescriptorHandleForHeapStart(), count};
        if (!checkHr(dmlDevice->CreateBindingTable(&table, IID_PPV_ARGS(&p.table)), "matrix binding table"))
            return false;
        const auto temporary = std::max(prep.TemporaryResourceSize, exec.TemporaryResourceSize);
        if ((temporary && !matrixBuffer(temporary, p.scratch)) ||
            (exec.PersistentResourceSize && !matrixBuffer(exec.PersistentResourceSize, p.persistent)))
            return false;
        DML_BUFFER_BINDING sb{p.scratch.Get(), 0, temporary}, pb{p.persistent.Get(), 0, exec.PersistentResourceSize};
        DML_BINDING_DESC scratch{DML_BINDING_TYPE_BUFFER, &sb}, persist{DML_BINDING_TYPE_BUFFER, &pb};
        if (prep.TemporaryResourceSize)
            p.table->BindTemporaryResource(&scratch);
        if (exec.PersistentResourceSize)
            p.table->BindOutputs(1, &persist);
        uint32_t slot;
        if (!acquireMiniSlot(slot))
            return false;
        ID3D12DescriptorHeap* heaps[] = {p.heap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        matrixRecorder->RecordDispatch(miniList.Get(), initializer.Get(), p.table.Get());
        if (!submitMiniSlot(slot) || !waitForGpuFence(miniFences[slot], "initialize native matrix"))
            return false;
        table.Dispatchable = p.op.Get();
        if (!checkHr(p.table->Reset(&table), "reset matrix binding table"))
            return false;
        if (exec.TemporaryResourceSize)
            p.table->BindTemporaryResource(&scratch);
        if (exec.PersistentResourceSize)
            p.table->BindPersistentResource(&persist);
        initializer.Reset();
        return true;
    }

    bool initMatrix(MatrixPass& p, unsigned m, unsigned k, unsigned n, const std::vector<uint16_t>& weights,
                    const std::vector<uint16_t>* biases, DmlTensorBuf& input, DmlTensorBuf& output) {
        if (weights.size() != size_t(k) * n || (biases && biases->size() != n))
            return false;
        // The model stores one row per output channel. Arrange constant weights
        // once at initialization so every frame can use a contiguous K x N GEMM.
        std::vector<uint16_t> packedWeights;
        if (nativeMediumGraphs) {
            packedWeights.resize(weights.size());
            for (unsigned inChannel = 0; inChannel < k; ++inChannel) {
                for (unsigned outChannel = 0; outChannel < n; ++outChannel) {
                    packedWeights[size_t(inChannel) * n + outChannel] = weights[size_t(outChannel) * k + inChannel];
                }
            }
        }
        const auto& gpuWeights = nativeMediumGraphs ? packedWeights : weights;
        uint32_t sizes[4][4] = {{1, 1, m, k}, {1, 1, nativeMediumGraphs ? k : n, nativeMediumGraphs ? n : k},
                                {1, 1, m, n}, {1, 1, m, n}};
        uint32_t strides[4] = {0, 0, 0, 1};
        uint64_t bytes[] = {uint64_t(m) * k * 2, uint64_t(n) * k * 2, uint64_t(n) * 2, uint64_t(m) * n * 2};
        DML_BUFFER_TENSOR_DESC buffers[4]{};
        DML_TENSOR_DESC tensors[4]{};
        for (unsigned i = 0; i < 4; ++i) {
            buffers[i] = {DML_TENSOR_DATA_TYPE_FLOAT16,
                          DML_TENSOR_FLAG_NONE,
                          4,
                          sizes[i],
                          i == 2 ? strides : nullptr,
                          bytes[i],
                          0};
            tensors[i] = {DML_TENSOR_TYPE_BUFFER, &buffers[i]};
        }
        DML_GEMM_OPERATOR_DESC mat{tensors,
                                   tensors + 1,
                                   biases ? tensors + 2 : nullptr,
                                   tensors + 3,
                                   DML_MATRIX_TRANSFORM_NONE,
                                   nativeMediumGraphs ? DML_MATRIX_TRANSFORM_NONE : DML_MATRIX_TRANSFORM_TRANSPOSE,
                                   1.0f,
                                   biases ? 1.0f : 0.0f,
                                   nullptr};
        DML_OPERATOR_DESC desc{DML_OPERATOR_GEMM, &mat};
        ComPtr<IDMLOperator> op;

        if (!checkHr(dmlDevice->CreateOperator(&desc, IID_PPV_ARGS(&op)), "native Gemm") ||
            !checkHr(dmlDevice->CompileOperator(op.Get(), DML_EXECUTION_FLAG_ALLOW_HALF_PRECISION_COMPUTATION,
                                                IID_PPV_ARGS(&p.op)),
                     "compile native Gemm"))
            return false;
        if (!uploadStaticBuffer(gpuWeights.data(), gpuWeights.size() * 2, p.weights, D3D12_RESOURCE_STATE_UNORDERED_ACCESS) ||
            (biases && !uploadStaticBuffer(biases->data(), biases->size() * 2, p.bias, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)) ||
            !prepareBindingTable(p))
            return false;
        DML_BUFFER_BINDING resources[] = {{input.res.Get(), 0, bytes[0]},
                                          {p.weights.res.Get(), 0, bytes[1]},
                                          {p.bias.res.Get(), 0, bytes[2]},
                                          {output.res.Get(), 0, bytes[3]}};
        DML_BINDING_DESC bind[] = {
            {DML_BINDING_TYPE_BUFFER, resources},
            {DML_BINDING_TYPE_BUFFER, resources + 1},
            {biases ? DML_BINDING_TYPE_BUFFER : DML_BINDING_TYPE_NONE, biases ? resources + 2 : nullptr},
            {DML_BINDING_TYPE_BUFFER, resources + 3}};
        p.table->BindInputs(3, bind);
        p.table->BindOutputs(1, bind + 3);
        return true;
    }
    void matrixBarrier(ID3D12Resource* r = nullptr) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        b.UAV.pResource = r;
        miniList->ResourceBarrier(1, &b);
    }
    void recordMatrix(MatrixPass& p) {
        ID3D12DescriptorHeap* heaps[] = {p.heap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        matrixRecorder->RecordDispatch(miniList.Get(), p.op.Get(), p.table.Get());
        matrixBarrier();
    }
    void recordNorm(unsigned block, unsigned phase) {
        const unsigned stage = block / 4, c = stage ? 256 : 128, s = stage ? 16 : 8;
        unsigned rows = (geo.padH / s) * (geo.padW / s);
        auto& x = stage ? tMedA2X : tMedA1X;
        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, x[phase].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                          D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->ResourceBarrier(1, &b);
        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature(normSig.Get());
        miniList->SetPipelineState(normPso.Get());
        unsigned params[] = {c, rows};
        miniList->SetComputeRoot32BitConstants(0, 2, params, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(kMediumNormSlotBase + block * 2 + phase));
        miniList->Dispatch((rows + 3) / 4, 1, 1);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        miniList->ResourceBarrier(1, &b);
        matrixBarrier();
    }
    static constexpr unsigned kMatrixMlpSlotBase = kMediumNormSlotBase + 16;
    static constexpr unsigned kProjectionSlotBase = kMatrixMlpSlotBase + 8;
    static constexpr unsigned kWarpInputSlot = kProjectionSlotBase + 8;
    static constexpr unsigned kSampledMidSlot = kWarpInputSlot + 1;
    static constexpr unsigned kResidualQkvSlotBase = kSampledMidSlot + 1;
    static constexpr unsigned kShuffleMlpSlotBase = kResidualQkvSlotBase + 6;
    static constexpr unsigned kEntryQkvSlotBase = kShuffleMlpSlotBase + 2;

    static unsigned qkvSlot(unsigned block) {
        const unsigned stage = block / 4, inner = block % 4;
        return inner ? kResidualQkvSlotBase + stage * 3 + inner - 1 : kEntryQkvSlotBase + stage;
    }

    // Store each 16x16 panel in lane order for one vector load per lane.
    static void appendMatrixWeights(std::vector<uint16_t>& packed, const std::vector<uint16_t>& w,
                                    unsigned outputs, unsigned inputs) {
        for (unsigned out = 0; out < outputs; out += 16) {
            for (unsigned in = 0; in < inputs; in += 16) {
                for (unsigned lane = 0; lane < 32; ++lane) {
                    auto first = w.begin() + (out + lane % 16) * inputs + in + (lane / 16) * 8;
                    packed.insert(packed.end(), first, first + 8);
                }
            }
        }
    }

    bool initializeMatrixMlp(const std::unordered_map<std::string, amd_vfg_detail::FgxTensor>& weights) {
        const char* shaders[] = {"VfgAmdMedMatrixMlp128.dxil", "VfgAmdMedMatrixMlp256.dxil"};
        const char* wideShaders[] = {"VfgAmdMedWideMlp128.dxil", "VfgAmdMedWideMlp256.dxil"};
        const bool wide = mediumFusionPreset;
        for (unsigned stage = 0; stage < 2; ++stage) {
            if (wide && createPipelineFromDxil(wideShaders[stage], 1, 2, 1, false, mlpRootSig[stage], mlpPso[stage], true)) {
                log::info("amd-vfg", std::format("Wide matrix MLP enabled for stage {}", stage + 1));
                continue;
            }
            if (!createPipelineFromDxil(shaders[stage], 1, 2, 1, false, mlpRootSig[stage], mlpPso[stage], true)) {
                log::warn("amd-vfg", "Matrix MLP shader unavailable; using DirectML GEMMs");
                return true;
            }
        }
        for (unsigned block = 0; block < 8; ++block) {
            const unsigned stage = block / 4, channels = stage ? 256 : 128, slot = kMatrixMlpSlotBase + block;
            const auto prefix = std::format("attn{}.{}.mlp.", stage + 1, block % 4);
            std::vector<uint16_t> packed;
            packed.reserve(8 * channels * channels + 5 * channels);
            // initializeMediumBlocks already checked the immutable tensor shapes.
            appendMatrixWeights(packed, weights.at(prefix + "fc1.weight").fp16, 4 * channels, channels);
            appendMatrixWeights(packed, weights.at(prefix + "fc2.weight").fp16, channels, 4 * channels);
            for (auto key : {"fc1.bias", "fc2.bias"}) {
                const auto& bias = weights.at(prefix + key).fp16;
                packed.insert(packed.end(), bias.begin(), bias.end());
            }
            auto& params = mlpParameters[block];
            if (!uploadStaticBuffer(packed.data(), packed.size() * sizeof(uint16_t), params)) return false;
            auto& norm = normalized[stage];
            auto& x = stage ? tMedA2X[0] : tMedA1X[0];
            stageRawBufSrv(norm.res.Get(), norm.alignedBytes, slot, 0);
            stageRawBufSrv(params.res.Get(), params.alignedBytes, slot, 1);
            createRawBufUav(x.res.Get(), x.alignedBytes, slot, 2);
            createRawBufUav(nullptr, 4, slot, 3);
        }
        mediumMatrixMlp = true;
        log::info("amd-vfg", "RDNA4 fused matrix MLP enabled for eight blocks");
        return true;
    }

    void initializeShuffleMlp() {
        const bool wide = mediumFusionPreset;
        for (unsigned stage = 0; stage < 2; ++stage) {
            const auto shader = std::format("VfgAmdMed{}ShuffleMlp{}.dxil", wide ? "Wide" : "", stage ? 256 : 128);
            if (!createPipelineFromDxil(shader.c_str(), 2, 3, 2, false, shuffleMlpSig[stage], shuffleMlpPso[stage], true)) {
                log::warn("amd-vfg", "Shuffle MLP shader unavailable; using DirectML transitions");
                return;
            }
            const unsigned slot = kShuffleMlpSlotBase + stage;
            auto& x = stage ? tMedA2X : tMedA1X;
            auto& fields = stage ? tMedAttn2Ps : tMedAttn1Ps;
            auto& weights = mlpParameters[stage * 4 + 3];
            auto& norm = normalized[stage];
            stageRawBufSrv(norm.res.Get(), norm.alignedBytes, slot, 0);
            stageRawBufSrv(weights.res.Get(), weights.alignedBytes, slot, 1);
            stageRawBufSrv(x[1].res.Get(), x[1].alignedBytes, slot, 2);
            createRawBufUav(x[0].res.Get(), x[0].alignedBytes, slot, 3);
            createRawBufUav(fields.res.Get(), fields.alignedBytes, slot, 4);
            createRawBufUav(nullptr, 4, slot, 5);
        }
        shuffleMlp = true;
        log::info("amd-vfg", "MLP writes both pixel-shuffled stage outputs");
    }

    void recordMatrixMlp(unsigned block) {
        const unsigned stage = block / 4, div = stage ? 16 : 8;
        const unsigned tokenWidth = geo.padW / div, rows = tokenWidth * (geo.padH / div);
        const bool shuffle = shuffleMlp && block % 4 == 3;
        D3D12_RESOURCE_BARRIER barriers[2]{};
        transitionBarrier(barriers[0], normalized[stage].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                          D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if (shuffle) {
            auto& x = stage ? tMedA2X : tMedA1X;
            transitionBarrier(barriers[1], x[1].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                              D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        const unsigned count = shuffle ? 2 : 1;
        miniList->ResourceBarrier(count, barriers);
        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature(shuffle ? shuffleMlpSig[stage].Get() : mlpRootSig[stage].Get());
        miniList->SetPipelineState(shuffle ? shuffleMlpPso[stage].Get() : mlpPso[stage].Get());
        const unsigned shape[] = {rows, tokenWidth};
        miniList->SetComputeRoot32BitConstants(0, count, shape, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(shuffle ? kShuffleMlpSlotBase + stage : kMatrixMlpSlotBase + block));
        miniList->Dispatch((rows + 15) / 16, 1, 1);
        for (unsigned i = 0; i < count; ++i) std::swap(barriers[i].Transition.StateBefore, barriers[i].Transition.StateAfter);
        miniList->ResourceBarrier(count, barriers);
        matrixBarrier();
    }
    bool initializeFusedProjection(const std::unordered_map<std::string, amd_vfg_detail::FgxTensor>& weights) {
        const char* shaders[] = {"VfgAmdMedProjectionNorm128.dxil", "VfgAmdMedProjectionNorm256.dxil"};
        for (unsigned stage = 0; stage < 2; ++stage) {
            if (!createPipelineFromDxil(shaders[stage], 1, 3, 2, false, projectionSig[stage], projectionPso[stage], true)) {
                log::warn("amd-vfg", "Fused projection shader unavailable; using DirectML projection");
                return true;
            }
        }
        for (unsigned block = 0; block < 8; ++block) {
            const unsigned stage = block / 4, channels = stage ? 256 : 128, slot = kProjectionSlotBase + block;
            const auto prefix = std::format("attn{}.{}.", stage + 1, block % 4);
            const auto& filter = weights.at(prefix + "attn.proj.weight").fp16;
            const auto& bias = weights.at(prefix + "attn.proj.bias").fp16;
            const auto& gain = weights.at(prefix + "norm2.weight").fp16;
            if (filter.size() != size_t(channels) * channels || bias.size() != channels || gain.size() != channels)
                return false;
            std::vector<uint16_t> packed;
            packed.reserve(filter.size() + bias.size() + gain.size());
            appendMatrixWeights(packed, filter, channels, channels);
            packed.insert(packed.end(), bias.begin(), bias.end());
            packed.insert(packed.end(), gain.begin(), gain.end());
            auto& params = projectionParameters[block];
            if (!uploadStaticBuffer(packed.data(), packed.size() * sizeof(uint16_t), params)) return false;
            auto& attn = stage ? tMedA2Attn : tMedA1Attn;
            auto& x = stage ? tMedA2X : tMedA1X;
            auto& norm = normalized[stage];
            stageRawBufSrv(attn.res.Get(), attn.alignedBytes, slot, 0);
            stageRawBufSrv(params.res.Get(), params.alignedBytes, slot, 1);
            stageRawBufSrv(x[0].res.Get(), x[0].alignedBytes, slot, 2);
            createRawBufUav(x[1].res.Get(), x[1].alignedBytes, slot, 3);
            createRawBufUav(norm.res.Get(), norm.alignedBytes, slot, 4);
            createRawBufUav(nullptr, 4, slot, 5);
        }
        fusedProjection = true;
        log::info("amd-vfg", "RDNA4 fused attention projection, residual and RMSNorm enabled for eight blocks");
        return true;
    }

    void recordFusedProjection(unsigned block) {
        const unsigned stage = block / 4, divisor = stage ? 16 : 8;
        const unsigned rows = (geo.padW / divisor) * (geo.padH / divisor);
        auto& attention = stage ? tMedA2Attn : tMedA1Attn;
        auto& residual = stage ? tMedA2X[0] : tMedA1X[0];
        D3D12_RESOURCE_BARRIER barriers[2]{};
        transitionBarrier(barriers[0], attention.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transitionBarrier(barriers[1], residual.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->ResourceBarrier(2, barriers);
        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature(projectionSig[stage].Get());
        miniList->SetPipelineState(projectionPso[stage].Get());
        miniList->SetComputeRoot32BitConstant(0, rows, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(kProjectionSlotBase + block));
        miniList->Dispatch((rows + 15) / 16, 1, 1);
        for (auto& barrier : barriers) std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        miniList->ResourceBarrier(2, barriers);
        matrixBarrier();
    }
    bool initializeResidualQkv(const std::unordered_map<std::string, amd_vfg_detail::FgxTensor>& weights) {
        for (unsigned stage = 0; stage < 2; ++stage) {
            const unsigned channels = stage ? 256 : 128;
            const auto shader = std::format("VfgAmdMedResidualQkv{}.dxil", channels);
            if (!createPipelineFromDxil(shader.c_str(), 1, 2, 2, false, residualQkvSig[stage], residualQkvPso[stage], true)) {
                log::warn("amd-vfg", "Fused residual QKV unavailable; keeping DirectML QKV");
                return !stageEntryQkv;
            }
            if (stageEntryQkv) {
                const auto entryShader = std::format("VfgAmdMedEntryQkv{}.dxil", channels);
                if (!createPipelineFromDxil(entryShader.c_str(), 1, 2, 1, false, entryQkvSig[stage], entryQkvPso[stage], true))
                    return false;
            }
            auto& x = stage ? tMedA2X : tMedA1X;
            auto& projection = stage ? tMedA2Qkv : tMedA1Qkv;
            for (unsigned inner = stageEntryQkv ? 0u : 1u; inner < 4; ++inner) {
                const unsigned block = stage * 4 + inner, slot = qkvSlot(block);
                const auto prefix = std::format("attn{}.{}.", stage + 1, inner);
                const auto& filter = weights.at(prefix + "attn.qkv.weight").fp16;
                const auto& gain = weights.at(prefix + "norm1.weight").fp16;
                if (filter.size() != size_t(3) * channels * channels || gain.size() != channels) return false;
                std::vector<uint16_t> packed;
                packed.reserve(filter.size() + gain.size());
                appendMatrixWeights(packed, filter, 3 * channels, channels);
                packed.insert(packed.end(), gain.begin(), gain.end());
                auto& params = qkvParameters[block];
                if (!uploadStaticBuffer(packed.data(), packed.size() * sizeof(uint16_t), params)) return false;
                const auto& input = x[inner ? 1 : 0];
                stageRawBufSrv(input.res.Get(), input.alignedBytes, slot, 0);
                stageRawBufSrv(params.res.Get(), params.alignedBytes, slot, 1);
                if (inner) createRawBufUav(x[0].res.Get(), x[0].alignedBytes, slot, 2);
                const unsigned outputSlot = inner ? 3u : 2u;
                createRawBufUav(projection.res.Get(), projection.alignedBytes, slot, outputSlot);
                createRawBufUav(nullptr, 4, slot, outputSlot + 1);
            }
        }
        fusedResidualQkv = true;
        log::info("amd-vfg", "Fused residual, RMSNorm and QKV enabled for six medium blocks");
        if (stageEntryQkv) log::info("amd-vfg", "WMMA stage-entry RMSNorm and QKV enabled for both medium stages");
        return true;
    }

    void recordQkv(unsigned block) {
        const unsigned stage = block / 4, divisor = stage ? 16 : 8;
        const unsigned rows = (geo.padW / divisor) * (geo.padH / divisor);
        const bool entry = block % 4 == 0;
        auto& input = (stage ? tMedA2X : tMedA1X)[entry ? 0 : 1];
        D3D12_RESOURCE_BARRIER barrier{};
        transitionBarrier(barrier, input.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->ResourceBarrier(1, &barrier);
        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature((entry ? entryQkvSig : residualQkvSig)[stage].Get());
        miniList->SetPipelineState((entry ? entryQkvPso : residualQkvPso)[stage].Get());
        miniList->SetComputeRoot32BitConstant(0, rows, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(qkvSlot(block)));
        miniList->Dispatch((rows + 15) / 16, 1, 1);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        miniList->ResourceBarrier(1, &barrier);
        matrixBarrier();
    }

    void recordNativeBlock(unsigned block) {
        auto& passes = matrixPass[block];
        // Attention projection, first residual/RMSNorm, MLP expansion, exact GELU,
        // MLP contraction, second residual/RMSNorm and next block's packed QKV.
        if (fusedProjection) {
            recordFusedProjection(block);
        } else {
            recordMatrix(passes[0]);
            recordNorm(block, 0);
        }
        if (mediumMatrixMlp) {
            recordMatrixMlp(block);
        } else {
            recordMatrix(passes[1]);
            recordMedExactGelu(block >= 4);
            recordMatrix(passes[2]);
        }
        if (block % 4 == 3) {
            if (block == 3 || !shuffleMlp) recordMatrix(medTransitions[block / 4]);
            if (block == 3 && stageEntryQkv) recordQkv(4);
        } else if (fusedResidualQkv) {
            recordQkv(block + 1);
        } else {
            recordNorm(block, 1);
            recordMatrix(passes[3]);
        }
    }
    bool nativeBlock(unsigned block) {
        uint32_t slot;
        if (!acquireMiniSlot(slot)) return false;
        recordNativeBlock(block);
        return submitMiniSlot(slot);
    }

    bool runMediumGraph(MatrixPass& pass) {
        uint32_t slot;
        if (!acquireMiniSlot(slot)) return false;
        recordMatrix(pass);
        return submitMiniSlot(slot);
    }

    bool runNativeBackbone(const std::function<void()>& checkpoint) {
        uint32_t slot;
        if (!acquireMiniSlot(slot)) return false;
        recordMatrix(medStem);
        if (stageEntryQkv) recordQkv(0);
        for (unsigned block = 0; block < 8; ++block) {
            recordMedWindowAttn(block >= 4, block % 4);
            recordNativeBlock(block);
            // Preserve the existing realtime callback boundaries. An offline
            // replay with no callback can record all eight blocks together.
            if ((checkpoint && block % 2 == 1) || block == 7) {
                if (!submitMiniSlot(slot)) return false;
                if (checkpoint) checkpoint();
                if (block < 7 && !acquireMiniSlot(slot)) return false;
            }
        }
        return true;
    }

    bool makeExecutionTable(const MatrixPass& source, MatrixPass& pass) {
        // All instances use the same queue. Only the bindings differ across phases.
        pass.op = source.op;
        pass.scratch = source.scratch;
        pass.persistent = source.persistent;
        const auto props = pass.op->GetBindingProperties();
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
            std::max(1u, props.RequiredDescriptorCount), D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        if (!checkHr(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pass.heap)), "execution descriptors"))
            return false;
        DML_BINDING_TABLE_DESC desc{pass.op.Get(), pass.heap->GetCPUDescriptorHandleForHeapStart(),
            pass.heap->GetGPUDescriptorHandleForHeapStart(), heap.NumDescriptors};
        if (!checkHr(dmlDevice->CreateBindingTable(&desc, IID_PPV_ARGS(&pass.table)), "execution bindings"))
            return false;
        DML_BUFFER_BINDING temporary{pass.scratch.Get(), 0, props.TemporaryResourceSize};
        DML_BUFFER_BINDING persistent{pass.persistent.Get(), 0, props.PersistentResourceSize};
        DML_BINDING_DESC scratch{DML_BINDING_TYPE_BUFFER, &temporary}, saved{DML_BINDING_TYPE_BUFFER, &persistent};
        if (temporary.SizeInBytes) pass.table->BindTemporaryResource(&scratch);
        if (persistent.SizeInBytes) pass.table->BindPersistentResource(&saved);
        return true;
    }

    static void bindGraphBuffers(MatrixPass& pass, const std::vector<DML_BUFFER_BINDING>& sources,
                                 const std::vector<DML_BUFFER_BINDING>& destinations) {
        auto descriptors = [](const std::vector<DML_BUFFER_BINDING>& bindings) {
            std::vector<DML_BINDING_DESC> result;
            result.reserve(bindings.size());
            for (const auto& binding : bindings) result.push_back({DML_BINDING_TYPE_BUFFER, &binding});
            return result;
        };
        const auto src = descriptors(sources), dst = descriptors(destinations);
        pass.table->BindInputs(static_cast<UINT>(src.size()), src.data());
        pass.table->BindOutputs(static_cast<UINT>(dst.size()), dst.data());
    }

    bool initializeMediumGraph(MatrixPass& pass, amd_vfg_detail::MediumGraph kind,
                               const std::unordered_map<std::string, amd_vfg_detail::FgxTensor>& weights,
                               std::initializer_list<const DmlTensorBuf*> activations,
                               std::initializer_list<const DmlTensorBuf*> outputs) {
        using Graph = amd_vfg_detail::MediumGraph;
        const bool externalQkv = stageEntryQkv && (kind == Graph::Stem || kind == Graph::FirstTransition ||
                                                   kind == Graph::FirstTransitionFromResidual);
        auto graph = amd_vfg_detail::compileMediumGraph(dmlDevice.Get(), kind, geo.padH, geo.padW, weights, !externalQkv);
        pass.op = std::move(graph.op);
        if (!prepareBindingTable(pass)) return false;
        std::vector<DML_BUFFER_BINDING> sources, destinations;
        for (const auto* tensor : activations) sources.push_back({tensor->res.Get(), 0, tensor->alignedBytes});
        for (const auto* values : graph.parameters) {
            auto& buffer = medGraphParameters.emplace_back();
            if (!uploadStaticBuffer(values->data(), values->size() * sizeof(uint16_t), buffer,
                                    D3D12_RESOURCE_STATE_UNORDERED_ACCESS)) return false;
            sources.push_back({buffer.res.Get(), 0, buffer.alignedBytes});
        }
        for (const auto* tensor : outputs) destinations.push_back({tensor->res.Get(), 0, tensor->alignedBytes});
        // The last graph output for a stage entry is QKV. Its shader binds that tensor directly.
        if (externalQkv) destinations.pop_back();
        if (kind == Graph::HighEndpointStem) {
            const uint64_t frameBytes = tImgsPad.tensorBytes / 2u;
            // Both parity slots can appear in either half of the pair after a
            // reset. Each table binds the same immutable parameters and scratch.
            for (unsigned slot = 0; slot < 2; ++slot) {
                for (unsigned half = 0; half < 2; ++half) {
                    auto& variant = endpointPasses[slot][half];
                    if (&variant != &pass && !makeExecutionTable(pass, variant)) return false;
                    sources.front() = {tImgsPad.res.Get(), half * frameBytes, frameBytes};
                    destinations.front() = {stemFeatures[slot].res.Get(), 0, stemFeatures[slot].alignedBytes};
                    bindGraphBuffers(variant, sources, destinations);
                }
            }
            return true;
        }
        bindGraphBuffers(pass, sources, destinations);
        if (residentPhases.res && (kind == Graph::CoarseHead || kind == Graph::FineHead)) {
            auto& phasePasses = kind == Graph::CoarseHead ? coarsePhasePasses : finePhasePasses;
            for (size_t phase = 0; phase < phasePasses.size(); ++phase) {
                auto& variant = phasePasses[phase];
                if (!makeExecutionTable(pass, variant)) return false;
                sources[activations.size() - 1] = {residentPhases.res.Get(), phase * 256u, 4};
                bindGraphBuffers(variant, sources, destinations);
            }
            if (kind == Graph::CoarseHead && mediumFusionPreset && flowResolution == 1080 &&
                (maxMultiplier == 3 || maxMultiplier == 4)) {
                // Bindings currently contain the last timestep. Each recorded
                // list substitutes its own resident scalar before it is closed.
                if (prepareCoarsePrediction(pass, sources, activations.size() - 1))
                    log::info("amd-vfg", "Medium 1080p next-phase coarse flow on compute queue");
                else
                    log::warn("amd-vfg", "Coarse prediction unavailable; using the primary DirectML queue");
            }
        }
        return true;
    }

    bool prepareCoarsePrediction(MatrixPass& original, std::vector<DML_BUFFER_BINDING> sources, size_t timestepInput) {
        auto candidate = std::make_unique<CoarsePrediction>();
        D3D12_COMMAND_QUEUE_DESC desc{};
        desc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
        if (!checkHr(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&candidate->queue)), "coarse prediction queue") ||
            !checkHr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&candidate->fence)), "coarse prediction fence") ||
            !matrixBuffer(tMedStage1.alignedBytes, candidate->output)) return false;

        for (unsigned sub = 2; sub < maxMultiplier; ++sub) {
            const auto phase = std::find(headPhases.begin(), headPhases.end(), float(sub) / float(maxMultiplier));
            if (phase == headPhases.end()) return false;
            const size_t index = size_t(phase - headPhases.begin());
            auto& job = candidate->phases[index];
            if (!makeExecutionTable(original, job.pass)) return false;
            sources[timestepInput] = {residentPhases.res.Get(), index * 256u, 4};
            bindGraphBuffers(job.pass, sources, {{candidate->output.Get(), 0, tMedStage1.alignedBytes}});
            if (!checkHr(device->CreateCommandAllocator(desc.Type, IID_PPV_ARGS(&job.allocator)), "coarse prediction allocator") ||
                !checkHr(device->CreateCommandList(0, desc.Type, job.allocator.Get(), nullptr, IID_PPV_ARGS(&job.list)),
                         "coarse prediction list")) return false;
            ID3D12DescriptorHeap* heaps[] = {job.pass.heap.Get()};
            job.list->SetDescriptorHeaps(1, heaps);
            matrixRecorder->RecordDispatch(job.list.Get(), job.pass.op.Get(), job.pass.table.Get());
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            job.list->ResourceBarrier(1, &barrier);
            if (!checkHr(job.list->Close(), "close coarse prediction list")) return false;
        }
        prediction = std::move(candidate);
        return true;
    }

    bool joinMediumPrediction() {
        if (!prediction || !prediction->subframe) return true;
        auto& p = *prediction;
        // A failed signal after ExecuteCommandLists may leave live work. Retry
        // it during drain before allowing the auxiliary resources to be freed.
        if (p.needsSignal) {
            if (!checkHr(p.queue->Signal(p.fence.Get(), p.value), "signal coarse prediction")) return false;
            p.needsSignal = false;
        }
        if (!checkHr(queue->Wait(p.fence.Get(), p.value), "join coarse prediction")) return false;
        p.subframe = 0;
        return true;
    }

    bool predictNextCoarse(unsigned parity, unsigned sub, unsigned multiplier) {
        if (!prediction || profileMedium || multiplier != maxMultiplier || sub + 1 >= multiplier) return true;
        auto& p = *prediction;
        const auto phase = std::find(headPhases.begin(), headPhases.end(), float(sub + 1) / float(multiplier));
        if (phase == headPhases.end()) return true;
        auto& job = p.phases[size_t(phase - headPhases.begin())];
        if (p.fence->GetCompletedValue() < job.lastUse) return true;
        // The current fine head has signaled fenceVal. Its coarse scratch can
        // now be reused while the primary queue packs and displays this phase.
        if (!checkHr(p.queue->Wait(fence.Get(), fenceVal), "wait for coarse prediction inputs")) return false;
        ID3D12CommandList* lists[] = {job.list.Get()};
        p.queue->ExecuteCommandLists(1, lists);
        p.parity = parity;
        p.subframe = sub + 1;
        p.multiplier = multiplier;
        job.lastUse = ++p.value;
        p.needsSignal = true;
        if (!checkHr(p.queue->Signal(p.fence.Get(), p.value), "signal next coarse field")) return false;
        p.needsSignal = false;
        return true;
    }

    void recordMediumPrediction(DmlTensorBuf& destination) {
        D3D12_RESOURCE_BARRIER barriers[2];
        transitionBarrier(barriers[0], prediction->output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        transitionBarrier(barriers[1], destination.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
        miniList->ResourceBarrier(2, barriers);
        miniList->CopyBufferRegion(destination.res.Get(), 0, prediction->output.Get(), 0, destination.tensorBytes);
        for (auto& b : barriers) std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        miniList->ResourceBarrier(2, barriers);
    }

    bool initializeMediumBlocks(const std::unordered_map<std::string, amd_vfg_detail::FgxTensor>& weights,
                                bool pinPhases, bool deferTransitions) {
        if (nativeMediumGraphs && pinPhases) {
            // DirectML buffer ranges are GPU-aligned. The FP16 scalar itself
            // occupies two bytes inside a four-byte tensor binding.
            std::array<uint16_t, headPhases.size() * 128> values{};
            for (size_t i = 0; i < headPhases.size(); ++i) values[i * 128] = floatToHalf(headPhases[i]);
            if (!uploadStaticBuffer(values.data(), sizeof(values), residentPhases, D3D12_RESOURCE_STATE_UNORDERED_ACCESS))
                return false;
        }
        if (!checkHr(dmlDevice->CreateCommandRecorder(IID_PPV_ARGS(&matrixRecorder)), "native matrix recorder") ||
            !createPipelineFromDxil("VfgAmdMedResidualNorm.dxil", 2, 2, 2, false, normSig, normPso))
            return false;
        for (unsigned stage = 0; stage < 2; ++stage) {
            const unsigned c = stage ? 256 : 128, s = stage ? 16 : 8, rows = (geo.padH / s) * (geo.padW / s);
            auto& x = stage ? tMedA2X : tMedA1X;
            auto& attn = stage ? tMedA2Attn : tMedA1Attn;
            auto& qkv = stage ? tMedA2Qkv : tMedA1Qkv;
            auto& mlp = stage ? tMedA2Mlp : tMedA1Mlp;
            auto& norm = normalized[stage];
            if (!allocFp16Tensor(norm, {rows, c}))
                return false;
            for (unsigned i = 0; i < (nativeMediumGraphs ? 4u : 3u); ++i) {
                const unsigned block = stage * 4 + i;
                auto prefix = std::format("attn{}.{}.", stage + 1, i);
                auto next = std::format("attn{}.{}.", stage + 1, i + 1);
                auto& pass = matrixPass[block];
                auto& projW = weights.at(prefix + "attn.proj.weight").fp16;
                auto& projB = weights.at(prefix + "attn.proj.bias").fp16;
                auto& oneW = weights.at(prefix + "mlp.fc1.weight").fp16;
                auto& oneB = weights.at(prefix + "mlp.fc1.bias").fp16;
                auto& twoW = weights.at(prefix + "mlp.fc2.weight").fp16;
                auto& twoB = weights.at(prefix + "mlp.fc2.bias").fp16;
                if (!initMatrix(pass[0], rows, c, c, projW, &projB, attn, x[1]) ||
                    !initMatrix(pass[1], rows, c, 4 * c, oneW, &oneB, norm, mlp) ||
                    !initMatrix(pass[2], rows, 4 * c, c, twoW, &twoB, mlp, x[0]) ||
                    (i < 3 && !initMatrix(pass[3], rows, c, 3 * c, weights.at(next + "attn.qkv.weight").fp16, nullptr, norm, qkv)))
                    return false;
                for (unsigned phase = 0; phase < (i < 3 ? 2u : 1u); ++phase) {
                    auto& coeff = weights.at(phase ? next + "norm1.weight" : prefix + "norm2.weight").fp16;
                    auto& scale = scales[block][phase];
                    if (!uploadStaticBuffer(coeff.data(), coeff.size() * 2, scale))
                        return false;
                    unsigned slot = kMediumNormSlotBase + block * 2 + phase;
                    stageRawBufSrv(x[phase].res.Get(), x[phase].alignedBytes, slot, 0);
                    stageRawBufSrv(scale.res.Get(), scale.alignedBytes, slot, 1);
                    createRawBufUav(x[1 - phase].res.Get(), x[1 - phase].alignedBytes, slot, 2);
                    createRawBufUav(norm.res.Get(), norm.alignedBytes, slot, 3);
                }
            }
        }
        if (!nativeMediumGraphs) return true;
        using Graph = amd_vfg_detail::MediumGraph;
        return initializeMediumGraph(medStem, Graph::Stem, weights, {&tMedImg1x}, {&tMedA1X[0], &tMedA1Qkv}) &&
               (deferTransitions || initializeMediumTransitions(weights)) &&
               initializeMediumGraph(medCoarseHead, Graph::CoarseHead, weights, {&tMedAttn2Ps, &tMedImg4x, &tTimestep}, {&tMedStage1}) &&
               initializeMediumGraph(medFineHead, Graph::FineHead, weights, {&tMedAttn1Ps, &tMedImg2x, &tMedMidWarp, &tTimestep}, {&tMedStage2});
    }

    bool initializeMediumTransitions(const std::unordered_map<std::string, amd_vfg_detail::FgxTensor>& weights) {
        using Graph = amd_vfg_detail::MediumGraph;
        if (shuffleMlp)
            return initializeMediumGraph(medTransitions[0], Graph::FirstTransitionFromResidual, weights,
                                         {&tMedA1X[0]}, {&tMedA2X[0], &tMedA2Qkv});
        return initializeMediumGraph(medTransitions[0], Graph::FirstTransition, weights, {&tMedA1X[0], &tMedA1X[1]},
                                     {&tMedAttn1Ps, &tMedA2X[0], &tMedA2Qkv}) &&
               initializeMediumGraph(medTransitions[1], Graph::LastTransition, weights, {&tMedA2X[0], &tMedA2X[1]}, {&tMedAttn2Ps});
    }

    bool dispatchMedExactGelu(bool isA2) {
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;

        recordMedExactGelu(isA2);
        return submitMiniSlot(slot);
    }

    void recordMedExactGelu(bool isA2) {
        const DmlTensorBuf& mlpBuf = isA2 ? tMedA2Mlp : tMedA1Mlp;
        const uint32_t H = isA2 ? (geo.padH / 16u) : (geo.padH / 8u);
        const uint32_t W = isA2 ? (geo.padW / 16u) : (geo.padW / 8u);
        const uint32_t C = isA2 ? 256u : 128u;
        const uint32_t totalF16x8 = (H * W * 4u * C) / 8u;

        D3D12_RESOURCE_BARRIER preB{};
        preB.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; preB.UAV.pResource = mlpBuf.res.Get();
        miniList->ResourceBarrier(1, &preB);

        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        miniList->SetComputeRootSignature(medGeluRootSig.Get());
        miniList->SetPipelineState(medGeluPso.Get());
        miniList->SetComputeRoot32BitConstants(0, 1, &totalF16x8, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(isA2 ? kMedGeluA2Slot : kMedGeluA1Slot));
        miniList->Dispatch((totalF16x8 + 255u) / 256u, 1u, 1u);

        D3D12_RESOURCE_BARRIER postB{};
        postB.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB.UAV.pResource = mlpBuf.res.Get();
        miniList->ResourceBarrier(1, &postB);
    }

    bool initializeSampledWarp() {
        ComPtr<ID3D12RootSignature> finalSig;
        ComPtr<ID3D12PipelineState> finalPso;
        if (!createPipelineFromDxil("VfgAmdMedPackWarpInputs.dxil", 3, 2, 2, false, warpInputPackSig, warpInputPackPso) ||
            !createPipelineFromDxil("VfgAmdMedSampledMidWarp.dxil", 2, 2, 1, true, sampledMidWarpSig, sampledMidWarpPso) ||
            !createPipelineFromDxil("VfgAmdMedSampledWarp.dxil", 10, 5, 1, true, finalSig, finalPso)) {
            log::warn("amd-vfg", "Texture warp shaders unavailable; using buffer mid-warp and the original final filter");
            return true;
        }
        warpInputFrames = makeTexture(device.Get(), geo.padW, 2 * geo.padH, kFieldFormat, true);
        if (!warpInputFrames) return false;
        stageRawBufSrv(tMedImg1x.res.Get(), tMedImg1x.alignedBytes, kWarpInputSlot, 0);
        stageRawBufSrv(tMedStage1.res.Get(), tMedStage1.alignedBytes, kWarpInputSlot, 1);
        makeUav(device.Get(), warpInputFrames.Get(), kFieldFormat, slotCpu(kWarpInputSlot, 2));
        makeUav(device.Get(), packedFields[1].Get(), kFieldFormat, slotCpu(kWarpInputSlot, 3));
        stageTexSrv(warpInputFrames.Get(), kSampledMidSlot, 0, kFieldFormat);
        stageTexSrv(packedFields[1].Get(), kSampledMidSlot, 1, kFieldFormat);
        createRawBufUav(tMedMidWarp.res.Get(), tMedMidWarp.alignedBytes, kSampledMidSlot, 2);
        mergeRootSig = std::move(finalSig);
        mergePso = std::move(finalPso);
        log::info("amd-vfg", "RDNA4 texture sampling enabled for the intermediate and final warps");
        return true;
    }

    void recordSampledMidWarp(bool firstForPair) {
        auto transition = [&](D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
            D3D12_RESOURCE_BARRIER barriers[2]{};
            transitionBarrier(barriers[0], warpInputFrames.Get(), from, to);
            transitionBarrier(barriers[1], packedFields[1].Get(), from, to);
            miniList->ResourceBarrier(2, barriers);
        };
        transition(D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const unsigned shape[] = {geo.padW, geo.padH, unsigned(firstForPair)};
        miniList->SetComputeRootSignature(warpInputPackSig.Get());
        miniList->SetPipelineState(warpInputPackPso.Get());
        miniList->SetComputeRoot32BitConstants(0, 3, shape, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(kWarpInputSlot));
        const unsigned divisor = firstForPair ? 1 : 4;
        miniList->Dispatch((geo.padW / divisor + 7) / 8, (geo.padH / divisor + 7) / 8, 3);

        transition(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->SetComputeRootSignature(sampledMidWarpSig.Get());
        miniList->SetPipelineState(sampledMidWarpPso.Get());
        miniList->SetComputeRoot32BitConstants(0, 2, shape, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(kSampledMidSlot));
        miniList->Dispatch((geo.padW / 2 + 31) / 32, (geo.padH / 2 + 3) / 4, 1);
        transition(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
    }

    void recordMedMidWarp(bool firstForPair) {

        D3D12_RESOURCE_BARRIER preB[2]{};
        transitionBarrier(preB[0], tMedImg1x.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transitionBarrier(preB[1], tMedStage1.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        miniList->ResourceBarrier(2, preB);

        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        miniList->SetDescriptorHeaps(1, heaps);
        if (warpInputFrames) {
            recordSampledMidWarp(firstForPair);
        } else {
            miniList->SetComputeRootSignature(midWarpRootSig.Get());
            miniList->SetPipelineState(midWarpPso.Get());
            const uint32_t consts[2] = {geo.padW, geo.padH};
            miniList->SetComputeRoot32BitConstants(0, 2, consts, 0);
            miniList->SetComputeRootDescriptorTable(1, slotGpu(kMidWarpSlot));
            const uint32_t w2 = geo.padW / 2u;
            const uint32_t h2 = geo.padH / 2u;
            miniList->Dispatch(((w2 / 2u) + 15u) / 16u, (h2 + 15u) / 16u, 1u);
        }

        D3D12_RESOURCE_BARRIER postB[3]{};
        transitionBarrier(postB[0], tMedImg1x.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        transitionBarrier(postB[1], tMedStage1.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[2].UAV.pResource = tMedMidWarp.res.Get();
        miniList->ResourceBarrier(3, postB);
    }

    bool dispatchMedMidWarp(bool firstForPair) {
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;
        recordMedMidWarp(firstForPair);
        return submitMiniSlot(slot);
    }

    void recordShotChange(ID3D12GraphicsCommandList* list, unsigned parity, bool compare) {
        if (cutState != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
            D3D12_RESOURCE_BARRIER b{};
            transitionBarrier(b, cutResults.Get(), cutState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            list->ResourceBarrier(1, &b);
            cutState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        }
        const core::SceneCadenceAnalyzer::Config scene{};
        const std::array<float, 6> thresholds = {
            float(scene.sceneCutSadThreshold), float(scene.sceneCutHistogramThreshold),
            float(scene.replacementSadThreshold), float(scene.replacementHistogramThreshold),
            float(scene.flashSadThreshold), float(scene.flashHistogramThreshold)
        };
        std::array<uint32_t, kShotChangeConstants> consts = {width, height, parity, compare ? 1u : 0u};
        std::memcpy(consts.data() + 4, thresholds.data(), sizeof(thresholds));

        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(cutRootSig.Get());
        list->SetPipelineState(cutPso.Get());
        list->SetComputeRoot32BitConstants(0, kShotChangeConstants, consts.data(), 0);
        list->SetComputeRootDescriptorTable(1, slotGpu(kCutSlotBase + parity));
        list->Dispatch(1, 1, 1);

        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, cutResults.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &b);
        cutState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    }

    void populateStaticDescriptors() {
        // Preprocess slots [0..3]:
        //   0: parity=0 (prev=in1, curr=in0)
        //   1: parity=1 (prev=in0, curr=in1)
        //   2: reset parity=0 (prev=in0, curr=in0)
        //   3: reset parity=1 (prev=in1, curr=in1)
        const std::array<std::pair<unsigned, unsigned>, 4> prePairs = {{{1, 0}, {0, 1}, {0, 0}, {1, 1}}};
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t slot = kPreSlotBase + i;
            stageTexSrv(inputs[prePairs[i].first].Get(), slot, 0);
            stageTexSrv(inputs[prePairs[i].second].Get(), slot, 1);
            if (quality == 1u) {
                createRawBufUav(tMedImg1x.res.Get(), tMedImg1x.alignedBytes, slot, 2);
                createRawBufUav(tMedImg2x.res.Get(), tMedImg2x.alignedBytes, slot, 3);
                createRawBufUav(tMedImg4x.res.Get(), tMedImg4x.alignedBytes, slot, 4);
            } else {
                createRawBufUav(tImgsPad.res.Get(), tImgsPad.alignedBytes, slot, 2);
            }
        }
        // ShotChange slots [4..5]: parity 0 -> (in1, in0), parity 1 -> (in0, in1)
        for (uint32_t parity = 0; parity < 2; ++parity) {
            const uint32_t slot = kCutSlotBase + parity;
            stageTexSrv(inputs[1u - parity].Get(), slot, 0);
            stageTexSrv(inputs[parity].Get(), slot, 1);
            createRawBufUav(cutResults.Get(), kShotChangeBytes, slot, 2);
        }
        if (quality == 1u) {
            // Medium Flash-LDS WindowAttn Stage 1 [6..9] and Stage 2 [10..13]
            for (uint32_t b = 0; b < 4; ++b) {
                const uint32_t s1 = kAttn4SlotBase + b;
                stageRawBufSrv(tMedA1Qkv.res.Get(), tMedA1Qkv.alignedBytes, s1, 0);
                stageRawBufSrv(medA1Rpb[b].res.Get(), medA1Rpb[b].alignedBytes, s1, 1);
                createRawBufUav(tMedA1Attn.res.Get(), tMedA1Attn.alignedBytes, s1, 2);

                const uint32_t s2 = kAttn5SlotBase + b;
                stageRawBufSrv(tMedA2Qkv.res.Get(), tMedA2Qkv.alignedBytes, s2, 0);
                stageRawBufSrv(medA2Rpb[b].res.Get(), medA2Rpb[b].alignedBytes, s2, 1);
                createRawBufUav(tMedA2Attn.res.Get(), tMedA2Attn.alignedBytes, s2, 2);
            }
            // Medium MidWarp [14]: img1x + stage1 -> midWarp
            stageRawBufSrv(tMedImg1x.res.Get(), tMedImg1x.alignedBytes, kMidWarpSlot, 0);
            stageRawBufSrv(tMedStage1.res.Get(), tMedStage1.alignedBytes, kMidWarpSlot, 1);
            createRawBufUav(tMedMidWarp.res.Get(), tMedMidWarp.alignedBytes, kMidWarpSlot, 2);
            if (medHlslGelu) {
                createRawBufUav(tMedA1Mlp.res.Get(), tMedA1Mlp.alignedBytes, kMedGeluA1Slot, 0);
                createRawBufUav(tMedA2Mlp.res.Get(), tMedA2Mlp.alignedBytes, kMedGeluA2Slot, 0);
            }
            return;
        }
        // WindowCrossAttn Stage 4 [6..9] and Stage 5 [10..13] (High only)
        for (uint32_t b = 0; b < 4; ++b) {
            const uint32_t s4 = kAttn4SlotBase + b;
            stageRawBufSrv(tB4Qkv.res.Get(), tB4Qkv.alignedBytes, s4, 0);
            stageRawBufSrv(b4CorBuf[b].res.Get(), b4CorBuf[b].alignedBytes, s4, 1);
            stageRawBufSrv(b4MaskBuf[b & 1u].res.Get(), b4MaskBuf[b & 1u].alignedBytes, s4, 2);
            createRawBufUav(tB4AppWin.res.Get(), tB4AppWin.alignedBytes, s4, 3);
            createRawBufUav(tB4MotDiff.res.Get(), tB4MotDiff.alignedBytes, s4, 4);

            const uint32_t s5 = kAttn5SlotBase + b;
            stageRawBufSrv(tB5Qkv.res.Get(), tB5Qkv.alignedBytes, s5, 0);
            stageRawBufSrv(b5CorBuf[b].res.Get(), b5CorBuf[b].alignedBytes, s5, 1);
            stageRawBufSrv(b5MaskBuf[b & 1u].res.Get(), b5MaskBuf[b & 1u].alignedBytes, s5, 2);
            createRawBufUav(tB5AppWin.res.Get(), tB5AppWin.alignedBytes, s5, 3);
            createRawBufUav(tB5MotDiff.res.Get(), tB5MotDiff.alignedBytes, s5, 4);
        }
        // FlowMidWarp [14]
        if (fusedDepthwise) {
            for (unsigned block = 0; block < depthwiseFilters.size(); ++block) {
                const auto& scratch = depthwiseScratch[block / 4];
                const auto& filter = depthwiseFilters[block];
                const uint32_t slot = kDepthwiseSlotBase + block;
                stageRawBufSrv(scratch.expanded.res.Get(), scratch.expanded.alignedBytes, slot, 0);
                stageRawBufSrv(filter.res.Get(), filter.alignedBytes, slot, 1);
                createRawBufUav(scratch.activated.res.Get(), scratch.activated.alignedBytes, slot, 2);
            }
        }
        stageRawBufSrv(tImgsPad.res.Get(), tImgsPad.alignedBytes, kMidWarpSlot, 0);
        stageRawBufSrv(tB0Out.res.Get(), tB0Out.alignedBytes, kMidWarpSlot, 1);
        createRawBufUav(tB1Extra.res.Get(), tB1Extra.alignedBytes, kMidWarpSlot, 2);
    }

    bool createPackedFields() {
        if (sampleHighFields) {
            packedFields[0] = makeTexture(device.Get(), geo.padW, 3u * geo.padH, kFieldFormat, true);
            if (!packedFields[0]) return false;
            const unsigned slot = kDepthwiseSlotBase + 8;
            stageRawBufSrv(tFlow.res.Get(), tFlow.alignedBytes, slot, 0);
            stageRawBufSrv(tMask.res.Get(), tMask.alignedBytes, slot, 1);
            makeUav(device.Get(), packedFields[0].Get(), kFieldFormat, slotCpu(slot, 2));
            return true;
        }
        for (unsigned i = 0; i < packedFields.size(); ++i) {
            const auto& stage = (i == 0) ? tMedStage2 : tMedStage1;
            const unsigned w = geo.padW >> (i + 1u);
            const unsigned h = geo.padH >> (i + 1u);
            packedFields[i] = makeTexture(device.Get(), w, 3u * h, kFieldFormat, true);
            if (!packedFields[i]) return false;
            stageRawBufSrv(stage.res.Get(), stage.alignedBytes, kPackSlot, i);
            makeUav(device.Get(), packedFields[i].Get(), kFieldFormat, slotCpu(kPackSlot, i + 2u));
        }
        return true;
    }

    void transitionPackedFields(ID3D12GraphicsCommandList* list, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER transitions[2]{};
        const unsigned count = sampleHighFields ? 1u : 2u;
        for (unsigned i = 0; i < count; ++i)
            transitionBarrier(transitions[i], packedFields[i].Get(), from, to);
        list->ResourceBarrier(count, transitions);
    }

    void recordPackFields(ID3D12GraphicsCommandList* list) {
        transitionPackedFields(list, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->SetComputeRootSignature(packRootSig.Get());
        list->SetPipelineState(packPso.Get());
        const unsigned divisor = sampleHighFields ? 1u : 2u;
        const uint32_t dims[] = {geo.padW / divisor, geo.padH / divisor};
        list->SetComputeRoot32BitConstants(0, 2, dims, 0);
        list->SetComputeRootDescriptorTable(1, slotGpu(sampleHighFields ? kDepthwiseSlotBase + 8 : kPackSlot));
        list->Dispatch((dims[0] + 7u) / 8u, (dims[1] + 7u) / 8u, 3);
        transitionPackedFields(list, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }

    uint32_t resolveMergeSlot(ID3D12Resource* outputTexture, unsigned parity, bool reset) {
        const uint32_t mode = parity + (reset ? 2u : 0u);
        const MergeSlotKey key{outputTexture, mode};
        if (const auto it = mergeSlots.find(key); it != mergeSlots.end()) return it->second.index;
        if (mergeSlots.size() >= kMaxMergeSlots) {
            log::error("amd-vfg", "exceeded maximum cached merge output texture slots");
            return UINT32_MAX;
        }
        const uint32_t slot = kMergeSlotBase + uint32_t(mergeSlots.size());
        const unsigned prevIdx = reset ? parity : (1u - parity);
        const unsigned currIdx = parity;
        stageTexSrv(inputs[prevIdx].Get(), slot, 0);
        stageTexSrv(inputs[currIdx].Get(), slot, 1);
        if (sampleHighFields) {
            stageTexSrv(packedFields[0].Get(), slot, 2, kFieldFormat);
            stageTexSrv(packedFields[0].Get(), slot, 3, kFieldFormat);
        } else if (packMediumFields) {
            for (unsigned i = 0; i < packedFields.size(); ++i)
                stageTexSrv(packedFields[i].Get(), slot, i + 2u, kFieldFormat);
        } else if (quality == 1u) {
            stageRawBufSrv(tMedStage2.res.Get(), tMedStage2.alignedBytes, slot, 2);
            stageRawBufSrv(tMedStage1.res.Get(), tMedStage1.alignedBytes, slot, 3);
        } else {
            stageRawBufSrv(tFlow.res.Get(), tFlow.alignedBytes, slot, 2);
            stageRawBufSrv(tMask.res.Get(), tMask.alignedBytes, slot, 3);
        }
        stageRawBufSrv(cutResults.Get(), kShotChangeBytes, slot, 4);
        makeUav(device.Get(), outputTexture, format, slotCpu(slot, 5));
        mergeSlots.emplace(key, MergeSlot{slot, ComPtr<ID3D12Resource>(outputTexture)});
        return slot;
    }
};

VfgAmdDmlBackend::VfgAmdDmlBackend() = default;
VfgAmdDmlBackend::~VfgAmdDmlBackend() { shutdown(); }

bool VfgAmdDmlBackend::initialize(gfx::D3D12DeviceContext& context,
                                  ID3D12CommandQueue* queue,
                                  const std::wstring& runtimeRoot,
                                  unsigned width,
                                  unsigned height,
                                  DXGI_FORMAT format,
                                  unsigned multiplier,
                                  unsigned flowResolution,
                                  unsigned quality) {
    return initialize(context, queue, runtimeRoot, width, height, format, multiplier, flowResolution, quality, {});
}

bool VfgAmdDmlBackend::initialize(gfx::D3D12DeviceContext& context, ID3D12CommandQueue* queue,
                                  const std::wstring& runtimeRoot, unsigned width, unsigned height,
                                  DXGI_FORMAT format, unsigned multiplier, unsigned flowResolution, unsigned quality,
                                  const std::array<ID3D12Resource*, 2>& history) {
    const bool preset = context.adapter().vendorId == kAmdVendorId && context.adapter().deviceId == 0x7550u &&
        context.adapter().description.find(L"9070 XT") != std::wstring::npos &&
        width == 3840 && height == 2160 && format == DXGI_FORMAT_R10G10B10A2_UNORM &&
        ((quality == 1 && multiplier >= 2 && multiplier <= 4) || (quality == 2 && multiplier == 2)) &&
        supportsWave32Fp16(context.device());
    if (initializeImpl(context, queue, runtimeRoot, width, height, format, multiplier, flowResolution, quality, history, preset))
        return true;
    if (!preset || !context.device() || FAILED(context.device()->GetDeviceRemovedReason())) return false;
    log::warn("amd-vfg", "Retrying initialization with the RX 9070 XT preset disabled");
    return initializeImpl(context, queue, runtimeRoot, width, height, format, multiplier, flowResolution, quality, history, false);
}

bool VfgAmdDmlBackend::initializeImpl(gfx::D3D12DeviceContext& context, ID3D12CommandQueue* queue,
                                      const std::wstring& runtimeRoot, unsigned width, unsigned height,
                                      DXGI_FORMAT format, unsigned multiplier, unsigned flowResolution, unsigned quality,
                                      const std::array<ID3D12Resource*, 2>& history, bool useRx9070XtPreset) {
    shutdown();

    if (context.adapter().vendorId != kAmdVendorId) {
        log::error("amd-vfg", std::format(
            "refused adapter vendor={} ({}): AMD VFG requires vendor 0x1002",
            context.adapter().vendorIdHex,
            runtime::pathUtf8(fs::path(context.adapter().description))));
        return false;
    }

    if (quality != 1u && quality != 2u) {
        log::error("amd-vfg", std::format("unsupported VFG DirectML quality={}", quality));
        return false;
    }

    if (!queue || width < 64u || height < 64u || multiplier < 2u || multiplier > FrameBatch::Capacity ||
        (format != DXGI_FORMAT_R8G8B8A8_UNORM && format != DXGI_FORMAT_R10G10B10A2_UNORM)) {
        log::error("amd-vfg", std::format("unsupported parameters size={}x{} format={} multiplier={}",
            width, height, unsigned(format), multiplier));
        return false;
    }

    if (!Impl::reapDeferred()) {
        log::error("amd-vfg", "Previous AMD VFG GPU work is still in flight");
        return false;
    }

    unsigned targetFlowRes = (quality == 1u)
        ? (engine::validVfgMediumFlowResolution(flowResolution) ? flowResolution : 540u)
        : (engine::validVfgHighFlowResolution(flowResolution) ? flowResolution : 540u);
    if (quality == 2u) {
        wchar_t envBuf[16]{};
        if (GetEnvironmentVariableW(L"VEYRA_TEST_AMD_VFG_FLOW_RES", envBuf, 16) > 0) {
            const unsigned v = unsigned(std::clamp(_wtoi(envBuf), 384, 540));
            if (engine::validVfgHighFlowResolution(v)) targetFlowRes = v;
        }
    }

    const auto modelPath = findModelDll(runtimeRoot);
    if (modelPath.empty()) {
        log::error("amd-vfg", "nvVFXVideoFrameGeneration.dll not found (read-only weight source required)");
        return false;
    }

    impl_ = std::make_unique<Impl>();
    auto& p = *impl_;
    const auto fail = [this]() {
        shutdown();
        return false;
    };
    p.rt = acquireSharedRuntime();
    if (!p.rt.ort) {
        log::error("amd-vfg", std::format("DirectML/ORT runtime unavailable: {}", p.rt.error));
        return fail();
    }

    const auto startTime = std::chrono::steady_clock::now();
    p.device = context.device();
    p.queue = queue;
    p.width = width;
    p.height = height;
    p.format = format;
    p.maxMultiplier = multiplier;
    p.flowResolution = targetFlowRes;
    p.quality = quality;
    p.geo = (quality == 1u)
        ? amd_vfg_detail::computeFgxMediumGeometry(width, height, targetFlowRes)
        : amd_vfg_detail::computeFgxFlowGeometry(width, height, targetFlowRes);
    {
        wchar_t envBuf[16]{};
        p.profileMedium = (quality == 1u && GetEnvironmentVariableW(L"VEYRA_TEST_MED_PROFILE", envBuf, 16) > 0 && envBuf[0] == L'1');
    }

    if (!checkHr(p.rt.createDevice(p.device.Get(), DML_CREATE_DEVICE_FLAG_NONE, IID_PPV_ARGS(&p.dmlDevice)), "DMLCreateDevice")) {
        return fail();
    }
    if (!p.checkOrt(p.rt.ort->CreateMemoryInfo("DML", OrtDeviceAllocator, 0, OrtMemTypeDefault, &p.dmlMemInfo), "CreateMemoryInfo(DML)") ||
        !p.checkOrt(p.rt.ort->CreateRunOptions(&p.runOpts), "CreateRunOptions")) {
        return fail();
    }

    std::string builderErr;
    amd_vfg_detail::FgxHybridBackbonePlan hybridPlan;
    bool highMatrixAttention = false;
    std::unordered_map<std::string, amd_vfg_detail::FgxTensor> mediumWeights;
    amd_vfg_detail::FgxMediumHybridBackbonePlan medHybridPlan;
    if (quality == 1u) {
        bool medGraphCapture = false;
        bool medHlslGelu = true; // Default: in-place HLSL ExactGelu (testable with VEYRA_TEST_MED_HLSL_GELU=0)
        {
            wchar_t envBuf[16]{};
            if (GetEnvironmentVariableW(L"VEYRA_TEST_MED_GRAPH_CAPTURE", envBuf, 16) > 0 && envBuf[0] == L'1') {
                medGraphCapture = true;
            }
            if (GetEnvironmentVariableW(L"VEYRA_TEST_MED_HLSL_GELU", envBuf, 16) > 0 && envBuf[0] == L'0') {
                medHlslGelu = false;
            }
        }
        p.medHlslGelu = medHlslGelu;
        const bool fixed4kAmd = context.adapter().vendorId == kAmdVendorId && width == 3840u && height == 2160u;
        const bool requestGraphs = useRx9070XtPreset;
        p.nativeMediumBlocks = medHlslGelu && !medGraphCapture && fixed4kAmd &&
            context.adapter().deviceId == 0x7550u && requestGraphs &&
            supportsWave32Fp16(context.device());
        p.nativeMediumGraphs = p.nativeMediumBlocks && requestGraphs && amd_vfg_detail::supportsMediumGraphOperators(p.dmlDevice.Get());
        if (useRx9070XtPreset && !p.nativeMediumGraphs) return fail();
        std::vector<uint8_t> s1Bytes, s2Bytes;
        try {
            auto& weights = mediumWeights;
            bool loaded = amd_vfg_detail::loadFgxMediumWeights(modelPath.wstring(), weights, builderErr);
            if (loaded && p.nativeMediumGraphs) {
                loaded = amd_vfg_detail::prepareFgxMediumAttentionBiases(weights, medHybridPlan, builderErr);
            } else if (loaded) {
                loaded = amd_vfg_detail::buildFgxMediumHybridBackbone(weights, p.geo.padH, p.geo.padW, medHlslGelu, medHybridPlan, builderErr) &&
                         amd_vfg_detail::buildFgxMediumStage1Onnx(weights, p.geo.padH, p.geo.padW, s1Bytes, builderErr) &&
                         amd_vfg_detail::buildFgxMediumStage2Onnx(weights, p.geo.padH, p.geo.padW, s2Bytes, builderErr);
            }
            if (!loaded) {
                log::error("amd-vfg", std::format("FGX_Medium model setup failed: {}", builderErr));
                return fail();
            }
        } catch (const std::bad_alloc&) {
            log::error("amd-vfg", "Insufficient memory for FGX_Medium model setup");
            return fail();
        }
        if (!p.nativeMediumBlocks) mediumWeights.clear();
        p.medSegSess.assign(medHybridPlan.segOnnx.size(), nullptr);
        for (size_t i = 0; i < medHybridPlan.segOnnx.size(); ++i) {
            // Native blocks replace both ORT segments of the first three blocks of each stage.
            if (p.nativeMediumBlocks && i > 0 && ((i - 1) / 2) % 4 < 3) {
                std::vector<uint8_t>().swap(medHybridPlan.segOnnx[i]);
                continue;
            }
            const std::string tag = std::format("med_seg{}", i);
            if (!p.createSessionFromBytes(tag.c_str(), medHybridPlan.segOnnx[i], p.medSegSess[i], medGraphCapture)) {
                return fail();
            }
            medHybridPlan.segOnnx[i].clear();
            medHybridPlan.segOnnx[i].shrink_to_fit();
        }
        if (!p.nativeMediumGraphs && (!p.createSessionFromBytes("med_s1", s1Bytes, p.medS1Session, medGraphCapture) ||
            !p.createSessionFromBytes("med_s2", s2Bytes, p.medS2Session, medGraphCapture))) {
            return fail();
        }
        const auto sessionCount = int(p.medS1Session != nullptr) + int(p.medS2Session != nullptr) + std::count_if(p.medSegSess.begin(), p.medSegSess.end(),
                                                    [](auto* session) { return session != nullptr; });
        log::info("amd-vfg", std::format("FGX_Medium {}x{} flow={}p pad={}x{} ortSessions={} nativeBlocks={} hlslGelu={} graphCapture={}",
            width, height, targetFlowRes, p.geo.padW, p.geo.padH, sessionCount,
            p.nativeMediumGraphs ? 8 : (p.nativeMediumBlocks ? 6 : 0), medHlslGelu, medGraphCapture));
        s1Bytes.clear(); s1Bytes.shrink_to_fit();
        s2Bytes.clear(); s2Bytes.shrink_to_fit();
        const bool cachePyramids = p.nativeMediumBlocks;
        p.packMediumFields = p.nativeMediumBlocks;
        if (p.packMediumFields && !p.createPipelineFromDxil("VfgAmdMedPackFields.dxil", 2u, 2u, 2u, false,
                                                          p.packRootSig, p.packPso)) return fail();
        if (cachePyramids && !p.createPipelineFromDxil("VfgAmdMedPreprocessCached.dxil", 8u, 2u, 3u, true,
                                                        p.cachedPreRootSig, p.cachedPrePso)) {
            return fail();
        }
        const char* attentionShader = p.nativeMediumGraphs ? "VfgAmdMedGraphAttention.dxil" :
                                      p.nativeMediumBlocks ? "VfgAmdMedWaveAttention.dxil" : "VfgAmdMedWindowAttn.dxil";
        if (!p.createPipelineFromDxil("VfgAmdMedPreprocess.dxil", 8u, 2u, 3u, true, p.preRootSig, p.prePso) ||
            !p.createPipelineFromDxil(attentionShader, 6u, 2u, 1u, false, p.attnRootSig, p.attnPso) ||
            (medHlslGelu && !p.createPipelineFromDxil("VfgAmdMedExactGelu.dxil", 1u, 0u, 1u, false, p.medGeluRootSig, p.medGeluPso)) ||
            !p.createPipelineFromDxil("VfgAmdMedMidWarp.dxil", 2u, 2u, 1u, false, p.midWarpRootSig, p.midWarpPso) ||
            !p.createPipelineFromDxil(p.packMediumFields ? "VfgAmdMedPackedWarp.dxil" : "VfgAmdMedFinalWarp.dxil",
                                      10u, 5u, 1u, true, p.mergeRootSig, p.mergePso) ||
            !p.createPipelineFromDxil("VfgAmdShotChange.dxil", kShotChangeConstants, 2u, 1u, false, p.cutRootSig, p.cutPso)) {
            return fail();
        }
    } else {
        // Read FGXEMA32 FP16 weights in read-only mode directly from untouched DLL and build static FP16 ONNX models in RAM.
        std::vector<uint8_t> fb0Bytes, fb1Bytes;
        const bool waveAttention = useRx9070XtPreset;
        highMatrixAttention = waveAttention;
        p.sampleHighFields = waveAttention;
        if (p.sampleHighFields && !p.createPipelineFromDxil("VfgAmdHighPackFields.dxil", 2, 2, 1, false, p.packRootSig, p.packPso))
            return fail();
        p.nativeEndpointStem = waveAttention &&
            amd_vfg_detail::supportsMediumGraphOperators(p.dmlDevice.Get());
        const bool tiledMerge = waveAttention && p.geo.flowW <= width / 4 && p.geo.flowH <= height / 4;
        p.fusedDepthwise = waveAttention;
        const bool high2xPreset = useRx9070XtPreset && p.nativeEndpointStem && p.fusedDepthwise &&
            multiplier == 2;
        p.bindMotionToStage = high2xPreset && (targetFlowRes == 480 || targetFlowRes == 540);
        p.singleThreadOrtSessions = high2xPreset && (targetFlowRes == 416 || targetFlowRes == 448 || targetFlowRes == 540);
        p.imageOrder = p.fusedDepthwise;
        using amd_vfg_detail::FgxHighBlockMode;
        const auto blockMode = p.fusedDepthwise ? FgxHighBlockMode::FusedDepthwise :
                               p.imageOrder ? FgxHighBlockMode::ImageOrder : FgxHighBlockMode::WindowOrder;
        try {
            std::unordered_map<std::string, amd_vfg_detail::FgxTensor> weights;
            if (!amd_vfg_detail::loadFgxEma32Weights(modelPath.wstring(), weights, builderErr) ||
                !amd_vfg_detail::buildFgxEma32HybridBackbone(weights, p.geo.padH, p.geo.padW, hybridPlan, builderErr,
                    p.nativeEndpointStem,
                    blockMode, p.bindMotionToStage) ||
                (!amd_vfg_detail::buildFgxEma32FlowB0Onnx(weights, p.geo.padH, p.geo.padW, fb0Bytes, builderErr) ||
                  !amd_vfg_detail::buildFgxEma32FlowB1Onnx(weights, p.geo.padH, p.geo.padW, fb1Bytes, builderErr))) {
                log::error("amd-vfg", std::format("FGXEMA32 model setup failed: {}", builderErr));
                return fail();
            }
            if (p.nativeEndpointStem) mediumWeights = std::move(weights);
        } catch (const std::bad_alloc&) {
            log::error("amd-vfg", "Insufficient memory for FGXEMA32 model setup");
            return fail();
        }

        const auto graphCount = 11u + (p.fusedDepthwise ? 8u : 0u) +
                                (!hybridPlan.singleFrameStem.empty() ? 1u : 0u);
        log::info("amd-vfg", std::format("loaded weights & built {} ONNX graphs for {}x{} flow={}p (pad={}x{}, imageOrder={}, fusedDepthwise={}, waveAttention={}, tiledMerge={})",
            graphCount, width, height, targetFlowRes, p.geo.padW, p.geo.padH, p.imageOrder, p.fusedDepthwise, waveAttention, tiledMerge));
        for (int i = 0; i < 9; ++i) {
            const std::string tag = std::format("bb_s{}", i);
            if (!p.createSessionFromBytes(tag.c_str(), hybridPlan.segOnnx[i], p.bbSegSess[i])) {
                return fail();
            }
            hybridPlan.segOnnx[i].clear();
            hybridPlan.segOnnx[i].shrink_to_fit();
        }
        if (p.fusedDepthwise) {
            for (unsigned block = 0; block < hybridPlan.depthwise.size(); ++block) {
                auto& prefix = hybridPlan.depthwise[block].prefixOnnx;
                const auto tag = std::format("bb_mlp_prefix_{}", block);
                if (!p.createSessionFromBytes(tag.c_str(), prefix, p.prefixSessions[block])) return fail();
                std::vector<uint8_t>().swap(prefix);
            }
            if (!p.createPipelineFromDxil("VfgAmdDepthwiseGelu.dxil", 3u, 2u, 1u, false,
                                         p.depthwiseRootSig, p.depthwisePso)) return fail();
        }
        if (!p.nativeEndpointStem && !hybridPlan.singleFrameStem.empty() &&
            !p.createSessionFromBytes("bb_frame_stem", hybridPlan.singleFrameStem, p.stemSession)) return fail();
        if (!p.createSessionFromBytes("flow_b0", fb0Bytes, p.fb0Session) ||
                                   !p.createSessionFromBytes("flow_b1", fb1Bytes, p.fb1Session)) {
            return fail();
        }
        const bool overlapCoarse = context.adapter().vendorId == kAmdVendorId && context.adapter().deviceId == 0x7550u &&
            context.adapter().description.find(L"9070 XT") != std::wstring::npos && width == 3840 && height == 2160 &&
            format == DXGI_FORMAT_R10G10B10A2_UNORM && (multiplier == 3 || multiplier == 4);
        if (overlapCoarse && !p.createHighPredictionSession(fb0Bytes)) {
            if (FAILED(p.device->GetDeviceRemovedReason())) return fail();
            p.releaseHighPrediction();
            log::warn("amd-vfg", "High coarse queue unavailable, using primary queue");
        }
        fb0Bytes.clear(); fb0Bytes.shrink_to_fit();
        fb1Bytes.clear(); fb1Bytes.shrink_to_fit();
        log::info("amd-vfg", std::format("compiled {} DirectML sessions, using {} HLSL compute pipelines",
                                        graphCount - unsigned(p.nativeEndpointStem), p.fusedDepthwise ? 6u : 5u));

        // Load precompiled DXIL HLSL compute pipelines
        const char* attentionShader = waveAttention ? "VfgAmdHighWaveAttention.dxil" :
            p.imageOrder ? "VfgAmdImageCrossAttn.dxil" : "VfgAmdWindowCrossAttn.dxil";
        if (!p.createPipelineFromDxil("VfgAmdPreprocess.dxil", 6u, 2u, 1u, true, p.preRootSig, p.prePso) ||
            !p.createPipelineFromDxil(attentionShader,
                                      p.imageOrder ? 7u : 4u, 3u, 2u, false, p.attnRootSig, p.attnPso) ||
            !p.createPipelineFromDxil("VfgAmdFlowMidWarp.dxil", 2u, 2u, 1u, false, p.midWarpRootSig, p.midWarpPso) ||
            !p.createPipelineFromDxil(p.sampleHighFields ? "VfgAmdHighSampledMerge.dxil" : tiledMerge ? "VfgAmdTiledMerge.dxil" : "VfgAmdFinalMerge.dxil",
                                      10u, 5u, 1u, true, p.mergeRootSig, p.mergePso) ||
            !p.createPipelineFromDxil("VfgAmdShotChange.dxil", kShotChangeConstants, 2u, 1u, false, p.cutRootSig, p.cutPso)) {
            return fail();
        }
    }

    // Create shader-visible descriptor heap + non-visible SRV stager
    const bool sampled = p.nativeMediumGraphs;
    p.mediumFusionPreset = useRx9070XtPreset && p.nativeMediumGraphs;
    const bool residualQkv = sampled && p.mediumFusionPreset;
    const bool shuffleMlp = sampled && p.mediumFusionPreset;
    // The 864p entry projection was faster inside the native graph in both paced trials.
    p.stageEntryQkv = residualQkv && targetFlowRes != 864u;
    const bool projection = sampled;
    const bool matrixMlp = projection;
    {
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        const uint32_t extraSlots = p.nativeMediumBlocks ? 17u : p.sampleHighFields ? 9u : p.fusedDepthwise ? 8u : p.packMediumFields ? 1u : 0u;
        const uint32_t slots = Impl::kDepthwiseSlotBase + extraSlots + (matrixMlp ? 8u : 0u) +
                               (projection ? 8u : 0u) + (sampled ? 2u : 0u) + (residualQkv ? 6u : 0u);
        const unsigned qkvSlots = p.stageEntryQkv ? Impl::kEntryQkvSlotBase + 2u : Impl::kEntryQkvSlotBase;
        hd.NumDescriptors = (shuffleMlp ? qkvSlots : slots) * Impl::kDescsPerSlot;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (!checkHr(p.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&p.descHeap)), "CreateDescriptorHeap")) {
            return fail();
        }
        p.descStride = p.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        if (!p.stager.initialize(p.device.Get(), 32u)) {
            log::error("amd-vfg", "DescriptorStager init failed");
            return fail();
        }
    }

    // Create mini command allocator ring & timestep upload ring
    for (uint32_t i = 0; i < Impl::kCmdRingSlots; ++i) {
        if (!checkHr(p.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&p.miniAllocs[i])), "CreateCommandAllocator")) {
            return fail();
        }
        p.miniFences[i] = 0;
    }
    if (!checkHr(p.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, p.miniAllocs[0].Get(), nullptr, IID_PPV_ARGS(&p.miniList)), "CreateCommandList")) {
        return fail();
    }
    if (!checkHr(p.miniList->Close(), "Close initial AMD VFG command list")) return fail();

    p.tUploadBuf = makeUploadBuffer(p.device.Get(), uint64_t(Impl::kCmdRingSlots) * 256u);
    if (!p.tUploadBuf || !checkHr(p.tUploadBuf->Map(0, nullptr, reinterpret_cast<void**>(&p.tUploadMapped)), "Map(tUploadBuf)")) {
        return fail();
    }
    std::memset(p.tUploadMapped, 0, size_t(Impl::kCmdRingSlots) * 256u);

    if (!checkHr(p.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&p.fence)), "CreateFence")) {
        return fail();
    }
    p.fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!p.fenceEvent) {
        log::error("amd-vfg", "CreateEventW failed");
        return fail();
    }

    // Input pair textures & shot-change buffer
    p.graphInputHistory = context.adapter().deviceId == 0x7550u && width == 3840 && height == 2160 &&
        history[0] && history[1] && history[0] != history[1] &&
        p.mediumFusionPreset;
    if (p.graphInputHistory) {
        for (auto* resource : history) {
            const auto desc = resource->GetDesc();
            ComPtr<ID3D12Device> owner;
            if (FAILED(resource->GetDevice(IID_PPV_ARGS(&owner))) || owner.Get() != p.device.Get() ||
                desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.Width != width || desc.Height != height ||
                desc.DepthOrArraySize != 1 || desc.MipLevels != 1 || desc.SampleDesc.Count != 1 || desc.Format != format ||
                (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) {
                p.graphInputHistory = false;
                break;
            }
        }
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (p.graphInputHistory) p.inputs[i] = history[i];
        else p.inputs[i] = makeTexture(p.device.Get(), width, height, format, false);
        p.inputStates[i] = D3D12_RESOURCE_STATE_COMMON;
        if (!p.inputs[i]) { return fail(); }
    }
    if (p.graphInputHistory) log::info("amd-vfg", "using graph-owned input history");
    {
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = kShotChangeBytes; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
        rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        if (!checkHr(p.device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&p.cutResults)), "Create shot-change buffer")) {
            return fail();
        }
        p.cutState = D3D12_RESOURCE_STATE_COMMON;
    }

    // Allocate FP16 DML tensors & bind sessions
    const int64_t H = int64_t(p.geo.padH), W = int64_t(p.geo.padW);
    const int64_t h2 = H / 2, w2 = W / 2;
    const int64_t h4 = H / 4, w4 = W / 4;

    if (quality == 1u) {
        const int64_t h8 = H / 8, w8 = W / 8, n1 = h8 * w8;
        const int64_t h16 = H / 16, w16 = W / 16, n2 = h16 * w16;
        if (!p.allocFp16Tensor(p.tMedImg1x,   {1, 6,  H,  W}) ||
            !p.allocFp16Tensor(p.tMedImg2x,   {1, 6,  h2, w2}) ||
            !p.allocFp16Tensor(p.tMedImg4x,   {1, 6,  h4, w4}) ||
            !p.allocFp16Tensor(p.tMedAttn1Ps, {1, 8,  h2, w2}) ||
            !p.allocFp16Tensor(p.tMedAttn2Ps, {1, 16, h4, w4}) ||
            !p.allocFp16Tensor(p.tTimestep,   {1, 1,  1,  1}) ||
            !p.allocFp16Tensor(p.tMedStage1,  {1, 12, h4, w4}) ||
            !p.allocFp16Tensor(p.tMedMidWarp, {1, 24, h2, w2}) ||
            !p.allocFp16Tensor(p.tMedStage2,  {1, 12, h2, w2}) ||
            !p.allocFp16Tensor(p.tMedA1X[0],  {n1, 128}) ||
            !p.allocFp16Tensor(p.tMedA1X[1],  {n1, 128}) ||
            !p.allocFp16Tensor(p.tMedA1Qkv,   {n1, 384}) ||
            !p.allocFp16Tensor(p.tMedA1Attn,  {n1, 128}) ||
            !p.allocFp16Tensor(p.tMedA2X[0],  {n2, 256}) ||
            !p.allocFp16Tensor(p.tMedA2X[1],  {n2, 256}) ||
            !p.allocFp16Tensor(p.tMedA2Qkv,   {n2, 768}) ||
            !p.allocFp16Tensor(p.tMedA2Attn,  {n2, 256}) ||
            (p.medHlslGelu && (!p.allocFp16Tensor(p.tMedA1Mlp, {n1, 512}) ||
                               !p.allocFp16Tensor(p.tMedA2Mlp, {n2, 1024})))) {
            return fail();
        }
        for (int bi = 0; bi < 4; ++bi) {
            if (!p.uploadStaticBuffer(medHybridPlan.a1RpbScaled[bi].data(), medHybridPlan.a1RpbScaled[bi].size() * 2u, p.medA1Rpb[bi]) ||
                !p.uploadStaticBuffer(medHybridPlan.a2RpbScaled[bi].data(), medHybridPlan.a2RpbScaled[bi].size() * 2u, p.medA2Rpb[bi])) {
                return fail();
            }
        }
        if (p.nativeMediumBlocks) {
            try {
                if (!p.initializeMediumBlocks(mediumWeights, useRx9070XtPreset, shuffleMlp))
                    return fail();
            } catch (const std::exception& e) {
                log::error("amd-vfg", std::format("fixed-shape Medium initialization: {}", e.what()));
                return fail();
            }
        }
        p.medSegBind.assign(p.medSegSess.size(), nullptr);
        for (size_t i = 0; i < p.medSegSess.size(); ++i) {
            if (!p.medSegSess[i]) continue;
            if (!p.checkOrt(p.rt.ort->CreateIoBinding(p.medSegSess[i], &p.medSegBind[i]), "CreateIoBinding(med_seg)")) {
                return fail();
            }
        }
        auto bindIn = [&](size_t seg, const char* nm, const DmlTensorBuf& b) {
            return p.checkOrt(p.rt.ort->BindInput(p.medSegBind[seg], nm, b.val), nm);
        };
        auto bindOut = [&](size_t seg, const char* nm, const DmlTensorBuf& b) {
            return p.checkOrt(p.rt.ort->BindOutput(p.medSegBind[seg], nm, b.val), nm);
        };
        if (!p.nativeMediumGraphs) {
            if (!bindIn(0, "img_1x", p.tMedImg1x) || !bindOut(0, "x_out", p.tMedA1X[0]) || !bindOut(0, "qkv_out", p.tMedA1Qkv)) {
                return fail();
            }
            if (!p.medHlslGelu) {
                for (int k = 1; k <= 3; ++k) {
                    const int inSlot = (k - 1) & 1, outSlot = k & 1;
                    if (!bindIn(size_t(k), "x_in", p.tMedA1X[inSlot]) || !bindIn(size_t(k), "attn_in", p.tMedA1Attn) ||
                        !bindOut(size_t(k), "x_out", p.tMedA1X[outSlot]) || !bindOut(size_t(k), "qkv_out", p.tMedA1Qkv)) {
                        return fail();
                    }
                }
                if (!bindIn(4, "x_in", p.tMedA1X[1]) || !bindIn(4, "attn_in", p.tMedA1Attn) ||
                    !bindOut(4, "attn1_ps", p.tMedAttn1Ps) || !bindOut(4, "x_out", p.tMedA2X[0]) || !bindOut(4, "qkv_out", p.tMedA2Qkv)) {
                    return fail();
                }
                for (int k = 1; k <= 3; ++k) {
                    const size_t seg = size_t(4 + k);
                    const int inSlot = (k - 1) & 1, outSlot = k & 1;
                    if (!bindIn(seg, "x_in", p.tMedA2X[inSlot]) || !bindIn(seg, "attn_in", p.tMedA2Attn) ||
                        !bindOut(seg, "x_out", p.tMedA2X[outSlot]) || !bindOut(seg, "qkv_out", p.tMedA2Qkv)) {
                        return fail();
                    }
                }
                if (!bindIn(8, "x_in", p.tMedA2X[1]) || !bindIn(8, "attn_in", p.tMedA2Attn) ||
                    !bindOut(8, "attn2_ps", p.tMedAttn2Ps)) {
                    return fail();
                }
            } else {
                for (int b = 0; b < 8; ++b) {
                    const bool isA2 = (b >= 4);
                    const int bi = b & 3;
                    const size_t segA = size_t(1 + b * 2);
                    const size_t segB = segA + 1u;
                    if (p.nativeMediumBlocks && bi < 3) continue;
                    auto& xArr = isA2 ? p.tMedA2X : p.tMedA1X;
                    const auto& attnBuf = isA2 ? p.tMedA2Attn : p.tMedA1Attn;
                    const auto& mlpBuf  = isA2 ? p.tMedA2Mlp  : p.tMedA1Mlp;
                    const auto& qkvBuf  = isA2 ? p.tMedA2Qkv  : p.tMedA1Qkv;
                    if (!bindIn(segA, "x_in", xArr[0]) || !bindIn(segA, "attn_in", attnBuf) ||
                        !bindOut(segA, "x1_out", xArr[1]) || !bindOut(segA, "mlp_out", mlpBuf)) {
                        return fail();
                    }
                    if (!bindIn(segB, "x1_in", xArr[1]) || !bindIn(segB, "mlp_in", mlpBuf)) {
                        return fail();
                    }
                    if (bi < 3) {
                        if (!bindOut(segB, "x_out", xArr[0]) || !bindOut(segB, "qkv_out", qkvBuf)) return fail();
                    } else if (!isA2) {
                        if (!bindOut(segB, "attn1_ps", p.tMedAttn1Ps) || !bindOut(segB, "x_out", p.tMedA2X[0]) || !bindOut(segB, "qkv_out", p.tMedA2Qkv)) return fail();
                    } else {
                        if (!bindOut(segB, "attn2_ps", p.tMedAttn2Ps)) return fail();
                    }
                }
            }
            if (!p.checkOrt(p.rt.ort->CreateIoBinding(p.medS1Session, &p.medS1Binding), "CreateIoBinding(med_s1)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.medS1Binding, "attn2_ps", p.tMedAttn2Ps.val), "BindInput(med_s1.attn2_ps)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.medS1Binding, "img_4x", p.tMedImg4x.val), "BindInput(med_s1.img_4x)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.medS1Binding, "timestep", p.tTimestep.val), "BindInput(med_s1.timestep)") ||
                !p.checkOrt(p.rt.ort->BindOutput(p.medS1Binding, "stage1_out", p.tMedStage1.val), "BindOutput(med_s1.stage1_out)")) {
                return fail();
            }
            if (!p.checkOrt(p.rt.ort->CreateIoBinding(p.medS2Session, &p.medS2Binding), "CreateIoBinding(med_s2)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.medS2Binding, "attn1_ps", p.tMedAttn1Ps.val), "BindInput(med_s2.attn1_ps)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.medS2Binding, "img_2x", p.tMedImg2x.val), "BindInput(med_s2.img_2x)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.medS2Binding, "mid_warp", p.tMedMidWarp.val), "BindInput(med_s2.mid_warp)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.medS2Binding, "timestep", p.tTimestep.val), "BindInput(med_s2.timestep)") ||
                !p.checkOrt(p.rt.ort->BindOutput(p.medS2Binding, "stage2_out", p.tMedStage2.val), "BindOutput(med_s2.stage2_out)")) {
                return fail();
            }
        }
    } else {
        const int64_t H4 = H / 8, W4 = W / 8;
        const int64_t H5 = H / 16, W5 = W / 16;
        p.b4NW = hybridPlan.b4NW;
        p.b5NW = hybridPlan.b5NW;
        const auto& b4Layout = hybridPlan.b4Layout;
        const auto& b5Layout = hybridPlan.b5Layout;

        if (!p.allocFp16Tensor(p.tImgsPad,      {2, 3,  H,  W}) ||
            !p.allocFp16Tensor(p.tB4Mot,        {2, 16, h2, w2}) ||
            !p.allocFp16Tensor(p.tB4App,        {2, 16, h2, w2}) ||
            !p.allocFp16Tensor(p.tB5Mot,        {2, 32, h4, w4}) ||
            !p.allocFp16Tensor(p.tB5App,        {2, 32, h4, w4}) ||
            !p.allocFp16Tensor(p.tTimestep,     {1, 1,  1,  1}) ||
            !p.allocFp16Tensor(p.tB0Out,        {1, 12, h4, w4}) ||
            !p.allocFp16Tensor(p.tB1Extra,      {1, 30, h2, w2}) ||
            !p.allocFp16Tensor(p.tFlow,         {1, 8,  H,  W}) ||
            !p.allocFp16Tensor(p.tMask,         {1, 4,  H,  W}) ||
            !p.allocFp16Tensor(p.tB4Xn1[0],     {2, H4 * W4, 256}) ||
            !p.allocFp16Tensor(p.tB4Xn1[1],     {2, H4 * W4, 256}) ||
            !p.allocFp16Tensor(p.tB4Qkv,        b4Layout.qkvShape) ||
            !p.allocFp16Tensor(p.tB4AppWin,     {2, b4Layout.outputTokens, 256}) ||
            !p.allocFp16Tensor(p.tB4MotDiff,    {2, b4Layout.outputTokens, 64}) ||
            !p.allocFp16Tensor(p.tB4MotAcc[0],  {2, H4 * W4, 64}) ||
            !p.allocFp16Tensor(p.tB4MotAcc[1],  {2, H4 * W4, 64}) ||
            !p.allocFp16Tensor(p.tB4MotAcc[2],  {2, H4 * W4, 64}) ||
            !p.allocFp16Tensor(p.tB5Xn1[0],     {2, H5 * W5, 512}) ||
            !p.allocFp16Tensor(p.tB5Xn1[1],     {2, H5 * W5, 512}) ||
            !p.allocFp16Tensor(p.tB5Qkv,        b5Layout.qkvShape) ||
            !p.allocFp16Tensor(p.tB5AppWin,     {2, b5Layout.outputTokens, 512}) ||
            !p.allocFp16Tensor(p.tB5MotDiff,    {2, b5Layout.outputTokens, 128}) ||
            !p.allocFp16Tensor(p.tB5MotAcc[0],  {2, H5 * W5, 128}) ||
            !p.allocFp16Tensor(p.tB5MotAcc[1],  {2, H5 * W5, 128}) ||
            !p.allocFp16Tensor(p.tB5MotAcc[2],  {2, H5 * W5, 128})) {
            return fail();
        }

        for (int s = 0; s < 2; ++s) {
            if (!p.uploadStaticBuffer(hybridPlan.b4MaskBits[s].data(), hybridPlan.b4MaskBits[s].size() * 4u, p.b4MaskBuf[s]) ||
                !p.uploadStaticBuffer(hybridPlan.b5MaskBits[s].data(), hybridPlan.b5MaskBits[s].size() * 4u, p.b5MaskBuf[s])) {
                return fail();
            }
        }
        for (int bi = 0; bi < 4; ++bi) {
            if (!p.uploadStaticBuffer(hybridPlan.b4CorFp16[bi].data(), hybridPlan.b4CorFp16[bi].size() * 2u, p.b4CorBuf[bi]) ||
                !p.uploadStaticBuffer(hybridPlan.b5CorFp16[bi].data(), hybridPlan.b5CorFp16[bi].size() * 2u, p.b5CorBuf[bi])) {
                return fail();
            }
        }

        // Bind 9 hybrid backbone segments + split flow head
        for (int i = 0; i < 9; ++i) {
            if (!p.checkOrt(p.rt.ort->CreateIoBinding(p.bbSegSess[i], &p.bbSegBind[i]), "CreateIoBinding(bb_seg)")) {
                return fail();
            }
        }
        auto bindIn = [&](int seg, const char* nm, const DmlTensorBuf& b) {
            return p.checkOrt(p.rt.ort->BindInput(p.bbSegBind[seg], nm, b.val), nm);
        };
        auto bindOut = [&](int seg, const char* nm, const DmlTensorBuf& b) {
            return p.checkOrt(p.rt.ort->BindOutput(p.bbSegBind[seg], nm, b.val), nm);
        };
        if (p.fusedDepthwise) {
            for (unsigned stage = 0; stage < p.depthwiseScratch.size(); ++stage) {
                const int64_t h = stage == 0 ? H4 : H5;
                const int64_t w = stage == 0 ? W4 : W5;
                const int64_t c = stage == 0 ? 256 : 512;
                auto& scratch = p.depthwiseScratch[stage];
                if (!p.allocFp16Tensor(scratch.expanded, {2, h, w, 4*c}) ||
                    !p.allocFp16Tensor(scratch.activated, {2, h, w, 4*c}) ||
                    !p.allocFp16Tensor(scratch.residual, {2, h*w, c}) ||
                    !p.allocFp16Tensor(scratch.motion, {2, h*w, c/4})) return fail();
            }
            for (unsigned block = 0; block < hybridPlan.depthwise.size(); ++block) {
                const auto& filter = hybridPlan.depthwise[block].coefficients;
                const auto& scratch = p.depthwiseScratch[block / 4];
                auto& binding = p.prefixBindings[block];
                // The first three motions are only consumed by the last block in this stage.
                const bool direct = p.bindMotionToStage && block % 4 != 3;
                const auto& motion = direct ? (block < 4 ? p.tB4MotAcc : p.tB5MotAcc)[block % 4] : scratch.motion;
                if (!p.uploadStaticBuffer(filter.data(), filter.size() * sizeof(uint16_t), p.depthwiseFilters[block]) ||
                    !p.checkOrt(p.rt.ort->CreateIoBinding(p.prefixSessions[block], &binding), "CreateIoBinding(bb_prefix)") ||
                    !p.checkOrt(p.rt.ort->BindOutput(binding, "residual", scratch.residual.val), "bb_prefix residual") ||
                    !p.checkOrt(p.rt.ort->BindOutput(binding, "motion", motion.val), "bb_prefix motion") ||
                    !p.checkOrt(p.rt.ort->BindOutput(binding, "expanded", scratch.expanded.val), "bb_prefix expanded") ||
                    !bindIn(block + 1, "residual", scratch.residual) ||
                    (!direct && !bindIn(block + 1, "motion", scratch.motion)) ||
                    !bindIn(block + 1, "activated", scratch.activated)) return fail();
            }
        }
        auto bindPostInputs = [&](int segment, const DmlTensorBuf& tokens, const DmlTensorBuf& appearance,
                                  const DmlTensorBuf& motion) {
            auto* binding = p.fusedDepthwise ? p.prefixBindings[segment - 1] : p.bbSegBind[segment];
            return p.checkOrt(p.rt.ort->BindInput(binding, "xn1_in", tokens.val), "xn1_in") &&
                   p.checkOrt(p.rt.ort->BindInput(binding, "app_win", appearance.val), "app_win") &&
                   p.checkOrt(p.rt.ort->BindInput(binding, "mot_diff", motion.val), "mot_diff");
        };

        if (p.stemSession || p.nativeEndpointStem) {
            if (p.stemSession && !p.allocFp16Tensor(p.stemInput,{1,3,H,W})) return fail();
            if (!p.checkOrt(p.rt.ort->CreateIoBinding(p.bbSegSess[0],&p.reverseStemTail),"CreateIoBinding(stem tail)")) return fail();
            for (unsigned i=0;i<2;i++) {
                if (!p.allocFp16Tensor(p.stemFeatures[i],{1,256,H4,W4})) return fail();
                if (p.stemSession && (!p.checkOrt(p.rt.ort->CreateIoBinding(p.stemSession,&p.stemBindings[i]),"CreateIoBinding(stem)") ||
                    !p.checkOrt(p.rt.ort->BindInput(p.stemBindings[i],"imgs_pad",p.stemInput.val),"BindInput(stem)") ||
                    !p.checkOrt(p.rt.ort->BindOutput(p.stemBindings[i],"features",p.stemFeatures[i].val),"BindOutput(stem)"))) return fail();
            }
            for (unsigned i=0;i<2;i++) {
                auto* tail=i?p.reverseStemTail:p.bbSegBind[0];
                if (!p.checkOrt(p.rt.ort->BindInput(tail,"previous",p.stemFeatures[1-i].val),"BindInput(previous stem)") ||
                    !p.checkOrt(p.rt.ort->BindInput(tail,"current",p.stemFeatures[i].val),"BindInput(current stem)")) return fail();
            }
            if (!p.checkOrt(p.rt.ort->BindOutput(p.reverseStemTail,"xn1_out",p.tB4Xn1[0].val),"BindOutput(stem xn1)") ||
                !p.checkOrt(p.rt.ort->BindOutput(p.reverseStemTail,"qkv_out",p.tB4Qkv.val),"BindOutput(stem qkv)")) return fail();
        } else if (!bindIn(0, "imgs_pad", p.tImgsPad)) return fail();
        if (!bindOut(0, "xn1_out", p.tB4Xn1[0]) || !bindOut(0, "qkv_out", p.tB4Qkv)) {
            return fail();
        }
        for (int k = 1; k <= 3; ++k) {
            const int inSlot = (k - 1) & 1, outSlot = k & 1;
            if (!bindPostInputs(k, p.tB4Xn1[inSlot], p.tB4AppWin, p.tB4MotDiff) ||
                (!p.bindMotionToStage && !bindOut(k, "mot_out", p.tB4MotAcc[k - 1])) ||
                !bindOut(k, "xn1_out", p.tB4Xn1[outSlot]) || !bindOut(k, "qkv_out", p.tB4Qkv)) {
                return fail();
            }
        }
        if (!bindPostInputs(4, p.tB4Xn1[1], p.tB4AppWin, p.tB4MotDiff) ||
            !bindIn(4, "mot0", p.tB4MotAcc[0]) || !bindIn(4, "mot1", p.tB4MotAcc[1]) || !bindIn(4, "mot2", p.tB4MotAcc[2]) ||
            !bindOut(4, "b4_mot_ps", p.tB4Mot) || !bindOut(4, "b4_app_ps", p.tB4App) ||
            !bindOut(4, "xn1_out", p.tB5Xn1[0]) || !bindOut(4, "qkv_out", p.tB5Qkv)) {
            return fail();
        }
        for (int k = 1; k <= 3; ++k) {
            const int seg = 4 + k, inSlot = (k - 1) & 1, outSlot = k & 1;
            if (!bindPostInputs(seg, p.tB5Xn1[inSlot], p.tB5AppWin, p.tB5MotDiff) ||
                (!p.bindMotionToStage && !bindOut(seg, "mot_out", p.tB5MotAcc[k - 1])) ||
                !bindOut(seg, "xn1_out", p.tB5Xn1[outSlot]) || !bindOut(seg, "qkv_out", p.tB5Qkv)) {
                return fail();
            }
        }
        if (!bindPostInputs(8, p.tB5Xn1[1], p.tB5AppWin, p.tB5MotDiff) ||
            !bindIn(8, "mot0", p.tB5MotAcc[0]) || !bindIn(8, "mot1", p.tB5MotAcc[1]) || !bindIn(8, "mot2", p.tB5MotAcc[2]) ||
            !bindOut(8, "b5_mot_ps", p.tB5Mot) || !bindOut(8, "b5_app_ps", p.tB5App)) {
            return fail();
        }

        if (!p.checkOrt(p.rt.ort->CreateIoBinding(p.fb0Session, &p.fb0Binding), "CreateIoBinding(flow_b0)") ||
            !p.checkOrt(p.rt.ort->BindInput(p.fb0Binding, "imgs_pad", p.tImgsPad.val), "BindInput(fb0.imgs_pad)") ||
            !p.checkOrt(p.rt.ort->BindInput(p.fb0Binding, "b5_mot_ps", p.tB5Mot.val), "BindInput(fb0.b5_mot_ps)") ||
            !p.checkOrt(p.rt.ort->BindInput(p.fb0Binding, "b5_app_ps", p.tB5App.val), "BindInput(fb0.b5_app_ps)") ||
            !p.checkOrt(p.rt.ort->BindInput(p.fb0Binding, "timestep", p.tTimestep.val), "BindInput(fb0.timestep)") ||
            !p.checkOrt(p.rt.ort->BindOutput(p.fb0Binding, "b0_out", p.tB0Out.val), "BindOutput(fb0.b0_out)")) {
            return fail();
        }
        if (!p.checkOrt(p.rt.ort->CreateIoBinding(p.fb1Session, &p.fb1Binding), "CreateIoBinding(flow_b1)") ||
            !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "b4_mot_ps", p.tB4Mot.val), "BindInput(fb1.b4_mot_ps)") ||
            !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "b4_app_ps", p.tB4App.val), "BindInput(fb1.b4_app_ps)") ||
            !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "b1_extra", p.tB1Extra.val), "BindInput(fb1.b1_extra)") ||
            !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "b0_out", p.tB0Out.val), "BindInput(fb1.b0_out)") ||
            !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "timestep", p.tTimestep.val), "BindInput(fb1.timestep)") ||
            !p.checkOrt(p.rt.ort->BindOutput(p.fb1Binding, "flow", p.tFlow.val), "BindOutput(fb1.flow)") ||
            !p.checkOrt(p.rt.ort->BindOutput(p.fb1Binding, "mask", p.tMask.val), "BindOutput(fb1.mask)")) {
            return fail();
        }
    }

    if ((p.packMediumFields || p.sampleHighFields) && !p.createPackedFields()) return fail();
    p.populateStaticDescriptors();
    if (p.nativeMediumGraphs) {
        if (matrixMlp && !p.enableMatrixAttention())
            return fail();
        if (matrixMlp && p.mediumMatrixAttention && !p.initializeMatrixMlp(mediumWeights)) return fail();
        if (projection && p.mediumMatrixMlp && !p.initializeFusedProjection(mediumWeights)) return fail();
        if (sampled && p.fusedProjection && !p.initializeSampledWarp()) return fail();
        if (residualQkv && p.fusedProjection && !p.initializeResidualQkv(mediumWeights)) return fail();
        if (p.stageEntryQkv && !p.fusedResidualQkv) return fail();
        if (shuffleMlp) {
            if (p.mediumMatrixMlp) p.initializeShuffleMlp();
            try {
                if (!p.initializeMediumTransitions(mediumWeights)) return fail();
            } catch (const std::exception& e) {
                log::error("amd-vfg", std::format("fixed-shape Medium transition initialization: {}", e.what()));
                return fail();
            }
        }
    }
    if (highMatrixAttention && !p.enableMatrixAttention()) return fail();
    if (p.nativeEndpointStem) {
        try {
            using Graph = amd_vfg_detail::MediumGraph;
            if (!checkHr(p.dmlDevice->CreateCommandRecorder(IID_PPV_ARGS(&p.matrixRecorder)), "high graph recorder")) return fail();
            if (p.nativeEndpointStem) {
                if (!p.initializeMediumGraph(p.endpointPasses[0][0], Graph::HighEndpointStem, mediumWeights,
                                             {&p.tImgsPad}, {&p.stemFeatures[0]})) return fail();
                log::info("amd-vfg", "High endpoint convolution cache initialized for adjacent pairs");
            }
        } catch (const std::exception& e) {
            log::error("amd-vfg", std::format("fixed-shape high graph initialization: {}", e.what()));
            return fail();
        }
    }
    if (p.nextHighCoarse.session) {
        if (p.bindHighPredictionPhases()) {
            log::info("amd-vfg", std::format("High {}p {}x next-phase coarse flow on compute queue", targetFlowRes, multiplier));
        } else {
            if (FAILED(p.device->GetDeviceRemovedReason()) || !p.drainGpu()) return fail();
            p.releaseHighPrediction();
            p.drainFence = 0;
            log::warn("amd-vfg", "High coarse bindings unavailable, using primary queue");
        }
    }
    p.ready = true;
    p.failed = false;
    if (p.mediumFusionPreset) log::info("amd-vfg", std::format("RX 9070 XT medium {}x fusion preset initialized", multiplier));
    if (p.bindMotionToStage) log::info("amd-vfg", "High 2x motion projections bound to stage inputs");
    if (p.singleThreadOrtSessions) log::info("amd-vfg", "High 2x DirectML sessions use a single CPU thread per session");
    if (useRx9070XtPreset) log::info("amd-vfg", "RX 9070 XT fixed-shape preset initialized");

    const double initMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - startTime).count();
    log::info("amd-vfg", std::format(
        "VFG DirectML+HLSL ready ({}) vendor={} adapter={} size={}x{} flow={}x{} pad={}x{} format={} maxMult={}X flowShort={}p initMs={:.0f}",
        quality == 1u ? "FGX_Medium" : "FGXEMA32 High",
        context.adapter().vendorIdHex,
        runtime::pathUtf8(fs::path(context.adapter().description)),
        width, height, p.geo.flowW, p.geo.flowH, p.geo.padW, p.geo.padH,
        unsigned(format), multiplier, targetFlowRes, initMs));
    return true;
}

bool VfgAmdDmlBackend::created() const { return impl_ && impl_->ready; }
bool VfgAmdDmlBackend::hasPair() const { return created() && impl_->havePair; }
bool VfgAmdDmlBackend::usesGraphInputHistory() const { return created() && impl_->graphInputHistory; }
bool VfgAmdDmlBackend::failed() const { return impl_ && impl_->failed; }

bool VfgAmdDmlBackend::capture(ID3D12GraphicsCommandList* list,
                               ID3D12Resource* texture,
                               unsigned parity,
                               CaptureMode mode) {
    if (!created()) return false;
    auto& p = *impl_;
    if (p.failed || !list || !texture || parity > 1u) return false;
    if (p.graphInputHistory && texture != p.inputs[parity].Get()) return false;
    const auto desc = texture->GetDesc();
    if (desc.Width != p.width || desc.Height != p.height || desc.Format != p.format) return false;

    p.hasGpuWork = true;
    if (!p.joinMediumPrediction() || !p.joinCoarsePrediction()) { p.failed = true; return false; }
    p.captureSources[parity] = texture;
    p.stemValid[parity] = false;
    if (mode == CaptureMode::ResetPair) p.stemValid.fill(false);
    // Graph-owned parity textures are already shader-readable on this queue.
    if (!p.graphInputHistory) {
        D3D12_RESOURCE_BARRIER b{};
        if (p.inputStates[parity] != D3D12_RESOURCE_STATE_COPY_DEST) {
            transitionBarrier(b, p.inputs[parity].Get(), p.inputStates[parity], D3D12_RESOURCE_STATE_COPY_DEST);
            list->ResourceBarrier(1, &b);
        }
        list->CopyResource(p.inputs[parity].Get(), texture);
        transitionBarrier(b, p.inputs[parity].Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &b);
        p.inputStates[parity] = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    }

    if (mode == CaptureMode::HistoryOnly) {
        p.havePair = false;
        p.haveFrame = true;
        p.backboneValid = false;
        return true;
    }

    const bool canCompare = (mode == CaptureMode::ComparePair) && p.haveFrame;
    // Ensure previous texture is also in NON_PIXEL_SHADER_RESOURCE if comparing
    const unsigned prevIdx = 1u - parity;
    if (!p.graphInputHistory && canCompare && p.inputStates[prevIdx] != D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) {
        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, p.inputs[prevIdx].Get(), p.inputStates[prevIdx], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &b);
        p.inputStates[prevIdx] = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    }

    p.recordShotChange(list, parity, canCompare);

    if (!canCompare) {
        p.haveFrame = true;
        p.havePair = false;
        p.backboneValid = false;
        return true;
    }

    // Record PreprocessCS directly onto caller's command list (zero extra submission)
    ID3D12DescriptorHeap* heaps[] = {p.descHeap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    const bool cachedPyramids = p.cachedPrePso && p.havePair && p.lastPairParity == prevIdx;
    list->SetComputeRootSignature(cachedPyramids ? p.cachedPreRootSig.Get() : p.preRootSig.Get());
    list->SetPipelineState(cachedPyramids ? p.cachedPrePso.Get() : p.prePso.Get());
    if (p.quality == 1u) {
        const uint32_t consts[8] = {
            p.geo.srcW, p.geo.srcH, p.geo.flowW, p.geo.flowH,
            p.geo.padW, p.geo.padH, p.geo.padL, p.geo.padT
        };
        list->SetComputeRoot32BitConstants(0, 8, consts, 0);
        list->SetComputeRootDescriptorTable(1, p.slotGpu(Impl::kPreSlotBase + parity));
        if (cachedPyramids) {
            list->Dispatch(p.geo.padW / 16u, p.geo.padH / 8u, 1u);
        } else {
            list->Dispatch(((p.geo.padW / 4u) + 7u) / 8u, ((p.geo.padH / 4u) + 7u) / 8u, 1u);
        }

        D3D12_RESOURCE_BARRIER uavB[3]{};
        uavB[0].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; uavB[0].UAV.pResource = p.tMedImg1x.res.Get();
        uavB[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; uavB[1].UAV.pResource = p.tMedImg2x.res.Get();
        uavB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; uavB[2].UAV.pResource = p.tMedImg4x.res.Get();
        list->ResourceBarrier(3, uavB);
    } else {
        const uint32_t consts[6] = {p.geo.flowW, p.geo.flowH, p.geo.padW, p.geo.padH, p.geo.padL, p.geo.padT};
        list->SetComputeRoot32BitConstants(0, 6, consts, 0);
        list->SetComputeRootDescriptorTable(1, p.slotGpu(Impl::kPreSlotBase + parity));
        list->Dispatch(((p.geo.padW / 2u) + 15u) / 16u, (p.geo.padH + 15u) / 16u, 2u);

        D3D12_RESOURCE_BARRIER uavB{};
        uavB.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        uavB.UAV.pResource = p.tImgsPad.res.Get();
        list->ResourceBarrier(1, &uavB);
    }

    p.haveFrame = true;
    p.havePair = true;
    p.backboneValid = false;
    p.lastPairParity = parity;
    return true;
}

bool VfgAmdDmlBackend::generate(unsigned parity, unsigned subframe, unsigned multiplier, bool reset,
                                const std::function<void()>& checkpoint) {
    if (!hasPair()) return false;
    auto& p = *impl_;
    if (p.failed || reset || parity != p.lastPairParity ||
        multiplier < 2u || multiplier > p.maxMultiplier || subframe < 1u || subframe >= multiplier) {
        return false;
    }

    const float timestep = float(subframe) / float(multiplier);

    if (p.quality == 1u) {
        const bool predicted = p.prediction && p.backboneValid && p.prediction->parity == parity &&
            p.prediction->subframe == subframe && p.prediction->multiplier == multiplier;
        if (!p.joinMediumPrediction()) { p.failed = true; return false; }
        auto syncMs = [&](const auto& t0) -> double {
            uint64_t f = 0;
            (void)p.signalFence(f, "med-prof");
            (void)p.waitForGpuFence(f, "med-prof");
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        };
        double bbMs = 0.0, s1Ms = 0.0, midMs = 0.0, s2Ms = 0.0;
        const bool firstForPair = !p.backboneValid;
        if (firstForPair) {
            const auto t0 = std::chrono::steady_clock::now();
            auto runMedSeg = [&](size_t idx) -> bool {
                return p.checkOrt(p.rt.ort->RunWithBinding(p.medSegSess[idx], p.runOpts, p.medSegBind[idx]), "RunWithBinding(med_seg)");
            };
            if (p.nativeMediumGraphs) {
                if (!p.runNativeBackbone(checkpoint)) { p.failed = true; return false; }
            } else if (!p.medHlslGelu) {
                for (int b = 0; b < 4; ++b) {
                    if (!runMedSeg(size_t(b)) || !p.dispatchMedWindowAttn(false, uint32_t(b))) { p.failed = true; return false; }
                }
                if (checkpoint) checkpoint();
                for (int b = 0; b < 4; ++b) {
                    if (!runMedSeg(size_t(4 + b)) || !p.dispatchMedWindowAttn(true, uint32_t(b))) { p.failed = true; return false; }
                }
                if (checkpoint) checkpoint();
                if (!runMedSeg(8)) { p.failed = true; return false; }
            } else {
                if (!runMedSeg(0)) { p.failed = true; return false; }
                for (int b = 0; b < 8; ++b) {
                    const bool isA2 = (b >= 4);
                    const uint32_t bi = uint32_t(b & 3);
                    const size_t segA = size_t(1 + b * 2);
                    const size_t segB = segA + 1u;
                    if (!p.dispatchMedWindowAttn(isA2, bi)) { p.failed = true; return false; }
                    const bool blockOk = p.nativeMediumBlocks && bi < 3 ? p.nativeBlock(b) :
                        (runMedSeg(segA) && p.dispatchMedExactGelu(isA2) && runMedSeg(segB));
                    if (!blockOk) {
                        p.failed = true;
                        return false;
                    }
                    if (checkpoint && (b == 1 || b == 3 || b == 5 || b == 7)) checkpoint();
                }
            }
            if (p.profileMedium) bbMs = syncMs(t0);
            p.backboneValid = true;
        }
        if (checkpoint) checkpoint();
        auto* coarseHead = &p.medCoarseHead;
        auto* fineHead = &p.medFineHead;
        const auto phase = std::find(p.headPhases.begin(), p.headPhases.end(), timestep);
        if (p.residentPhases.res && phase != p.headPhases.end()) {
            const auto index = static_cast<size_t>(phase - p.headPhases.begin());
            coarseHead = &p.coarsePhasePasses[index];
            fineHead = &p.finePhasePasses[index];
        } else if (!p.uploadTimestepToGpu(timestep)) { p.failed = true; return false; }

        if (p.residentPhases.res && !checkpoint && !p.profileMedium) {
            uint32_t slot = 0;
            if (!p.acquireMiniSlot(slot)) { p.failed = true; return false; }
            if (predicted) p.recordMediumPrediction(p.tMedStage1);
            else p.recordMatrix(*coarseHead);
            p.recordMedMidWarp(firstForPair);
            p.recordMatrix(*fineHead);
            if (!p.submitMiniSlot(slot) || !p.predictNextCoarse(parity, subframe, multiplier)) { p.failed = true; return false; }
            return true;
        }

        const auto t1 = std::chrono::steady_clock::now();
        if (predicted) {
            uint32_t slot = 0;
            if (!p.acquireMiniSlot(slot)) { p.failed = true; return false; }
            p.recordMediumPrediction(p.tMedStage1);
            if (!p.submitMiniSlot(slot)) { p.failed = true; return false; }
        } else if (!(p.nativeMediumGraphs ? p.runMediumGraph(*coarseHead) : p.checkOrt(p.rt.ort->RunWithBinding(p.medS1Session, p.runOpts, p.medS1Binding), "RunWithBinding(med_s1)"))) {
            p.failed = true;
            return false;
        }
        if (p.profileMedium) s1Ms = syncMs(t1);
        if (checkpoint) checkpoint();

        const auto t2 = std::chrono::steady_clock::now();
        if (!p.dispatchMedMidWarp(firstForPair)) { p.failed = true; return false; }
        if (p.profileMedium) midMs = syncMs(t2);
        if (checkpoint) checkpoint();

        const auto t3 = std::chrono::steady_clock::now();
        if (!(p.nativeMediumGraphs ? p.runMediumGraph(*fineHead) : p.checkOrt(p.rt.ort->RunWithBinding(p.medS2Session, p.runOpts, p.medS2Binding), "RunWithBinding(med_s2)"))) {
            p.failed = true;
            return false;
        }
        if (p.profileMedium) {
            s2Ms = syncMs(t3);
            log::info("amd-vfg", std::format("MED_PROFILE sub={}/{} bb={:.2f}ms s1={:.2f}ms mid={:.2f}ms s2={:.2f}ms",
                subframe, multiplier, bbMs, s1Ms, midMs, s2Ms));
        }
        if (!p.predictNextCoarse(parity, subframe, multiplier)) { p.failed = true; return false; }
        return true;
    }

    // Run 9-segment hybrid backbone ONCE per pair (subframe 1); reuse cached GPU features for subframes 2..M-1!
    if (!p.backboneValid) {
        if ((p.stemSession || p.nativeEndpointStem) && (!p.computeStem(1u-parity,0) || !p.computeStem(parity,1))) {
            p.failed=true; return false;
        }
        auto runSeg = [&](int idx) -> bool {
            if (p.fusedDepthwise && idx > 0) {
                const auto block = unsigned(idx - 1);
                if (!p.checkOrt(p.rt.ort->RunWithBinding(p.prefixSessions[block], p.runOpts, p.prefixBindings[block]),
                                "RunWithBinding(bb_prefix)") || !p.dispatchDepthwise(block)) return false;
            }
            auto* binding = (idx==0 && p.reverseStemTail && parity==1) ? p.reverseStemTail : p.bbSegBind[idx];
            return p.checkOrt(p.rt.ort->RunWithBinding(p.bbSegSess[idx], p.runOpts, binding), "RunWithBinding(bb_seg)");
        };
        for (int b = 0; b < 4; ++b) {
            if (!runSeg(b) || !p.dispatchWindowCrossAttn(false, uint32_t(b))) { p.failed = true; return false; }
            if (checkpoint && b == 1) checkpoint();
        }
        if (checkpoint) checkpoint();
        for (int b = 0; b < 4; ++b) {
            if (!runSeg(4 + b) || !p.dispatchWindowCrossAttn(true, uint32_t(b))) { p.failed = true; return false; }
            if (checkpoint && b == 1) checkpoint();
        }
        if (checkpoint) checkpoint();
        if (!runSeg(8)) { p.failed = true; return false; }
        p.backboneValid = true;
    }

    if (checkpoint) checkpoint();
    const auto& pending = p.nextHighCoarse;
    const bool usePrediction = pending.subframe == subframe && pending.multiplier == multiplier && pending.parity == parity;
    if (!p.joinCoarsePrediction() || !p.uploadTimestepToGpu(timestep)) { p.failed = true; return false; }
    if (usePrediction) {
        uint32_t slot = 0;
        if (!p.acquireMiniSlot(slot)) { p.failed = true; return false; }
        p.recordPredictedCoarse();
        if (!p.submitMiniSlot(slot)) { p.failed = true; return false; }
    } else if (!p.checkOrt(p.rt.ort->RunWithBinding(p.fb0Session, p.runOpts, p.fb0Binding), "RunWithBinding(flow_b0)")) {
        p.failed = true;
        return false;
    }
    if (checkpoint) checkpoint();
    if (!p.dispatchFlowMidWarp() || !p.predictHighCoarse(parity, subframe, multiplier) ||
        !p.checkOrt(p.rt.ort->RunWithBinding(p.fb1Session, p.runOpts, p.fb1Binding), "RunWithBinding(flow_b1)")) {
        p.failed = true;
        return false;
    }
    return true;
}

bool VfgAmdDmlBackend::copyOutput(ID3D12GraphicsCommandList* list,
                                  ID3D12Resource* outputTexture,
                                  unsigned parity,
                                  bool reset) {
    if (!created()) return false;
    auto& p = *impl_;
    if (p.failed || !list || !outputTexture || parity > 1u) return false;
    const auto desc = outputTexture->GetDesc();
    if (desc.Width != p.width || desc.Height != p.height || desc.Format != p.format) return false;

    const uint32_t mergeSlot = p.resolveMergeSlot(outputTexture, parity, reset);
    if (mergeSlot == UINT32_MAX) { p.failed = true; return false; }

    ID3D12Resource* outBuf0 = (p.quality == 1u) ? p.tMedStage2.res.Get() : p.tFlow.res.Get();
    ID3D12Resource* outBuf1 = (p.quality == 1u) ? p.tMedStage1.res.Get() : p.tMask.res.Get();

    // Transition flow/mask (or stage2/stage1) UAV -> SRV (and cutResults PREDICATION -> SRV for subframes 2..M-1)
    std::array<D3D12_RESOURCE_BARRIER, 3> preB{};
    UINT preCount = 2;
    transitionBarrier(preB[0], outBuf0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    transitionBarrier(preB[1], outBuf1, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if (p.cutState != D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) {
        transitionBarrier(preB[2], p.cutResults.Get(), p.cutState, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        p.cutState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        preCount = 3;
    }
    list->ResourceBarrier(preCount, preB.data());

    ID3D12DescriptorHeap* heaps[] = {p.descHeap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    if (p.packMediumFields || p.sampleHighFields) p.recordPackFields(list);
    list->SetComputeRootSignature(p.mergeRootSig.Get());
    list->SetPipelineState(p.mergePso.Get());
    const uint32_t consts[10] = {
        p.geo.srcW, p.geo.srcH, p.geo.flowW, p.geo.flowH,
        p.geo.padW, p.geo.padH, p.geo.padL, p.geo.padT,
        parity, reset ? 1u : 0u
    };
    list->SetComputeRoot32BitConstants(0, 10, consts, 0);
    list->SetComputeRootDescriptorTable(1, p.slotGpu(mergeSlot));
    list->Dispatch((p.width + 15u) / 16u, (p.height + 15u) / 16u, 1u);

    // Restore flow/mask (or stage2/stage1) to UAV, emit UAV barrier on outputTexture, and put cutResults in PREDICATION
    // for downstream BorderGuard / FgAntiFlicker passes.
    std::array<D3D12_RESOURCE_BARRIER, 4> postB{};
    transitionBarrier(postB[0], outBuf0, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    transitionBarrier(postB[1], outBuf1, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    postB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[2].UAV.pResource = outputTexture;
    transitionBarrier(postB[3], p.cutResults.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_PREDICATION);
    list->ResourceBarrier(4, postB.data());
    if (p.packMediumFields || p.sampleHighFields)
        p.transitionPackedFields(list, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
    p.cutState = D3D12_RESOURCE_STATE_PREDICATION;
    return true;
}

ID3D12Resource* VfgAmdDmlBackend::shotChangeResults() const {
    return created() ? impl_->cutResults.Get() : nullptr;
}

void VfgAmdDmlBackend::reset() {
    if (!impl_) return;
    impl_->stemValid.fill(false);
    impl_->haveFrame = false;
    impl_->havePair = false;
    impl_->backboneValid = false;
}

void VfgAmdDmlBackend::shutdown() {
    if (!impl_) return;
    if (impl_->drainGpu() || impl_->canReleaseGpuResources()) {
        impl_->releaseResources();
        impl_.reset();
        return;
    }
    log::error("amd-vfg", "Queue drain failed with work still in flight. Retaining AMD VFG GPU resources.");
    Impl::reapDeferred(impl_.release());
}

#else

bool VfgAmdDmlBackend::compiledIn() { return false; }
struct VfgAmdDmlBackend::Impl {};
VfgAmdDmlBackend::VfgAmdDmlBackend() = default;
VfgAmdDmlBackend::~VfgAmdDmlBackend() = default;
bool VfgAmdDmlBackend::initialize(gfx::D3D12DeviceContext&, ID3D12CommandQueue*, const std::wstring&, unsigned, unsigned, DXGI_FORMAT, unsigned, unsigned, unsigned) {
    log::error("amd-vfg", "AMD VFG DirectML unavailable: configure VEYRA_ORT_DML_ROOT");
    return false;
}
bool VfgAmdDmlBackend::created() const { return false; }
bool VfgAmdDmlBackend::initialize(gfx::D3D12DeviceContext& context, ID3D12CommandQueue* queue,
                                  const std::wstring& root, unsigned width, unsigned height, DXGI_FORMAT format,
                                  unsigned multiplier, unsigned flowResolution, unsigned quality, const std::array<ID3D12Resource*, 2>&) {
    return initialize(context, queue, root, width, height, format, multiplier, flowResolution, quality);
}
bool VfgAmdDmlBackend::usesGraphInputHistory() const { return false; }
bool VfgAmdDmlBackend::hasPair() const { return false; }
bool VfgAmdDmlBackend::failed() const { return false; }
bool VfgAmdDmlBackend::capture(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned, CaptureMode) { return false; }
bool VfgAmdDmlBackend::generate(unsigned, unsigned, unsigned, bool, const std::function<void()>&) { return false; }
bool VfgAmdDmlBackend::copyOutput(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned, bool) { return false; }
ID3D12Resource* VfgAmdDmlBackend::shotChangeResults() const { return nullptr; }
void VfgAmdDmlBackend::reset() {}
void VfgAmdDmlBackend::shutdown() {}

#endif

} // namespace veyra::pipeline
