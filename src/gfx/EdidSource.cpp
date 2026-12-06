// Resolve a display's EDID from its HMONITOR; see the header for the notes.
#include "veyra/gfx/EdidSource.h"

#include <dxgi1_6.h>
#include <setupapi.h>
#include <devguid.h>
#include <initguid.h>
#include <wrl/client.h>

#include <optional>
#include <string>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "uuid.lib")

namespace veyra::gfx {
namespace {

using Microsoft::WRL::ComPtr;

// Map an HMONITOR to the DXGI output's GDI device name (\\.\DISPLAY1).
// Reuse the enumeration the present path already does, so this looks at the same
// panel the HDR query does.
std::optional<std::wstring> deviceNameOfMonitor(HMONITOR monitor) {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return std::nullopt;
    for (UINT a = 0;; ++a) {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(a, &adapter) == DXGI_ERROR_NOT_FOUND) break;
        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(i, &output) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_OUTPUT_DESC desc{};
            if (FAILED(output->GetDesc(&desc))) continue;
            if (desc.Monitor == monitor) return std::wstring(desc.DeviceName);
        }
    }
    return std::nullopt;
}

// Read the EDID of one monitor device instance (DISPLAY\XXX\INSTANCE).
std::vector<uint8_t> edidOfDevice(HDEVINFO set, SP_DEVINFO_DATA& info) {
    // DIREG_DEV opens that instance's Device Parameters key, which holds EDID.
    HKEY key = SetupDiOpenDevRegKey(set, &info, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
    if (key == INVALID_HANDLE_VALUE) return {};
    DWORD type = 0, size = 0;
    std::vector<uint8_t> data;
    if (RegQueryValueExW(key, L"EDID", nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
        type == REG_BINARY && size >= 128 && size <= 8192) {
        data.resize(size);
        if (RegQueryValueExW(key, L"EDID", nullptr, &type, data.data(), &size) != ERROR_SUCCESS)
            data.clear();
        else
            data.resize(size);
    }
    RegCloseKey(key);
    return data;
}

} // namespace

std::vector<uint8_t> readMonitorEdid(HMONITOR monitor) {
    if (monitor == nullptr) return {};
    const auto gdiName = deviceNameOfMonitor(monitor);
    if (!gdiName) return {};

    // Find the monitor attached to the GDI device and take its instance id.
    //
    // 2026-12-01: EnumDisplayDevices returns the *device class* path here
    // (MONITOR\XGM0030\{4d36e96e-...}\0006), not the device instance path
    // (DISPLAY\XGM0030\5&7bf951d&1&UID4352) that the Enum registry key is built
    // from - so it cannot be spliced into a registry path directly. The instance
    // path only comes from SetupAPI, which is why this function enumerates the
    // monitor class and matches on the PnP device string instead.
    std::wstring wantedDevice;
    {
        DISPLAY_DEVICEW dd{};
        dd.cb = sizeof(dd);
        // Index 0 on a GDI device name is the adapter; the monitor entries follow.
        // Collect every non-empty DeviceString to match against later.
        std::vector<std::wstring> candidates;
        for (DWORD i = 0; EnumDisplayDevicesW(gdiName->c_str(), i, &dd, 0); ++i) {
            if ((dd.StateFlags & DISPLAY_DEVICE_ACTIVE) && dd.DeviceID[0])
                candidates.emplace_back(dd.DeviceID);
            dd = DISPLAY_DEVICEW{};
            dd.cb = sizeof(dd);
        }
        if (!candidates.empty()) wantedDevice = candidates.front();
    }

    HDEVINFO set = SetupDiGetClassDevsW(&GUID_DEVCLASS_MONITOR, nullptr, nullptr,
                                        DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) return {};
    std::vector<uint8_t> result;
    SP_DEVINFO_DATA info{};
    info.cbSize = sizeof(info);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &info); ++i) {
        wchar_t instance[512]{};
        if (!SetupDiGetDeviceInstanceIdW(set, &info, instance, 512, nullptr)) continue;
        auto edid = edidOfDevice(set, info);
        if (edid.empty()) continue;
        // Prefer the instance whose vendor id appears in the GDI monitor's device
        // path, so multiple attached displays resolve to their own EDID.
        bool match = wantedDevice.empty();
        if (!match) {
            // wantedDevice looks like MONITOR\XGM0030\{guid}\0006; instance like
            // DISPLAY\XGM0030\5&7bf951d&1&UID4352. Compare the vendor segment.
            const std::wstring w(wantedDevice);
            const auto wStart = w.find(L'\\');
            const auto wEnd = wStart == std::wstring::npos ? std::wstring::npos : w.find(L'\\', wStart + 1);
            if (wStart != std::wstring::npos && wEnd != std::wstring::npos) {
                const auto vendor = w.substr(wStart + 1, wEnd - wStart - 1);
                match = std::wstring(instance).find(vendor) != std::wstring::npos;
            }
        }
        if (!match) continue;
        result = std::move(edid);
        break;
    }
    SetupDiDestroyDeviceInfoList(set);
    return result;
}

} // namespace veyra::gfx
