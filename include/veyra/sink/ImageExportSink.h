#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <d3d12.h>
#include <wrl/client.h>
namespace veyra::gfx { class D3D12DeviceContext; class CommandSlotRing; }
namespace veyra::sink {
struct RgbaImage { uint32_t width=0, height=0; std::vector<uint8_t> pixels; };
enum class ImageAlpha { Preserve, Opaque };
// Controls how HDR frames are saved by screenshots and frame export.
// SDR frames are unaffected and always save directly to the requested path.
enum class HdrScreenshotMode {
    AutoSdr = 0, // Tone-map HDR -> SDR (BT.2390) and save as PNG/JPG
    Both = 1,    // Save both tone-mapped SDR (PNG/JPG) and lossless HDR (.jxr)
    HdrOnly = 2, // Save lossless HDR (.jxr) only
};
struct HdrScreenshotResult {
    std::wstring primaryPath;   // PNG/JPG for AutoSdr & Both; .jxr for HdrOnly
    std::wstring secondaryPath; // .jxr when Both succeeded; empty otherwise
    bool saved = false;
    bool convertedToSdr = false;
};
// One optional explicit readback. A caller records on the queue that owns
// the source's COMMON state and waits for that queue's fence before mapping.
struct ImageReadback {
    Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    uint64_t bytes = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};
bool prepareImageReadback(ID3D12Device*, ID3D12Resource*, ImageReadback&);
void recordImageReadback(ID3D12GraphicsCommandList*, ID3D12Resource*, const ImageReadback&);
bool readImagePixels(const ImageReadback&, RgbaImage&);
// Image export / explicit diagnostics only. Never used by playback or video export.
bool readRgba8(gfx::D3D12DeviceContext&, gfx::CommandSlotRing&, ID3D12Resource*, RgbaImage&);
// Straight RGBA input. Video screenshots are opaque even if an intermediate
// texture's alpha is not; omit it before viewers can premultiply and quantize RGB.
// Generic image export preserves real transparency by default.
bool saveImage(const std::wstring& path, const RgbaImage&, bool jpeg=false, ImageAlpha alpha=ImageAlpha::Preserve);
bool saveHdrScreenshot(const std::wstring& path,gfx::D3D12DeviceContext&,gfx::CommandSlotRing&,ID3D12Resource*);
bool saveHdrScreenshot(const std::wstring& path, const RgbaImage&, DXGI_FORMAT);
bool toneMapHdrToSdr(const RgbaImage& raw, DXGI_FORMAT format, RgbaImage& sdrOut,
                     float sourcePeakNits = 1000.0f, float targetPeakNits = 203.0f);
HdrScreenshotResult saveHdrFrame(const std::wstring& requestedPath, const RgbaImage& raw, DXGI_FORMAT format,
                                 HdrScreenshotMode mode, float sourcePeakNits = 1000.0f);
HdrScreenshotResult saveHdrFrame(const std::wstring& requestedPath, gfx::D3D12DeviceContext&,
                                 gfx::CommandSlotRing&, ID3D12Resource*, HdrScreenshotMode mode,
                                 float sourcePeakNits = 1000.0f);
bool loadImage(const std::wstring& path, RgbaImage&);
}
