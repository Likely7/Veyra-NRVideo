#pragma once

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "veyra/Result.h"

namespace veyra::gfx {

template <typename T>
using ComPtr = Microsoft::WRL::ComPtr<T>;

struct AdapterInfo {
    std::wstring description;
    uint32_t vendorId = 0;
    uint32_t deviceId = 0;               // PCI device id, e.g. 0x2684 = AD102
    std::string vendorIdHex;             // "0x10DE"
    uint64_t luid = 0;                   // DXGI_ADAPTER_DESC1 LUID (High<<32 | Low)
    std::string luidString;              // "0xHigh:0xLow"
    uint64_t dedicatedVideoMemoryBytes = 0;
    bool isNvidia = false;
    bool isSoftware = false;
    std::wstring driverVersion;          // registry DisplayVersion when found
    std::wstring driverVersionSource;    // "registry" or "dxgi-raw"
};

// Compute adapter chosen in settings -> "Also use this graphics card for computing" (0 = default order,
// highest-performance hardware adapter first). A device created without
// requiredLuid tries it first and falls back to the default order. Kept in
// the process environment (VEYRA_COMPUTE_ADAPTER_LUID) so export worker
// processes, which create their own device, inherit it.
void setPreferredAdapterLuid(uint64_t luid);
uint64_t preferredAdapterLuid();

// Opt-in Windows 10 FSR 4 ML unlock (#210): runtime-only DirectX 12 Agility SDK
// loading via ID3D12SDKConfiguration1::CreateDeviceFactory (never static PE
// D3D12SDKVersion/D3D12SDKPath exports) and targeted FSR FG IAT shim.
// Default false; enabled when setWin10Fsr4UnlockOptIn(true) was called OR
// environment variable VEYRA_WIN10_FSR4_UNLOCK=1 is set.
void setWin10Fsr4UnlockOptIn(bool enabled);
bool win10Fsr4UnlockOptIn();

// Reads the exported UINT D3D12SDKVersion value from a PE DLL (e.g.
// agility\D3D12Core.dll) via a read-only file mapping with strict DOS/NT/section
// bounds validation, without loading the DLL into the process loader table.
inline std::optional<UINT> readD3D12SdkVersionFromPe(const std::filesystem::path& dllPath)
{
    if (dllPath.empty()) {
        return std::nullopt;
    }
    const HANDLE file = CreateFileW(
        dllPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return std::nullopt;
    }
    struct HandleCloser {
        HANDLE handle = nullptr;
        ~HandleCloser() {
            if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
                CloseHandle(handle);
            }
        }
    } fileGuard{ file };

    LARGE_INTEGER sizeLi{};
    if (!GetFileSizeEx(file, &sizeLi) ||
        sizeLi.QuadPart < static_cast<LONGLONG>(sizeof(IMAGE_DOS_HEADER)) ||
        sizeLi.QuadPart > static_cast<LONGLONG>(256ull << 20)) {
        return std::nullopt;
    }
    const uint64_t fileSize = static_cast<uint64_t>(sizeLi.QuadPart);

    const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (mapping == nullptr) {
        return std::nullopt;
    }
    HandleCloser mappingGuard{ mapping };

    const void* const view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    if (view == nullptr) {
        return std::nullopt;
    }
    struct ViewUnmapper {
        const void* ptr = nullptr;
        ~ViewUnmapper() {
            if (ptr != nullptr) {
                UnmapViewOfFile(ptr);
            }
        }
    } viewGuard{ view };

    const auto* const bytes = static_cast<const unsigned char*>(view);
    IMAGE_DOS_HEADER dos{};
    std::memcpy(&dos, bytes, sizeof(dos));
    if (dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER))) {
        return std::nullopt;
    }
    const uint64_t ntOffset = static_cast<uint64_t>(dos.e_lfanew);
    if (ntOffset > fileSize || sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) > fileSize - ntOffset) {
        return std::nullopt;
    }

    DWORD ntSignature = 0;
    std::memcpy(&ntSignature, bytes + ntOffset, sizeof(ntSignature));
    if (ntSignature != IMAGE_NT_SIGNATURE) {
        return std::nullopt;
    }

    IMAGE_FILE_HEADER fileHeader{};
    std::memcpy(&fileHeader, bytes + ntOffset + sizeof(DWORD), sizeof(fileHeader));
    const uint64_t optOffset = ntOffset + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);
    if (fileHeader.SizeOfOptionalHeader < sizeof(WORD) ||
        optOffset > fileSize ||
        fileHeader.SizeOfOptionalHeader > fileSize - optOffset) {
        return std::nullopt;
    }

    WORD optMagic = 0;
    std::memcpy(&optMagic, bytes + optOffset, sizeof(optMagic));
    IMAGE_DATA_DIRECTORY exportDir{};
    if (optMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        constexpr size_t kMinOpt64 = offsetof(IMAGE_OPTIONAL_HEADER64, DataDirectory) +
            (IMAGE_DIRECTORY_ENTRY_EXPORT + 1) * sizeof(IMAGE_DATA_DIRECTORY);
        if (fileHeader.SizeOfOptionalHeader < kMinOpt64) {
            return std::nullopt;
        }
        IMAGE_OPTIONAL_HEADER64 opt64{};
        const size_t copySize = fileHeader.SizeOfOptionalHeader < sizeof(opt64)
            ? static_cast<size_t>(fileHeader.SizeOfOptionalHeader) : sizeof(opt64);
        std::memcpy(&opt64, bytes + optOffset, copySize);
        if (opt64.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXPORT) {
            return std::nullopt;
        }
        exportDir = opt64.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    } else if (optMagic == IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
        constexpr size_t kMinOpt32 = offsetof(IMAGE_OPTIONAL_HEADER32, DataDirectory) +
            (IMAGE_DIRECTORY_ENTRY_EXPORT + 1) * sizeof(IMAGE_DATA_DIRECTORY);
        if (fileHeader.SizeOfOptionalHeader < kMinOpt32) {
            return std::nullopt;
        }
        IMAGE_OPTIONAL_HEADER32 opt32{};
        const size_t copySize = fileHeader.SizeOfOptionalHeader < sizeof(opt32)
            ? static_cast<size_t>(fileHeader.SizeOfOptionalHeader) : sizeof(opt32);
        std::memcpy(&opt32, bytes + optOffset, copySize);
        if (opt32.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXPORT) {
            return std::nullopt;
        }
        exportDir = opt32.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    } else {
        return std::nullopt;
    }

    if (exportDir.VirtualAddress == 0 || exportDir.Size < sizeof(IMAGE_EXPORT_DIRECTORY)) {
        return std::nullopt;
    }

    const uint64_t sectionsOffset = optOffset + fileHeader.SizeOfOptionalHeader;
    const uint64_t sectionsBytes = static_cast<uint64_t>(fileHeader.NumberOfSections) * sizeof(IMAGE_SECTION_HEADER);
    if (sectionsOffset > fileSize || sectionsBytes > fileSize - sectionsOffset) {
        return std::nullopt;
    }

    auto rvaToOffset = [&](uint32_t rva, uint64_t needBytes) -> std::optional<uint64_t> {
        for (WORD i = 0; i < fileHeader.NumberOfSections; ++i) {
            IMAGE_SECTION_HEADER sec{};
            std::memcpy(&sec, bytes + sectionsOffset + static_cast<uint64_t>(i) * sizeof(IMAGE_SECTION_HEADER), sizeof(sec));
            const uint64_t va = sec.VirtualAddress;
            const uint64_t vSize = sec.Misc.VirtualSize;
            const uint64_t rSize = sec.SizeOfRawData;
            const uint64_t span = vSize > rSize ? vSize : rSize;
            if (static_cast<uint64_t>(rva) >= va && static_cast<uint64_t>(rva) < va + span) {
                const uint64_t delta = static_cast<uint64_t>(rva) - va;
                if (delta > rSize || needBytes > rSize - delta) {
                    return std::nullopt;
                }
                const uint64_t fileOff = static_cast<uint64_t>(sec.PointerToRawData) + delta;
                if (fileOff > fileSize || needBytes > fileSize - fileOff) {
                    return std::nullopt;
                }
                return fileOff;
            }
        }
        return std::nullopt;
    };

    const auto expOff = rvaToOffset(exportDir.VirtualAddress, sizeof(IMAGE_EXPORT_DIRECTORY));
    if (!expOff) {
        return std::nullopt;
    }
    IMAGE_EXPORT_DIRECTORY exp{};
    std::memcpy(&exp, bytes + *expOff, sizeof(exp));
    if (exp.NumberOfNames == 0 || exp.NumberOfFunctions == 0) {
        return std::nullopt;
    }

    const auto namesOff = rvaToOffset(exp.AddressOfNames, static_cast<uint64_t>(exp.NumberOfNames) * sizeof(DWORD));
    const auto ordOff = rvaToOffset(exp.AddressOfNameOrdinals, static_cast<uint64_t>(exp.NumberOfNames) * sizeof(WORD));
    const auto funcsOff = rvaToOffset(exp.AddressOfFunctions, static_cast<uint64_t>(exp.NumberOfFunctions) * sizeof(DWORD));
    if (!namesOff || !ordOff || !funcsOff) {
        return std::nullopt;
    }

    static constexpr char kTargetName[] = "D3D12SDKVersion";
    for (DWORD i = 0; i < exp.NumberOfNames; ++i) {
        DWORD nameRva = 0;
        std::memcpy(&nameRva, bytes + *namesOff + static_cast<uint64_t>(i) * sizeof(DWORD), sizeof(nameRva));
        const auto nameOff = rvaToOffset(nameRva, sizeof(kTargetName));
        if (!nameOff) {
            continue;
        }
        if (std::memcmp(bytes + *nameOff, kTargetName, sizeof(kTargetName)) != 0) {
            continue;
        }
        WORD ordinal = 0;
        std::memcpy(&ordinal, bytes + *ordOff + static_cast<uint64_t>(i) * sizeof(WORD), sizeof(ordinal));
        if (ordinal >= exp.NumberOfFunctions) {
            return std::nullopt;
        }
        DWORD funcRva = 0;
        std::memcpy(&funcRva, bytes + *funcsOff + static_cast<uint64_t>(ordinal) * sizeof(DWORD), sizeof(funcRva));
        if (funcRva >= exportDir.VirtualAddress &&
            funcRva < exportDir.VirtualAddress + exportDir.Size) {
            return std::nullopt;
        }
        const auto valOff = rvaToOffset(funcRva, sizeof(UINT));
        if (!valOff) {
            return std::nullopt;
        }
        UINT sdkVersion = 0;
        std::memcpy(&sdkVersion, bytes + *valOff, sizeof(sdkVersion));
        if (sdkVersion == 0) {
            return std::nullopt;
        }
        return sdkVersion;
    }
    return std::nullopt;
}

struct DeviceContextDesc {
    bool enableDebugLayer = false;
    uint32_t commandSlotCount = 4;
    uint32_t requiredVendorId = 0; // 0: highest-performance hardware adapter
    uint64_t requiredLuid = 0; // 0: no adapter identity constraint
};

// One DXGI adapter + one ID3D12Device + one direct command queue + one fence
// timeline with a rotating command-slot ring (Playbook sections 6.1/6.2).
class D3D12DeviceContext {
public:
    D3D12DeviceContext() = default;
    ~D3D12DeviceContext();

    D3D12DeviceContext(const D3D12DeviceContext&) = delete;
    D3D12DeviceContext& operator=(const D3D12DeviceContext&) = delete;

    // Initialization order: optional debug layer -> factory -> NVIDIA adapter
    // (vendor 0x10DE, non-software) -> device at >= 12_0 -> direct queue ->
    // fence/event -> command slot ring. Every step logs its real result.
    bool initialize(const DeviceContextDesc& desc, Status& status);
    void shutdown(); // reverse-order teardown

    bool initialized() const { return initialized_; }
    bool debugLayerEnabled() const { return debugLayerEnabled_; }

    ID3D12Device* device() const { return device_.Get(); }
    ID3D12CommandQueue* directQueue() const { return queue_.Get(); }
    ID3D12Fence* fence() const { return fence_.Get(); }
    HANDLE fenceEvent() const { return fenceEvent_; }
    uint64_t fenceCompletedValue() const { return fence_->GetCompletedValue(); }

    // Fence-timeline ownership: CommandSlotRing is the ONLY component allowed
    // to Signal this fence. The device context provides the fence/event and
    // waits; a second independent counter here previously risked duplicate or
    // non-monotonic values once Evaluate loops arrive (Phase 1 Reviewer P2).
    const AdapterInfo& adapter() const { return adapterInfo_; }
    const std::string& featureLevelString() const { return featureLevel_; }
    uint32_t commandSlotCount() const { return commandSlotCount_; }
    bool videoMemoryInfo(uint64_t& budget,uint64_t& usage) const;

    // CPU wait until `value` completes; returns false on wait timeout/failure.
    bool waitForFenceValue(uint64_t value, uint32_t timeoutMs = 10000);

    // GetDeviceRemovedReason; returns true when the device is still alive.
    bool checkDeviceAlive(uint32_t& removedReason) const;
    // Bounded DRED snapshot on a failure path, never a normal per-frame readback.
    bool reportDeviceFailure(std::string_view operation, uint64_t requestedFence=0) const;

    // Exercises the full slot ring: acquire (wait+reset), empty command list
    // with timestamp begin/end markers, execute, signal, wait idle. Phase 0
    // skeleton proof that allocator/list/fence plumbing works end to end.
    bool exerciseSlotRing();

private:
    bool initialized_ = false;
    bool debugLayerEnabled_ = false;
    uint32_t commandSlotCount_ = 0;

    ComPtr<IDXGIFactory6> factory_;
    ComPtr<IDXGIAdapter1> adapter_;
    // Released AFTER device_ in shutdown() and destructor (declared before device_).
    ComPtr<ID3D12DeviceFactory> deviceFactory_;
    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<ID3D12Fence> fence_;
    HANDLE fenceEvent_ = nullptr;

    AdapterInfo adapterInfo_{};
    std::string featureLevel_;
};

} // namespace veyra::gfx
