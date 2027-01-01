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
#include "VfgDmlGraphBuilder.h"
#include "VfgEma32OnnxBuilder.h"
#include "VfgMediumOnnxBuilder.h"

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

#ifdef VEYRA_HAS_VFG_AMD_DML
#include <DirectML.h>
#include <onnxruntime_c_api.h>
#include <dml_provider_factory.h>
#endif

namespace veyra::pipeline {
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kAmdVendorId = 0x1002u;
constexpr uint32_t kNvidiaVendorId = 0x10DEu;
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
    ID3D12Resource* hudLayout = nullptr;
    bool operator==(const MergeSlotKey&) const = default;
};

struct MergeSlotKeyHash {
    size_t operator()(const MergeSlotKey& k) const noexcept {
        return std::hash<void*>{}(k.output) ^ std::hash<void*>{}(k.hudLayout) ^
               (size_t(k.mode) * 0x9e3779b97f4a7c15ull);
    }
};

struct NativeOpExec {
    ComPtr<IDMLCompiledOperator> op;
    ComPtr<IDMLBindingTable> bindingTable;
    uint32_t descOffset = 0;
    uint32_t descCount = 0;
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
    bool useNativeDml = false;
    bool useAsyncCoarse = false;
    ComPtr<IDMLCommandRecorder> dmlRecorder;
    ComPtr<IDMLCommandRecorder> asyncDmlRecorder;
    ComPtr<ID3D12Resource> dmlPersistentBuf;
    ComPtr<ID3D12Resource> dmlTempBuf;
    ComPtr<ID3D12Resource> dmlTempBufAsync;
    ComPtr<ID3D12Resource> dmlStaticConstBuf;
    uint64_t dmlTempBytes = 0;
    uint64_t dmlTempAsyncBytes = 0;
    uint32_t dmlDescTotal = 0;

    // Native DirectML compiled operators & pre-bound tables (zero ORT on hot path)
    NativeOpExec dmlMedStem;
    std::array<NativeOpExec, 8> dmlMedBlockA;
    std::array<NativeOpExec, 8> dmlMedBlockB;
    NativeOpExec dmlMedStage1;
    std::array<NativeOpExec, 2> dmlMedStage1Async; // [coarseSlot] on async compute queue
    NativeOpExec dmlMedStage2;

    std::array<NativeOpExec, 2> dmlHighStem;       // [0]=slot0, [1]=slot1 (shared op, 2 binding tables)
    std::array<NativeOpExec, 8> dmlHighBlockA;     // b4.0..3 + b5.0..3 post-attn + LN2 + fc1
    std::array<NativeOpExec, 8> dmlHighBlockB;     // b4.0..3 + b5.0..3 fc2 + res + next pre-attn / ps
    std::array<NativeOpExec, 2> dmlHighFlowB0;     // [0]=parity0, [1]=parity1 (direct -> tB0Out[0])
    std::array<NativeOpExec, 4> dmlHighFlowB0Async;// [parity*2 + coarseSlot] on async compute queue
    NativeOpExec dmlHighFlowB1;

    // High cached endpoint buffers (per parity slot 0/1)
    std::array<DmlTensorBuf, 2> tImgSlot;
    std::array<DmlTensorBuf, 2> tHighStemXn1;
    std::array<DmlTensorBuf, 2> tHighStemQkv;
    std::array<bool, 2> highImgValid{false, false};
    std::array<bool, 2> highStemValid{false, false};

    OrtMemoryInfo* dmlMemInfo = nullptr;
    OrtRunOptions* runOpts = nullptr;
    bool ortGraphReplay = false;
    std::array<OrtSession*, 9> bbSegSess{};
    std::array<OrtIoBinding*, 9> bbSegBind{};
    OrtSession* fb0Session = nullptr;
    OrtSession* fb1Session = nullptr;
    OrtIoBinding* fb0Binding = nullptr;
    OrtIoBinding* fb1Binding = nullptr;

    // FGX_Medium (quality == 1) sessions & bindings
    bool medHlslGelu = false;
    std::vector<OrtSession*> medSegSess;
    std::vector<OrtIoBinding*> medSegBind;
    OrtSession* medS1Session = nullptr;
    OrtSession* medS2Session = nullptr;
    OrtIoBinding* medS1Binding = nullptr;
    OrtIoBinding* medS2Binding = nullptr;

    // Input pair textures & GPU shot-change predication buffer
    std::array<ComPtr<ID3D12Resource>, 2> inputs;
    std::array<ComPtr<ID3D12Resource>, 2> captureSources;
    std::array<D3D12_RESOURCE_STATES, 2> inputStates{D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON};
    ComPtr<ID3D12Resource> cutResults;
    D3D12_RESOURCE_STATES cutState = D3D12_RESOURCE_STATE_COMMON;

    // Zero-copy D3D12 <-> DirectML FP16 tensors (High FGXEMA32)
    DmlTensorBuf tImgsPad;
    DmlTensorBuf tB4Mot, tB4App, tB5Mot, tB5App;
    DmlTensorBuf tTimestep, tTimestepAsync;
    std::array<DmlTensorBuf, 2> tB0Out;
    DmlTensorBuf tB1Extra, tB1Out;
    DmlTensorBuf tFlow, tMask;

    // Zero-copy D3D12 <-> DirectML FP16 tensors (Medium FGX_Medium)
    DmlTensorBuf tMedImg1x, tMedImg2x, tMedImg4x;
    DmlTensorBuf tMedAttn1Ps, tMedAttn2Ps;
    std::array<DmlTensorBuf, 2> tMedStage1;
    DmlTensorBuf tMedMidWarp, tMedStage2;
    std::array<DmlTensorBuf, 2> tMedA1X, tMedA2X;
    DmlTensorBuf tMedA1Qkv, tMedA1Attn, tMedA1Mlp;
    DmlTensorBuf tMedA2Qkv, tMedA2Attn, tMedA2Mlp;
    std::array<StaticGpuBuf, 4> medA1Rpb, medA2Rpb;

    uint32_t b4NW = 0, b4Hp = 0, b4Wp = 0, b4PadL = 0, b4PadT = 0, b4NWx = 0;
    uint32_t b5NW = 0, b5Hp = 0, b5Wp = 0, b5PadL = 0, b5PadT = 0, b5NWx = 0;
    std::array<DmlTensorBuf, 2> tB4Xn1, tB5Xn1;
    DmlTensorBuf tB4Qkv, tB4AppWin, tB4MotDiff, tB4MlpIn, tB4MlpOut;
    DmlTensorBuf tB5Qkv, tB5AppWin, tB5MotDiff, tB5MlpIn, tB5MlpOut;
    std::array<DmlTensorBuf, 4> tB4MotAcc, tB5MotAcc;

    // Static Flash-LDS WindowCrossAttn & NHWC DWConv+GELU lookup tables
    std::array<StaticGpuBuf, 2> b4MaskBuf, b5MaskBuf;
    std::array<StaticGpuBuf, 4> b4CorBuf, b5CorBuf;
    std::array<StaticGpuBuf, 4> b4QkvPadBuf, b5QkvPadBuf;
    std::array<StaticGpuBuf, 4> b4DwWbBuf, b5DwWbBuf;

    // Precompiled DXIL HLSL compute pipelines
    ComPtr<ID3D12RootSignature> preRootSig, attnRootSig, medGeluRootSig, highDwRootSig, midWarpRootSig, mergeRootSig, cutRootSig;
    ComPtr<ID3D12PipelineState> prePso, attnPso, medGeluPso, highDwPso, midWarpPso, mergePso, cutPso;

    // Fixed static shader-visible descriptor heap (ZERO per-frame overwrites!)
    // Layout (up to 6 SRVs and 1 UAV per slot):
    //   [0..3]   Preprocess (4 pair modes: (0,1), (1,0), (0,0), (1,1))
    //   [4..5]   ShotChange (parity 0: prev=1 curr=0; parity 1: prev=0 curr=1)
    //   [6..9]   WindowCrossAttn Stage 4 / MedWindowAttn Stage 1 (b=0..3)
    //   [10..13] WindowCrossAttn Stage 5 / MedWindowAttn Stage 2 (b=0..3)
    //   [14..17] FlowMidWarpSlot (parity*2 + coarseSlot) / MedMidWarp (coarseSlot 0..1) / ORT MidWarp
    //   [18..21] HighDwGelu Stage 4 (b=0..3) / [18..19] MedExactGelu Stage 1/2
    //   [22..25] HighDwGelu Stage 5 (b=0..3)
    //   [26..121] FinalMerge (up to 96 permanent (outputTex, pairMode+coarseSlot) slots)
    static constexpr uint32_t kDescsPerSlot = 7u;
    static constexpr uint32_t kPreSlotBase = 0u;
    static constexpr uint32_t kCutSlotBase = 4u;
    static constexpr uint32_t kAttn4SlotBase = 6u;
    static constexpr uint32_t kAttn5SlotBase = 10u;
    static constexpr uint32_t kMidWarpSlot = 14u;
    static constexpr uint32_t kMedGeluA1Slot = 18u;
    static constexpr uint32_t kMedGeluA2Slot = 19u;
    static constexpr uint32_t kHighDw4SlotBase = 18u;
    static constexpr uint32_t kHighDw5SlotBase = 22u;
    static constexpr uint32_t kMergeSlotBase = 26u;
    static constexpr uint32_t kMaxMergeSlots = 96u;
    static constexpr uint32_t kTotalDescSlots = kMergeSlotBase + kMaxMergeSlots;

    ComPtr<ID3D12DescriptorHeap> descHeap;
    DescriptorStager stager;
    uint32_t descStride = 0;
    struct MergeSlot {
        uint32_t index;
        ComPtr<ID3D12Resource> output;
        ComPtr<ID3D12Resource> hudLayout;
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

    // Dedicated async compute queue for bit-exact 3X/4X coarse-flow lookahead overlap
    static constexpr uint32_t kAsyncRingSlots = 16u;
    ComPtr<ID3D12CommandQueue> asyncQueue;
    std::array<ComPtr<ID3D12CommandAllocator>, kAsyncRingSlots> asyncAllocs;
    std::array<uint64_t, kAsyncRingSlots> asyncFences{};
    ComPtr<ID3D12GraphicsCommandList> asyncList;
    ComPtr<ID3D12Resource> tUploadAsyncBuf;
    uint8_t* tUploadAsyncMapped = nullptr;
    uint32_t asyncCursor = 0;
    ComPtr<ID3D12Fence> asyncSyncFence; // Direct -> Async
    ComPtr<ID3D12Fence> asyncDoneFence; // Async -> Direct
    HANDLE asyncFenceEvent = nullptr;
    uint64_t asyncSyncVal = 0;
    uint64_t asyncDoneVal = 0;
    bool asyncTimestepUploaded = false;
    uint16_t asyncLastTimestepHalf = 0u;
    bool asyncPending = false;
    unsigned asyncPendingParity = 0u;
    unsigned asyncPendingSub = 0u;
    unsigned asyncPendingMult = 0u;
    uint32_t asyncPendingSlot = 0u;
    uint64_t asyncPendingFence = 0u;
    uint32_t lastCoarseSlot = 0u;

    ComPtr<ID3D12Fence> fence;
    HANDLE fenceEvent = nullptr;
    uint64_t fenceVal = 0;
    uint64_t drainFence = 0;
    bool hasGpuWork = false;
    Impl* deferredNext = nullptr;

    // Optional per-op GPU timestamp profiler (enabled only when VEYRA_VFG_DML_PROFILE=1)
    bool profileOps = false;
    static constexpr uint32_t kMaxProfStamps = 128u;
    ComPtr<ID3D12QueryHeap> profHeap;
    ComPtr<ID3D12Resource> profReadback;
    uint64_t profFreq = 0;
    uint32_t profFrameCounter = 0;
    std::vector<const char*> profLabels;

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

    bool waitForFenceObject(ID3D12Fence* f, HANDLE ev, uint64_t target, const char* operation) {
        if (!f || target == 0) return true;
        const auto completed = f->GetCompletedValue();
        if (completed != UINT64_MAX && completed >= target) return true;
        DWORD wait = WAIT_FAILED;
        if (completed != UINT64_MAX) {
            if (!checkHr(f->SetEventOnCompletion(target, ev), "SetEventOnCompletion")) return false;
            wait = gfx::detail::waitForFenceEvent(device.Get(), f, ev, target, 10000);
            if (wait == WAIT_OBJECT_0) return true;
        }
        log::error("amd-vfg", std::format("{} fence={} completed={} wait={} removedReason=0x{:08X}",
            operation, target, f->GetCompletedValue(), wait, unsigned(device->GetDeviceRemovedReason())));
        return false;
    }

    bool waitForGpuFence(uint64_t target, const char* operation) {
        return waitForFenceObject(fence.Get(), fenceEvent, target, operation);
    }

    bool canReleaseGpuResources() const {
        if (!hasGpuWork) return true;
        if (FAILED(device->GetDeviceRemovedReason())) return true;
        const auto completed = fence->GetCompletedValue();
        if (completed == UINT64_MAX) return true;
        const bool directDone = (drainFence != 0 && completed >= drainFence);
        bool asyncDone = true;
        if (asyncDoneFence && asyncDoneVal > 0) {
            const auto ac = asyncDoneFence->GetCompletedValue();
            asyncDone = (ac == UINT64_MAX || ac >= asyncDoneVal);
        }
        return directDone && asyncDone;
    }

    bool drainGpu() {
        if (canReleaseGpuResources()) return true;
        if (!drainFence && !signalFence(drainFence, "Signal AMD VFG drain fence")) return false;
        const bool okDirect = waitForGpuFence(drainFence, "AMD VFG drain");
        const bool okAsync = (!asyncDoneFence || asyncDoneVal == 0) ||
            waitForFenceObject(asyncDoneFence.Get(), asyncFenceEvent, asyncDoneVal, "AMD VFG async drain");
        return (okDirect && okAsync) || canReleaseGpuResources();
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
            if (!item->canReleaseGpuResources() && !item->drainFence)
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
        if (rt.ort) {
            for (auto& b : bbSegBind) { if (b) { rt.ort->ReleaseIoBinding(b); b = nullptr; } }
            for (auto& b : medSegBind) { if (b) { rt.ort->ReleaseIoBinding(b); b = nullptr; } }
            medSegBind.clear();
            if (fb0Binding) { rt.ort->ReleaseIoBinding(fb0Binding); fb0Binding = nullptr; }
            if (fb1Binding) { rt.ort->ReleaseIoBinding(fb1Binding); fb1Binding = nullptr; }
            if (medS1Binding) { rt.ort->ReleaseIoBinding(medS1Binding); medS1Binding = nullptr; }
            if (medS2Binding) { rt.ort->ReleaseIoBinding(medS2Binding); medS2Binding = nullptr; }
            if (runOpts) { rt.ort->ReleaseRunOptions(runOpts); runOpts = nullptr; }
        }

        freeTensor(tImgsPad);
        for (auto& t : tImgSlot) freeTensor(t);
        for (auto& t : tHighStemXn1) freeTensor(t);
        for (auto& t : tHighStemQkv) freeTensor(t);
        dmlMedStem = {};
        for (auto& o : dmlMedBlockA) o = {};
        for (auto& o : dmlMedBlockB) o = {};
        dmlMedStage1 = {};
        for (auto& o : dmlMedStage1Async) o = {};
        dmlMedStage2 = {};
        for (auto& o : dmlHighStem) o = {};
        for (auto& o : dmlHighBlockA) o = {};
        for (auto& o : dmlHighBlockB) o = {};
        for (auto& o : dmlHighFlowB0) o = {};
        for (auto& o : dmlHighFlowB0Async) o = {};
        dmlHighFlowB1 = {};
        dmlPersistentBuf.Reset();
        dmlTempBuf.Reset();
        dmlTempBufAsync.Reset();
        dmlStaticConstBuf.Reset();
        dmlRecorder.Reset();
        asyncDmlRecorder.Reset();
        dmlTempBytes = 0;
        dmlTempAsyncBytes = 0;
        dmlDescTotal = 0;
        freeTensor(tB4Mot); freeTensor(tB4App); freeTensor(tB5Mot); freeTensor(tB5App);
        freeTensor(tTimestep); freeTensor(tTimestepAsync);
        for (auto& t : tB0Out) freeTensor(t);
        freeTensor(tB1Extra); freeTensor(tB1Out);
        freeTensor(tFlow); freeTensor(tMask);
        freeTensor(tMedImg1x); freeTensor(tMedImg2x); freeTensor(tMedImg4x);
        freeTensor(tMedAttn1Ps); freeTensor(tMedAttn2Ps);
        for (auto& t : tMedStage1) freeTensor(t);
        freeTensor(tMedMidWarp); freeTensor(tMedStage2);
        for (auto& t : tMedA1X) freeTensor(t);
        for (auto& t : tMedA2X) freeTensor(t);
        freeTensor(tMedA1Qkv); freeTensor(tMedA1Attn); freeTensor(tMedA1Mlp);
        freeTensor(tMedA2Qkv); freeTensor(tMedA2Attn); freeTensor(tMedA2Mlp);
        for (auto& s : medA1Rpb) s.res.Reset();
        for (auto& s : medA2Rpb) s.res.Reset();
        for (auto& t : tB4Xn1) freeTensor(t);
        freeTensor(tB4Qkv); freeTensor(tB4AppWin); freeTensor(tB4MotDiff); freeTensor(tB4MlpIn); freeTensor(tB4MlpOut);
        for (auto& t : tB4MotAcc) freeTensor(t);
        for (auto& t : tB5Xn1) freeTensor(t);
        freeTensor(tB5Qkv); freeTensor(tB5AppWin); freeTensor(tB5MotDiff); freeTensor(tB5MlpIn); freeTensor(tB5MlpOut);
        for (auto& t : tB5MotAcc) freeTensor(t);

        for (auto& s : b4MaskBuf) s.res.Reset();
        for (auto& s : b5MaskBuf) s.res.Reset();
        for (auto& s : b4CorBuf) s.res.Reset();
        for (auto& s : b5CorBuf) s.res.Reset();
        for (auto& s : b4QkvPadBuf) s.res.Reset();
        for (auto& s : b5QkvPadBuf) s.res.Reset();
        for (auto& s : b4DwWbBuf) s.res.Reset();
        for (auto& s : b5DwWbBuf) s.res.Reset();

        if (rt.ort) {
            for (auto& s : bbSegSess) { if (s) { rt.ort->ReleaseSession(s); s = nullptr; } }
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
        if (tUploadAsyncBuf && tUploadAsyncMapped) { tUploadAsyncBuf->Unmap(0, nullptr); tUploadAsyncMapped = nullptr; }
        tUploadAsyncBuf.Reset();
        staticUpload.Reset();
        miniList.Reset();
        for (auto& a : miniAllocs) a.Reset();
        asyncList.Reset();
        for (auto& a : asyncAllocs) a.Reset();
        asyncSyncFence.Reset();
        asyncDoneFence.Reset();
        if (asyncFenceEvent) { CloseHandle(asyncFenceEvent); asyncFenceEvent = nullptr; }
        asyncQueue.Reset();
        mergeSlots.clear();
        descHeap.Reset();
        prePso.Reset(); preRootSig.Reset();
        attnPso.Reset(); attnRootSig.Reset();
        medGeluPso.Reset(); medGeluRootSig.Reset();
        highDwPso.Reset(); highDwRootSig.Reset();
        midWarpPso.Reset(); midWarpRootSig.Reset();
        mergePso.Reset(); mergeRootSig.Reset();
        cutPso.Reset(); cutRootSig.Reset();
        for (auto& tex : inputs) tex.Reset();
        for (auto& source : captureSources) source.Reset();
        cutResults.Reset();
        fence.Reset();
        profHeap.Reset();
        profReadback.Reset();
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
        if (useNativeDml) return true;
        if (!checkOrt(rt.dml->CreateGPUAllocationFromD3DResource(out.res.Get(), &out.dmlAlloc), "CreateGPUAllocationFromD3DResource"))
            return false;
        return checkOrt(rt.ort->CreateTensorWithDataAsOrtValue(
            dmlMemInfo, out.dmlAlloc, size_t(out.tensorBytes), shape.data(), shape.size(),
            ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16, &out.val), "CreateTensorWithDataAsOrtValue");
    }

    bool createSessionFromBytes(const char* tag, const std::vector<uint8_t>& bytes, OrtSession*& outSession) {
        auto tryCreate = [&](bool noFusion) -> bool {
            OrtSessionOptions* opts = nullptr;
            if (!checkOrt(rt.ort->CreateSessionOptions(&opts), "CreateSessionOptions")) return false;
            auto cleanup = [&]() { if (opts) rt.ort->ReleaseSessionOptions(opts); };
            if (!checkOrt(rt.ort->DisableMemPattern(opts), "DisableMemPattern") ||
                !checkOrt(rt.ort->SetSessionExecutionMode(opts, ORT_SEQUENTIAL), "SetSessionExecutionMode") ||
                !checkOrt(rt.ort->SetSessionGraphOptimizationLevel(opts, ORT_ENABLE_ALL), "SetSessionGraphOptimizationLevel")) {
                cleanup(); return false;
            }
            if (ortGraphReplay && !checkOrt(rt.ort->AddSessionConfigEntry(opts, "ep.dml.enable_graph_capture", "1"),
                                            "Enable DirectML graph capture")) {
                cleanup(); return false;
            }
            if (noFusion) {
                if (OrtStatus* st = rt.ort->AddSessionConfigEntry(opts, "ep.dml.disable_graph_fusion", "1"))
                    rt.ort->ReleaseStatus(st);
            }
            if (!checkOrt(rt.dml->SessionOptionsAppendExecutionProvider_DML1(opts, dmlDevice.Get(), queue.Get()),
                          "SessionOptionsAppendExecutionProvider_DML1")) {
                cleanup(); return false;
            }
            const std::string op = std::format("CreateSessionFromArray({})", tag);
            const bool ok = checkOrt(rt.ort->CreateSessionFromArray(rt.env, bytes.data(), bytes.size(), opts, &outSession), op.c_str());
            cleanup();
            return ok;
        };
        if (tryCreate(false)) return true;
        if (ortGraphReplay) return false;
        log::warn("amd-vfg", std::format("retrying session {} without DML graph fusion", tag));
        return tryCreate(true);
    }

    // Each session has fixed shapes and owns the same bound GPU buffers for its
    // entire lifetime. Record once while the graph is being built. Repeated
    // ordinary fused runs on ORT 1.24.4 retain queue references every frame.
    // The first call also compiles the graph and must stay off the live path.
    bool primeOrtGraphs() {
        // Fresh committed tensors (HEAP_FLAG_NONE) are zeroed. Outputs here
        // are scratch only; neither the source history nor the pair is valid.
        // All work uses the same direct queue as subsequent preprocessing.
        hasGpuWork = true;
        const auto prime = [&](OrtSession* session, OrtIoBinding* binding) {
            return checkOrt(rt.ort->RunWithBinding(session, runOpts, binding), "Prime DirectML graph");
        };
        if (quality == 1u) {
            for (size_t i = 0; i < medSegSess.size(); ++i)
                if (!prime(medSegSess[i], medSegBind[i])) return false;
            return prime(medS1Session, medS1Binding) && prime(medS2Session, medS2Binding);
        }
        for (size_t i = 0; i < bbSegSess.size(); ++i)
            if (!prime(bbSegSess[i], bbSegBind[i])) return false;
        return prime(fb0Session, fb0Binding) && prime(fb1Session, fb1Binding);
    }

    bool createPipelineFromDxil(const char* dxilName, uint32_t numConsts, uint32_t numSrvs, uint32_t numUavs,
                                bool linearSampler, ComPtr<ID3D12RootSignature>& outSig, ComPtr<ID3D12PipelineState>& outPso) {
        std::vector<uint8_t> cs;
        if (!loadShaderBytes(dxilName, cs)) return false;

        D3D12_DESCRIPTOR_RANGE1 ranges[2]{};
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

    bool uploadStaticBuffer(const void* data, uint64_t byteSize, StaticGpuBuf& out) {
        out.alignedBytes = alignUp(std::max<uint64_t>(byteSize, 4u), 256u);
        D3D12_HEAP_PROPERTIES defHp{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = out.alignedBytes; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
        rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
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
        transitionBarrier(b, out.res.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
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

    void recordUavBarrier(ID3D12GraphicsCommandList* list) const {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        b.UAV.pResource = nullptr;
        list->ResourceBarrier(1, &b);
    }

    void recordDmlDispatch(ID3D12GraphicsCommandList* list, const NativeOpExec& exec) const {
        dmlRecorder->RecordDispatch(list, exec.op.Get(), exec.bindingTable.Get());
        recordUavBarrier(list);
    }

    void recordTimestepUpload(ID3D12GraphicsCommandList* list, uint32_t slot, float timestep) {
        const uint16_t h = floatToHalf(timestep);
        if (timestepUploaded && h == lastTimestepHalf) return;
        const uint64_t srcOff = uint64_t(slot) * 256u;
        const uint32_t packed = uint32_t(h);
        std::memcpy(tUploadMapped + srcOff, &packed, sizeof(packed));

        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, tTimestep.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
        list->ResourceBarrier(1, &b);
        list->CopyBufferRegion(tTimestep.res.Get(), 0, tUploadBuf.Get(), srcOff, 4u);
        transitionBarrier(b, tTimestep.res.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->ResourceBarrier(1, &b);
        timestepUploaded = true;
        lastTimestepHalf = h;
    }

    void recordWindowCrossAttnCompact(ID3D12GraphicsCommandList* list, bool isStage5, uint32_t blockIdx) const {
        const DmlTensorBuf& qkvBuf = isStage5 ? tB5Qkv : tB4Qkv;
        const DmlTensorBuf& appBuf = isStage5 ? tB5AppWin : tB4AppWin;
        const DmlTensorBuf& motBuf = isStage5 ? tB5MotDiff : tB4MotDiff;
        const uint32_t H        = isStage5 ? (geo.padH / 16u) : (geo.padH / 8u);
        const uint32_t W        = isStage5 ? (geo.padW / 16u) : (geo.padW / 8u);
        const uint32_t padL     = isStage5 ? b5PadL : b4PadL;
        const uint32_t padT     = isStage5 ? b5PadT : b4PadT;
        const uint32_t Hp       = isStage5 ? b5Hp : b4Hp;
        const uint32_t Wp       = isStage5 ? b5Wp : b4Wp;
        const uint32_t nWx      = isStage5 ? b5NWx : b4NWx;
        const uint32_t nW       = isStage5 ? b5NW : b4NW;
        const uint32_t shift    = (blockIdx & 1u) ? 3u : 0u;
        const uint32_t C        = isStage5 ? 512u : 256u;
        const uint32_t numHeads = isStage5 ? 16u  : 8u;
        const uint32_t md       = isStage5 ? 128u : 64u;
        const uint32_t descSlot = (isStage5 ? kAttn5SlotBase : kAttn4SlotBase) + blockIdx;

        D3D12_RESOURCE_BARRIER preB{};
        transitionBarrier(preB, qkvBuf.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &preB);

        list->SetComputeRootSignature(attnRootSig.Get());
        list->SetPipelineState(attnPso.Get());
        const uint32_t consts[10] = {H, W, padL, padT, Hp, Wp, nWx, shift, C, md};
        list->SetComputeRoot32BitConstants(0, 10, consts, 0);
        list->SetComputeRootDescriptorTable(1, slotGpu(descSlot));
        list->Dispatch(numHeads, nW, 2u);

        D3D12_RESOURCE_BARRIER postB[3]{};
        transitionBarrier(postB[0], qkvBuf.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[1].UAV.pResource = appBuf.res.Get();
        postB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[2].UAV.pResource = motBuf.res.Get();
        list->ResourceBarrier(3, postB);
    }

    void recordHighDwGelu(ID3D12GraphicsCommandList* list, bool isStage5, uint32_t blockIdx) const {
        const DmlTensorBuf& mlpIn  = isStage5 ? tB5MlpIn  : tB4MlpIn;
        const DmlTensorBuf& mlpOut = isStage5 ? tB5MlpOut : tB4MlpOut;
        const uint32_t H  = isStage5 ? (geo.padH / 16u) : (geo.padH / 8u);
        const uint32_t W  = isStage5 ? (geo.padW / 16u) : (geo.padW / 8u);
        const uint32_t C4 = isStage5 ? 2048u : 1024u;
        const uint32_t descSlot = (isStage5 ? kHighDw5SlotBase : kHighDw4SlotBase) + blockIdx;

        D3D12_RESOURCE_BARRIER preB{};
        transitionBarrier(preB, mlpIn.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &preB);

        list->SetComputeRootSignature(highDwRootSig.Get());
        list->SetPipelineState(highDwPso.Get());
        const uint32_t consts[3] = {H, W, C4};
        list->SetComputeRoot32BitConstants(0, 3, consts, 0);
        list->SetComputeRootDescriptorTable(1, slotGpu(descSlot));
        list->Dispatch(C4 / 128u, (W + 15u) / 16u, 2u * H);

        D3D12_RESOURCE_BARRIER postB[2]{};
        transitionBarrier(postB[0], mlpIn.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[1].UAV.pResource = mlpOut.res.Get();
        list->ResourceBarrier(2, postB);
    }

    void recordFlowMidWarpSlot(ID3D12GraphicsCommandList* list, unsigned parity, uint32_t coarseSlot) const {
        D3D12_RESOURCE_BARRIER preB{};
        transitionBarrier(preB, tB0Out[coarseSlot].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &preB);

        list->SetComputeRootSignature(midWarpRootSig.Get());
        list->SetPipelineState(midWarpPso.Get());
        const uint32_t consts[2] = {geo.padW, geo.padH};
        list->SetComputeRoot32BitConstants(0, 2, consts, 0);
        list->SetComputeRootDescriptorTable(1, slotGpu(kMidWarpSlot + parity * 2u + coarseSlot));
        const uint32_t w2 = geo.padW / 2u;
        const uint32_t h2 = geo.padH / 2u;
        list->Dispatch(((w2 / 2u) + 15u) / 16u, (h2 + 15u) / 16u, 1u);

        D3D12_RESOURCE_BARRIER postB[2]{};
        transitionBarrier(postB[0], tB0Out[coarseSlot].res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[1].UAV.pResource = tB1Extra.res.Get();
        list->ResourceBarrier(2, postB);
    }

    void recordMedWindowAttn(ID3D12GraphicsCommandList* list, bool isA2, uint32_t blockIdx) const {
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
        list->ResourceBarrier(1, &preB);

        list->SetComputeRootSignature(attnRootSig.Get());
        list->SetPipelineState(attnPso.Get());
        const uint32_t consts[6] = {H, W, C, numHeads, shift, nWx};
        list->SetComputeRoot32BitConstants(0, 6, consts, 0);
        list->SetComputeRootDescriptorTable(1, slotGpu(descSlot));
        list->Dispatch(numHeads, nWx, nWy);

        D3D12_RESOURCE_BARRIER postB[2]{};
        transitionBarrier(postB[0], qkvBuf.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[1].UAV.pResource = attnBuf.res.Get();
        list->ResourceBarrier(2, postB);
    }

    void recordMedExactGelu(ID3D12GraphicsCommandList* list, bool isA2) const {
        const DmlTensorBuf& mlpBuf = isA2 ? tMedA2Mlp : tMedA1Mlp;
        const uint32_t H = isA2 ? (geo.padH / 16u) : (geo.padH / 8u);
        const uint32_t W = isA2 ? (geo.padW / 16u) : (geo.padW / 8u);
        const uint32_t C = isA2 ? 256u : 128u;
        const uint32_t totalF16x8 = (H * W * 4u * C) / 8u;

        list->SetComputeRootSignature(medGeluRootSig.Get());
        list->SetPipelineState(medGeluPso.Get());
        list->SetComputeRoot32BitConstants(0, 1, &totalF16x8, 0);
        list->SetComputeRootDescriptorTable(1, slotGpu(isA2 ? kMedGeluA2Slot : kMedGeluA1Slot));
        list->Dispatch((totalF16x8 + 255u) / 256u, 1u, 1u);

        D3D12_RESOURCE_BARRIER postB{};
        postB.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB.UAV.pResource = mlpBuf.res.Get();
        list->ResourceBarrier(1, &postB);
    }

    void recordMedMidWarp(ID3D12GraphicsCommandList* list, uint32_t coarseSlot = 0u) const {
        D3D12_RESOURCE_BARRIER preB[2]{};
        transitionBarrier(preB[0], tMedImg1x.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transitionBarrier(preB[1], tMedStage1[coarseSlot].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(2, preB);

        list->SetComputeRootSignature(midWarpRootSig.Get());
        list->SetPipelineState(midWarpPso.Get());
        const uint32_t consts[2] = {geo.padW, geo.padH};
        list->SetComputeRoot32BitConstants(0, 2, consts, 0);
        list->SetComputeRootDescriptorTable(1, slotGpu(kMidWarpSlot + coarseSlot));
        const uint32_t w2 = geo.padW / 2u;
        const uint32_t h2 = geo.padH / 2u;
        list->Dispatch(((w2 / 2u) + 15u) / 16u, (h2 + 15u) / 16u, 1u);

        D3D12_RESOURCE_BARRIER postB[3]{};
        transitionBarrier(postB[0], tMedImg1x.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        transitionBarrier(postB[1], tMedStage1[coarseSlot].res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[2].UAV.pResource = tMedMidWarp.res.Get();
        list->ResourceBarrier(3, postB);
    }

    bool kickAsyncCoarse(unsigned parity, unsigned nextSub, unsigned multiplier, uint32_t targetSlot, uint64_t waitDirectSyncVal) {
        const uint32_t ringSlot = asyncCursor;
        asyncCursor = (asyncCursor + 1u) % kAsyncRingSlots;
        if (!waitForFenceObject(asyncDoneFence.Get(), asyncFenceEvent, asyncFences[ringSlot], "AMD VFG async allocator")) return false;
        if (!checkHr(asyncAllocs[ringSlot]->Reset(), "Reset asyncAlloc") ||
            !checkHr(asyncList->Reset(asyncAllocs[ringSlot].Get(), nullptr), "Reset asyncList")) {
            return false;
        }
        ID3D12DescriptorHeap* heaps[] = {descHeap.Get()};
        asyncList->SetDescriptorHeaps(1, heaps);

        const float nextT = float(nextSub) / float(multiplier);
        const uint16_t h = floatToHalf(nextT);
        if (!asyncTimestepUploaded || h != asyncLastTimestepHalf) {
            const uint64_t srcOff = uint64_t(ringSlot) * 256u;
            const uint32_t packed = uint32_t(h);
            std::memcpy(tUploadAsyncMapped + srcOff, &packed, sizeof(packed));
            D3D12_RESOURCE_BARRIER b{};
            transitionBarrier(b, tTimestepAsync.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
            asyncList->ResourceBarrier(1, &b);
            asyncList->CopyBufferRegion(tTimestepAsync.res.Get(), 0, tUploadAsyncBuf.Get(), srcOff, 4u);
            transitionBarrier(b, tTimestepAsync.res.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            asyncList->ResourceBarrier(1, &b);
            asyncTimestepUploaded = true;
            asyncLastTimestepHalf = h;
        }

        const NativeOpExec& exec = (quality == 1u)
            ? dmlMedStage1Async[targetSlot]
            : dmlHighFlowB0Async[parity * 2u + targetSlot];
        asyncDmlRecorder->RecordDispatch(asyncList.Get(), exec.op.Get(), exec.bindingTable.Get());
        recordUavBarrier(asyncList.Get());

        if (!checkHr(asyncList->Close(), "Close asyncList")) return false;
        if (!checkHr(asyncQueue->Wait(asyncSyncFence.Get(), waitDirectSyncVal), "asyncQueue->Wait")) return false;
        ID3D12CommandList* lists[] = {asyncList.Get()};
        hasGpuWork = true;
        asyncQueue->ExecuteCommandLists(1, lists);
        const uint64_t doneVal = ++asyncDoneVal;
        if (!checkHr(asyncQueue->Signal(asyncDoneFence.Get(), doneVal), "asyncQueue->Signal")) return false;
        asyncFences[ringSlot] = doneVal;
        asyncPending = true;
        asyncPendingParity = parity;
        asyncPendingSub = nextSub;
        asyncPendingMult = multiplier;
        asyncPendingSlot = targetSlot;
        asyncPendingFence = doneVal;
        return true;
    }

    bool createDescriptorHeap(uint32_t extraDmlDescriptors) {
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = kTotalDescSlots * kDescsPerSlot + extraDmlDescriptors;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (!checkHr(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&descHeap)), "CreateDescriptorHeap")) {
            return false;
        }
        descStride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        if (!stager.initialize(device.Get(), 32u)) {
            log::error("amd-vfg", "DescriptorStager init failed");
            return false;
        }
        dmlDescTotal = extraDmlDescriptors;
        return true;
    }

    struct NativeBindSpec {
        uint32_t uniqueOpIdx = 0;
        NativeOpExec* target = nullptr;
        std::vector<const DmlTensorBuf*> dynamicInputs;
        std::vector<const DmlTensorBuf*> outputs;
        bool useAsyncTemp = false;
    };

    bool initializeNativeDmlOps(std::vector<amd_vfg_detail::DmlCompiledGraph*>& uniqueOps,
                                const std::vector<NativeBindSpec>& bindSpecs) {
        if (!checkHr(dmlDevice->CreateCommandRecorder(IID_PPV_ARGS(&dmlRecorder)), "CreateCommandRecorder")) {
            return false;
        }

        const size_t opCount = uniqueOps.size();
        std::vector<IDMLCompiledOperator*> rawOps(opCount);
        std::vector<DML_BINDING_PROPERTIES> opProps(opCount);
        std::vector<uint64_t> persistOff(opCount, 0);
        std::vector<uint64_t> persistSize(opCount, 0);

        uint64_t totalPersistBytes = 0;
        uint64_t maxTempBytes = 0;
        uint64_t totalOwnedBytes = 0;
        uint64_t totalConstBytes = 0;

        struct StaticLoc {
            uint64_t offset = 0;
            uint64_t alignedSize = 0;
            bool ownedByDml = false;
        };
        std::vector<std::vector<StaticLoc>> staticLocs(opCount);

        for (size_t i = 0; i < opCount; ++i) {
            auto* g = uniqueOps[i];
            rawOps[i] = g->op.Get();
            opProps[i] = g->op->GetBindingProperties();
            if (opProps[i].PersistentResourceSize > 0) {
                persistOff[i] = totalPersistBytes;
                persistSize[i] = opProps[i].PersistentResourceSize;
                totalPersistBytes += alignUp(persistSize[i], 256u);
            }
            maxTempBytes = std::max(maxTempBytes, opProps[i].TemporaryResourceSize);

            staticLocs[i].resize(g->staticInputs.size());
            for (size_t j = 0; j < g->staticInputs.size(); ++j) {
                const auto& s = g->staticInputs[j];
                const uint64_t sz = alignUp(std::max<uint64_t>(s.bytes.size(), 4u), 256u);
                staticLocs[i][j].alignedSize = sz;
                staticLocs[i][j].ownedByDml = s.ownedByDml;
                if (s.ownedByDml) {
                    staticLocs[i][j].offset = totalOwnedBytes;
                    totalOwnedBytes += sz;
                } else {
                    staticLocs[i][j].offset = totalConstBytes;
                    totalConstBytes += sz;
                }
            }
        }

        ComPtr<IDMLOperatorInitializer> initializer;
        if (!checkHr(dmlDevice->CreateOperatorInitializer(UINT(opCount), rawOps.data(), IID_PPV_ARGS(&initializer)),
                     "CreateOperatorInitializer")) {
            return false;
        }
        const DML_BINDING_PROPERTIES initProps = initializer->GetBindingProperties();
        maxTempBytes = std::max(maxTempBytes, initProps.TemporaryResourceSize);

        auto createDefaultUavBuf = [&](uint64_t bytes, D3D12_RESOURCE_STATES initState,
                                       ComPtr<ID3D12Resource>& outRes, const char* tag) -> bool {
            if (bytes == 0) return true;
            D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
            D3D12_RESOURCE_DESC rd{};
            rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            rd.Width = alignUp(bytes, 256u);
            rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
            rd.SampleDesc.Count = 1;
            rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            return checkHr(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                           initState, nullptr, IID_PPV_ARGS(&outRes)), tag);
        };

        uint64_t maxAsyncTempBytes = 0;
        for (const auto& spec : bindSpecs) {
            if (spec.useAsyncTemp) {
                maxAsyncTempBytes = std::max(maxAsyncTempBytes, opProps[spec.uniqueOpIdx].TemporaryResourceSize);
            }
        }
        dmlTempBytes = alignUp(std::max<uint64_t>(maxTempBytes, 256u), 256u);
        dmlTempAsyncBytes = (maxAsyncTempBytes > 0) ? alignUp(maxAsyncTempBytes, 256u) : 0u;
        if (!createDefaultUavBuf(totalPersistBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, dmlPersistentBuf, "Create(dmlPersistentBuf)") ||
            !createDefaultUavBuf(dmlTempBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, dmlTempBuf, "Create(dmlTempBuf)") ||
            !createDefaultUavBuf(dmlTempAsyncBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, dmlTempBufAsync, "Create(dmlTempBufAsync)") ||
            !createDefaultUavBuf(totalConstBytes, D3D12_RESOURCE_STATE_COPY_DEST, dmlStaticConstBuf, "Create(dmlStaticConstBuf)")) {
            return false;
        }

        ComPtr<ID3D12Resource> ownedGpuBuf;
        ComPtr<ID3D12Resource> ownedUploadBuf;
        ComPtr<ID3D12Resource> constUploadBuf;
        if (totalOwnedBytes > 0) {
            if (!createDefaultUavBuf(totalOwnedBytes, D3D12_RESOURCE_STATE_COPY_DEST, ownedGpuBuf, "Create(dmlOwnedWeights)")) {
                return false;
            }
            ownedUploadBuf = makeUploadBuffer(device.Get(), totalOwnedBytes);
            if (!ownedUploadBuf) return false;
            uint8_t* mapped = nullptr;
            if (!checkHr(ownedUploadBuf->Map(0, nullptr, reinterpret_cast<void**>(&mapped)), "Map(ownedUploadBuf)")) return false;
            std::memset(mapped, 0, size_t(totalOwnedBytes));
            for (size_t i = 0; i < opCount; ++i) {
                for (size_t j = 0; j < uniqueOps[i]->staticInputs.size(); ++j) {
                    if (staticLocs[i][j].ownedByDml) {
                        const auto& bytes = uniqueOps[i]->staticInputs[j].bytes;
                        if (!bytes.empty()) std::memcpy(mapped + staticLocs[i][j].offset, bytes.data(), bytes.size());
                    }
                }
            }
            ownedUploadBuf->Unmap(0, nullptr);
        }
        if (totalConstBytes > 0) {
            constUploadBuf = makeUploadBuffer(device.Get(), totalConstBytes);
            if (!constUploadBuf) return false;
            uint8_t* mapped = nullptr;
            if (!checkHr(constUploadBuf->Map(0, nullptr, reinterpret_cast<void**>(&mapped)), "Map(constUploadBuf)")) return false;
            std::memset(mapped, 0, size_t(totalConstBytes));
            for (size_t i = 0; i < opCount; ++i) {
                for (size_t j = 0; j < uniqueOps[i]->staticInputs.size(); ++j) {
                    if (!staticLocs[i][j].ownedByDml) {
                        const auto& bytes = uniqueOps[i]->staticInputs[j].bytes;
                        if (!bytes.empty()) std::memcpy(mapped + staticLocs[i][j].offset, bytes.data(), bytes.size());
                    }
                }
            }
            constUploadBuf->Unmap(0, nullptr);
        }

        // Dedicated init descriptor heap (released immediately after RecordInitialize completes)
        ComPtr<ID3D12DescriptorHeap> initHeap;
        {
            D3D12_DESCRIPTOR_HEAP_DESC hd{};
            hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            hd.NumDescriptors = std::max(1u, initProps.RequiredDescriptorCount);
            hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            if (!checkHr(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&initHeap)), "CreateDescriptorHeap(DML init)")) {
                return false;
            }
        }
        ComPtr<IDMLBindingTable> initTable;
        {
            DML_BINDING_TABLE_DESC td{};
            td.Dispatchable = initializer.Get();
            td.CPUDescriptorHandle = initHeap->GetCPUDescriptorHandleForHeapStart();
            td.GPUDescriptorHandle = initHeap->GetGPUDescriptorHandleForHeapStart();
            td.SizeInDescriptors = std::max(1u, initProps.RequiredDescriptorCount);
            if (!checkHr(dmlDevice->CreateBindingTable(&td, IID_PPV_ARGS(&initTable)), "CreateBindingTable(DML init)")) {
                return false;
            }
        }
        if (initProps.TemporaryResourceSize > 0) {
            DML_BUFFER_BINDING tb{dmlTempBuf.Get(), 0, initProps.TemporaryResourceSize};
            DML_BINDING_DESC td{DML_BINDING_TYPE_BUFFER, &tb};
            initTable->BindTemporaryResource(&td);
        }

        // Bind OWNED_BY_DML weight inputs and persistent outputs for operator initialization
        std::vector<std::vector<DML_BUFFER_BINDING>> perOpInitBufs(opCount);
        std::vector<DML_BUFFER_ARRAY_BINDING> arrayBindings(opCount);
        std::vector<DML_BINDING_DESC> initInputDescs(opCount);
        std::vector<DML_BUFFER_BINDING> persistBufBindings(opCount);
        std::vector<DML_BINDING_DESC> initOutputDescs(opCount);

        for (size_t i = 0; i < opCount; ++i) {
            const auto* g = uniqueOps[i];
            perOpInitBufs[i].assign(g->totalInputs, DML_BUFFER_BINDING{nullptr, 0, 0});
            bool hasAnyOwned = false;
            for (size_t j = 0; j < g->staticInputs.size(); ++j) {
                if (staticLocs[i][j].ownedByDml) {
                    perOpInitBufs[i][g->staticInputs[j].inputIndex] = DML_BUFFER_BINDING{
                        ownedGpuBuf.Get(), staticLocs[i][j].offset, staticLocs[i][j].alignedSize
                    };
                    hasAnyOwned = true;
                }
            }
            if (hasAnyOwned) {
                arrayBindings[i] = DML_BUFFER_ARRAY_BINDING{UINT(perOpInitBufs[i].size()), perOpInitBufs[i].data()};
                initInputDescs[i] = DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER_ARRAY, &arrayBindings[i]};
            } else {
                initInputDescs[i] = DML_BINDING_DESC{DML_BINDING_TYPE_NONE, nullptr};
            }

            if (persistSize[i] > 0) {
                persistBufBindings[i] = DML_BUFFER_BINDING{dmlPersistentBuf.Get(), persistOff[i], persistSize[i]};
                initOutputDescs[i] = DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER, &persistBufBindings[i]};
            } else {
                initOutputDescs[i] = DML_BINDING_DESC{DML_BINDING_TYPE_NONE, nullptr};
            }
        }
        initTable->BindInputs(UINT(opCount), initInputDescs.data());
        initTable->BindOutputs(UINT(opCount), initOutputDescs.data());

        // Upload weight/const staging buffers and execute RecordInitialize in ONE GPU submission
        if (!waitForGpuFence(miniFences[0], "Native DML init allocator") ||
            !checkHr(miniAllocs[0]->Reset(), "Reset alloc(DML init)") ||
            !checkHr(miniList->Reset(miniAllocs[0].Get(), nullptr), "Reset list(DML init)")) {
            return false;
        }
        std::vector<D3D12_RESOURCE_BARRIER> copyBarriers;
        if (totalOwnedBytes > 0) {
            miniList->CopyBufferRegion(ownedGpuBuf.Get(), 0, ownedUploadBuf.Get(), 0, totalOwnedBytes);
            D3D12_RESOURCE_BARRIER b{};
            transitionBarrier(b, ownedGpuBuf.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            copyBarriers.push_back(b);
        }
        if (totalConstBytes > 0) {
            miniList->CopyBufferRegion(dmlStaticConstBuf.Get(), 0, constUploadBuf.Get(), 0, totalConstBytes);
            D3D12_RESOURCE_BARRIER b{};
            transitionBarrier(b, dmlStaticConstBuf.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            copyBarriers.push_back(b);
        }
        if (!copyBarriers.empty()) {
            miniList->ResourceBarrier(UINT(copyBarriers.size()), copyBarriers.data());
        }
        ID3D12DescriptorHeap* initHeaps[] = {initHeap.Get()};
        miniList->SetDescriptorHeaps(1, initHeaps);
        dmlRecorder->RecordDispatch(miniList.Get(), initializer.Get(), initTable.Get());
        recordUavBarrier(miniList.Get());
        if (!submitMiniSlot(0) || !waitForGpuFence(miniFences[0], "Native DML RecordInitialize")) {
            return false;
        }
        // Release temporary staging/weight buffers & CPU copies immediately!
        ownedUploadBuf.Reset();
        ownedGpuBuf.Reset();
        constUploadBuf.Reset();
        initTable.Reset();
        initHeap.Reset();
        initializer.Reset();
        for (auto* g : uniqueOps) {
            for (auto& s : g->staticInputs) {
                s.bytes.clear();
                s.bytes.shrink_to_fit();
            }
        }

        // Calculate total DML descriptors for unified shader-visible heap & create it!
        uint32_t totalDmlDescs = 0;
        for (const auto& spec : bindSpecs) {
            totalDmlDescs += std::max(1u, opProps[spec.uniqueOpIdx].RequiredDescriptorCount);
        }
        if (!createDescriptorHeap(totalDmlDescs)) return false;

        // Pre-bind every execution binding table inside unified descHeap (ZERO per-frame rebinding!)
        const uint32_t dmlBaseDesc = kTotalDescSlots * kDescsPerSlot;
        uint32_t cursor = dmlBaseDesc;
        for (const auto& spec : bindSpecs) {
            const uint32_t idx = spec.uniqueOpIdx;
            const auto* g = uniqueOps[idx];
            const uint32_t reqDescs = std::max(1u, opProps[idx].RequiredDescriptorCount);

            NativeOpExec& dst = *spec.target;
            dst.op = g->op;
            dst.descOffset = cursor;
            dst.descCount = reqDescs;

            DML_BINDING_TABLE_DESC td{};
            td.Dispatchable = dst.op.Get();
            td.CPUDescriptorHandle = {descHeap->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(cursor) * descStride};
            td.GPUDescriptorHandle = {descHeap->GetGPUDescriptorHandleForHeapStart().ptr + UINT64(cursor) * descStride};
            td.SizeInDescriptors = reqDescs;
            if (!checkHr(dmlDevice->CreateBindingTable(&td, IID_PPV_ARGS(&dst.bindingTable)), "CreateBindingTable(DML exec)")) {
                return false;
            }
            cursor += reqDescs;

            if (persistSize[idx] > 0) {
                DML_BUFFER_BINDING pb{dmlPersistentBuf.Get(), persistOff[idx], persistSize[idx]};
                DML_BINDING_DESC pd{DML_BINDING_TYPE_BUFFER, &pb};
                dst.bindingTable->BindPersistentResource(&pd);
            }
            if (opProps[idx].TemporaryResourceSize > 0) {
                ID3D12Resource* tmpRes = (spec.useAsyncTemp && dmlTempBufAsync) ? dmlTempBufAsync.Get() : dmlTempBuf.Get();
                DML_BUFFER_BINDING tb{tmpRes, 0, opProps[idx].TemporaryResourceSize};
                DML_BINDING_DESC td2{DML_BINDING_TYPE_BUFFER, &tb};
                dst.bindingTable->BindTemporaryResource(&td2);
            }

            std::vector<DML_BUFFER_BINDING> inBufs(g->totalInputs);
            std::vector<DML_BINDING_DESC> inDescs(g->totalInputs, DML_BINDING_DESC{DML_BINDING_TYPE_NONE, nullptr});
            for (uint32_t d = 0; d < spec.dynamicInputs.size(); ++d) {
                const auto* buf = spec.dynamicInputs[d];
                inBufs[d] = DML_BUFFER_BINDING{buf->res.Get(), 0, buf->alignedBytes};
                inDescs[d] = DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER, &inBufs[d]};
            }
            for (size_t j = 0; j < g->staticInputs.size(); ++j) {
                if (!staticLocs[idx][j].ownedByDml) {
                    const uint32_t slotIdx = g->staticInputs[j].inputIndex;
                    inBufs[slotIdx] = DML_BUFFER_BINDING{
                        dmlStaticConstBuf.Get(), staticLocs[idx][j].offset, staticLocs[idx][j].alignedSize
                    };
                    inDescs[slotIdx] = DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER, &inBufs[slotIdx]};
                }
            }
            dst.bindingTable->BindInputs(g->totalInputs, inDescs.data());

            std::vector<DML_BUFFER_BINDING> outBufs(spec.outputs.size());
            std::vector<DML_BINDING_DESC> outDescs(spec.outputs.size());
            for (size_t o = 0; o < spec.outputs.size(); ++o) {
                const auto* buf = spec.outputs[o];
                outBufs[o] = DML_BUFFER_BINDING{buf->res.Get(), 0, buf->alignedBytes};
                outDescs[o] = DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER, &outBufs[o]};
            }
            dst.bindingTable->BindOutputs(UINT(outDescs.size()), outDescs.data());
        }

        log::info("amd-vfg", std::format(
            "Native DirectML initialized {} ops ({} binding tables): persist={:.1f}MiB temp={:.1f}MiB const={:.2f}MiB descs={}",
            opCount, bindSpecs.size(),
            double(totalPersistBytes) / (1024.0 * 1024.0),
            double(dmlTempBytes) / (1024.0 * 1024.0),
            double(totalConstBytes) / (1024.0 * 1024.0),
            totalDmlDescs));
        return true;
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
        const uint32_t consts[4] = {nW, C, numHeads, md};
        miniList->SetComputeRoot32BitConstants(0, 4, consts, 0);
        miniList->SetComputeRootDescriptorTable(1, slotGpu(descSlot));
        miniList->Dispatch(numHeads, nW, 2u);

        D3D12_RESOURCE_BARRIER postB[3]{};
        transitionBarrier(postB[0], qkvBuf.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[1].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[1].UAV.pResource = appBuf.res.Get();
        postB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[2].UAV.pResource = motBuf.res.Get();
        miniList->ResourceBarrier(3, postB);
        return submitMiniSlot(slot);
    }

    bool dispatchFlowMidWarp() {
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;

        D3D12_RESOURCE_BARRIER preB[2]{};
        transitionBarrier(preB[0], tImgsPad.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transitionBarrier(preB[1], tB0Out[0].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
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
        transitionBarrier(postB[1], tB0Out[0].res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[2].UAV.pResource = tB1Extra.res.Get();
        miniList->ResourceBarrier(3, postB);
        return submitMiniSlot(slot);
    }

    bool dispatchMedWindowAttn(bool isA2, uint32_t blockIdx) {
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;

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
        return submitMiniSlot(slot);
    }

    bool dispatchMedExactGelu(bool isA2) {
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;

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
        return submitMiniSlot(slot);
    }

    bool dispatchMedMidWarp() {
        uint32_t slot = 0;
        if (!acquireMiniSlot(slot)) return false;

        D3D12_RESOURCE_BARRIER preB[2]{};
        transitionBarrier(preB[0], tMedImg1x.res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transitionBarrier(preB[1], tMedStage1[0].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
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
        transitionBarrier(postB[0], tMedImg1x.res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        transitionBarrier(postB[1], tMedStage1[0].res.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        postB[2].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; postB[2].UAV.pResource = tMedMidWarp.res.Get();
        miniList->ResourceBarrier(3, postB);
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
            if (quality == 1u) {
                stageTexSrv(inputs[prePairs[i].first].Get(), slot, 0);
                stageTexSrv(inputs[prePairs[i].second].Get(), slot, 1);
                createRawBufUav(tMedImg1x.res.Get(), tMedImg1x.alignedBytes, slot, 2);
                createRawBufUav(tMedImg2x.res.Get(), tMedImg2x.alignedBytes, slot, 3);
                createRawBufUav(tMedImg4x.res.Get(), tMedImg4x.alignedBytes, slot, 4);
            } else if (useNativeDml) {
                // Native High uses per-endpoint single-frame preprocess (z=1): slot 0 -> inputs[0]->tImgSlot[0], slot 1 -> inputs[1]->tImgSlot[1]
                const unsigned idx = i & 1u;
                stageTexSrv(inputs[idx].Get(), slot, 0);
                stageTexSrv(inputs[idx].Get(), slot, 1);
                createRawBufUav(tImgSlot[idx].res.Get(), tImgSlot[idx].alignedBytes, slot, 2);
            } else {
                stageTexSrv(inputs[prePairs[i].first].Get(), slot, 0);
                stageTexSrv(inputs[prePairs[i].second].Get(), slot, 1);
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
            // Medium MidWarp [14..15]: img1x + stage1[coarseSlot] -> midWarp
            const uint32_t medCoarseSlots = useNativeDml ? 2u : 1u;
            for (uint32_t cs = 0; cs < medCoarseSlots; ++cs) {
                const uint32_t slot = kMidWarpSlot + cs;
                stageRawBufSrv(tMedImg1x.res.Get(), tMedImg1x.alignedBytes, slot, 0);
                stageRawBufSrv(tMedStage1[cs].res.Get(), tMedStage1[cs].alignedBytes, slot, 1);
                createRawBufUav(tMedMidWarp.res.Get(), tMedMidWarp.alignedBytes, slot, 2);
            }
            if (medHlslGelu) {
                createRawBufUav(tMedA1Mlp.res.Get(), tMedA1Mlp.alignedBytes, kMedGeluA1Slot, 0);
                createRawBufUav(tMedA2Mlp.res.Get(), tMedA2Mlp.alignedBytes, kMedGeluA2Slot, 0);
            }
            return;
        }
        // WindowCrossAttn Stage 4 [6..9] and Stage 5 [10..13] (High only)
        if (useNativeDml) {
            for (uint32_t b = 0; b < 4; ++b) {
                const uint32_t s4 = kAttn4SlotBase + b;
                stageRawBufSrv(tB4Qkv.res.Get(), tB4Qkv.alignedBytes, s4, 0);
                stageRawBufSrv(b4CorBuf[b].res.Get(), b4CorBuf[b].alignedBytes, s4, 1);
                stageRawBufSrv(b4MaskBuf[b & 1u].res.Get(), b4MaskBuf[b & 1u].alignedBytes, s4, 2);
                stageRawBufSrv(b4QkvPadBuf[b].res.Get(), b4QkvPadBuf[b].alignedBytes, s4, 3);
                createRawBufUav(tB4AppWin.res.Get(), tB4AppWin.alignedBytes, s4, 4);
                createRawBufUav(tB4MotDiff.res.Get(), tB4MotDiff.alignedBytes, s4, 5);

                const uint32_t s5 = kAttn5SlotBase + b;
                stageRawBufSrv(tB5Qkv.res.Get(), tB5Qkv.alignedBytes, s5, 0);
                stageRawBufSrv(b5CorBuf[b].res.Get(), b5CorBuf[b].alignedBytes, s5, 1);
                stageRawBufSrv(b5MaskBuf[b & 1u].res.Get(), b5MaskBuf[b & 1u].alignedBytes, s5, 2);
                stageRawBufSrv(b5QkvPadBuf[b].res.Get(), b5QkvPadBuf[b].alignedBytes, s5, 3);
                createRawBufUav(tB5AppWin.res.Get(), tB5AppWin.alignedBytes, s5, 4);
                createRawBufUav(tB5MotDiff.res.Get(), tB5MotDiff.alignedBytes, s5, 5);

                const uint32_t dw4 = kHighDw4SlotBase + b;
                stageRawBufSrv(tB4MlpIn.res.Get(), tB4MlpIn.alignedBytes, dw4, 0);
                stageRawBufSrv(b4DwWbBuf[b].res.Get(), b4DwWbBuf[b].alignedBytes, dw4, 1);
                createRawBufUav(tB4MlpOut.res.Get(), tB4MlpOut.alignedBytes, dw4, 2);

                const uint32_t dw5 = kHighDw5SlotBase + b;
                stageRawBufSrv(tB5MlpIn.res.Get(), tB5MlpIn.alignedBytes, dw5, 0);
                stageRawBufSrv(b5DwWbBuf[b].res.Get(), b5DwWbBuf[b].alignedBytes, dw5, 1);
                createRawBufUav(tB5MlpOut.res.Get(), tB5MlpOut.alignedBytes, dw5, 2);
            }
            // FlowMidWarpSlot [14..17]: parity*2 + coarseSlot -> t0=b0Out[cs], u0=b1Extra, u1=imgPrev, u2=imgCurr
            for (uint32_t parity = 0; parity < 2; ++parity) {
                for (uint32_t cs = 0; cs < 2; ++cs) {
                    const uint32_t slot = kMidWarpSlot + parity * 2u + cs;
                    stageRawBufSrv(tB0Out[cs].res.Get(),            tB0Out[cs].alignedBytes,            slot, 0);
                    createRawBufUav(tB1Extra.res.Get(),             tB1Extra.alignedBytes,              slot, 1);
                    createRawBufUav(tImgSlot[1u - parity].res.Get(), tImgSlot[1u - parity].alignedBytes, slot, 2);
                    createRawBufUav(tImgSlot[parity].res.Get(),      tImgSlot[parity].alignedBytes,      slot, 3);
                }
            }
        } else {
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
            stageRawBufSrv(tImgsPad.res.Get(), tImgsPad.alignedBytes, kMidWarpSlot, 0);
            stageRawBufSrv(tB0Out[0].res.Get(), tB0Out[0].alignedBytes, kMidWarpSlot, 1);
            createRawBufUav(tB1Extra.res.Get(), tB1Extra.alignedBytes, kMidWarpSlot, 2);
        }
    }

    uint32_t resolveMergeSlot(ID3D12Resource* outputTexture, unsigned parity, bool reset, uint32_t coarseSlot,
                              ID3D12Resource* hudLayout) {
        const uint32_t mode = parity + (reset ? 2u : 0u) + (coarseSlot ? 4u : 0u);
        const MergeSlotKey key{outputTexture, mode, hudLayout};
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
        if (quality == 1u) {
            stageRawBufSrv(tMedStage2.res.Get(), tMedStage2.alignedBytes, slot, 2);
            stageRawBufSrv(tMedStage1[coarseSlot].res.Get(), tMedStage1[coarseSlot].alignedBytes, slot, 3);
        } else if (useNativeDml) {
            stageRawBufSrv(tB1Out.res.Get(), tB1Out.alignedBytes, slot, 2);
            stageRawBufSrv(tB0Out[coarseSlot].res.Get(), tB0Out[coarseSlot].alignedBytes, slot, 3);
        } else {
            stageRawBufSrv(tFlow.res.Get(), tFlow.alignedBytes, slot, 2);
            stageRawBufSrv(tMask.res.Get(), tMask.alignedBytes, slot, 3);
        }
        stageRawBufSrv(cutResults.Get(), kShotChangeBytes, slot, 4);
        if (quality == 2u) stageTexSrv(hudLayout, slot, 5, DXGI_FORMAT_R32_UINT);
        makeUav(device.Get(), outputTexture, format, slotCpu(slot, quality == 2u ? 6 : 5));
        mergeSlots.emplace(key, MergeSlot{slot, ComPtr<ID3D12Resource>(outputTexture), ComPtr<ID3D12Resource>(hudLayout)});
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
    bool retryPlainOrt = false;
    const auto start = [&](bool allowOptimized) {
        return initializeImpl(context, queue, runtimeRoot, width, height, format, multiplier,
                              flowResolution, quality, allowOptimized, retryPlainOrt);
    };
    if (start(true)) return true;
    // A driver may advertise the feature level yet reject a fused graph or
    // shader. Retry once with the original ORT path, never on a removed device.
    if (!retryPlainOrt || !context.device() || FAILED(context.device()->GetDeviceRemovedReason())) return false;
    log::warn("amd-vfg", "Optimized initialization failed. Retrying with plain ORT DirectML.");
    return start(false);
}

bool VfgAmdDmlBackend::initializeImpl(gfx::D3D12DeviceContext& context, ID3D12CommandQueue* queue,
                                        const std::wstring& runtimeRoot, unsigned width, unsigned height,
                                        DXGI_FORMAT format, unsigned multiplier, unsigned flowResolution,
                                        unsigned quality, bool allowOptimized, bool& retryPlainOrt) {
    shutdown();

    // Supported on AMD (0x1002) and NVIDIA (0x10DE) D3D12 adapters.
    if (context.adapter().vendorId != kAmdVendorId && context.adapter().vendorId != kNvidiaVendorId) {
        log::error("amd-vfg", std::format(
            "refused unsupported adapter vendor={} ({}): VFG DirectML + HLSL requires AMD (0x1002) or NVIDIA (0x10DE)",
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
        p.profileOps = (GetEnvironmentVariableW(L"VEYRA_VFG_DML_PROFILE", envBuf, 16) > 0 && envBuf[0] == L'1');
    }

    if (!checkHr(p.rt.createDevice(p.device.Get(), DML_CREATE_DEVICE_FLAG_NONE, IID_PPV_ARGS(&p.dmlDevice)), "DMLCreateDevice")) {
        return fail();
    }
    bool nativeWave32 = false;
    {
        wchar_t envBuf[16]{};
        const bool forceOrt = (GetEnvironmentVariableW(L"VEYRA_VFG_DML_FORCE_ORT", envBuf, 16) > 0 && envBuf[0] == L'1');
        D3D12_FEATURE_DATA_SHADER_MODEL smData{D3D_SHADER_MODEL_6_6};
        const bool supportsSm66 = SUCCEEDED(p.device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &smData, sizeof(smData))) &&
                                  smData.HighestShaderModel >= D3D_SHADER_MODEL_6_6;
        // The fused shaders explicitly request WaveSize(32) and native FP16.
        // Shader model alone doesn't establish either capability.
        D3D12_FEATURE_DATA_D3D12_OPTIONS1 wave{};
        D3D12_FEATURE_DATA_D3D12_OPTIONS4 types{};
        nativeWave32 = supportsSm66 &&
            SUCCEEDED(p.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &wave, sizeof(wave))) &&
            wave.WaveOps && wave.WaveLaneCountMin <= 32 && wave.WaveLaneCountMax >= 32 &&
            SUCCEEDED(p.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS4, &types, sizeof(types))) &&
            types.Native16BitShaderOpsSupported;
        const auto shDir = runtime::shaderDirectory();
        const bool hasNativeHighShaders =
            nativeWave32 &&
            regularFile(shDir / L"VfgAmdHighDwGelu.dxil") &&
            regularFile(shDir / L"VfgAmdWindowCrossAttnCompact.dxil") &&
            regularFile(shDir / L"VfgAmdFlowMidWarpSlot.dxil") &&
            regularFile(shDir / L"VfgAmdFinalMergeDirect.dxil");
        // Allow native DirectML single-command-list path on both AMD and NVIDIA
        // when SM 6.6 / Wave32 / native FP16 / DML FL 6.3 checks pass; falls back to ORT on init failure.
        p.useNativeDml = allowOptimized && !forceOrt &&
            (quality == 1u || hasNativeHighShaders) &&
            amd_vfg_detail::supportsNativeDmlFeatureLevel63(p.dmlDevice.Get());
        p.ortGraphReplay = allowOptimized && !p.useNativeDml && !forceOrt;
        retryPlainOrt = p.useNativeDml;
        wchar_t asyncBuf[16]{};
        const bool asyncOff = (GetEnvironmentVariableW(L"VEYRA_VFG_DML_ASYNC_COARSE", asyncBuf, 16) > 0 && asyncBuf[0] == L'0');
        p.useAsyncCoarse = p.useNativeDml && !asyncOff && (multiplier >= 3u);
    }
    if (!p.useNativeDml) {
        if (!p.checkOrt(p.rt.ort->CreateMemoryInfo("DML", OrtDeviceAllocator, 0, OrtMemTypeDefault, &p.dmlMemInfo), "CreateMemoryInfo(DML)") ||
            !p.checkOrt(p.rt.ort->CreateRunOptions(&p.runOpts), "CreateRunOptions")) {
            return fail();
        }
    }

    // Create mini command allocator ring, timestep upload ring, fence, input textures & shot-change buffer first
    // so both native DirectML initialization and static buffer uploads can use them immediately.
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
    if (p.profileOps) {
        D3D12_QUERY_HEAP_DESC qd{};
        qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        qd.Count = Impl::kMaxProfStamps;
        if (SUCCEEDED(p.device->CreateQueryHeap(&qd, IID_PPV_ARGS(&p.profHeap))) &&
            SUCCEEDED(p.queue->GetTimestampFrequency(&p.profFreq)) && p.profFreq > 0) {
            D3D12_HEAP_PROPERTIES rhp{D3D12_HEAP_TYPE_READBACK};
            D3D12_RESOURCE_DESC rrd{};
            rrd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            rrd.Width = uint64_t(Impl::kMaxProfStamps) * sizeof(uint64_t);
            rrd.Height = 1; rrd.DepthOrArraySize = 1; rrd.MipLevels = 1;
            rrd.SampleDesc.Count = 1; rrd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            (void)p.device->CreateCommittedResource(&rhp, D3D12_HEAP_FLAG_NONE, &rrd,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&p.profReadback));
        }
    }
    p.fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!p.fenceEvent) {
        log::error("amd-vfg", "CreateEventW failed");
        return fail();
    }
    if (p.useAsyncCoarse) {
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
        qd.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
        bool asyncOk = SUCCEEDED(p.device->CreateCommandQueue(&qd, IID_PPV_ARGS(&p.asyncQueue))) &&
                       SUCCEEDED(p.dmlDevice->CreateCommandRecorder(IID_PPV_ARGS(&p.asyncDmlRecorder))) &&
                       SUCCEEDED(p.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&p.asyncSyncFence))) &&
                       SUCCEEDED(p.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&p.asyncDoneFence)));
        if (asyncOk) {
            p.asyncFenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            asyncOk = (p.asyncFenceEvent != nullptr);
        }
        for (uint32_t i = 0; asyncOk && i < Impl::kAsyncRingSlots; ++i) {
            asyncOk = SUCCEEDED(p.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE, IID_PPV_ARGS(&p.asyncAllocs[i])));
            p.asyncFences[i] = 0;
        }
        if (asyncOk) {
            asyncOk = SUCCEEDED(p.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, p.asyncAllocs[0].Get(), nullptr, IID_PPV_ARGS(&p.asyncList))) &&
                      SUCCEEDED(p.asyncList->Close());
        }
        if (asyncOk) {
            p.tUploadAsyncBuf = makeUploadBuffer(p.device.Get(), uint64_t(Impl::kAsyncRingSlots) * 256u);
            asyncOk = p.tUploadAsyncBuf && SUCCEEDED(p.tUploadAsyncBuf->Map(0, nullptr, reinterpret_cast<void**>(&p.tUploadAsyncMapped)));
            if (asyncOk) std::memset(p.tUploadAsyncMapped, 0, size_t(Impl::kAsyncRingSlots) * 256u);
        }
        if (!asyncOk) {
            log::warn("amd-vfg", "Async compute queue unavailable; falling back to single-queue native DirectML");
            p.useAsyncCoarse = false;
        }
    }

    for (unsigned i = 0; i < 2; ++i) {
        p.inputs[i] = makeTexture(p.device.Get(), width, height, format, false);
        p.inputStates[i] = D3D12_RESOURCE_STATE_COMMON;
        if (!p.inputs[i]) { return fail(); }
    }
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

    const int64_t H = int64_t(p.geo.padH), W = int64_t(p.geo.padW);
    const int64_t h2 = H / 2, w2 = W / 2;
    const int64_t h4 = H / 4, w4 = W / 4;

    std::string builderErr;
    if (p.useNativeDml) {
        if (quality == 1u) {
            p.medHlslGelu = true;
            amd_vfg_detail::MediumNativeDmlPlan plan;
            try {
                std::unordered_map<std::string, amd_vfg_detail::FgxTensor> weights;
                if (!amd_vfg_detail::loadFgxMediumWeights(modelPath.wstring(), weights, builderErr) ||
                    !amd_vfg_detail::buildFgxMediumNativeDml(p.dmlDevice.Get(), weights, p.geo.padH, p.geo.padW, plan, builderErr)) {
                    log::error("amd-vfg", std::format("FGX_Medium native DirectML setup failed: {}", builderErr));
                    return fail();
                }
            } catch (const std::bad_alloc&) {
                log::error("amd-vfg", "Insufficient memory for FGX_Medium native DirectML setup");
                return fail();
            }

            const auto shDir = runtime::shaderDirectory();
            wchar_t sm66Buf[16]{};
            const bool disableMedSm66 = (GetEnvironmentVariableW(L"VEYRA_VFG_DML_MED_SM66", sm66Buf, 16) > 0 && sm66Buf[0] == L'0');
            const char* medAttnShader = (nativeWave32 && !disableMedSm66 && regularFile(shDir / L"VfgAmdMedWindowAttnSm66.dxil"))
                ? "VfgAmdMedWindowAttnSm66.dxil"
                : "VfgAmdMedWindowAttn.dxil";

            if (!p.createPipelineFromDxil("VfgAmdMedPreprocess.dxil", 8u, 2u, 3u, true, p.preRootSig, p.prePso) ||
                !p.createPipelineFromDxil(medAttnShader, 6u, 2u, 1u, false, p.attnRootSig, p.attnPso) ||
                !p.createPipelineFromDxil("VfgAmdMedExactGelu.dxil", 1u, 0u, 1u, false, p.medGeluRootSig, p.medGeluPso) ||
                !p.createPipelineFromDxil("VfgAmdMedMidWarp.dxil", 2u, 2u, 1u, false, p.midWarpRootSig, p.midWarpPso) ||
                !p.createPipelineFromDxil("VfgAmdMedFinalWarp.dxil", 10u, 5u, 1u, true, p.mergeRootSig, p.mergePso) ||
                !p.createPipelineFromDxil("VfgAmdShotChange.dxil", kShotChangeConstants, 2u, 1u, false, p.cutRootSig, p.cutPso)) {
                return fail();
            }

            const int64_t h8 = H / 8, w8 = W / 8, n1 = h8 * w8;
            const int64_t h16 = H / 16, w16 = W / 16, n2 = h16 * w16;
            if (!p.allocFp16Tensor(p.tMedImg1x,   {1, 6,  H,  W}) ||
                !p.allocFp16Tensor(p.tMedImg2x,   {1, 6,  h2, w2}) ||
                !p.allocFp16Tensor(p.tMedImg4x,   {1, 6,  h4, w4}) ||
                !p.allocFp16Tensor(p.tMedAttn1Ps, {1, 8,  h2, w2}) ||
                !p.allocFp16Tensor(p.tMedAttn2Ps, {1, 16, h4, w4}) ||
                !p.allocFp16Tensor(p.tTimestep,   {1, 1,  1,  1}) ||
                (p.useAsyncCoarse && !p.allocFp16Tensor(p.tTimestepAsync, {1, 1, 1, 1})) ||
                !p.allocFp16Tensor(p.tMedStage1[0], {1, 12, h4, w4}) ||
                !p.allocFp16Tensor(p.tMedStage1[1], {1, 12, h4, w4}) ||
                !p.allocFp16Tensor(p.tMedMidWarp, {1, 24, h2, w2}) ||
                !p.allocFp16Tensor(p.tMedStage2,  {1, 12, h2, w2}) ||
                !p.allocFp16Tensor(p.tMedA1X[0],  {n1, 128}) ||
                !p.allocFp16Tensor(p.tMedA1X[1],  {n1, 128}) ||
                !p.allocFp16Tensor(p.tMedA1Qkv,   {n1, 384}) ||
                !p.allocFp16Tensor(p.tMedA1Attn,  {n1, 128}) ||
                !p.allocFp16Tensor(p.tMedA1Mlp,   {n1, 512}) ||
                !p.allocFp16Tensor(p.tMedA2X[0],  {n2, 256}) ||
                !p.allocFp16Tensor(p.tMedA2X[1],  {n2, 256}) ||
                !p.allocFp16Tensor(p.tMedA2Qkv,   {n2, 768}) ||
                !p.allocFp16Tensor(p.tMedA2Attn,  {n2, 256}) ||
                !p.allocFp16Tensor(p.tMedA2Mlp,   {n2, 1024})) {
                return fail();
            }
            for (int bi = 0; bi < 4; ++bi) {
                if (!p.uploadStaticBuffer(plan.a1RpbScaled[bi].data(), plan.a1RpbScaled[bi].size() * 2u, p.medA1Rpb[bi]) ||
                    !p.uploadStaticBuffer(plan.a2RpbScaled[bi].data(), plan.a2RpbScaled[bi].size() * 2u, p.medA2Rpb[bi])) {
                    return fail();
                }
            }

            std::vector<amd_vfg_detail::DmlCompiledGraph*> uniqueOps;
            std::vector<Impl::NativeBindSpec> specs;
            uniqueOps.reserve(19);
            specs.reserve(19);

            auto addOp = [&](amd_vfg_detail::DmlCompiledGraph& g, NativeOpExec& dst,
                             std::initializer_list<const DmlTensorBuf*> ins,
                             std::initializer_list<const DmlTensorBuf*> outs) {
                const uint32_t idx = uint32_t(uniqueOps.size());
                uniqueOps.push_back(&g);
                specs.push_back(Impl::NativeBindSpec{idx, &dst, ins, outs});
            };

            addOp(plan.stem, p.dmlMedStem, {&p.tMedImg1x}, {&p.tMedA1X[0], &p.tMedA1Qkv});
            for (int b = 0; b < 8; ++b) {
                const bool isA2 = (b >= 4);
                const int bi = b & 3;
                const auto& xArr = isA2 ? p.tMedA2X : p.tMedA1X;
                const auto& attnBuf = isA2 ? p.tMedA2Attn : p.tMedA1Attn;
                const auto& mlpBuf  = isA2 ? p.tMedA2Mlp  : p.tMedA1Mlp;
                const auto& qkvBuf  = isA2 ? p.tMedA2Qkv  : p.tMedA1Qkv;

                addOp(plan.blockA[b], p.dmlMedBlockA[b], {&xArr[0], &attnBuf}, {&xArr[1], &mlpBuf});
                if (bi < 3) {
                    addOp(plan.blockB[b], p.dmlMedBlockB[b], {&xArr[1], &mlpBuf}, {&xArr[0], &qkvBuf});
                } else if (!isA2) {
                    addOp(plan.blockB[b], p.dmlMedBlockB[b], {&xArr[1], &mlpBuf}, {&p.tMedAttn1Ps, &p.tMedA2X[0], &p.tMedA2Qkv});
                } else {
                    addOp(plan.blockB[b], p.dmlMedBlockB[b], {&xArr[1], &mlpBuf}, {&p.tMedAttn2Ps});
                }
            }
            const uint32_t s1Idx = uint32_t(uniqueOps.size());
            uniqueOps.push_back(&plan.stage1);
            specs.push_back(Impl::NativeBindSpec{s1Idx, &p.dmlMedStage1, {&p.tMedAttn2Ps, &p.tMedImg4x, &p.tTimestep}, {&p.tMedStage1[0]}, false});
            if (p.useAsyncCoarse) {
                specs.push_back(Impl::NativeBindSpec{s1Idx, &p.dmlMedStage1Async[0], {&p.tMedAttn2Ps, &p.tMedImg4x, &p.tTimestepAsync}, {&p.tMedStage1[0]}, true});
                specs.push_back(Impl::NativeBindSpec{s1Idx, &p.dmlMedStage1Async[1], {&p.tMedAttn2Ps, &p.tMedImg4x, &p.tTimestepAsync}, {&p.tMedStage1[1]}, true});
            }
            addOp(plan.stage2, p.dmlMedStage2, {&p.tMedAttn1Ps, &p.tMedImg2x, &p.tMedMidWarp, &p.tTimestep}, {&p.tMedStage2});

            if (!p.initializeNativeDmlOps(uniqueOps, specs)) return fail();
        } else {
            amd_vfg_detail::HighNativeDmlPlan plan;
            try {
                std::unordered_map<std::string, amd_vfg_detail::FgxTensor> weights;
                if (!amd_vfg_detail::loadFgxEma32Weights(modelPath.wstring(), weights, builderErr) ||
                    !amd_vfg_detail::buildFgxHighNativeDml(p.dmlDevice.Get(), weights, p.geo.padH, p.geo.padW, plan, builderErr)) {
                    log::error("amd-vfg", std::format("FGXEMA32 native DirectML setup failed: {}", builderErr));
                    return fail();
                }
            } catch (const std::bad_alloc&) {
                log::error("amd-vfg", "Insufficient memory for FGXEMA32 native DirectML setup");
                return fail();
            }

            if (!p.createPipelineFromDxil("VfgAmdPreprocess.dxil", 6u, 2u, 1u, true, p.preRootSig, p.prePso) ||
                !p.createPipelineFromDxil("VfgAmdWindowCrossAttnCompact.dxil", 10u, 4u, 2u, false, p.attnRootSig, p.attnPso) ||
                !p.createPipelineFromDxil("VfgAmdHighDwGelu.dxil", 3u, 2u, 1u, false, p.highDwRootSig, p.highDwPso) ||
                !p.createPipelineFromDxil("VfgAmdFlowMidWarpSlot.dxil", 2u, 1u, 3u, false, p.midWarpRootSig, p.midWarpPso) ||
                !p.createPipelineFromDxil("VfgAmdFinalMergeDirect.dxil", 11u, 6u, 1u, true, p.mergeRootSig, p.mergePso) ||
                !p.createPipelineFromDxil("VfgAmdShotChange.dxil", kShotChangeConstants, 2u, 1u, false, p.cutRootSig, p.cutPso)) {
                return fail();
            }

            const int64_t H4 = H / 8, W4 = W / 8;
            const int64_t H5 = H / 16, W5 = W / 16;
            p.b4NW = plan.b4NW; p.b4Hp = plan.b4Hp; p.b4Wp = plan.b4Wp;
            p.b4PadL = plan.b4PadL; p.b4PadT = plan.b4PadT; p.b4NWx = plan.b4NWx;
            p.b5NW = plan.b5NW; p.b5Hp = plan.b5Hp; p.b5Wp = plan.b5Wp;
            p.b5PadL = plan.b5PadL; p.b5PadT = plan.b5PadT; p.b5NWx = plan.b5NWx;

            if (!p.allocFp16Tensor(p.tImgSlot[0],    {1, 3,  H,  W}) ||
                !p.allocFp16Tensor(p.tImgSlot[1],    {1, 3,  H,  W}) ||
                !p.allocFp16Tensor(p.tHighStemXn1[0],{1, H4 * W4, 256}) ||
                !p.allocFp16Tensor(p.tHighStemXn1[1],{1, H4 * W4, 256}) ||
                !p.allocFp16Tensor(p.tHighStemQkv[0],{1, H4 * W4, 768}) ||
                !p.allocFp16Tensor(p.tHighStemQkv[1],{1, H4 * W4, 768}) ||
                !p.allocFp16Tensor(p.tB4Mot,         {2, 16, h2, w2}) ||
                !p.allocFp16Tensor(p.tB4App,         {2, 16, h2, w2}) ||
                !p.allocFp16Tensor(p.tB5Mot,         {2, 32, h4, w4}) ||
                !p.allocFp16Tensor(p.tB5App,         {2, 32, h4, w4}) ||
                !p.allocFp16Tensor(p.tTimestep,      {1, 1,  1,  1}) ||
                (p.useAsyncCoarse && !p.allocFp16Tensor(p.tTimestepAsync, {1, 1, 1, 1})) ||
                !p.allocFp16Tensor(p.tB0Out[0],      {1, 12, h4, w4}) ||
                !p.allocFp16Tensor(p.tB0Out[1],      {1, 12, h4, w4}) ||
                !p.allocFp16Tensor(p.tB1Extra,       {1, 30, h2, w2}) ||
                !p.allocFp16Tensor(p.tB1Out,         {1, 12, h2, w2}) ||
                !p.allocFp16Tensor(p.tB4Xn1[0],      {2, H4 * W4, 256}) ||
                !p.allocFp16Tensor(p.tB4Xn1[1],      {2, H4 * W4, 256}) ||
                !p.allocFp16Tensor(p.tB4Qkv,         {2, H4 * W4, 768}) ||
                !p.allocFp16Tensor(p.tB4AppWin,      {2, H4 * W4, 256}) ||
                !p.allocFp16Tensor(p.tB4MotDiff,     {2, H4 * W4, 64}) ||
                !p.allocFp16Tensor(p.tB4MlpIn,       {2, H4 * W4, 1024}) ||
                !p.allocFp16Tensor(p.tB4MlpOut,      {2, H4 * W4, 1024}) ||
                !p.allocFp16Tensor(p.tB4MotAcc[0],   {2, H4 * W4, 64}) ||
                !p.allocFp16Tensor(p.tB4MotAcc[1],   {2, H4 * W4, 64}) ||
                !p.allocFp16Tensor(p.tB4MotAcc[2],   {2, H4 * W4, 64}) ||
                !p.allocFp16Tensor(p.tB4MotAcc[3],   {2, H4 * W4, 64}) ||
                !p.allocFp16Tensor(p.tB5Xn1[0],      {2, H5 * W5, 512}) ||
                !p.allocFp16Tensor(p.tB5Xn1[1],      {2, H5 * W5, 512}) ||
                !p.allocFp16Tensor(p.tB5Qkv,         {2, H5 * W5, 1536}) ||
                !p.allocFp16Tensor(p.tB5AppWin,      {2, H5 * W5, 512}) ||
                !p.allocFp16Tensor(p.tB5MotDiff,     {2, H5 * W5, 128}) ||
                !p.allocFp16Tensor(p.tB5MlpIn,       {2, H5 * W5, 2048}) ||
                !p.allocFp16Tensor(p.tB5MlpOut,      {2, H5 * W5, 2048}) ||
                !p.allocFp16Tensor(p.tB5MotAcc[0],   {2, H5 * W5, 128}) ||
                !p.allocFp16Tensor(p.tB5MotAcc[1],   {2, H5 * W5, 128}) ||
                !p.allocFp16Tensor(p.tB5MotAcc[2],   {2, H5 * W5, 128}) ||
                !p.allocFp16Tensor(p.tB5MotAcc[3],   {2, H5 * W5, 128})) {
                return fail();
            }

            for (int s = 0; s < 2; ++s) {
                if (!p.uploadStaticBuffer(plan.b4MaskBits[s].data(), plan.b4MaskBits[s].size() * 4u, p.b4MaskBuf[s]) ||
                    !p.uploadStaticBuffer(plan.b5MaskBits[s].data(), plan.b5MaskBits[s].size() * 4u, p.b5MaskBuf[s])) {
                    return fail();
                }
            }
            for (int bi = 0; bi < 4; ++bi) {
                if (!p.uploadStaticBuffer(plan.b4CorFp16[bi].data(),    plan.b4CorFp16[bi].size() * 2u,    p.b4CorBuf[bi]) ||
                    !p.uploadStaticBuffer(plan.b5CorFp16[bi].data(),    plan.b5CorFp16[bi].size() * 2u,    p.b5CorBuf[bi]) ||
                    !p.uploadStaticBuffer(plan.b4QkvPadFp16[bi].data(), plan.b4QkvPadFp16[bi].size() * 2u, p.b4QkvPadBuf[bi]) ||
                    !p.uploadStaticBuffer(plan.b5QkvPadFp16[bi].data(), plan.b5QkvPadFp16[bi].size() * 2u, p.b5QkvPadBuf[bi]) ||
                    !p.uploadStaticBuffer(plan.b4DwWbFp16[bi].data(),   plan.b4DwWbFp16[bi].size() * 2u,   p.b4DwWbBuf[bi]) ||
                    !p.uploadStaticBuffer(plan.b5DwWbFp16[bi].data(),   plan.b5DwWbFp16[bi].size() * 2u,   p.b5DwWbBuf[bi])) {
                    return fail();
                }
            }

            std::vector<amd_vfg_detail::DmlCompiledGraph*> uniqueOps;
            std::vector<Impl::NativeBindSpec> specs;
            uniqueOps.reserve(19);
            specs.reserve(21);

            // Op 0: shared endpointStem, 2 pre-bound parity tables
            const uint32_t stemIdx = uint32_t(uniqueOps.size());
            uniqueOps.push_back(&plan.endpointStem);
            specs.push_back(Impl::NativeBindSpec{stemIdx, &p.dmlHighStem[0], {&p.tImgSlot[0]}, {&p.tHighStemXn1[0], &p.tHighStemQkv[0]}});
            specs.push_back(Impl::NativeBindSpec{stemIdx, &p.dmlHighStem[1], {&p.tImgSlot[1]}, {&p.tHighStemXn1[1], &p.tHighStemQkv[1]}});

            // Ops 1..16: blockA[0..7] and blockB[0..7] split around HLSL NHWC DWConv+FastGELU
            for (int b = 0; b < 8; ++b) {
                const bool isS5 = (b >= 4);
                const int bi = b & 3;
                const auto& xArr   = isS5 ? p.tB5Xn1    : p.tB4Xn1;
                const auto& appBuf = isS5 ? p.tB5AppWin : p.tB4AppWin;
                const auto& motBuf = isS5 ? p.tB5MotDiff: p.tB4MotDiff;
                const auto& mlpIn  = isS5 ? p.tB5MlpIn  : p.tB4MlpIn;
                const auto& mlpOut = isS5 ? p.tB5MlpOut : p.tB4MlpOut;
                const auto& qkvBuf = isS5 ? p.tB5Qkv    : p.tB4Qkv;
                const auto& motAcc = isS5 ? p.tB5MotAcc : p.tB4MotAcc;

                const uint32_t idxA = uint32_t(uniqueOps.size());
                uniqueOps.push_back(&plan.blockA[b]);
                specs.push_back(Impl::NativeBindSpec{idxA, &p.dmlHighBlockA[b],
                    {&xArr[0], &appBuf, &motBuf},
                    {&motAcc[bi], &xArr[1], &mlpIn}});

                const uint32_t idxB = uint32_t(uniqueOps.size());
                uniqueOps.push_back(&plan.blockB[b]);
                if (bi < 3) {
                    specs.push_back(Impl::NativeBindSpec{idxB, &p.dmlHighBlockB[b],
                        {&xArr[1], &mlpOut},
                        {&xArr[0], &qkvBuf}});
                } else if (!isS5) {
                    specs.push_back(Impl::NativeBindSpec{idxB, &p.dmlHighBlockB[b],
                        {&xArr[1], &mlpOut, &p.tB4MotAcc[0], &p.tB4MotAcc[1], &p.tB4MotAcc[2], &p.tB4MotAcc[3]},
                        {&p.tB4Mot, &p.tB4App, &p.tB5Xn1[0], &p.tB5Qkv}});
                } else {
                    specs.push_back(Impl::NativeBindSpec{idxB, &p.dmlHighBlockB[b],
                        {&xArr[1], &mlpOut, &p.tB5MotAcc[0], &p.tB5MotAcc[1], &p.tB5MotAcc[2], &p.tB5MotAcc[3]},
                        {&p.tB5Mot, &p.tB5App}});
                }
            }

            // Op 17: shared flowB0, 2 direct parity tables (+ 4 async compute tables when maxMultiplier >= 3)
            const uint32_t fb0Idx = uint32_t(uniqueOps.size());
            uniqueOps.push_back(&plan.flowB0);
            specs.push_back(Impl::NativeBindSpec{fb0Idx, &p.dmlHighFlowB0[0],
                {&p.tImgSlot[1], &p.tImgSlot[0], &p.tB5Mot, &p.tB5App, &p.tTimestep}, {&p.tB0Out[0]}, false});
            specs.push_back(Impl::NativeBindSpec{fb0Idx, &p.dmlHighFlowB0[1],
                {&p.tImgSlot[0], &p.tImgSlot[1], &p.tB5Mot, &p.tB5App, &p.tTimestep}, {&p.tB0Out[0]}, false});
            if (p.useAsyncCoarse) {
                for (uint32_t cs = 0; cs < 2; ++cs) {
                    specs.push_back(Impl::NativeBindSpec{fb0Idx, &p.dmlHighFlowB0Async[0u + cs],
                        {&p.tImgSlot[1], &p.tImgSlot[0], &p.tB5Mot, &p.tB5App, &p.tTimestepAsync}, {&p.tB0Out[cs]}, true});
                    specs.push_back(Impl::NativeBindSpec{fb0Idx, &p.dmlHighFlowB0Async[2u + cs],
                        {&p.tImgSlot[0], &p.tImgSlot[1], &p.tB5Mot, &p.tB5App, &p.tTimestepAsync}, {&p.tB0Out[cs]}, true});
                }
            }

            // Op 18: flowB1 -> direct b1_out [1, 12, h2, w2]
            const uint32_t fb1Idx = uint32_t(uniqueOps.size());
            uniqueOps.push_back(&plan.flowB1);
            specs.push_back(Impl::NativeBindSpec{fb1Idx, &p.dmlHighFlowB1,
                {&p.tB4Mot, &p.tB4App, &p.tB1Extra, &p.tTimestep}, {&p.tB1Out}});

            if (!p.initializeNativeDmlOps(uniqueOps, specs)) return fail();
        }
    } else {
        amd_vfg_detail::FgxHybridBackbonePlan hybridPlan;
        amd_vfg_detail::FgxMediumHybridBackbonePlan medHybridPlan;
        retryPlainOrt = p.ortGraphReplay;
        if (quality == 1u) {
            bool medHlslGelu = true;
            {
                wchar_t envBuf[16]{};
                if (GetEnvironmentVariableW(L"VEYRA_TEST_MED_HLSL_GELU", envBuf, 16) > 0 && envBuf[0] == L'0') {
                    medHlslGelu = false;
                }
            }
            p.medHlslGelu = medHlslGelu;
            std::vector<uint8_t> s1Bytes, s2Bytes;
            try {
                std::unordered_map<std::string, amd_vfg_detail::FgxTensor> weights;
                if (!amd_vfg_detail::loadFgxMediumWeights(modelPath.wstring(), weights, builderErr) ||
                    !amd_vfg_detail::buildFgxMediumHybridBackbone(weights, p.geo.padH, p.geo.padW, medHlslGelu, medHybridPlan, builderErr) ||
                    !amd_vfg_detail::buildFgxMediumStage1Onnx(weights, p.geo.padH, p.geo.padW, s1Bytes, builderErr) ||
                    !amd_vfg_detail::buildFgxMediumStage2Onnx(weights, p.geo.padH, p.geo.padW, s2Bytes, builderErr)) {
                    log::error("amd-vfg", std::format("FGX_Medium model setup failed: {}", builderErr));
                    return fail();
                }
            } catch (const std::bad_alloc&) {
                log::error("amd-vfg", "Insufficient memory for FGX_Medium model setup");
                return fail();
            }
            log::info("amd-vfg", std::format("loaded FGX_Medium weights & built {} hybrid ONNX graphs for {}x{} flow={}p (pad={}x{}, hlslGelu={}, graphCapture={})",
                medHybridPlan.segOnnx.size() + 2u, width, height, targetFlowRes, p.geo.padW, p.geo.padH,
                medHlslGelu ? 1 : 0, p.ortGraphReplay ? 1 : 0));
            p.medSegSess.assign(medHybridPlan.segOnnx.size(), nullptr);
            for (size_t i = 0; i < medHybridPlan.segOnnx.size(); ++i) {
                const std::string tag = std::format("med_seg{}", i);
                if (!p.createSessionFromBytes(tag.c_str(), medHybridPlan.segOnnx[i], p.medSegSess[i])) {
                    return fail();
                }
                medHybridPlan.segOnnx[i].clear();
                medHybridPlan.segOnnx[i].shrink_to_fit();
            }
            if (!p.createSessionFromBytes("med_s1", s1Bytes, p.medS1Session) ||
                !p.createSessionFromBytes("med_s2", s2Bytes, p.medS2Session)) {
                return fail();
            }
            s1Bytes.clear(); s1Bytes.shrink_to_fit();
            s2Bytes.clear(); s2Bytes.shrink_to_fit();
            if (!p.createPipelineFromDxil("VfgAmdMedPreprocess.dxil", 8u, 2u, 3u, true, p.preRootSig, p.prePso) ||
                !p.createPipelineFromDxil("VfgAmdMedWindowAttn.dxil", 6u, 2u, 1u, false, p.attnRootSig, p.attnPso) ||
                (medHlslGelu && !p.createPipelineFromDxil("VfgAmdMedExactGelu.dxil", 1u, 0u, 1u, false, p.medGeluRootSig, p.medGeluPso)) ||
                !p.createPipelineFromDxil("VfgAmdMedMidWarp.dxil", 2u, 2u, 1u, false, p.midWarpRootSig, p.midWarpPso) ||
                !p.createPipelineFromDxil("VfgAmdMedFinalWarp.dxil", 10u, 5u, 1u, true, p.mergeRootSig, p.mergePso) ||
                !p.createPipelineFromDxil("VfgAmdShotChange.dxil", kShotChangeConstants, 2u, 1u, false, p.cutRootSig, p.cutPso)) {
                return fail();
            }
        } else {
            std::vector<uint8_t> fb0Bytes, fb1Bytes;
            try {
                std::unordered_map<std::string, amd_vfg_detail::FgxTensor> weights;
                if (!amd_vfg_detail::loadFgxEma32Weights(modelPath.wstring(), weights, builderErr) ||
                    !amd_vfg_detail::buildFgxEma32HybridBackbone(weights, p.geo.padH, p.geo.padW, hybridPlan, builderErr) ||
                    !amd_vfg_detail::buildFgxEma32FlowB0Onnx(weights, p.geo.padH, p.geo.padW, fb0Bytes, builderErr) ||
                    !amd_vfg_detail::buildFgxEma32FlowB1Onnx(weights, p.geo.padH, p.geo.padW, fb1Bytes, builderErr)) {
                    log::error("amd-vfg", std::format("FGXEMA32 model setup failed: {}", builderErr));
                    return fail();
                }
            } catch (const std::bad_alloc&) {
                log::error("amd-vfg", "Insufficient memory for FGXEMA32 model setup");
                return fail();
            }

            log::info("amd-vfg", std::format("loaded weights & built 11 ONNX graphs for {}x{} flow={}p (pad={}x{})",
                width, height, targetFlowRes, p.geo.padW, p.geo.padH));
            for (int i = 0; i < 9; ++i) {
                const std::string tag = std::format("bb_s{}", i);
                if (!p.createSessionFromBytes(tag.c_str(), hybridPlan.segOnnx[i], p.bbSegSess[i])) {
                    return fail();
                }
                hybridPlan.segOnnx[i].clear();
                hybridPlan.segOnnx[i].shrink_to_fit();
            }
            if (!p.createSessionFromBytes("flow_b0", fb0Bytes, p.fb0Session) ||
                !p.createSessionFromBytes("flow_b1", fb1Bytes, p.fb1Session)) {
                return fail();
            }
            fb0Bytes.clear(); fb0Bytes.shrink_to_fit();
            fb1Bytes.clear(); fb1Bytes.shrink_to_fit();
            log::info("amd-vfg", "compiled 11 DirectML sessions; creating 5 HLSL compute pipelines");

            if (!p.createPipelineFromDxil("VfgAmdPreprocess.dxil", 6u, 2u, 1u, true, p.preRootSig, p.prePso) ||
                !p.createPipelineFromDxil("VfgAmdWindowCrossAttn.dxil", 4u, 3u, 2u, false, p.attnRootSig, p.attnPso) ||
                !p.createPipelineFromDxil("VfgAmdFlowMidWarp.dxil", 2u, 2u, 1u, false, p.midWarpRootSig, p.midWarpPso) ||
                !p.createPipelineFromDxil("VfgAmdFinalMerge.dxil", 11u, 6u, 1u, true, p.mergeRootSig, p.mergePso) ||
                !p.createPipelineFromDxil("VfgAmdShotChange.dxil", kShotChangeConstants, 2u, 1u, false, p.cutRootSig, p.cutPso)) {
                return fail();
            }
        }

        if (!p.createDescriptorHeap(0u)) return fail();

        if (quality == 1u) {
            const int64_t h8 = H / 8, w8 = W / 8, n1 = h8 * w8;
            const int64_t h16 = H / 16, w16 = W / 16, n2 = h16 * w16;
            if (!p.allocFp16Tensor(p.tMedImg1x,   {1, 6,  H,  W}) ||
                !p.allocFp16Tensor(p.tMedImg2x,   {1, 6,  h2, w2}) ||
                !p.allocFp16Tensor(p.tMedImg4x,   {1, 6,  h4, w4}) ||
                !p.allocFp16Tensor(p.tMedAttn1Ps, {1, 8,  h2, w2}) ||
                !p.allocFp16Tensor(p.tMedAttn2Ps, {1, 16, h4, w4}) ||
                !p.allocFp16Tensor(p.tTimestep,   {1, 1,  1,  1}) ||
                !p.allocFp16Tensor(p.tMedStage1[0], {1, 12, h4, w4}) ||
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
            p.medSegBind.assign(p.medSegSess.size(), nullptr);
            for (size_t i = 0; i < p.medSegSess.size(); ++i) {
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
                !p.checkOrt(p.rt.ort->BindOutput(p.medS1Binding, "stage1_out", p.tMedStage1[0].val), "BindOutput(med_s1.stage1_out)")) {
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
        } else {
            const int64_t H4 = H / 8, W4 = W / 8;
            const int64_t H5 = H / 16, W5 = W / 16;
            p.b4NW = hybridPlan.b4NW;
            p.b5NW = hybridPlan.b5NW;
            const int64_t nW4 = int64_t(p.b4NW), nW5 = int64_t(p.b5NW);

            if (!p.allocFp16Tensor(p.tImgsPad,      {2, 3,  H,  W}) ||
                !p.allocFp16Tensor(p.tB4Mot,        {2, 16, h2, w2}) ||
                !p.allocFp16Tensor(p.tB4App,        {2, 16, h2, w2}) ||
                !p.allocFp16Tensor(p.tB5Mot,        {2, 32, h4, w4}) ||
                !p.allocFp16Tensor(p.tB5App,        {2, 32, h4, w4}) ||
                !p.allocFp16Tensor(p.tTimestep,     {1, 1,  1,  1}) ||
                !p.allocFp16Tensor(p.tB0Out[0],     {1, 12, h4, w4}) ||
                !p.allocFp16Tensor(p.tB1Extra,      {1, 30, h2, w2}) ||
                !p.allocFp16Tensor(p.tFlow,         {1, 8,  H,  W}) ||
                !p.allocFp16Tensor(p.tMask,         {1, 4,  H,  W}) ||
                !p.allocFp16Tensor(p.tB4Xn1[0],     {2, H4 * W4, 256}) ||
                !p.allocFp16Tensor(p.tB4Xn1[1],     {2, H4 * W4, 256}) ||
                !p.allocFp16Tensor(p.tB4Qkv,        {2, nW4, 49, 768}) ||
                !p.allocFp16Tensor(p.tB4AppWin,     {2, nW4 * 49, 256}) ||
                !p.allocFp16Tensor(p.tB4MotDiff,    {2, nW4 * 49, 64}) ||
                !p.allocFp16Tensor(p.tB4MotAcc[0],  {2, H4 * W4, 64}) ||
                !p.allocFp16Tensor(p.tB4MotAcc[1],  {2, H4 * W4, 64}) ||
                !p.allocFp16Tensor(p.tB4MotAcc[2],  {2, H4 * W4, 64}) ||
                !p.allocFp16Tensor(p.tB5Xn1[0],     {2, H5 * W5, 512}) ||
                !p.allocFp16Tensor(p.tB5Xn1[1],     {2, H5 * W5, 512}) ||
                !p.allocFp16Tensor(p.tB5Qkv,        {2, nW5, 49, 1536}) ||
                !p.allocFp16Tensor(p.tB5AppWin,     {2, nW5 * 49, 512}) ||
                !p.allocFp16Tensor(p.tB5MotDiff,    {2, nW5 * 49, 128}) ||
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

            if (!bindIn(0, "imgs_pad", p.tImgsPad) || !bindOut(0, "xn1_out", p.tB4Xn1[0]) || !bindOut(0, "qkv_out", p.tB4Qkv)) {
                return fail();
            }
            for (int k = 1; k <= 3; ++k) {
                const int inSlot = (k - 1) & 1, outSlot = k & 1;
                if (!bindIn(k, "xn1_in", p.tB4Xn1[inSlot]) || !bindIn(k, "app_win", p.tB4AppWin) || !bindIn(k, "mot_diff", p.tB4MotDiff) ||
                    !bindOut(k, "mot_out", p.tB4MotAcc[k - 1]) || !bindOut(k, "xn1_out", p.tB4Xn1[outSlot]) || !bindOut(k, "qkv_out", p.tB4Qkv)) {
                    return fail();
                }
            }
            if (!bindIn(4, "xn1_in", p.tB4Xn1[1]) || !bindIn(4, "app_win", p.tB4AppWin) || !bindIn(4, "mot_diff", p.tB4MotDiff) ||
                !bindIn(4, "mot0", p.tB4MotAcc[0]) || !bindIn(4, "mot1", p.tB4MotAcc[1]) || !bindIn(4, "mot2", p.tB4MotAcc[2]) ||
                !bindOut(4, "b4_mot_ps", p.tB4Mot) || !bindOut(4, "b4_app_ps", p.tB4App) ||
                !bindOut(4, "xn1_out", p.tB5Xn1[0]) || !bindOut(4, "qkv_out", p.tB5Qkv)) {
                return fail();
            }
            for (int k = 1; k <= 3; ++k) {
                const int seg = 4 + k, inSlot = (k - 1) & 1, outSlot = k & 1;
                if (!bindIn(seg, "xn1_in", p.tB5Xn1[inSlot]) || !bindIn(seg, "app_win", p.tB5AppWin) || !bindIn(seg, "mot_diff", p.tB5MotDiff) ||
                    !bindOut(seg, "mot_out", p.tB5MotAcc[k - 1]) || !bindOut(seg, "xn1_out", p.tB5Xn1[outSlot]) || !bindOut(seg, "qkv_out", p.tB5Qkv)) {
                    return fail();
                }
            }
            if (!bindIn(8, "xn1_in", p.tB5Xn1[1]) || !bindIn(8, "app_win", p.tB5AppWin) || !bindIn(8, "mot_diff", p.tB5MotDiff) ||
                !bindIn(8, "mot0", p.tB5MotAcc[0]) || !bindIn(8, "mot1", p.tB5MotAcc[1]) || !bindIn(8, "mot2", p.tB5MotAcc[2]) ||
                !bindOut(8, "b5_mot_ps", p.tB5Mot) || !bindOut(8, "b5_app_ps", p.tB5App)) {
                return fail();
            }

            if (!p.checkOrt(p.rt.ort->CreateIoBinding(p.fb0Session, &p.fb0Binding), "CreateIoBinding(flow_b0)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.fb0Binding, "imgs_pad", p.tImgsPad.val), "BindInput(fb0.imgs_pad)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.fb0Binding, "b5_mot_ps", p.tB5Mot.val), "BindInput(fb0.b5_mot_ps)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.fb0Binding, "b5_app_ps", p.tB5App.val), "BindInput(fb0.b5_app_ps)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.fb0Binding, "timestep", p.tTimestep.val), "BindInput(fb0.timestep)") ||
                !p.checkOrt(p.rt.ort->BindOutput(p.fb0Binding, "b0_out", p.tB0Out[0].val), "BindOutput(fb0.b0_out)")) {
                return fail();
            }
            if (!p.checkOrt(p.rt.ort->CreateIoBinding(p.fb1Session, &p.fb1Binding), "CreateIoBinding(flow_b1)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "b4_mot_ps", p.tB4Mot.val), "BindInput(fb1.b4_mot_ps)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "b4_app_ps", p.tB4App.val), "BindInput(fb1.b4_app_ps)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "b1_extra", p.tB1Extra.val), "BindInput(fb1.b1_extra)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "b0_out", p.tB0Out[0].val), "BindInput(fb1.b0_out)") ||
                !p.checkOrt(p.rt.ort->BindInput(p.fb1Binding, "timestep", p.tTimestep.val), "BindInput(fb1.timestep)") ||
                !p.checkOrt(p.rt.ort->BindOutput(p.fb1Binding, "flow", p.tFlow.val), "BindOutput(fb1.flow)") ||
                !p.checkOrt(p.rt.ort->BindOutput(p.fb1Binding, "mask", p.tMask.val), "BindOutput(fb1.mask)")) {
                return fail();
            }
        }
    }

    if (p.ortGraphReplay && !p.primeOrtGraphs()) return fail();
    p.populateStaticDescriptors();
    p.ready = true;
    p.failed = false;

    const double initMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - startTime).count();
    log::info("amd-vfg", std::format(
        "VFG DirectML+HLSL ready ({}, {}) vendor={} adapter={} size={}x{} flow={}x{} pad={}x{} format={} maxMult={}X flowShort={}p initMs={:.0f}",
        quality == 1u ? "FGX_Medium" : "FGXEMA32 High",
        p.useNativeDml ? "native-dml" : (p.ortGraphReplay ? "ort-dml-replay" : "ort-dml"),
        context.adapter().vendorIdHex,
        runtime::pathUtf8(fs::path(context.adapter().description)),
        width, height, p.geo.flowW, p.geo.flowH, p.geo.padW, p.geo.padH,
        unsigned(format), multiplier, targetFlowRes, initMs));
    return true;
}

bool VfgAmdDmlBackend::created() const { return impl_ && impl_->ready; }
bool VfgAmdDmlBackend::hasPair() const { return created() && impl_->havePair; }
bool VfgAmdDmlBackend::failed() const { return impl_ && impl_->failed; }

bool VfgAmdDmlBackend::refreshInputRegion(ID3D12GraphicsCommandList* list,
                                          ID3D12Resource* texture,
                                          unsigned parity,
                                          const D3D12_BOX& box) {
    if (!created()) return false;
    auto& p = *impl_;
    if (p.failed || !list || !texture || parity > 1u || !p.haveFrame) return false;
    if (box.left >= box.right || box.top >= box.bottom || box.right > p.width || box.bottom > p.height) return false;
    const auto desc = texture->GetDesc();
    if (desc.Width != p.width || desc.Height != p.height || desc.Format != p.format) return false;
    if (p.inputStates[parity] != D3D12_RESOURCE_STATE_COPY_DEST) {
        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, p.inputs[parity].Get(), p.inputStates[parity], D3D12_RESOURCE_STATE_COPY_DEST);
        list->ResourceBarrier(1, &b);
        p.inputStates[parity] = D3D12_RESOURCE_STATE_COPY_DEST;
    }
    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource = texture;
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource = p.inputs[parity].Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&dst, box.left, box.top, 0, &src, &box);
    {
        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, p.inputs[parity].Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &b);
        p.inputStates[parity] = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    }
    // Invalidate cached Native DirectML High endpoint preprocess/stem features so the
    // next capture/generate recomputes optical flow from the refreshed input texture.
    p.highImgValid[parity] = false;
    p.highStemValid[parity] = false;
    p.backboneValid = false;
    return true;
}

bool VfgAmdDmlBackend::capture(ID3D12GraphicsCommandList* list,
                               ID3D12Resource* texture,
                               unsigned parity,
                               CaptureMode mode) {
    if (!created()) return false;
    auto& p = *impl_;
    if (p.failed || !list || !texture || parity > 1u) return false;
    const auto desc = texture->GetDesc();
    if (desc.Width != p.width || desc.Height != p.height || desc.Format != p.format) return false;

    p.hasGpuWork = true;
    if (p.useAsyncCoarse && p.asyncDoneFence && p.asyncDoneVal > 0) {
        (void)p.queue->Wait(p.asyncDoneFence.Get(), p.asyncDoneVal);
    }
    p.asyncPending = false;
    p.captureSources[parity] = texture;
    // Copy real frame into inputs[parity] and transition to SRV
    if (p.inputStates[parity] != D3D12_RESOURCE_STATE_COPY_DEST) {
        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, p.inputs[parity].Get(), p.inputStates[parity], D3D12_RESOURCE_STATE_COPY_DEST);
        list->ResourceBarrier(1, &b);
        p.inputStates[parity] = D3D12_RESOURCE_STATE_COPY_DEST;
    }
    list->CopyResource(p.inputs[parity].Get(), texture);
    {
        D3D12_RESOURCE_BARRIER b{};
        transitionBarrier(b, p.inputs[parity].Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &b);
        p.inputStates[parity] = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    }

    // For Native DirectML High, preprocess the incoming single endpoint frame into tImgSlot[parity]
    // immediately (even on HistoryOnly or first ComparePair) so steady state preprocesses ONCE per pair!
    auto recordHighEndpointPreprocess = [&](unsigned slotIdx) {
        ID3D12DescriptorHeap* heaps[] = {p.descHeap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(p.preRootSig.Get());
        list->SetPipelineState(p.prePso.Get());
        const uint32_t consts[6] = {p.geo.flowW, p.geo.flowH, p.geo.padW, p.geo.padH, p.geo.padL, p.geo.padT};
        list->SetComputeRoot32BitConstants(0, 6, consts, 0);
        list->SetComputeRootDescriptorTable(1, p.slotGpu(Impl::kPreSlotBase + slotIdx));
        list->Dispatch(((p.geo.padW / 2u) + 15u) / 16u, (p.geo.padH + 15u) / 16u, 1u);

        D3D12_RESOURCE_BARRIER uavB{};
        uavB.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        uavB.UAV.pResource = p.tImgSlot[slotIdx].res.Get();
        list->ResourceBarrier(1, &uavB);
        p.highImgValid[slotIdx] = true;
        p.highStemValid[slotIdx] = false;
    };

    if (p.useNativeDml && p.quality == 2u) {
        recordHighEndpointPreprocess(parity);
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
    if (canCompare && p.inputStates[prevIdx] != D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) {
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

    if (p.useNativeDml && p.quality == 2u) {
        if (!p.highImgValid[prevIdx]) {
            recordHighEndpointPreprocess(prevIdx);
        }
    } else {
        // Record PreprocessCS directly onto caller's command list (zero extra submission)
        ID3D12DescriptorHeap* heaps[] = {p.descHeap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(p.preRootSig.Get());
        list->SetPipelineState(p.prePso.Get());
        if (p.quality == 1u) {
            const uint32_t consts[8] = {
                p.geo.srcW, p.geo.srcH, p.geo.flowW, p.geo.flowH,
                p.geo.padW, p.geo.padH, p.geo.padL, p.geo.padT
            };
            list->SetComputeRoot32BitConstants(0, 8, consts, 0);
            list->SetComputeRootDescriptorTable(1, p.slotGpu(Impl::kPreSlotBase + parity));
            list->Dispatch(((p.geo.padW / 4u) + 7u) / 8u, ((p.geo.padH / 4u) + 7u) / 8u, 1u);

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

    if (p.useNativeDml) {
        if (checkpoint) checkpoint();

        auto recordBackbone = [&](ID3D12GraphicsCommandList* list, auto& mark) {
            if (p.backboneValid) return;
            if (p.quality == 1u) {
                p.recordDmlDispatch(list, p.dmlMedStem); mark("medStem");
                for (uint32_t b = 0; b < 8u; ++b) {
                    const bool isA2 = (b >= 4u);
                    const uint32_t bi = b & 3u;
                    p.recordMedWindowAttn(list, isA2, bi); mark(isA2 ? "a2_attn" : "a1_attn");
                    p.recordDmlDispatch(list, p.dmlMedBlockA[b]); mark(isA2 ? "a2_blkA" : "a1_blkA");
                    p.recordMedExactGelu(list, isA2); mark(isA2 ? "a2_gelu" : "a1_gelu");
                    p.recordDmlDispatch(list, p.dmlMedBlockB[b]); mark(isA2 ? "a2_blkB" : "a1_blkB");
                }
            } else {
                const unsigned prevIdx = 1u - parity;
                const unsigned currIdx = parity;
                if (!p.highStemValid[prevIdx]) {
                    p.recordDmlDispatch(list, p.dmlHighStem[prevIdx]); mark("stemPrev");
                    p.highStemValid[prevIdx] = true;
                }
                if (!p.highStemValid[currIdx]) {
                    p.recordDmlDispatch(list, p.dmlHighStem[currIdx]); mark("stemCurr");
                    p.highStemValid[currIdx] = true;
                }

                // Assemble paired [prev, curr] real-token stem buffers from cached single-endpoint slots.
                D3D12_RESOURCE_BARRIER preCopy[6]{};
                transitionBarrier(preCopy[0], p.tHighStemXn1[prevIdx].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                transitionBarrier(preCopy[1], p.tHighStemXn1[currIdx].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                transitionBarrier(preCopy[2], p.tHighStemQkv[prevIdx].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                transitionBarrier(preCopy[3], p.tHighStemQkv[currIdx].res.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                transitionBarrier(preCopy[4], p.tB4Xn1[0].res.Get(),             D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
                transitionBarrier(preCopy[5], p.tB4Qkv.res.Get(),                D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
                list->ResourceBarrier(6, preCopy);

                const uint64_t xn1Half = p.tHighStemXn1[0].tensorBytes;
                const uint64_t qkvHalf = p.tHighStemQkv[0].tensorBytes;
                list->CopyBufferRegion(p.tB4Xn1[0].res.Get(), 0,       p.tHighStemXn1[prevIdx].res.Get(), 0, xn1Half);
                list->CopyBufferRegion(p.tB4Xn1[0].res.Get(), xn1Half, p.tHighStemXn1[currIdx].res.Get(), 0, xn1Half);
                list->CopyBufferRegion(p.tB4Qkv.res.Get(),    0,       p.tHighStemQkv[prevIdx].res.Get(), 0, qkvHalf);
                list->CopyBufferRegion(p.tB4Qkv.res.Get(),    qkvHalf, p.tHighStemQkv[currIdx].res.Get(), 0, qkvHalf);

                D3D12_RESOURCE_BARRIER postCopy[6]{};
                transitionBarrier(postCopy[0], p.tHighStemXn1[prevIdx].res.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                transitionBarrier(postCopy[1], p.tHighStemXn1[currIdx].res.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                transitionBarrier(postCopy[2], p.tHighStemQkv[prevIdx].res.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                transitionBarrier(postCopy[3], p.tHighStemQkv[currIdx].res.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                transitionBarrier(postCopy[4], p.tB4Xn1[0].res.Get(),             D3D12_RESOURCE_STATE_COPY_DEST,   D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                transitionBarrier(postCopy[5], p.tB4Qkv.res.Get(),                D3D12_RESOURCE_STATE_COPY_DEST,   D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                list->ResourceBarrier(6, postCopy);
                mark("pairCopy");

                for (uint32_t b = 0; b < 8u; ++b) {
                    const bool isS5 = (b >= 4u);
                    const uint32_t bi = b & 3u;
                    p.recordWindowCrossAttnCompact(list, isS5, bi); mark(isS5 ? "b5_attn" : "b4_attn");
                    p.recordDmlDispatch(list, p.dmlHighBlockA[b]);  mark(isS5 ? "b5_blkA" : "b4_blkA");
                    p.recordHighDwGelu(list, isS5, bi);             mark(isS5 ? "b5_dwGelu" : "b4_dwGelu");
                    p.recordDmlDispatch(list, p.dmlHighBlockB[b]);  mark(isS5 ? "b5_blkB" : "b4_blkB");
                }
            }
            p.backboneValid = true;
        };

        auto recordCoarse = [&](ID3D12GraphicsCommandList* list, auto& mark) {
            if (p.quality == 1u) {
                p.recordDmlDispatch(list, p.dmlMedStage1); mark("medStage1");
            } else {
                p.recordDmlDispatch(list, p.dmlHighFlowB0[parity]); mark("flowB0");
            }
        };

        auto recordFine = [&](ID3D12GraphicsCommandList* list, uint32_t coarseSlot, auto& mark) {
            if (p.quality == 1u) {
                p.recordMedMidWarp(list, coarseSlot); mark("medMidWarp");
                p.recordDmlDispatch(list, p.dmlMedStage2); mark("medStage2");
            } else {
                p.recordFlowMidWarpSlot(list, parity, coarseSlot); mark("flowMidWarp");
                p.recordDmlDispatch(list, p.dmlHighFlowB1); mark("flowB1");
            }
        };

        const bool canAsync = p.useAsyncCoarse && (multiplier >= 3u) && !p.profileOps;
        const bool asyncHit = canAsync && p.asyncPending && p.backboneValid &&
            p.asyncPendingParity == parity && p.asyncPendingSub == subframe && p.asyncPendingMult == multiplier;

        if (asyncHit) {
            const uint32_t coarseSlot = p.asyncPendingSlot;
            const uint64_t waitFence = p.asyncPendingFence;
            p.asyncPending = false;

            if (subframe + 1u < multiplier) {
                const uint64_t syncVal = ++p.asyncSyncVal;
                if (!checkHr(p.queue->Signal(p.asyncSyncFence.Get(), syncVal), "Signal asyncSync(sub)") ||
                    !p.kickAsyncCoarse(parity, subframe + 1u, multiplier, 1u - coarseSlot, syncVal)) {
                    p.failed = true;
                    return false;
                }
            }
            if (!checkHr(p.queue->Wait(p.asyncDoneFence.Get(), waitFence), "Wait asyncDone")) {
                p.failed = true;
                return false;
            }

            uint32_t slot = 0;
            if (!p.acquireMiniSlot(slot)) { p.failed = true; return false; }
            auto* list = p.miniList.Get();
            ID3D12DescriptorHeap* heaps[] = {p.descHeap.Get()};
            list->SetDescriptorHeaps(1, heaps);
            auto noMark = [](const char*) {};
            p.recordTimestepUpload(list, slot, timestep);
            recordFine(list, coarseSlot, noMark);
            if (!p.submitMiniSlot(slot)) { p.failed = true; return false; }
            p.lastCoarseSlot = coarseSlot;
            return true;
        }

        if (canAsync && (subframe + 1u < multiplier)) {
            p.asyncPending = false;
            if (p.asyncDoneFence && p.asyncDoneVal > 0) {
                if (!checkHr(p.queue->Wait(p.asyncDoneFence.Get(), p.asyncDoneVal), "Wait prior asyncDone")) {
                    p.failed = true;
                    return false;
                }
            }
            // CmdList A: Backbone + subframe 1 coarse flow -> slot 0, then signal async compute for subframe 2 -> slot 1
            uint32_t slotA = 0;
            if (!p.acquireMiniSlot(slotA)) { p.failed = true; return false; }
            auto* listA = p.miniList.Get();
            ID3D12DescriptorHeap* heaps[] = {p.descHeap.Get()};
            listA->SetDescriptorHeaps(1, heaps);
            auto noMark = [](const char*) {};
            recordBackbone(listA, noMark);
            p.recordTimestepUpload(listA, slotA, timestep);
            recordCoarse(listA, noMark);
            if (!p.submitMiniSlot(slotA)) { p.failed = true; return false; }

            const uint64_t syncVal = ++p.asyncSyncVal;
            if (!checkHr(p.queue->Signal(p.asyncSyncFence.Get(), syncVal), "Signal asyncSync(bb)") ||
                !p.kickAsyncCoarse(parity, subframe + 1u, multiplier, 1u, syncVal)) {
                p.failed = true;
                return false;
            }

            // CmdList B: MidWarp(slot 0) + FineHead on Direct queue overlapping with async coarse(sub+1 -> slot 1)
            uint32_t slotB = 0;
            if (!p.acquireMiniSlot(slotB)) { p.failed = true; return false; }
            auto* listB = p.miniList.Get();
            listB->SetDescriptorHeaps(1, heaps);
            recordFine(listB, 0u, noMark);
            if (!p.submitMiniSlot(slotB)) { p.failed = true; return false; }
            p.lastCoarseSlot = 0u;
            return true;
        }

        // Single-command-list path (2X, profiling, or async disabled)
        p.asyncPending = false;
        uint32_t slot = 0;
        if (!p.acquireMiniSlot(slot)) { p.failed = true; return false; }
        auto* list = p.miniList.Get();
        ID3D12DescriptorHeap* heaps[] = {p.descHeap.Get()};
        list->SetDescriptorHeaps(1, heaps);

        const bool doProf = p.profileOps && p.profHeap && p.profReadback && ((++p.profFrameCounter) == 15u);
        uint32_t stampIdx = 0;
        if (doProf) {
            p.profLabels.clear();
            list->EndQuery(p.profHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, stampIdx++);
        }
        auto mark = [&](const char* label) {
            if (doProf && stampIdx < Impl::kMaxProfStamps) {
                p.profLabels.push_back(label);
                list->EndQuery(p.profHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, stampIdx++);
            }
        };

        recordBackbone(list, mark);
        p.recordTimestepUpload(list, slot, timestep);
        recordCoarse(list, mark);
        recordFine(list, 0u, mark);

        if (doProf) {
            list->ResolveQueryData(p.profHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, stampIdx, p.profReadback.Get(), 0);
        }
        if (!p.submitMiniSlot(slot)) { p.failed = true; return false; }
        p.lastCoarseSlot = 0u;
        if (doProf && p.waitForGpuFence(p.miniFences[slot], "profReadback")) {
            uint64_t* ts = nullptr;
            D3D12_RANGE rr{0, size_t(stampIdx) * sizeof(uint64_t)};
            if (SUCCEEDED(p.profReadback->Map(0, &rr, reinterpret_cast<void**>(&ts)))) {
                const double toMs = 1000.0 / double(p.profFreq);
                double total = 0.0;
                std::fprintf(stderr, "=== GPU OP PROFILE (q=%u flow=%up) ===\n", p.quality, p.flowResolution);
                for (size_t i = 0; i < p.profLabels.size(); ++i) {
                    const double dt = double(ts[i + 1] - ts[i]) * toMs;
                    total += dt;
                    std::fprintf(stderr, "  %-12s : %6.3f ms\n", p.profLabels[i], dt);
                }
                std::fprintf(stderr, "  TOTAL        : %6.3f ms\n", total);
                D3D12_RANGE wr{0, 0};
                p.profReadback->Unmap(0, &wr);
            }
        }
        return true;
    }

    if (p.quality == 1u) {
        auto syncMs = [&](const auto& t0) -> double {
            uint64_t f = 0;
            (void)p.signalFence(f, "med-prof");
            (void)p.waitForGpuFence(f, "med-prof");
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        };
        double bbMs = 0.0, s1Ms = 0.0, midMs = 0.0, s2Ms = 0.0;
        if (!p.backboneValid) {
            const auto t0 = std::chrono::steady_clock::now();
            auto runMedSeg = [&](size_t idx) -> bool {
                return p.checkOrt(p.rt.ort->RunWithBinding(p.medSegSess[idx], p.runOpts, p.medSegBind[idx]), "RunWithBinding(med_seg)");
            };
            if (!p.medHlslGelu) {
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
                    if (!p.dispatchMedWindowAttn(isA2, bi) ||
                        !runMedSeg(segA) ||
                        !p.dispatchMedExactGelu(isA2) ||
                        !runMedSeg(segB)) {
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
        if (!p.uploadTimestepToGpu(timestep)) { p.failed = true; return false; }

        const auto t1 = std::chrono::steady_clock::now();
        if (!p.checkOrt(p.rt.ort->RunWithBinding(p.medS1Session, p.runOpts, p.medS1Binding), "RunWithBinding(med_s1)")) {
            p.failed = true;
            return false;
        }
        if (p.profileMedium) s1Ms = syncMs(t1);
        if (checkpoint) checkpoint();

        const auto t2 = std::chrono::steady_clock::now();
        if (!p.dispatchMedMidWarp()) { p.failed = true; return false; }
        if (p.profileMedium) midMs = syncMs(t2);
        if (checkpoint) checkpoint();

        const auto t3 = std::chrono::steady_clock::now();
        if (!p.checkOrt(p.rt.ort->RunWithBinding(p.medS2Session, p.runOpts, p.medS2Binding), "RunWithBinding(med_s2)")) {
            p.failed = true;
            return false;
        }
        if (p.profileMedium) {
            s2Ms = syncMs(t3);
            log::info("amd-vfg", std::format("MED_PROFILE sub={}/{} bb={:.2f}ms s1={:.2f}ms mid={:.2f}ms s2={:.2f}ms",
                subframe, multiplier, bbMs, s1Ms, midMs, s2Ms));
        }
        return true;
    }

    // Run 9-segment hybrid backbone ONCE per pair (subframe 1); reuse cached GPU features for subframes 2..M-1!
    if (!p.backboneValid) {
        auto runSeg = [&](int idx) -> bool {
            return p.checkOrt(p.rt.ort->RunWithBinding(p.bbSegSess[idx], p.runOpts, p.bbSegBind[idx]), "RunWithBinding(bb_seg)");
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
    if (!p.uploadTimestepToGpu(timestep) ||
        !p.checkOrt(p.rt.ort->RunWithBinding(p.fb0Session, p.runOpts, p.fb0Binding), "RunWithBinding(flow_b0)")) {
        p.failed = true;
        return false;
    }
    if (checkpoint) checkpoint();
    if (!p.dispatchFlowMidWarp() ||
        !p.checkOrt(p.rt.ort->RunWithBinding(p.fb1Session, p.runOpts, p.fb1Binding), "RunWithBinding(flow_b1)")) {
        p.failed = true;
        return false;
    }
    return true;
}

bool VfgAmdDmlBackend::copyOutput(ID3D12GraphicsCommandList* list,
                                  ID3D12Resource* outputTexture,
                                  unsigned parity,
                                  bool reset, ID3D12Resource* hudLayout) {
    if (!created()) return false;
    auto& p = *impl_;
    if (p.failed || !list || !outputTexture || parity > 1u) return false;
    const auto desc = outputTexture->GetDesc();
    if (desc.Width != p.width || desc.Height != p.height || desc.Format != p.format) return false;

    const uint32_t coarseSlot = p.useNativeDml ? p.lastCoarseSlot : 0u;
    const uint32_t mergeSlot = p.resolveMergeSlot(outputTexture, parity, reset, coarseSlot, hudLayout);
    if (mergeSlot == UINT32_MAX) { p.failed = true; return false; }

    ID3D12Resource* outBuf0 = (p.quality == 1u) ? p.tMedStage2.res.Get()
                            : (p.useNativeDml   ? p.tB1Out.res.Get() : p.tFlow.res.Get());
    ID3D12Resource* outBuf1 = (p.quality == 1u) ? p.tMedStage1[coarseSlot].res.Get()
                            : (p.useNativeDml   ? p.tB0Out[coarseSlot].res.Get() : p.tMask.res.Get());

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
    list->SetComputeRootSignature(p.mergeRootSig.Get());
    list->SetPipelineState(p.mergePso.Get());
    const uint32_t consts[11] = {
        p.geo.srcW, p.geo.srcH, p.geo.flowW, p.geo.flowH,
        p.geo.padW, p.geo.padH, p.geo.padL, p.geo.padT,
        parity, reset ? 1u : 0u, hudLayout ? 1u : 0u
    };
    list->SetComputeRoot32BitConstants(0, p.quality == 2u ? 11u : 10u, consts, 0);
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
    p.cutState = D3D12_RESOURCE_STATE_PREDICATION;
    return true;
}

ID3D12Resource* VfgAmdDmlBackend::shotChangeResults() const {
    return created() ? impl_->cutResults.Get() : nullptr;
}

void VfgAmdDmlBackend::reset() {
    if (!impl_) return;
    if (impl_->useAsyncCoarse && impl_->queue && impl_->asyncDoneFence && impl_->asyncDoneVal > 0) {
        (void)impl_->queue->Wait(impl_->asyncDoneFence.Get(), impl_->asyncDoneVal);
    }
    impl_->haveFrame = false;
    impl_->havePair = false;
    impl_->backboneValid = false;
    impl_->highImgValid = {false, false};
    impl_->highStemValid = {false, false};
    impl_->asyncPending = false;
    impl_->lastCoarseSlot = 0u;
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
bool VfgAmdDmlBackend::hasPair() const { return false; }
bool VfgAmdDmlBackend::failed() const { return false; }
bool VfgAmdDmlBackend::capture(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned, CaptureMode) { return false; }
bool VfgAmdDmlBackend::refreshInputRegion(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned, const D3D12_BOX&) { return false; }
bool VfgAmdDmlBackend::generate(unsigned, unsigned, unsigned, bool, const std::function<void()>&) { return false; }
bool VfgAmdDmlBackend::copyOutput(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned, bool, ID3D12Resource*) { return false; }
ID3D12Resource* VfgAmdDmlBackend::shotChangeResults() const { return nullptr; }
void VfgAmdDmlBackend::reset() {}
void VfgAmdDmlBackend::shutdown() {}

#endif

} // namespace veyra::pipeline
