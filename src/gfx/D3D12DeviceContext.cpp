#include "veyra/gfx/D3D12DeviceContext.h"
#include "FenceEventWait.h"
#include <cwchar>

#include <windows.h>
#include <winevt.h>
#pragma comment(lib, "wevtapi.lib")

#include <atomic>
#include <format>
#include <mutex>
#include <string>
#include <vector>

#include "veyra/Log.h"
#include "veyra/NgxResult.h"
#include "veyra/RuntimePaths.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/PresentationHooks.h"

namespace veyra::gfx {

namespace {

std::string narrow(const std::wstring& text)
{
    if (text.empty()) {
        return {};
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) {
        return {};
    }
    std::string converted(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), converted.data(), length, nullptr, nullptr);
    return converted;
}

// Driver version from the kernel service key: first the friendly
// DisplayVersion string when present, otherwise the file version of the
// nvlddmkm.sys image the ImagePath value points at.
std::wstring queryNvidiaDriverVersion()
{
    HKEY key = nullptr;
    const LONG openResult = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\nvlddmkm",
        0, KEY_QUERY_VALUE, &key);
    if (openResult != ERROR_SUCCESS) {
        return {};
    }

    wchar_t display[64]{};
    DWORD displaySize = sizeof(display);
    if (RegQueryValueExW(key, L"DisplayVersion", nullptr, nullptr, reinterpret_cast<LPBYTE>(display), &displaySize) == ERROR_SUCCESS &&
        displaySize >= sizeof(wchar_t) && display[0] != L'\0') {
        RegCloseKey(key);
        return std::wstring(display);
    }

    wchar_t imagePath[512]{};
    DWORD imagePathSize = sizeof(imagePath);
    if (RegQueryValueExW(key, L"ImagePath", nullptr, nullptr, reinterpret_cast<LPBYTE>(imagePath), &imagePathSize) != ERROR_SUCCESS ||
        imagePathSize < sizeof(wchar_t) || imagePath[0] == L'\0') {
        RegCloseKey(key);
        return {};
    }
    RegCloseKey(key);

    // ImagePath uses the kernel form "\SystemRoot\..."; ExpandEnvironmentStrings
    // only handles %%-references, so translate the prefix manually.
    std::wstring driverFile(imagePath);
    const wchar_t* systemRootPrefix = L"\\SystemRoot";
    const size_t prefixLength = 11; // wcslen(L"\\SystemRoot")
    if (_wcsnicmp(driverFile.c_str(), systemRootPrefix, prefixLength) == 0) {
        wchar_t windowsDir[MAX_PATH]{};
        const UINT windowsLength = GetWindowsDirectoryW(windowsDir, MAX_PATH);
        if (windowsLength == 0 || windowsLength >= MAX_PATH) {
            return {};
        }
        driverFile = std::wstring(windowsDir) + driverFile.substr(prefixLength);
    }

    DWORD handle = 0;
    const DWORD versionSize = GetFileVersionInfoSizeW(driverFile.c_str(), &handle);
    if (versionSize == 0) {
        return {};
    }
    std::vector<unsigned char> buffer(versionSize);
    if (!GetFileVersionInfoW(driverFile.c_str(), 0, versionSize, buffer.data())) {
        return {};
    }
    VS_FIXEDFILEINFO* fixedInfo = nullptr;
    UINT length = 0;
    if (VerQueryValueW(buffer.data(), L"\\", reinterpret_cast<void**>(&fixedInfo), &length) && length >= sizeof(VS_FIXEDFILEINFO)) {
        return std::format(L"{}.{}.{}.{}",
            HIWORD(fixedInfo->dwFileVersionMS), LOWORD(fixedInfo->dwFileVersionMS),
            HIWORD(fixedInfo->dwFileVersionLS), LOWORD(fixedInfo->dwFileVersionLS));
    }
    return {};
}

bool fillAdapterInfo(IDXGIAdapter1* adapter, const DXGI_ADAPTER_DESC1& desc, AdapterInfo& info)
{
    info.description = desc.Description;
    info.vendorId = desc.VendorId;
    info.vendorIdHex = std::format("0x{:04X}", desc.VendorId);
    info.luid = (static_cast<uint64_t>(static_cast<uint32_t>(desc.AdapterLuid.HighPart)) << 32)
        | static_cast<uint32_t>(desc.AdapterLuid.LowPart);
    info.luidString = std::format("0x{:08X}:0x{:016X}",
        static_cast<uint32_t>(desc.AdapterLuid.HighPart),
        static_cast<uint64_t>(desc.AdapterLuid.LowPart));
    info.dedicatedVideoMemoryBytes = desc.DedicatedVideoMemory;
    info.isNvidia = desc.VendorId == 0x10DE;
    info.deviceId = desc.DeviceId;
    info.isSoftware = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
    info.driverVersion = info.isNvidia?queryNvidiaDriverVersion():std::wstring{};
    info.driverVersionSource = info.driverVersion.empty() ? L"unavailable" : L"registry";
    if (info.driverVersion.empty() && adapter) {
        LARGE_INTEGER umdVer{};
        if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umdVer)) && umdVer.QuadPart != 0) {
            info.driverVersion = std::format(L"{}.{}.{}.{}",
                HIWORD(umdVer.HighPart), LOWORD(umdVer.HighPart),
                HIWORD(umdVer.LowPart), LOWORD(umdVer.LowPart));
            info.driverVersionSource = L"dxgi-umd";
        }
    }
    return !info.isSoftware;
}

std::atomic<bool> g_win10Fsr4UnlockOptIn{false};

bool windows11OrNewer()
{
    static const bool cached = [] {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        if (const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
            if (const auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))) {
                OSVERSIONINFOW info{};
                info.dwOSVersionInfoSize = sizeof(info);
                if (fn(&info) == 0) {
                    return info.dwMajorVersion > 10 || (info.dwMajorVersion == 10 && info.dwBuildNumber >= 22000);
                }
            }
        }
        return true;
    }();
    return cached;
}

std::filesystem::path executableDirectory()
{
    wchar_t path[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (length == 0 || length >= std::size(path)) {
        return {};
    }
    return std::filesystem::path(path).parent_path();
}

} // namespace

D3D12DeviceContext::~D3D12DeviceContext()
{
    shutdown();
}

void setPreferredAdapterLuid(uint64_t luid)
{
    if (!luid) { SetEnvironmentVariableW(L"VEYRA_COMPUTE_ADAPTER_LUID", nullptr); return; }
    SetEnvironmentVariableW(L"VEYRA_COMPUTE_ADAPTER_LUID", std::format(L"{:016X}", luid).c_str());
}

uint64_t preferredAdapterLuid()
{
    wchar_t text[32]{};
    const DWORD length = GetEnvironmentVariableW(L"VEYRA_COMPUTE_ADAPTER_LUID", text, 32);
    return length && length < 32 ? std::wcstoull(text, nullptr, 16) : 0;
}

void setWin10Fsr4UnlockOptIn(bool enabled)
{
    g_win10Fsr4UnlockOptIn.store(enabled, std::memory_order_relaxed);
}

bool win10Fsr4UnlockOptIn()
{
    if (g_win10Fsr4UnlockOptIn.load(std::memory_order_relaxed)) {
        return true;
    }
    wchar_t value[4]{};
    return GetEnvironmentVariableW(L"VEYRA_WIN10_FSR4_UNLOCK", value, 4) == 1 && value[0] == L'1';
}

bool D3D12DeviceContext::initialize(const DeviceContextDesc& desc, Status& status)
{
    if (initialized_) {
        shutdown();
    }
    device_.Reset();
    deviceFactory_.Reset();

    // 1. Optional debug layer.
    if (desc.enableDebugLayer) {
        ComPtr<ID3D12Debug> debug;
        HRESULT result = D3D12GetDebugInterface(IID_PPV_ARGS(&debug));
        if (SUCCEEDED(result)) {
            debug->EnableDebugLayer();
            debugLayerEnabled_ = true;
            veyra::log::info("gfx", "d3d12 debug layer enabled");
        }
        else {
            veyra::log::warn("gfx", std::format("d3d12 debug layer unavailable hr={}; continuing without it", veyra::hresultString(result)));
        }
    }

    // 2. DXGI factory.
    const UINT factoryFlags = debugLayerEnabled_ ? DXGI_CREATE_FACTORY_DEBUG : 0;
    HRESULT result = CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&factory_));
    if (FAILED(result)) {
        status = Status::DeviceFailure;
        veyra::log::error("gfx", std::format("CreateDXGIFactory2 failed hr={}", veyra::hresultString(result)));
        return false;
    }

    // Keep every backend on one hardware adapter. Never silently use WARP.
    // The user's compute adapter (preferredAdapterLuid) is tried first when
    // the caller did not pin one; the default order remains the fallback.
    DXGI_ADAPTER_DESC1 chosenDesc{};
    bool chosen = false;
    const uint64_t preferred = desc.requiredLuid ? 0 : preferredAdapterLuid();
    for (int pass = preferred ? 0 : 1; pass < 2 && !chosen; ++pass)
    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> candidate;
        const HRESULT enumResult = factory_->EnumAdapterByGpuPreference(
            index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&candidate));
        if (enumResult == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (FAILED(enumResult)) {
            status = Status::DeviceFailure;
            veyra::log::error("gfx", std::format("EnumAdapterByGpuPreference index={} failed hr={}", index, veyra::hresultString(enumResult)));
            return false;
        }

        DXGI_ADAPTER_DESC1 candidateDesc{};
        result = candidate->GetDesc1(&candidateDesc);
        if (FAILED(result)) {
            status = Status::DeviceFailure;
            veyra::log::error("gfx", std::format("adapter GetDesc1 index={} failed hr={}", index, veyra::hresultString(result)));
            return false;
        }

        const bool isSoftware = (candidateDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        veyra::log::info("gfx", std::format("adapter[{}] vendorId=0x{:04X} software={} dedicatedVideoMiB={} desc={}",
            index, candidateDesc.VendorId, isSoftware,
            candidateDesc.DedicatedVideoMemory / (1024 * 1024),
            narrow(candidateDesc.Description)));

        const auto candidateLuid=(uint64_t(uint32_t(candidateDesc.AdapterLuid.HighPart))<<32)|candidateDesc.AdapterLuid.LowPart;
        if (pass == 0 && candidateLuid != preferred) continue;
        if ((!desc.requiredVendorId||candidateDesc.VendorId==desc.requiredVendorId) &&
            (!desc.requiredLuid||candidateLuid==desc.requiredLuid) && !isSoftware &&
            SUCCEEDED(D3D12CreateDevice(candidate.Get(),D3D_FEATURE_LEVEL_12_0,__uuidof(ID3D12Device),nullptr))) {
            adapter_ = candidate;
            chosenDesc = candidateDesc;
            chosen = true;
            break;
        }
    }

    if (!chosen) {
        status = Status::DeviceFailure;
        veyra::log::error("gfx", "no compatible requested D3D12 hardware adapter found");
        return false;
    }
    if (preferred) {
        const auto luid = (uint64_t(uint32_t(chosenDesc.AdapterLuid.HighPart)) << 32) | chosenDesc.AdapterLuid.LowPart;
        (luid == preferred ? veyra::log::info : veyra::log::warn)("gfx", std::format("compute adapter preference={:016X} used={} desc={}",
            preferred, luid == preferred ? "yes" : "no (unavailable; default order)", narrow(chosenDesc.Description)));
    }
    fillAdapterInfo(adapter_.Get(), chosenDesc, adapterInfo_);

    // Microsoft DRED settings apply to subsequently created devices.
    // Keep DRED always on (AutoBreadcrumbs + PageFault) on NVIDIA and Intel as in
    // 2.2.2 (U5). On AMD (0x1002), PageFault FORCED_ON triggers a driver stack
    // overflow (0xC00000FD) inside amdxc64.dll when DirectML compiles compute graphs
    // (AMD VFG DirectML / RIFE), so keep PageFault off on AMD adapters while
    // retaining AutoBreadcrumbs diagnostics unless VEYRA_DISABLE_DRED=1.
    wchar_t disableDred[2]{};
    const bool dredOff = GetEnvironmentVariableW(L"VEYRA_DISABLE_DRED", disableDred, 2) == 1 && disableDred[0] == L'1';
    const bool amdDmlDredWorkaround = (chosenDesc.VendorId == 0x1002u);
    const auto breadcrumbsEnablement = dredOff
        ? D3D12_DRED_ENABLEMENT_FORCED_OFF : D3D12_DRED_ENABLEMENT_FORCED_ON;
    const auto pageFaultEnablement = (dredOff || amdDmlDredWorkaround)
        ? D3D12_DRED_ENABLEMENT_FORCED_OFF : D3D12_DRED_ENABLEMENT_FORCED_ON;

    // 4. Device at minimum feature level 12_0, reporting the highest level.
    // On Windows 10 when explicitly opted in (#210), attempt runtime-only Agility
    // SDK loading via ID3D12SDKConfiguration1::CreateDeviceFactory from .\agility\.
    // On ANY failure, clean up and fall back seamlessly to standard D3D12CreateDevice.
    bool agilityUsed = false;
    if (!windows11OrNewer() && win10Fsr4UnlockOptIn()) {
        const auto exeDir = executableDirectory();
        const auto agilityCore = exeDir.empty() ? std::filesystem::path{} : (exeDir / L"agility" / L"D3D12Core.dll");
        const auto sdkVersion = readD3D12SdkVersionFromPe(agilityCore);
        if (!sdkVersion) {
            veyra::log::warn("gfx", std::format(
                "win10 agility opt-in active but {} is missing or invalid; falling back to standard D3D12CreateDevice",
                veyra::runtime::pathUtf8(agilityCore)));
        } else {
            HMODULE d3d12Module = GetModuleHandleW(L"d3d12.dll");
            if (!d3d12Module) {
                d3d12Module = LoadLibraryW(L"d3d12.dll");
            }
            using D3D12GetInterfaceFn = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
            const auto getInterface = d3d12Module
                ? reinterpret_cast<D3D12GetInterfaceFn>(GetProcAddress(d3d12Module, "D3D12GetInterface"))
                : nullptr;
            if (!getInterface) {
                veyra::log::warn("gfx", std::format(
                    "win10 agility opt-in: D3D12GetInterface unavailable win32={}; falling back to standard D3D12CreateDevice",
                    GetLastError()));
            } else {
                ComPtr<ID3D12SDKConfiguration1> sdkConfig;
                HRESULT agilityHr = getInterface(CLSID_D3D12SDKConfiguration, IID_PPV_ARGS(&sdkConfig));
                if (FAILED(agilityHr) || !sdkConfig) {
                    veyra::log::warn("gfx", std::format(
                        "win10 agility opt-in: ID3D12SDKConfiguration1 unavailable hr={} (requires Win10 KB5029331+); falling back to standard D3D12CreateDevice",
                        veyra::hresultString(agilityHr)));
                } else {
                    ComPtr<ID3D12DeviceFactory> factory;
                    agilityHr = sdkConfig->CreateDeviceFactory(*sdkVersion, ".\\agility\\", IID_PPV_ARGS(&factory));
                    if (FAILED(agilityHr) || !factory) {
                        veyra::log::warn("gfx", std::format(
                            "win10 agility opt-in: CreateDeviceFactory(sdkVersion={}, path=.\\agility\\) failed hr={}; falling back to standard D3D12CreateDevice",
                            *sdkVersion, veyra::hresultString(agilityHr)));
                    } else {
                        if (desc.enableDebugLayer) {
                            ComPtr<ID3D12Debug> factoryDebug;
                            const HRESULT dbgHr = factory->GetConfigurationInterface(CLSID_D3D12Debug, IID_PPV_ARGS(&factoryDebug));
                            if (SUCCEEDED(dbgHr) && factoryDebug) {
                                factoryDebug->EnableDebugLayer();
                                debugLayerEnabled_ = true;
                                veyra::log::info("gfx", "d3d12 agility factory debug layer enabled");
                            } else {
                                veyra::log::warn("gfx", std::format(
                                    "d3d12 agility factory debug layer unavailable hr={}; continuing without it",
                                    veyra::hresultString(dbgHr)));
                            }
                        }
                        // Preserve AMD (0x1002) PageFault FORCED_OFF workaround on the Agility factory path too.
                        ComPtr<ID3D12DeviceRemovedExtendedDataSettings1> factoryDred;
                        const HRESULT factoryDredHr = factory->GetConfigurationInterface(
                            CLSID_D3D12DeviceRemovedExtendedData, IID_PPV_ARGS(&factoryDred));
                        if (SUCCEEDED(factoryDredHr) && factoryDred) {
                            factoryDred->SetAutoBreadcrumbsEnablement(breadcrumbsEnablement);
                            factoryDred->SetPageFaultEnablement(pageFaultEnablement);
                        }
                        const bool factoryBreadcrumbs = SUCCEEDED(factoryDredHr) && !dredOff;
                        const bool factoryPageFault = SUCCEEDED(factoryDredHr) && !dredOff && !amdDmlDredWorkaround;
                        veyra::log::info("dred", std::format(
                            "configured on agility factory hr=0x{:X} breadcrumbs={} pageFault={} requestedOff={} amdWorkaround={}",
                            unsigned(factoryDredHr), factoryBreadcrumbs, factoryPageFault, dredOff, amdDmlDredWorkaround));

                        agilityHr = factory->CreateDevice(adapter_.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_));
                        if (SUCCEEDED(agilityHr) && device_) {
                            deviceFactory_ = std::move(factory);
                            agilityUsed = true;
                            veyra::log::info("gfx", std::format(
                                "win10 agility device created sdkVersion={} path=.\\agility\\",
                                *sdkVersion));
                        } else {
                            veyra::log::warn("gfx", std::format(
                                "win10 agility opt-in: ID3D12DeviceFactory::CreateDevice failed sdkVersion={} hr={}; falling back to standard D3D12CreateDevice",
                                *sdkVersion, veyra::hresultString(agilityHr)));
                            device_.Reset();
                            factory.Reset();
                            deviceFactory_.Reset();
                        }
                    }
                }
            }
        }
    }

    if (!agilityUsed) {
        deviceFactory_.Reset();
        HRESULT dredHr;
        {
            // DRED enablement is process-wide. Apply it and create the device together
            // so concurrent NVIDIA and AMD contexts cannot pick up each other's settings.
            static std::mutex deviceCreationMutex;
            const std::lock_guard lock(deviceCreationMutex);
            ComPtr<ID3D12DeviceRemovedExtendedDataSettings1> dredSettings;
            dredHr = D3D12GetDebugInterface(IID_PPV_ARGS(&dredSettings));
            if (SUCCEEDED(dredHr)) {
                dredSettings->SetAutoBreadcrumbsEnablement(breadcrumbsEnablement);
                dredSettings->SetPageFaultEnablement(pageFaultEnablement);
            }
            result = D3D12CreateDevice(adapter_.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_));
        }
        const bool breadcrumbsEnabled = SUCCEEDED(dredHr) && !dredOff;
        const bool pageFaultEnabled = SUCCEEDED(dredHr) && !dredOff && !amdDmlDredWorkaround;
        veyra::log::info("dred", std::format("configured before device creation hr=0x{:X} breadcrumbs={} pageFault={} requestedOff={} amdWorkaround={}",
            unsigned(dredHr), breadcrumbsEnabled, pageFaultEnabled, dredOff, amdDmlDredWorkaround));

        if (FAILED(result)) {
            status = Status::DeviceFailure;
            veyra::log::error("gfx", std::format("D3D12CreateDevice failed hr={}", veyra::hresultString(result)));
            return false;
        }
    }

    const D3D_FEATURE_LEVEL requested[] = { D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0 };
    D3D12_FEATURE_DATA_FEATURE_LEVELS featureLevels{};
    featureLevels.pFeatureLevelsRequested = requested;
    featureLevels.NumFeatureLevels = static_cast<UINT>(std::size(requested));
    const HRESULT flResult = device_->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &featureLevels, sizeof(featureLevels));
    if (SUCCEEDED(flResult)) {
        const uint32_t packed = static_cast<uint32_t>(featureLevels.MaxSupportedFeatureLevel);
        featureLevel_ = std::format("{}_{}", packed >> 12, (packed >> 8) & 0xF);
    }
    else {
        featureLevel_ = "12_0";
    }

    std::string maxShaderModel = "unknown";
    HRESULT smResult = E_FAIL;
    for (const D3D_SHADER_MODEL candidate : {
             D3D_SHADER_MODEL_6_6, D3D_SHADER_MODEL_6_5, D3D_SHADER_MODEL_6_4,
             D3D_SHADER_MODEL_6_3, D3D_SHADER_MODEL_6_2, D3D_SHADER_MODEL_6_1,
             D3D_SHADER_MODEL_6_0, D3D_SHADER_MODEL_5_1}) {
        D3D12_FEATURE_DATA_SHADER_MODEL shaderModel{ candidate };
        smResult = device_->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shaderModel, sizeof(shaderModel));
        if (SUCCEEDED(smResult)) {
            const uint32_t sm = static_cast<uint32_t>(shaderModel.HighestShaderModel);
            maxShaderModel = std::format("{}.{}", (sm >> 4) & 0xFu, sm & 0xFu);
            break;
        }
        if (smResult != E_INVALIDARG) {
            break;
        }
    }
    veyra::log::info("gfx", std::format("device created featureLevelMax={} checkHr={} maxShaderModel={} smCheckHr={} agility={}",
        featureLevel_, veyra::hresultString(flResult), maxShaderModel, veyra::hresultString(smResult), agilityUsed));

    // 5. Direct command queue.
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    queueDesc.NodeMask = 0;
    result = device_->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue_));
    if (FAILED(result)) {
        status = Status::DeviceFailure;
        veyra::log::error("gfx", std::format("CreateCommandQueue failed hr={}", veyra::hresultString(result)));
        return false;
    }
    queue_->SetName(L"Veyra direct queue");   // DRED names the queue a hang happened on

    // 6. Fence + event.
    result = device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
    if (FAILED(result)) {
        status = Status::DeviceFailure;
        veyra::log::error("gfx", std::format("CreateFence failed hr={}", veyra::hresultString(result)));
        return false;
    }
    fenceEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (fenceEvent_ == nullptr) {
        status = Status::DeviceFailure;
        veyra::log::error("gfx", std::format("CreateEventW failed lastError={}", GetLastError()));
        return false;
    }

    commandSlotCount_ = desc.commandSlotCount;
    initialized_ = true;
    veyra::log::info("gfx", std::format("device context initialized adapter={} vendor={} luid={} driver={} ({}) featureLevel={} slots={}",
        narrow(adapterInfo_.description), adapterInfo_.vendorIdHex, adapterInfo_.luidString,
        narrow(adapterInfo_.driverVersion.empty() ? std::wstring(L"<none>") : adapterInfo_.driverVersion),
        narrow(adapterInfo_.driverVersionSource),
        featureLevel_, commandSlotCount_));
    return true;
}

void D3D12DeviceContext::shutdown()
{
    if (!initialized_) {
        fence_.Reset();
        queue_.Reset();
        device_.Reset();
        deviceFactory_.Reset();
        adapter_.Reset();
        factory_.Reset();
        return;
    }
    // Slot work is drained by CommandSlotRing::shutdown(); the context only
    // owns the fence/event lifetime (ring is the sole signaler).
    if (fenceEvent_ != nullptr) {
        CloseHandle(fenceEvent_);
        fenceEvent_ = nullptr;
    }
    fence_.Reset();
    queue_.Reset();
    device_.Reset();
    deviceFactory_.Reset();
    adapter_.Reset();
    factory_.Reset();
    initialized_ = false;
    veyra::log::info("gfx", "device context shutdown complete");
}

bool D3D12DeviceContext::waitForFenceValue(uint64_t value, uint32_t timeoutMs)
{
    if(!fence_)return false;
    const auto completed=fence_->GetCompletedValue();
    if(completed==UINT64_MAX){reportDeviceFailure("fence-sentinel",value);return false;}
    if (completed >= value) {
        return true;
    }
    const HRESULT result = fence_->SetEventOnCompletion(value, fenceEvent_);
    if (FAILED(result)) {
        veyra::log::error("gfx", std::format("SetEventOnCompletion failed hr={} value={}", veyra::hresultString(result), value));
        return false;
    }
    const auto wait=detail::waitForFenceEvent(device_.Get(),fence_.Get(),fenceEvent_,value,timeoutMs);
    if(wait!=WAIT_OBJECT_0){reportDeviceFailure("fence-wait",value);return false;}
    uint32_t reason=0;
    return checkDeviceAlive(reason);
}

bool D3D12DeviceContext::checkDeviceAlive(uint32_t& removedReason) const
{
    const HRESULT reason = device_?device_->GetDeviceRemovedReason():E_POINTER;
    removedReason = static_cast<uint32_t>(reason);
    return SUCCEEDED(reason);
}
bool D3D12DeviceContext::reportDeviceFailure(std::string_view operation,uint64_t requestedFence) const {
    uint32_t reason=0;const bool alive=checkDeviceAlive(reason);
    const auto completed=fence_?fence_->GetCompletedValue():0;
    veyra::log::error("gpu-failure",std::format("operation={} alive={} removedReason=0x{:X} requestedFence={} completedFence={} sentinel={} adapter={} device=0x{:X} luid={} driver={}",operation,alive,reason,requestedFence,completed,completed==UINT64_MAX,narrow(adapterInfo_.description),adapterInfo_.deviceId,adapterInfo_.luidString,narrow(adapterInfo_.driverVersion)));
    // Which capture and overlay tools shared the GPU (once per run): the 2026-10-15 hangs
    // came with Douyin Live Companion running, and the log could not show it.
    static bool reportedCompany=false;
    if(!reportedCompany){
        reportedCompany=true;
        veyra::log::warn("gpu-failure",std::format("concurrent douyinCompanion={} nvidiaOverlay={} gamePP={} rivaTuner={} modules={}",
            gfx::douyinLiveCompanionRunning(),gfx::nvidiaOverlayRunning(),gfx::gamePPRunning(),gfx::rivaTunerRunning(),gfx::thirdPartyModules()));
    }
    // Read at most 16 recent display/driver events; no application logs,
    // registry changes or global diagnostic settings are touched.
    const auto events=EvtQuery(nullptr,L"System",L"*[System[(Provider[@Name='Display'] or Provider[@Name='nvlddmkm']) and (EventID=4101 or EventID=153 or EventID=13 or EventID=14) and TimeCreated[timediff(@SystemTime)<=60000]]]",EvtQueryChannelPath|EvtQueryReverseDirection);
    if(events) {
        EVT_HANDLE items[16]{};DWORD count=0;
        if(EvtNext(events,16,items,0,0,&count))for(DWORD i=0;i<count;++i) {
            DWORD bytes=0,properties=0;
            EvtRender(nullptr,items[i],EvtRenderEventXml,0,nullptr,&bytes,&properties);
            if(bytes>0&&bytes<=65536) {
                std::vector<wchar_t> xml(bytes/sizeof(wchar_t)+1);
                if(EvtRender(nullptr,items[i],EvtRenderEventXml,DWORD(xml.size()*sizeof(wchar_t)),xml.data(),&bytes,&properties))
                    veyra::log::error("gpu-system-event",std::format("recent60s={} xml={}",i,narrow(xml.data())));
            }
            EvtClose(items[i]);
        }
        else veyra::log::info("gpu-system-event",std::format("no readable recent display events win32={}",GetLastError()));
        EvtClose(events);
    } else veyra::log::warn("gpu-system-event",std::format("query unavailable win32={}",GetLastError()));
    if(alive||!device_)return alive;
    ComPtr<ID3D12DeviceRemovedExtendedData1> dred;
    const auto query=device_.As(&dred);
    if(FAILED(query)){veyra::log::error("dred",std::format("QueryInterface hr=0x{:X}",unsigned(query)));return false;}
    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 crumbs{};
    const auto crumbsHr=dred->GetAutoBreadcrumbsOutput1(&crumbs);
    veyra::log::error("dred",std::format("breadcrumb query hr=0x{:X}",unsigned(crumbsHr)));
    if(SUCCEEDED(crumbsHr)) {
        uint32_t count=0;
        for(auto* n=crumbs.pHeadAutoBreadcrumbNode;n&&count<16;n=n->pNext,++count) {
            const auto last=n->pLastBreadcrumbValue?*n->pLastBreadcrumbValue:0;
            const auto nextOp=n->pCommandHistory&&last<std::min(n->BreadcrumbCount,65536u)?unsigned(n->pCommandHistory[last]):UINT_MAX;
            // The op types around the stop point (D3D12_AUTO_BREADCRUMB_OP: dispatches, copies,
            // barriers, resolves), so a hang inside NR's dispatches reads differently from one
            // in a copy or a resolve.
            std::string around;
            if(n->pCommandHistory)for(uint32_t k=last>6?last-6:0;k<std::min(n->BreadcrumbCount,last+6);++k)around+=std::format("{}{}",around.empty()?"":",",unsigned(n->pCommandHistory[k]));
            veyra::log::error("dred",std::format("breadcrumb={} completed={} total={} nextOp={} list={} queue={} ops[{}..]={}",count,last,n->BreadcrumbCount,nextOp,n->pCommandListDebugNameA?n->pCommandListDebugNameA:"unnamed",n->pCommandQueueDebugNameA?n->pCommandQueueDebugNameA:"unnamed",last>6?last-6:0,around));
        }
    }
    D3D12_DRED_PAGE_FAULT_OUTPUT1 fault{};const auto faultHr=dred->GetPageFaultAllocationOutput1(&fault);
    veyra::log::error("dred",std::format("pageFault query hr=0x{:X} address=0x{:X}",unsigned(faultHr),fault.PageFaultVA));
    if(SUCCEEDED(faultHr))for(const auto& group:{fault.pHeadExistingAllocationNode,fault.pHeadRecentFreedAllocationNode}) {
        uint32_t count=0;for(auto* n=group;n&&count<16;n=n->pNext,++count)
            veyra::log::error("dred",std::format("allocation={} type={} name={}",count,unsigned(n->AllocationType),n->ObjectNameA?n->ObjectNameA:"unnamed"));
    }
    return false;
}

bool D3D12DeviceContext::videoMemoryInfo(uint64_t& budget,uint64_t& usage) const {
    ComPtr<IDXGIAdapter3> adapter;DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if(!adapter_||FAILED(adapter_.As(&adapter))||FAILED(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)))return false;
    budget=info.Budget;usage=info.CurrentUsage;return true;
}

bool D3D12DeviceContext::exerciseSlotRing()
{
    CommandSlotRing ring;
    Status status = Status::Ok;
    if (!ring.initialize(device_.Get(), queue_.Get(), fence_.Get(), fenceEvent_, commandSlotCount_, status)) {
        veyra::log::error("gfx", std::format("exerciseSlotRing: ring init failed status={}", veyra::statusString(status)));
        return false;
    }
    if (!ring.exerciseAll()) {
        return false;
    }
    ring.shutdown();
    return true;
}

} // namespace veyra::gfx
