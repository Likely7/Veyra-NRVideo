// SPDX-License-Identifier: GPL-3.0-only
// Picture grab for the picture-quality comparison (ImageQualityCapture.h).
#include "ImageQualityCapture.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_6.h>
#include <psapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <iterator>
#include <thread>
#endif

namespace veyra::ui::image_capture {

#ifdef _WIN32
namespace {
using Microsoft::WRL::ComPtr;

std::wstring lower(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return text;
}

std::wstring fullPath(const std::wstring& path) {
    wchar_t buffer[32768];
    const DWORD n = GetFullPathNameW(path.c_str(), DWORD(std::size(buffer)), buffer, nullptr);
    return n > 0 && n < std::size(buffer) ? std::wstring(buffer, n) : path;
}

std::string narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(std::size_t(std::max(0, n)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string hr(const char* what, HRESULT code) {
    char buffer[96];
    std::snprintf(buffer, sizeof buffer, "%s failed (0x%08lX)", what, static_cast<unsigned long>(code));
    return buffer;
}

struct WindowSearch {
    DWORD pid = 0;
    HWND best = nullptr;
    long long bestArea = 0;
};

BOOL CALLBACK collectWindow(HWND window, LPARAM param) {
    auto& search = *reinterpret_cast<WindowSearch*>(param);
    DWORD owner = 0;
    GetWindowThreadProcessId(window, &owner);
    if (owner != search.pid || !IsWindowVisible(window) || IsIconic(window)) return TRUE;
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked) return TRUE;
    RECT client{};
    if (!GetClientRect(window, &client)) return TRUE;
    const long long area = (long long)(client.right - client.left) * (client.bottom - client.top);
    if (area > search.bestArea) {
        search.best = window;
        search.bestArea = area;
    }
    return TRUE;
}

// The window the picture is in: the process's largest visible top-level window.
HWND mainWindow(DWORD pid) {
    WindowSearch search{pid, nullptr, 0};
    EnumWindows(collectWindow, reinterpret_cast<LPARAM>(&search));
    return search.best;
}

float halfToFloat(std::uint16_t h) {
    const std::uint32_t sign = std::uint32_t(h & 0x8000u) << 16;
    std::uint32_t exponent = (h >> 10) & 0x1Fu;
    std::uint32_t mantissa = h & 0x3FFu;
    std::uint32_t bits;
    if (exponent == 0) {
        if (mantissa == 0) {
            bits = sign;
        } else {  // subnormal
            exponent = 127 - 15 + 1;
            while (!(mantissa & 0x400u)) {
                mantissa <<= 1;
                --exponent;
            }
            bits = sign | (exponent << 23) | ((mantissa & 0x3FFu) << 13);
        }
    } else if (exponent == 31) {
        bits = sign | 0x7F800000u | (mantissa << 13);
    } else {
        bits = sign | ((exponent + 127 - 15) << 23) | (mantissa << 13);
    }
    float out;
    std::memcpy(&out, &bits, sizeof out);
    return out;
}

std::uint8_t byte(double v) { return std::uint8_t(std::clamp(std::lround(v * 255.0), 0L, 255L)); }

double srgbEncode(double linear) {
    linear = std::clamp(linear, 0.0, 1.0);
    return linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
}

// SMPTE ST 2084 of absolute luminance. scRGB 1.0 is 80 cd/m2.
double pqEncode(double scRgb) {
    const double y = std::clamp(scRgb * 80.0 / 10000.0, 0.0, 1.0);
    constexpr double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0;
    constexpr double c1 = 3424.0 / 4096.0, c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
    const double p = std::pow(y, m1);
    return std::pow((c1 + c2 * p) / (1.0 + c3 * p), m2);
}

bool monitorIsHdr(IDXGIOutput* output) {
    ComPtr<IDXGIOutput6> six;
    DXGI_OUTPUT_DESC1 desc{};
    return SUCCEEDED(output->QueryInterface(IID_PPV_ARGS(&six))) && SUCCEEDED(six->GetDesc1(&desc))
           && desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
}

struct Duplicator {
    ComPtr<IDXGIOutput> output;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> duplication;
    ComPtr<ID3D11Texture2D> staging;
    DXGI_OUTDUPL_DESC desc{};
    RECT desktop{};  // the output's desktop coordinates

    std::string open() {
        duplication.Reset();
        ComPtr<IDXGIOutput5> five;
        HRESULT code = E_NOINTERFACE;
        if (SUCCEEDED(output.As(&five))) {
            // FP16 first: on an HDR desktop that keeps values above SDR white.
            const DXGI_FORMAT formats[] = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_B8G8R8A8_UNORM};
            code = five->DuplicateOutput1(device.Get(), 0, UINT(std::size(formats)), formats, &duplication);
        }
        if (FAILED(code)) {
            ComPtr<IDXGIOutput1> one;
            if (FAILED(output.As(&one))) return "This Windows version has no desktop duplication";
            code = one->DuplicateOutput(device.Get(), &duplication);
        }
        if (code == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE) return "Another program is already duplicating this screen (limit reached). Close screen recorders and try again";
        if (code == E_ACCESSDENIED) return "Windows refused screen duplication (secure desktop, UAC prompt or lock screen)";
        if (FAILED(code)) return hr("Desktop duplication", code);
        duplication->GetDesc(&desc);
        return {};
    }
};
}  // namespace

std::vector<std::uint32_t> processesFor(const std::wstring& exePath) {
    std::vector<std::uint32_t> found;
    std::vector<DWORD> ids(4096);
    DWORD bytes = 0;
    if (exePath.empty() || !EnumProcesses(ids.data(), DWORD(ids.size() * sizeof(DWORD)), &bytes)) return found;
    const DWORD self = GetCurrentProcessId();
    const auto wanted = lower(fullPath(exePath));
    for (DWORD i = 0; i < bytes / sizeof(DWORD); ++i) {
        const DWORD pid = ids[i];
        if (pid == 0 || pid == self) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) continue;
        wchar_t buffer[32768];
        DWORD size = DWORD(std::size(buffer));
        const bool ok = QueryFullProcessImageNameW(process, 0, buffer, &size);
        CloseHandle(process);
        if (ok && lower(fullPath(std::wstring(buffer, size))) == wanted) found.push_back(std::uint32_t(pid));
    }
    return found;
}

Grab grabWindow(std::uint32_t pid, int count, int intervalMs) {
    Grab grab;
    count = std::clamp(count, 1, 32);
    HWND window = mainWindow(DWORD(pid));
    if (!window) {
        grab.error = "No visible window was found for that program";
        return grab;
    }
    {
        wchar_t title[256];
        const int n = GetWindowTextW(window, title, int(std::size(title)));
        grab.windowTitle = narrow(std::wstring(title, std::size_t(std::max(0, n))));
    }
    RECT client{};
    GetClientRect(window, &client);
    POINT origin{0, 0};
    ClientToScreen(window, &origin);
    const RECT target{origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
    grab.windowX = int(target.left);
    grab.windowY = int(target.top);
    // The picture is read from the screen, so the window must be the one on top
    // at its centre (another window or this settings page would be grabbed instead).
    const POINT centre{(target.left + target.right) / 2, (target.top + target.bottom) / 2};
    HWND top = WindowFromPoint(centre);
    DWORD topPid = 0;
    if (top) GetWindowThreadProcessId(GetAncestor(top, GA_ROOT), &topPid);
    if (topPid != DWORD(pid)) {
        wchar_t title[256] = L"";
        if (top) GetWindowTextW(GetAncestor(top, GA_ROOT), title, int(std::size(title)));
        grab.error = "The picture was covered by another window";
        if (title[0]) grab.error += ": " + narrow(title);
        grab.error += ". Bring the video to the front during the countdown";
        return grab;
    }

    HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    ComPtr<IDXGIFactory1> factory;
    if (const auto code = CreateDXGIFactory1(IID_PPV_ARGS(&factory)); FAILED(code)) {
        grab.error = hr("DXGI factory", code);
        return grab;
    }
    Duplicator dup;
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; !dup.output && factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
        ComPtr<IDXGIOutput> output;
        for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
            DXGI_OUTPUT_DESC desc{};
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == monitor) {
                dup.output = output;
                dup.desktop = desc.DesktopCoordinates;
                if (desc.Rotation != DXGI_MODE_ROTATION_IDENTITY && desc.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED) {
                    grab.error = "Rotated displays are not supported";
                    return grab;
                }
                break;
            }
            output.Reset();
        }
        if (!dup.output) adapter.Reset();
    }
    if (!dup.output) {
        grab.error = "The screen showing the window was not found on a graphics adapter";
        return grab;
    }
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    if (const auto code = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
                                            UINT(std::size(levels)), D3D11_SDK_VERSION, &dup.device, nullptr, &dup.context);
        FAILED(code)) {
        grab.error = hr("D3D11 device", code);
        return grab;
    }
    if (auto error = dup.open(); !error.empty()) {
        grab.error = error;
        return grab;
    }
    grab.hdr = monitorIsHdr(dup.output.Get());
    const bool half = dup.desc.ModeDesc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    grab.format = half ? "FP16 scRGB" : "BGRA8";
    grab.monitorWidth = int(dup.desc.ModeDesc.Width);
    grab.monitorHeight = int(dup.desc.ModeDesc.Height);

    // Client area in output pixels, clipped to the output.
    const int left = std::max(0, int(target.left - dup.desktop.left));
    const int topY = std::max(0, int(target.top - dup.desktop.top));
    const int right = std::min(grab.monitorWidth, int(target.right - dup.desktop.left));
    const int bottom = std::min(grab.monitorHeight, int(target.bottom - dup.desktop.top));
    const int width = right - left, height = bottom - topY;
    if (width < 16 || height < 16) {
        grab.error = "The window is too small or off screen";
        return grab;
    }
    D3D11_TEXTURE2D_DESC stagingDesc{};
    stagingDesc.Width = UINT(width);
    stagingDesc.Height = UINT(height);
    stagingDesc.MipLevels = 1;
    stagingDesc.ArraySize = 1;
    stagingDesc.Format = dup.desc.ModeDesc.Format;
    stagingDesc.SampleDesc.Count = 1;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (const auto code = dup.device->CreateTexture2D(&stagingDesc, nullptr, &dup.staging); FAILED(code)) {
        grab.error = hr("Staging texture", code);
        return grab;
    }

    bool haveImage = false;
    bool reopened = false;
    const auto readStaging = [&](Frame& frame) -> bool {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(dup.context->Map(dup.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
        frame.width = width;
        frame.height = height;
        frame.rgb.resize(std::size_t(width) * std::size_t(height) * 3);
        for (int y = 0; y < height; ++y) {
            const auto* row = static_cast<const std::uint8_t*>(mapped.pData) + std::size_t(y) * mapped.RowPitch;
            auto* out = frame.rgb.data() + std::size_t(y) * std::size_t(width) * 3;
            for (int x = 0; x < width; ++x, out += 3) {
                if (half) {
                    std::uint16_t h[4];
                    std::memcpy(h, row + std::size_t(x) * 8, sizeof h);
                    for (int c = 0; c < 3; ++c) {
                        const double v = halfToFloat(h[c]);
                        out[c] = byte(grab.hdr ? pqEncode(v) : srgbEncode(v));
                    }
                } else {
                    const auto* p = row + std::size_t(x) * 4;  // B, G, R, A
                    out[0] = p[2];
                    out[1] = p[1];
                    out[2] = p[0];
                }
            }
        }
        dup.context->Unmap(dup.staging.Get(), 0);
        return true;
    };

    for (int i = 0; i < count; ++i) {
        if (i > 0) std::this_thread::sleep_for(std::chrono::milliseconds(std::max(0, intervalMs)));
        DXGI_OUTDUPL_FRAME_INFO info{};
        ComPtr<IDXGIResource> resource;
        HRESULT code = dup.duplication->AcquireNextFrame(haveImage ? 100 : 1000, &info, &resource);
        if (code == DXGI_ERROR_ACCESS_LOST && !reopened) {
            // Mode change or fullscreen switch: open once more.
            reopened = true;
            if (auto error = dup.open(); !error.empty()) {
                grab.error = error;
                break;
            }
            code = dup.duplication->AcquireNextFrame(1000, &info, &resource);
        }
        if (code == DXGI_ERROR_WAIT_TIMEOUT && haveImage) {
            // Nothing was presented since the last grab: the screen still shows it.
            ++grab.unchangedFrames;
            Frame frame;
            if (readStaging(frame)) grab.frames.push_back(std::move(frame));
            continue;
        }
        if (FAILED(code)) {
            grab.error = code == DXGI_ERROR_WAIT_TIMEOUT ? "The screen did not deliver a picture within a second" : hr("Reading the screen", code);
            break;
        }
        ComPtr<ID3D11Texture2D> texture;
        if (SUCCEEDED(resource.As(&texture))) {
            const D3D11_BOX box{UINT(left), UINT(topY), 0, UINT(right), UINT(bottom), 1};
            dup.context->CopySubresourceRegion(dup.staging.Get(), 0, 0, 0, 0, texture.Get(), 0, &box);
            haveImage = true;
        }
        resource.Reset();
        dup.duplication->ReleaseFrame();
        Frame frame;
        if (haveImage && readStaging(frame)) grab.frames.push_back(std::move(frame));
    }
    if (grab.frames.empty() && grab.error.empty()) grab.error = "No picture could be read from the screen";
    return grab;
}

#else

std::vector<std::uint32_t> processesFor(const std::wstring&) { return {}; }

Grab grabWindow(std::uint32_t, int, int) {
    Grab grab;
    grab.error = "Reading the screen needs Windows";
    return grab;
}

#endif

}  // namespace veyra::ui::image_capture
