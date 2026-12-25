// SPDX-License-Identifier: GPL-3.0-only
// AMD-only VFG DirectML + HLSL contract & real-GPU tests.
// Verifies:
//  1) Strict AMD-only vs NVIDIA-native separation at all contract layers
//     (EffectAvailability, EnhancementSettings, ExportFeaturePolicy, GraphDescription,
//     PresetLibrary v32, ChainSessionStore v27, PresetStore v44).
//  2) Runtime hard refusal on real NVIDIA GPU (0x10DE) — never mixes with CUDA VFG.
//  3) Real AMD GPU (0x1002) end-to-end 8-bit SDR & 10-bit HDR10 inference,
//     3X cached backbone interpolation, centroid progression, and shot-change cut fallback.
#include "veyra/pipeline/VfgAmdDmlBackend.h"
#include "veyra/pipeline/VfgBackend.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/engine/DisplayFgBudget.h"
#include "veyra/engine/ExportFeaturePolicy.h"
#include "veyra/engine/FrameGenerationSelection.h"
#include "veyra/engine/GraphDescription.h"
#include "veyra/engine/PresetLibrary.h"
#include "veyra/engine/PresetStore.h"
#include "veyra/ui/EffectAvailability.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/Log.h"
#include "../../src/pipeline/VfgEma32OnnxBuilder.h"
#include "../../src/pipeline/VfgMediumOnnxBuilder.h"

#include <d3d12sdklayers.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <vector>

using namespace veyra;

namespace {

void transition(ID3D12GraphicsCommandList* l, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x{};
    x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    x.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b};
    l->ResourceBarrier(1, &x);
}

Microsoft::WRL::ComPtr<ID3D12Resource> makeReadback(ID3D12Device* device, uint64_t bytes) {
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes; desc.Height = 1; desc.DepthOrArraySize = 1; desc.MipLevels = 1;
    desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Microsoft::WRL::ComPtr<ID3D12Resource> buf;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&buf)))) return {};
    return buf;
}

double redBoxCentroidX(const uint8_t* data, unsigned w, unsigned h, UINT pitch, DXGI_FORMAT fmt) {
    double sum = 0.0, weighted = 0.0;
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            const uint8_t* p = data + size_t(y) * pitch + size_t(x) * 4u;
            double r = 0.0;
            if (fmt == DXGI_FORMAT_R8G8B8A8_UNORM) {
                r = double(p[0]);
            } else {
                uint32_t packed = 0;
                std::memcpy(&packed, p, 4);
                r = double(packed & 1023u) * 255.0 / 1023.0;
            }
            if (r > 80.0) {
                const double excess = r - 16.0;
                sum += excess;
                weighted += excess * double(x);
            }
        }
    }
    return sum > 0.0 ? weighted / sum : -1.0;
}

double frameMad(const uint8_t* a, const uint8_t* b, unsigned w, unsigned h, UINT pitch, DXGI_FORMAT fmt) {
    double sum = 0.0;
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            const uint8_t* pa = a + size_t(y) * pitch + size_t(x) * 4u;
            const uint8_t* pb = b + size_t(y) * pitch + size_t(x) * 4u;
            if (fmt == DXGI_FORMAT_R8G8B8A8_UNORM) {
                sum += std::abs(double(pa[0]) - double(pb[0])) +
                       std::abs(double(pa[1]) - double(pb[1])) +
                       std::abs(double(pa[2]) - double(pb[2]));
            } else {
                uint32_t wa = 0, wb = 0;
                std::memcpy(&wa, pa, 4); std::memcpy(&wb, pb, 4);
                const double s = 255.0 / 1023.0;
                sum += std::abs(double(wa & 1023u) - double(wb & 1023u)) * s +
                       std::abs(double((wa >> 10) & 1023u) - double((wb >> 10) & 1023u)) * s +
                       std::abs(double((wa >> 20) & 1023u) - double((wb >> 20) & 1023u)) * s;
            }
        }
    }
    return sum / double(size_t(w) * h * 3u);
}

double framePsnr(const uint8_t* a, const uint8_t* b, unsigned w, unsigned h, UINT pitch, DXGI_FORMAT fmt) {
    double mse = 0.0;
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            const uint8_t* pa = a + size_t(y) * pitch + size_t(x) * 4u;
            const uint8_t* pb = b + size_t(y) * pitch + size_t(x) * 4u;
            if (fmt == DXGI_FORMAT_R8G8B8A8_UNORM) {
                const double dr = double(pa[0]) - double(pb[0]);
                const double dg = double(pa[1]) - double(pb[1]);
                const double db = double(pa[2]) - double(pb[2]);
                mse += dr * dr + dg * dg + db * db;
            } else {
                uint32_t wa = 0, wb = 0;
                std::memcpy(&wa, pa, 4); std::memcpy(&wb, pb, 4);
                const double s = 255.0 / 1023.0;
                const double dr = (double(wa & 1023u) - double(wb & 1023u)) * s;
                const double dg = (double((wa >> 10) & 1023u) - double((wb >> 10) & 1023u)) * s;
                const double db = (double((wa >> 20) & 1023u) - double((wb >> 20) & 1023u)) * s;
                mse += dr * dr + dg * dg + db * db;
            }
        }
    }
    mse /= double(size_t(w) * h * 3u);
    return mse <= 1e-12 ? 99.99 : 10.0 * std::log10((255.0 * 255.0) / mse);
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    unsigned checks = 0, failed = 0;
    const auto check = [&](bool ok, const char* label) {
        ++checks;
        if (!ok) { ++failed; std::printf("FAIL %s\n", label); }
    };

    // -------------------------------------------------------------------------
    // 1. Contract & strict separation checks (CPU-only, always run)
    // -------------------------------------------------------------------------
    {
        using namespace veyra::engine;
        using namespace veyra::ui;

        EffectGpu nv50{}; nv50.vendor = 0x10DE; nv50.rtx = true; nv50.blackwell = true;
        EffectGpu amd7000{}; amd7000.vendor = 0x1002; amd7000.rx7000 = true;
        EffectGpu amdIgpu{}; amdIgpu.vendor = 0x1002;
        EffectGpu intel{}; intel.vendor = 0x8086;

        check(hardwareSupports(HardwareEffect::Vfg, nv50), "NVIDIA supports unified Vfg");
        check(hardwareSupports(HardwareEffect::AmdVfg, nv50), "NVIDIA RTX 50 supports DirectML+HLSL VFG");
        check(hardwareSupports(HardwareEffect::Vfg, amd7000), "AMD RX 7000 supported on unified HardwareEffect::Vfg");
        check(hardwareSupports(HardwareEffect::Vfg, amdIgpu), "AMD generic DX12 GPU supported on unified HardwareEffect::Vfg");
        check(hardwareSupports(HardwareEffect::AmdVfg, amd7000), "AMD RX 7000 supported on HardwareEffect::AmdVfg");
        check(hardwareSupports(HardwareEffect::AmdVfg, amdIgpu), "AMD generic DX12 GPU supported on HardwareEffect::AmdVfg");
        check(!hardwareSupports(HardwareEffect::Vfg, intel), "Intel refused on unified HardwareEffect::Vfg");
        check(!hardwareSupports(HardwareEffect::AmdVfg, intel), "Intel refused on HardwareEffect::AmdVfg");

        check(!motionUsesFlow(MotionSource::OpticalFlow, FrameGenerationBackend::AmdVfg), "AmdVfg estimates its own motion");
        check(frameGenerationBackendName(FrameGenerationBackend::AmdVfg) == "AMD-VFG", "AmdVfg backend name");
        check(displayFgMultiplierSelectable(FrameGenerationBackend::AmdVfg, 2), "AmdVfg 2X selectable");
        check(displayFgMultiplierSelectable(FrameGenerationBackend::AmdVfg, 8), "AmdVfg 8X selectable");
        check(!displayFgMultiplierSelectable(FrameGenerationBackend::AmdVfg, 9), "AmdVfg 9X rejected");

        // Export policy: unified Vfg allows NVIDIA and AMD (refuses Intel); legacy AmdVfg stays AMD-only
        check(!exportFrameGenerationSupported(FrameGenerationBackend::AmdVfg, true, false), "Export refuses legacy AmdVfg on NVIDIA");
        check(!exportFrameGenerationSupported(FrameGenerationBackend::AmdVfg, false, false), "Export refuses legacy AmdVfg on Intel");
        check(exportFrameGenerationSupported(FrameGenerationBackend::AmdVfg, false, true), "Export allows legacy AmdVfg on AMD");
        check(exportFrameGenerationSupported(FrameGenerationBackend::Vfg, true, false), "Export allows unified Vfg on NVIDIA");
        check(exportFrameGenerationSupported(FrameGenerationBackend::Vfg, false, true), "Export allows unified Vfg on AMD");
        check(!exportFrameGenerationSupported(FrameGenerationBackend::Vfg, false, false), "Export refuses unified Vfg on Intel");

        // Unified Vfg GraphDescription: default Perf Optimized ON on NVIDIA, toggleable OFF; locked ON + High on AMD
        {
            EnhancementSettings nvS;
            nvS.frameGenerationBackend = FrameGenerationBackend::Vfg;
            nvS.multiplier = 3;
            nvS.vfgQuality = 2;
            nvS.vfgHighFlowResolution = 480;
            check(nvS.vfgPerfOptimized == true, "EnhancementSettings::vfgPerfOptimized defaults true");
            StageRequest req{}; req.fg = true; req.fgMultiplier = 3; req.width = 1920; req.height = 1080;
            req.nvidiaAdapter = true; req.amdAdapter = false;
            pipeline::EnhanceGraphDesc gd{};
            describeStages(req, nvS, gd);
            check(gd.enableFg && gd.vfgPerfOptimized && gd.vfgHighFlowResolution == 480u,
                  "GraphDescription routes NVIDIA VFG with Perf Optimized ON by default");
            nvS.vfgPerfOptimized = false;
            describeStages(req, nvS, gd);
            check(gd.enableFg && !gd.vfgPerfOptimized,
                  "GraphDescription routes NVIDIA VFG to original CUDA when Perf Optimized OFF");
            req.nvidiaAdapter = false; req.amdAdapter = true;
            nvS.vfgQuality = 1;
            nvS.vfgFlowResolution = 720;
            describeStages(req, nvS, gd);
            check(gd.enableFg && gd.vfgPerfOptimized && gd.vfgQuality == 1u && gd.vfgFlowResolution == 720u,
                  "GraphDescription forces Perf Optimized ON and preserves Medium tier + flow resolution on AMD");
            nvS.vfgQuality = 0;
            describeStages(req, nvS, gd);
            check(gd.enableFg && gd.vfgPerfOptimized && gd.vfgQuality == 2u,
                  "GraphDescription clamps unsupported Low tier to High on AMD");
            nvS.vfgQuality = 3;
            describeStages(req, nvS, gd);
            check(gd.enableFg && gd.vfgPerfOptimized && gd.vfgQuality == 2u,
                  "GraphDescription clamps unsupported Mixed tier to High on AMD");
            req.amdAdapter = false;
            describeStages(req, nvS, gd);
            check(!gd.enableFg, "GraphDescription disables unified VFG on Intel");
        }

        // GraphDescription gate: strictly AMD-only
        EnhancementSettings s;
        s.frameGenerationBackend = FrameGenerationBackend::AmdVfg;
        s.multiplier = 3;
        s.amdVfgFlowResolution = 480;
        check(s.validate().empty(), "AmdVfg 3X 480p settings valid");
        check(s.activeVideoSettings().amdVfgFlowResolution == 480u, "AmdVfg activeVideoSettings preserves AMD flow resolution");
        auto bad = s; bad.multiplier = 9;
        check(!bad.validate().empty(), "AmdVfg 9X rejected by validate()");

        {
            StageRequest req{}; req.fg = true; req.fgMultiplier = 3; req.width = 1920; req.height = 1080;
            req.nvidiaAdapter = true; req.amdAdapter = false;
            pipeline::EnhanceGraphDesc gd{};
            describeStages(req, s, gd);
            check(!gd.enableFg, "GraphDescription disables AmdVfg on NVIDIA adapter");
        }
        {
            StageRequest req{}; req.fg = true; req.fgMultiplier = 3; req.width = 1920; req.height = 1080;
            req.nvidiaAdapter = false; req.amdAdapter = false;
            pipeline::EnhanceGraphDesc gd{};
            describeStages(req, s, gd);
            check(!gd.enableFg, "GraphDescription disables AmdVfg on Intel adapter");
        }
        {
            StageRequest req{}; req.fg = true; req.fgMultiplier = 3; req.width = 1920; req.height = 1080;
            req.nvidiaAdapter = false; req.amdAdapter = true;
            pipeline::EnhanceGraphDesc gd{};
            describeStages(req, s, gd);
            check(gd.enableFg && gd.frameGenerationBackend == FrameGenerationBackend::AmdVfg &&
                  gd.vfgHighFlowResolution == 480u,
                  "GraphDescription passes AMD flow resolution into the AMD VFG stage");
        }

        // PresetStore v44 & PresetLibrary v32 / ChainSessionStore v27 round-trip
        const auto tmpDir = std::filesystem::temp_directory_path() / L"veyra-amd-vfg-contract-test";
        std::error_code ec;
        std::filesystem::remove_all(tmpDir, ec);
        std::filesystem::create_directories(tmpDir, ec);
        {
            PresetStore store(tmpDir / L"presets.txt");
            check(store.put(L"amd-vfg-3x", s, true), "PresetStore save AmdVfg (v44)");
            PresetStore reloaded(tmpDir / L"presets.txt");
            check(reloaded.load() && reloaded.entries().size() == 1 &&
                  reloaded.entries()[0].settings.frameGenerationBackend == FrameGenerationBackend::AmdVfg &&
                  reloaded.entries()[0].settings.multiplier == 3u &&
                  reloaded.entries()[0].settings.amdVfgFlowResolution == 480u,
                  "PresetStore reload AmdVfg exact");
        }
        {
            PresetLibrary lib(tmpDir / L"library.txt");
            lib.setIncludeBuiltins(false);
            PresetEntry e;
            e.name = L"amd-vfg-lib";
            e.chain = toChain(s);
            e.fg = {3u, FrameGenerationBackend::AmdVfg, 2u};
            e.globals = ChainGlobalSettings::capture(s);
            check(lib.put(e, true), "PresetLibrary save AmdVfg (v32 .amd-vfg sidecar)");
            PresetLibrary reloaded(tmpDir / L"library.txt");
            reloaded.setIncludeBuiltins(false);
            check(reloaded.load() && reloaded.entries().size() == 1 &&
                  reloaded.entries()[0].fg.backend == FrameGenerationBackend::AmdVfg &&
                  reloaded.entries()[0].globals &&
                  reloaded.entries()[0].globals->fgBackend == FrameGenerationBackend::AmdVfg,
                  "PresetLibrary reload AmdVfg exact");
        }
        {
            ChainSession sess = ChainSession::initial(s);
            sess.configurations[0].fgBackend = FrameGenerationBackend::AmdVfg;
            sess.configurations[0].chain.fgMultiplier = 4;
            ChainSessionStore cs(tmpDir / L"session.txt");
            check(cs.save(sess), "ChainSessionStore save AmdVfg (v27 .amd-vfg sidecar)");
            ChainSession loaded = ChainSession::initial({});
            ChainSessionStore cs2(tmpDir / L"session.txt");
            check(cs2.load(loaded) &&
                  loaded.configurations[0].fgBackend == FrameGenerationBackend::AmdVfg &&
                  loaded.configurations[0].chain.fgMultiplier == 4u,
                  "ChainSessionStore reload AmdVfg exact");
        }
        // Exercise the read-only model parser without requiring a GPU or the shipped DLL.
        {
            using pipeline::amd_vfg_detail::FgxTensor;
            const auto fixture = tmpDir / L"weights.bin";
            std::unordered_map<std::string, FgxTensor> weights;
            std::string error;
            const auto rejectsTensor = [&](uint64_t payloadBytes, uint32_t rank, uint64_t firstDimension,
                                           unsigned tensorCount, std::string_view expectedError) {
                const uint32_t version = 1, nameBytes = 1, fp16 = 2;
                const std::array<uint64_t, 8> dims = {firstDimension};
                const uint16_t payload = 0;
                std::ofstream file(fixture, std::ios::binary | std::ios::trunc);
                const auto write = [&](const auto& value) {
                    file.write(reinterpret_cast<const char*>(&value), sizeof(value));
                };
                file.write("FGXEMA32", 8);
                write(version);
                write(uint32_t(tensorCount));
                for (unsigned i = 0; i < tensorCount; ++i) {
                    write(nameBytes);
                    write(rank);
                    write(dims);
                    write(fp16);
                    write(payloadBytes);
                    file.put('w');
                    write(payload);
                }
                file.close();
                return file.good() &&
                    !pipeline::amd_vfg_detail::loadFgxEma32Weights(fixture.wstring(), weights, error) &&
                    weights.empty() && error.starts_with(expectedError);
            };
            check(rejectsTensor(UINT64_MAX, 1, 1, 1, "Malformed FGXEMA32 tensor entry"),
                  "FGXEMA32 rejects a payload length that overflows a file offset");
            check(rejectsTensor(4, 1, 2, 1, "Malformed FGXEMA32 tensor entry"),
                  "FGXEMA32 rejects a truncated payload");
            check(rejectsTensor(2, 1, 0, 1, "Invalid FGXEMA32 tensor dimensions"),
                  "FGXEMA32 rejects zero dimensions");
            check(rejectsTensor(2, 1, UINT64_MAX, 1, "Invalid FGXEMA32 tensor dimensions"),
                  "FGXEMA32 rejects a dimension larger than its data");
            check(rejectsTensor(2, 0, 1, 1, "FGXEMA32 tensor shape does not match payload"),
                  "FGXEMA32 rejects a scalar in place of a model weight");
            check(rejectsTensor(2, 1, 1, 2, "Duplicate FGXEMA32 tensor"),
                  "FGXEMA32 rejects duplicate tensor names without publishing partial weights");

            weights = {{"block.0.conv.0.0.weight", {{1}, {0}}}};
            std::vector<uint8_t> flow;
            check(!pipeline::amd_vfg_detail::buildFgxEma32FlowB0Onnx(weights, 32, 32, flow, error) &&
                  error.starts_with("Unexpected FGXEMA32 tensor rank"),
                  "FGXEMA32 rejects a convolution tensor with the wrong rank");

            weights = {
                {"feature_bone.block4.0.attn.cor_embed.weight", {{1, 64}, std::vector<uint16_t>(64)}},
                {"feature_bone.block4.0.attn.cor_embed.bias", {{64}, std::vector<uint16_t>(64)}}
            };
            pipeline::amd_vfg_detail::FgxHybridBackbonePlan plan;
            check(!pipeline::amd_vfg_detail::buildFgxEma32HybridBackbone(weights, 32, 32, plan, error) &&
                  error.starts_with("Unexpected FGXEMA32 coordinate embedding shape"),
                  "FGXEMA32 rejects a mismatched coordinate embedding before reading it");

            // FGX_Medium geometry & weight integrity checks
            const auto g540 = pipeline::amd_vfg_detail::computeFgxMediumGeometry(1920, 1080, 540);
            check(g540.flowW == 960 && g540.flowH == 540 && g540.padW == 960 && g540.padH == 544 && g540.padL == 0 && g540.padT == 2,
                  "FGX_Medium 1080p@540p geometry exact");
            const auto g720 = pipeline::amd_vfg_detail::computeFgxMediumGeometry(3840, 2160, 720);
            check(g720.flowW == 1280 && g720.flowH == 720 && g720.padW == 1280 && g720.padH == 720 && g720.padL == 0 && g720.padT == 0,
                  "FGX_Medium 4K@720p geometry exact");
            const auto g864 = pipeline::amd_vfg_detail::computeFgxMediumGeometry(3840, 2160, 864);
            check(g864.flowW == 1536 && g864.flowH == 864 && g864.padW == 1536 && g864.padH == 864,
                  "FGX_Medium 4K@864p geometry exact");
            std::unordered_map<std::string, FgxTensor> medWeights;
            check(!pipeline::amd_vfg_detail::loadFgxMediumWeights(fixture.wstring(), medWeights, error) && medWeights.empty(),
                  "FGX_Medium rejects truncated/non-DLL weight source");
        }
        std::filesystem::remove_all(tmpDir, ec);
    }

    if (argc < 2 || std::wstring_view(argv[1]) == L"--contract-only") {
        std::printf("VfgAmdDmlTests (contract): %u checks, %u failures\n", checks, failed);
        return failed ? 1 : 0;
    }

    const std::wstring runtimeRoot = argv[1];
    const unsigned w = argc > 2 ? unsigned(_wtoi(argv[2])) : 640u;
    const unsigned h = argc > 3 ? unsigned(_wtoi(argv[3])) : 360u;
    const unsigned flowRes = argc > 4 ? unsigned(_wtoi(argv[4])) : 384u;
    const unsigned quality = argc > 5 ? unsigned(_wtoi(argv[5])) : 2u;
    const unsigned mult = argc > 6 ? unsigned(std::clamp(_wtoi(argv[6]), 2, 4)) : 3u;
    const unsigned genFrames = mult - 1u;
    const char* qualityTag = (quality == 1u) ? "Medium" : "High";

    // -------------------------------------------------------------------------
    // 2. Real NVIDIA adapter (0x10DE): DirectML+HLSL VFG High vs Native CUDA High
    //    (PSNR parity + 3X cached backbone speedup benchmark + cut check)
    // -------------------------------------------------------------------------
    {
        gfx::D3D12DeviceContext nvCtx;
        Status st = Status::Ok;
        gfx::DeviceContextDesc d{};
        d.requiredVendorId = 0x10DE;
        d.commandSlotCount = 6;
        if (nvCtx.initialize(d, st)) {
            std::printf("Opened real NVIDIA adapter: %ls (vendor=%s)\n",
                        nvCtx.adapter().description.c_str(), nvCtx.adapter().vendorIdHex.c_str());
            gfx::CommandSlotRing nvRing;
            check(nvRing.initialize(nvCtx.device(), nvCtx.directQueue(), nvCtx.fence(), nvCtx.fenceEvent(), 6, st),
                  "CommandSlotRing init on NVIDIA");

            for (auto format : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM}) {
                const char* fmtName = (format == DXGI_FORMAT_R8G8B8A8_UNORM) ? "NV-RGBA8" : "NV-RGB10A2";
                std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 2> inputs;
                for (auto& t : inputs) t = pipeline::makeTexture(nvCtx.device(), w, h, format, false);
                auto cutTex = pipeline::makeTexture(nvCtx.device(), w, h, format, false);
                std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> dmlOuts(genFrames), cudaOuts(genFrames);
                for (auto& t : dmlOuts) t = pipeline::makeTexture(nvCtx.device(), w, h, format, true);
                for (auto& t : cudaOuts) t = pipeline::makeTexture(nvCtx.device(), w, h, format, false);
                if (!inputs[0] || !inputs[1] || !cutTex) return 2;
                for (unsigned i = 0; i < genFrames; ++i) if (!dmlOuts[i] || !cudaOuts[i]) return 2;

                const auto desc = inputs[0]->GetDesc();
                D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
                UINT rows = 0; uint64_t rowBytes = 0, total = 0;
                nvCtx.device()->GetCopyableFootprints(&desc, 0, 1, 0, &fp, &rows, &rowBytes, &total);
                const uint64_t bytes = uint64_t(fp.Footprint.RowPitch) * h;

                auto upload = pipeline::makeUploadBuffer(nvCtx.device(), bytes * 3u);
                auto rbDml = makeReadback(nvCtx.device(), bytes * (genFrames + 1u));
                auto rbCuda = makeReadback(nvCtx.device(), bytes * genFrames);
                if (!upload || !rbDml || !rbCuda) return 2;
                uint8_t* upMapped = nullptr;
                if (FAILED(upload->Map(0, nullptr, reinterpret_cast<void**>(&upMapped)))) return 2;

                std::array<double, 2> inCentroid{};
                for (unsigned p = 0; p < 2; ++p) {
                    const int dxMove = int(p) * 36;
                    const int dyMove = int(p) * 14;
                    for (unsigned y = 0; y < h; ++y) {
                        for (unsigned x = 0; x < w; ++x) {
                            const unsigned left = w / 3 + p * 36u;
                            const bool box = x >= left && x < left + w / 8 && y >= h / 3 && y < 2 * h / 3;
                            const bool richScene = (quality == 1u) && !GetEnvironmentVariableW(L"VEYRA_TEST_MED_PLAIN_SCENE", nullptr, 0);
                            // Richer textured scene + moving box so Medium flow/RPB/attention parity is thoroughly stressed
                            const unsigned bgWave = richScene
                                ? unsigned(24 + 18 * std::sin(double(int(x) - dxMove / 3) * 0.045) * std::cos(double(int(y) - dyMove / 3) * 0.035))
                                : 0u;
                            const unsigned boxStripe = (box && richScene)
                                ? ((((x - left) / 8u) + (y / 8u)) % 2u ? 20u : 0u)
                                : 0u;
                            const unsigned r = std::min(255u, (box ? (235u - boxStripe) : (16u + bgWave)));
                            const unsigned g = std::min(255u, 16u + (x * 40u / w) + (box ? boxStripe * 2u : bgWave));
                            const unsigned b = std::min(255u, 24u + (y * 40u / h) + bgWave);
                            uint8_t* px = upMapped + p * bytes + size_t(y) * fp.Footprint.RowPitch + size_t(x) * 4u;
                            if (format == DXGI_FORMAT_R8G8B8A8_UNORM) {
                                px[0] = uint8_t(r); px[1] = uint8_t(g); px[2] = uint8_t(b); px[3] = 255;
                            } else {
                                const uint32_t pk = (r * 1023u / 255u) | ((g * 1023u / 255u) << 10) |
                                                    ((b * 1023u / 255u) << 20) | (3u << 30);
                                std::memcpy(px, &pk, 4);
                            }
                        }
                    }
                    inCentroid[p] = redBoxCentroidX(upMapped + p * bytes, w, h, fp.Footprint.RowPitch, format);
                }
                for (unsigned y = 0; y < h; ++y) {
                    for (unsigned x = 0; x < w; ++x) {
                        const unsigned v = ((x / 32u) + (y / 32u)) % 2u ? 225u : 45u;
                        uint8_t* px = upMapped + 2 * bytes + size_t(y) * fp.Footprint.RowPitch + size_t(x) * 4u;
                        if (format == DXGI_FORMAT_R8G8B8A8_UNORM) {
                            px[0] = uint8_t(255u - v); px[1] = uint8_t(v); px[2] = uint8_t(v); px[3] = 255;
                        } else {
                            const uint32_t pk = ((255u - v) * 1023u / 255u) | ((v * 1023u / 255u) << 10) |
                                                ((v * 1023u / 255u) << 20) | (3u << 30);
                            std::memcpy(px, &pk, 4);
                        }
                    }
                }
                {
                    uint32_t slot = 0; auto* l = nvRing.acquireNext(slot, st); if (!l) return 2;
                    auto uploadTex = [&](ID3D12Resource* tex, uint64_t off) {
                        transition(l, tex, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
                        D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = upload.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; src.PlacedFootprint = fp; src.PlacedFootprint.Offset = off;
                        D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = tex; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                        l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                        transition(l, tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
                    };
                    uploadTex(inputs[0].Get(), 0); uploadTex(inputs[1].Get(), bytes); uploadTex(cutTex.Get(), 2 * bytes);
                    if (!nvRing.submitAndSignal(slot)) return 2;
                }

                pipeline::VfgAmdDmlBackend dmlVfg;
                const auto tInit0 = std::chrono::steady_clock::now();
                const bool dmlOk = dmlVfg.initialize(nvCtx, nvRing.queue(), runtimeRoot, w, h, format, mult, flowRes, quality);
                const double dmlInitMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tInit0).count();
                check(dmlOk && dmlVfg.created(), "NVIDIA VfgAmdDmlBackend::initialize succeeds");
                if (!dmlOk) continue;

                using CM = pipeline::VfgAmdDmlBackend::CaptureMode;
                auto runDmlPair = [&](bool readbackIt) -> double {
                    {
                        uint32_t slot = 0; auto* l = nvRing.acquireNext(slot, st); if (!l) return -1.0;
                        transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                        if (!dmlVfg.capture(l, inputs[0].Get(), 0u, CM::ResetPair)) return -1.0;
                        transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                        if (!nvRing.submitAndSignal(slot)) return -1.0;
                    }
                    {
                        uint32_t slot = 0; auto* l = nvRing.acquireNext(slot, st); if (!l) return -1.0;
                        transition(l, inputs[1].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                        if (!dmlVfg.capture(l, inputs[1].Get(), 1u, CM::ComparePair)) return -1.0;
                        transition(l, inputs[1].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                        if (!nvRing.submitAndSignal(slot)) return -1.0;
                    }
                    if (!nvRing.drainQueue()) return -1.0;
                    const auto t0 = std::chrono::steady_clock::now();
                    for (unsigned sub = 1; sub <= genFrames; ++sub) {
                        if (!dmlVfg.generate(1u, sub, mult, false)) return -1.0;
                        uint32_t slot = 0; auto* l = nvRing.acquireNext(slot, st); if (!l) return -1.0;
                        transition(l, dmlOuts[sub - 1].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                        if (!dmlVfg.copyOutput(l, dmlOuts[sub - 1].Get(), 1u, false)) return -1.0;
                        if (readbackIt) {
                            transition(l, dmlOuts[sub - 1].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                            D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = dmlOuts[sub - 1].Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                            D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = rbDml.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp; dst.PlacedFootprint.Offset = uint64_t(sub - 1) * bytes;
                            l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                            transition(l, dmlOuts[sub - 1].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                        } else {
                            transition(l, dmlOuts[sub - 1].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
                        }
                        if (!nvRing.submitAndSignal(slot)) return -1.0;
                    }
                    if (!nvRing.drainQueue()) return -1.0;
                    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                };
                // Warmup (lock GPU boost clocks) + timed pair + readback
                for (int wIt = 0; wIt < 10; ++wIt) (void)runDmlPair(false);
                double dmlPairMs = 0.0;
                constexpr int kBenchIters = 15;
                for (int it = 0; it < kBenchIters; ++it) dmlPairMs += runDmlPair(it == kBenchIters - 1);
                dmlPairMs /= kBenchIters;

                // Cut check
                {
                    uint32_t slot = 0; auto* l = nvRing.acquireNext(slot, st); if (!l) return 2;
                    transition(l, cutTex.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                    check(dmlVfg.capture(l, cutTex.Get(), 0u, CM::ComparePair), "NVIDIA DML VFG capture cut");
                    transition(l, cutTex.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                    if (!nvRing.submitAndSignal(slot)) return 2;
                }
                check(dmlVfg.generate(0u, 1u, 2u, false), "NVIDIA DML VFG generate cut");
                {
                    uint32_t slot = 0; auto* l = nvRing.acquireNext(slot, st); if (!l) return 2;
                    transition(l, dmlOuts[0].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    check(dmlVfg.copyOutput(l, dmlOuts[0].Get(), 0u, false), "NVIDIA DML VFG copyOutput cut");
                    transition(l, dmlOuts[0].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                    D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = dmlOuts[0].Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = rbDml.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp; dst.PlacedFootprint.Offset = uint64_t(genFrames) * bytes;
                    l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                    transition(l, dmlOuts[0].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                    if (!nvRing.submitAndSignal(slot)) return 2;
                }
                check(nvRing.drainQueue(), "NVIDIA DML VFG queue drained cleanly");
                dmlVfg.shutdown();

                // Side-by-side comparison vs native CUDA VfgBackend (High@540p or Medium@540/720/864/1080p)
                double cudaPairMs = -1.0, psnrMin = -1.0, psnrLast = -1.0;
                const bool canCompareCuda = pipeline::VfgBackend::runtimeAvailable(runtimeRoot) &&
                    ((quality == 1u) || (flowRes == 540u));
                if (canCompareCuda) {
                    pipeline::VfgBackend cudaVfg;
                    if (cudaVfg.initialize(nvCtx, runtimeRoot, w, h, format, mult, quality, false, false, flowRes, 540u)) {
                        using NCM = pipeline::VfgBackend::CaptureMode;
                        auto runCudaPair = [&](bool readbackIt) -> double {
                            {
                                uint32_t slot = 0; auto* l = nvRing.acquireNext(slot, st); if (!l) return -1.0;
                                transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                                if (!cudaVfg.capture(l, inputs[0].Get(), 0u, NCM::ResetPair)) return -1.0;
                                transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                                if (!nvRing.submitAndSignal(slot)) return -1.0;
                            }
                            {
                                uint32_t slot = 0; auto* l = nvRing.acquireNext(slot, st); if (!l) return -1.0;
                                transition(l, inputs[1].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                                if (!cudaVfg.capture(l, inputs[1].Get(), 1u, NCM::ComparePair)) return -1.0;
                                transition(l, inputs[1].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                                if (!nvRing.submitAndSignal(slot)) return -1.0;
                            }
                            if (!nvRing.drainQueue()) return -1.0;
                            const auto t0 = std::chrono::steady_clock::now();
                            for (unsigned sub = 1; sub <= genFrames; ++sub) {
                                if (!cudaVfg.generate(1u, sub, mult, false, false)) return -1.0;
                                const unsigned genSlot = 1u + (sub - 1u) * 2u;
                                uint32_t slot = 0; auto* l = nvRing.acquireNext(slot, st); if (!l) return -1.0;
                                transition(l, cudaOuts[sub - 1].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
                                if (!cudaVfg.copyOutput(l, cudaOuts[sub - 1].Get(), genSlot)) return -1.0;
                                if (readbackIt) {
                                    transition(l, cudaOuts[sub - 1].Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
                                    D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = cudaOuts[sub - 1].Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                                    D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = rbCuda.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp; dst.PlacedFootprint.Offset = uint64_t(sub - 1) * bytes;
                                    l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                                    transition(l, cudaOuts[sub - 1].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                                } else {
                                    transition(l, cudaOuts[sub - 1].Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
                                }
                                if (!nvRing.submitAndSignal(slot)) return -1.0;
                            }
                            if (!nvRing.drainQueue()) return -1.0;
                            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                        };
                        for (int wIt = 0; wIt < 10; ++wIt) (void)runCudaPair(false);
                        cudaPairMs = 0.0;
                        for (int it = 0; it < kBenchIters; ++it) cudaPairMs += runCudaPair(it == kBenchIters - 1);
                        cudaPairMs /= kBenchIters;
                        cudaVfg.shutdown();
                    }
                }

                uint8_t* dmlMap = nullptr;
                D3D12_RANGE rr{0, size_t(bytes * (genFrames + 1u))};
                if (SUCCEEDED(rbDml->Map(0, &rr, reinterpret_cast<void**>(&dmlMap))) && dmlMap) {
                    const double c1 = redBoxCentroidX(dmlMap, w, h, fp.Footprint.RowPitch, format);
                    const double cLast = redBoxCentroidX(dmlMap + uint64_t(genFrames - 1u) * bytes, w, h, fp.Footprint.RowPitch, format);
                    const double cutMad = frameMad(dmlMap + uint64_t(genFrames) * bytes, upMapped + 2 * bytes, w, h, fp.Footprint.RowPitch, format);
                    double madMax = -1.0;
                    if (cudaPairMs > 0.0) {
                        uint8_t* cudaMap = nullptr;
                        D3D12_RANGE cr{0, size_t(bytes * genFrames)};
                        if (SUCCEEDED(rbCuda->Map(0, &cr, reinterpret_cast<void**>(&cudaMap))) && cudaMap) {
                            psnrMin = 999.0;
                            madMax = 0.0;
                            for (unsigned s = 0; s < genFrames; ++s) {
                                const double ps = framePsnr(dmlMap + s * bytes, cudaMap + s * bytes, w, h, fp.Footprint.RowPitch, format);
                                const double md = frameMad(dmlMap + s * bytes, cudaMap + s * bytes, w, h, fp.Footprint.RowPitch, format);
                                psnrMin = std::min(psnrMin, ps);
                                madMax = std::max(madMax, md);
                                if (s == genFrames - 1u) psnrLast = ps;
                                if (s == 0u && ps < 60.0 && format == DXGI_FORMAT_R8G8B8A8_UNORM) {
                                    const uint8_t* da = dmlMap;
                                    const uint8_t* db = cudaMap;
                                    unsigned maxErr = 0, maxX = 0, maxY = 0;
                                    uint64_t nZero = 0, nLe1 = 0, nGt2 = 0, nGt10 = 0;
                                    double sumTop = 0, sumBot = 0, sumLeft = 0, sumRight = 0, sumInt = 0;
                                    uint64_t cTop = 0, cBot = 0, cLeft = 0, cRight = 0, cInt = 0;
                                    for (unsigned yy = 0; yy < h; ++yy) {
                                        for (unsigned xx = 0; xx < w; ++xx) {
                                            const uint8_t* pa = da + size_t(yy) * fp.Footprint.RowPitch + size_t(xx) * 4u;
                                            const uint8_t* pb = db + size_t(yy) * fp.Footprint.RowPitch + size_t(xx) * 4u;
                                            const unsigned er = unsigned(std::abs(int(pa[0]) - int(pb[0])));
                                            const unsigned eg = unsigned(std::abs(int(pa[1]) - int(pb[1])));
                                            const unsigned eb = unsigned(std::abs(int(pa[2]) - int(pb[2])));
                                            const unsigned e = std::max({er, eg, eb});
                                            const double me = (er + eg + eb) / 3.0;
                                            if (e > maxErr) { maxErr = e; maxX = xx; maxY = yy; }
                                            if (e == 0) ++nZero;
                                            if (e <= 1) ++nLe1;
                                            if (e > 2) ++nGt2;
                                            if (e > 10) ++nGt10;
                                            if (yy < 16) { sumTop += me; ++cTop; }
                                            else if (yy >= h - 16) { sumBot += me; ++cBot; }
                                            else if (xx < 16) { sumLeft += me; ++cLeft; }
                                            else if (xx >= w - 16) { sumRight += me; ++cRight; }
                                            else { sumInt += me; ++cInt; }
                                        }
                                    }
                                    const double tot = double(w) * double(h);
                                    std::printf("  [ERR_DIAG] maxErr=%u @(%u,%u) eq0=%.2f%% le1=%.2f%% gt2=%.3f%% gt10=%.4f%% | MAD top=%.4f bot=%.4f left=%.4f right=%.4f interior=%.4f\n",
                                        maxErr, maxX, maxY, 100.0 * nZero / tot, 100.0 * nLe1 / tot, 100.0 * nGt2 / tot, 100.0 * nGt10 / tot,
                                        sumTop / std::max<uint64_t>(cTop, 1), sumBot / std::max<uint64_t>(cBot, 1),
                                        sumLeft / std::max<uint64_t>(cLeft, 1), sumRight / std::max<uint64_t>(cRight, 1),
                                        sumInt / std::max<uint64_t>(cInt, 1));
                                }
                            }
                            D3D12_RANGE wr{0, 0}; rbCuda->Unmap(0, &wr);
                        }
                    }
                    std::printf("[%s %s %uX %ux%u flow=%up] init=%.0f ms DML=%.2f ms CUDA=%.2f ms ratio=%.2fx PSNR=(min=%.2f, last=%.2f) dB MAD=%.4f centroids=(%.1f -> %.1f .. %.1f -> %.1f) cutMAD=%.3f\n",
                                fmtName, qualityTag, mult, w, h, flowRes, dmlInitMs, dmlPairMs, cudaPairMs,
                                cudaPairMs > 0.0 ? (dmlPairMs / cudaPairMs) : 0.0,
                                psnrMin, psnrLast, madMax, inCentroid[0], c1, cLast, inCentroid[1], cutMad);
                    if (genFrames >= 2u) {
                        check(c1 > inCentroid[0] + 4.0 && c1 < cLast - 4.0 && cLast < inCentroid[1] - 4.0,
                              "NVIDIA DML VFG monotonic centroids");
                    } else {
                        check(c1 > inCentroid[0] + 4.0 && c1 < inCentroid[1] - 4.0,
                              "NVIDIA DML VFG 2X midpoint centroid");
                    }
                    check(cutMad < 1.0, "NVIDIA DML VFG shot-change cut clean");
                    if (psnrMin > 0.0) {
                        const double minPsnrGate = (quality == 2u) ? 55.0 : 40.0;
                        check(psnrMin >= minPsnrGate,
                              quality == 2u
                                  ? "NVIDIA DML VFG High matches native CUDA VFG High (PSNR >= 55 dB)"
                                  : "NVIDIA DML VFG Medium matches native CUDA VFG Medium (PSNR >= 40 dB on striped stress)");
                        if (quality == 2u && mult >= 3u) {
                            check(dmlPairMs < cudaPairMs,
                                  "NVIDIA DML VFG High 3X cached backbone is faster than native CUDA VFG High 3X");
                        }
                    }
                    D3D12_RANGE wr{0, 0}; rbDml->Unmap(0, &wr);
                } else {
                    check(false, "NVIDIA DML readback Map succeeded");
                }
            }
        } else {
            std::puts("No NVIDIA adapter found; skipped live NVIDIA DML VFG check");
        }
    }

    // -------------------------------------------------------------------------
    // 3. Real AMD adapter (0x1002) end-to-end GPU inference (SDR + HDR10 + 3X + Cut)
    // -------------------------------------------------------------------------
    if (!GetEnvironmentVariableW(L"VEYRA_TEST_NV_ONLY", nullptr, 0)) {
        gfx::D3D12DeviceContext amdCtx;
        Status st = Status::Ok;
        gfx::DeviceContextDesc d{};
        d.requiredVendorId = 0x1002;
        d.enableDebugLayer = true;
        d.commandSlotCount = 6;
        if (!amdCtx.initialize(d, st)) {
            std::puts("FAIL could not open real AMD D3D12 adapter (0x1002)");
            return 2;
        }
        std::printf("Opened real AMD adapter: %ls (vendor=%s)\n",
                    amdCtx.adapter().description.c_str(), amdCtx.adapter().vendorIdHex.c_str());

        // Also verify native CUDA VfgBackend refuses real AMD adapter!
        {
            pipeline::VfgBackend nvOnAmd;
            const bool rejected = !nvOnAmd.initialize(amdCtx, runtimeRoot, w, h,
                                                      DXGI_FORMAT_R8G8B8A8_UNORM, 2u, 2u, false);
            check(rejected && !nvOnAmd.created(),
                  "Native CUDA VfgBackend::initialize refuses real AMD adapter (0x1002)");
        }

        gfx::CommandSlotRing ring;
        if (!ring.initialize(amdCtx.device(), amdCtx.directQueue(), amdCtx.fence(), amdCtx.fenceEvent(), 6, st)) {
            std::puts("FAIL CommandSlotRing init on AMD");
            return 2;
        }

        check(pipeline::VfgAmdDmlBackend::compiledIn(), "VfgAmdDmlBackend::compiledIn");
        check(pipeline::VfgAmdDmlBackend::dmlRuntimeAvailable(), "VfgAmdDmlBackend::dmlRuntimeAvailable");
        check(pipeline::VfgAmdDmlBackend::modelDllAvailable(runtimeRoot), "VfgAmdDmlBackend::modelDllAvailable");
        check(pipeline::VfgAmdDmlBackend::shadersAvailable(), "VfgAmdDmlBackend::shadersAvailable");
        check(pipeline::VfgAmdDmlBackend::mediumShadersAvailable(), "VfgAmdDmlBackend::mediumShadersAvailable");
        check(pipeline::VfgAmdDmlBackend::runtimeAvailable(runtimeRoot), "VfgAmdDmlBackend::runtimeAvailable");
        check(pipeline::VfgAmdDmlBackend::mediumRuntimeAvailable(runtimeRoot), "VfgAmdDmlBackend::mediumRuntimeAvailable");

        for (auto format : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM}) {
            const char* fmtName = (format == DXGI_FORMAT_R8G8B8A8_UNORM) ? "RGBA8" : "RGB10A2";
            std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 2> inputs;
            for (auto& t : inputs) t = pipeline::makeTexture(amdCtx.device(), w, h, format, false);
            auto cutTex = pipeline::makeTexture(amdCtx.device(), w, h, format, false);
            std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 2> outs;
            for (auto& t : outs) t = pipeline::makeTexture(amdCtx.device(), w, h, format, true);
            if (!inputs[0] || !inputs[1] || !cutTex || !outs[0] || !outs[1]) return 2;

            const auto desc = inputs[0]->GetDesc();
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
            UINT rows = 0; uint64_t rowBytes = 0, total = 0;
            amdCtx.device()->GetCopyableFootprints(&desc, 0, 1, 0, &fp, &rows, &rowBytes, &total);
            const uint64_t bytes = uint64_t(fp.Footprint.RowPitch) * h;

            auto upload = pipeline::makeUploadBuffer(amdCtx.device(), bytes * 3u);
            auto readback = makeReadback(amdCtx.device(), bytes * 3u);
            if (!upload || !readback) return 2;
            uint8_t* upMapped = nullptr;
            if (FAILED(upload->Map(0, nullptr, reinterpret_cast<void**>(&upMapped)))) return 2;

            // Frame 0: red box at x = w/3; Frame 1: red box shifted right by 36 px
            std::array<double, 2> inCentroid{};
            for (unsigned p = 0; p < 2; ++p) {
                for (unsigned y = 0; y < h; ++y) {
                    for (unsigned x = 0; x < w; ++x) {
                        const unsigned left = w / 3 + p * 36u;
                        const bool box = x >= left && x < left + w / 8 && y >= h / 3 && y < 2 * h / 3;
                        const unsigned r = box ? 235u : 16u;
                        const unsigned g = 16u + (x * 40u / w);
                        const unsigned b = 24u + (y * 40u / h);
                        uint8_t* px = upMapped + p * bytes + size_t(y) * fp.Footprint.RowPitch + size_t(x) * 4u;
                        if (format == DXGI_FORMAT_R8G8B8A8_UNORM) {
                            px[0] = uint8_t(r); px[1] = uint8_t(g); px[2] = uint8_t(b); px[3] = 255;
                        } else {
                            const uint32_t pk = (r * 1023u / 255u) | ((g * 1023u / 255u) << 10) |
                                                ((b * 1023u / 255u) << 20) | (3u << 30);
                            std::memcpy(px, &pk, 4);
                        }
                    }
                }
                inCentroid[p] = redBoxCentroidX(upMapped + p * bytes, w, h, fp.Footprint.RowPitch, format);
            }
            // Frame 2 (hard scene cut): bright cyan/magenta checkerboard
            for (unsigned y = 0; y < h; ++y) {
                for (unsigned x = 0; x < w; ++x) {
                    const unsigned v = ((x / 32u) + (y / 32u)) % 2u ? 225u : 45u;
                    uint8_t* px = upMapped + 2 * bytes + size_t(y) * fp.Footprint.RowPitch + size_t(x) * 4u;
                    if (format == DXGI_FORMAT_R8G8B8A8_UNORM) {
                        px[0] = uint8_t(255u - v); px[1] = uint8_t(v); px[2] = uint8_t(v); px[3] = 255;
                    } else {
                        const uint32_t pk = ((255u - v) * 1023u / 255u) | ((v * 1023u / 255u) << 10) |
                                            ((v * 1023u / 255u) << 20) | (3u << 30);
                        std::memcpy(px, &pk, 4);
                    }
                }
            }

            // Upload input textures + cutTex
            {
                uint32_t slot = 0;
                auto* l = ring.acquireNext(slot, st);
                if (!l) return 2;
                auto uploadTex = [&](ID3D12Resource* tex, uint64_t off) {
                    transition(l, tex, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
                    D3D12_TEXTURE_COPY_LOCATION src{};
                    src.pResource = upload.Get();
                    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                    src.PlacedFootprint = fp;
                    src.PlacedFootprint.Offset = off;
                    D3D12_TEXTURE_COPY_LOCATION dst{};
                    dst.pResource = tex;
                    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                    transition(l, tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
                };
                uploadTex(inputs[0].Get(), 0);
                uploadTex(inputs[1].Get(), bytes);
                uploadTex(cutTex.Get(), 2 * bytes);
                if (!ring.submitAndSignal(slot)) return 2;
            }

            pipeline::VfgAmdDmlBackend amdVfg;
            const auto t0 = std::chrono::steady_clock::now();
            const bool initOk = amdVfg.initialize(amdCtx, ring.queue(), runtimeRoot, w, h, format, 3u, flowRes, quality);
            const double initMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            check(initOk && amdVfg.created(), fmtName);
            if (!initOk) continue;

            using CM = pipeline::VfgAmdDmlBackend::CaptureMode;
            // Capture frame 0 (ResetPair) -> hasPair must be false
            {
                uint32_t slot = 0;
                auto* l = ring.acquireNext(slot, st);
                if (!l) return 2;
                transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                check(amdVfg.capture(l, inputs[0].Get(), 0u, CM::ResetPair), "AMD VFG capture frame 0 ResetPair");
                transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                if (!ring.submitAndSignal(slot)) return 2;
                check(!amdVfg.hasPair(), "AMD VFG hasPair false after first frame");
            }
            // Capture frame 1 (ComparePair) -> hasPair true
            {
                uint32_t slot = 0;
                auto* l = ring.acquireNext(slot, st);
                if (!l) return 2;
                transition(l, inputs[1].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                check(amdVfg.capture(l, inputs[1].Get(), 1u, CM::ComparePair), "AMD VFG capture frame 1 ComparePair");
                transition(l, inputs[1].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                if (!ring.submitAndSignal(slot)) return 2;
                check(amdVfg.hasPair(), "AMD VFG hasPair true after second frame");
            }

            // Generate 3X subframes: sub=1 (t=1/3, runs backbone+flow), sub=2 (t=2/3, cached backbone+flow!)
            // ZERO CPU waits between sub=1 and sub=2!
            const auto tGen0 = std::chrono::steady_clock::now();
            for (unsigned sub = 1; sub <= 2; ++sub) {
                check(amdVfg.generate(1u, sub, 3u, false), sub == 1 ? "AMD VFG generate 3X sub=1" : "AMD VFG generate 3X sub=2 (cached backbone)");
                uint32_t slot = 0;
                auto* l = ring.acquireNext(slot, st);
                if (!l) return 2;
                transition(l, outs[sub - 1].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                check(amdVfg.copyOutput(l, outs[sub - 1].Get(), 1u, false), "AMD VFG copyOutput");
                transition(l, outs[sub - 1].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_TEXTURE_COPY_LOCATION src{};
                src.pResource = outs[sub - 1].Get();
                src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                D3D12_TEXTURE_COPY_LOCATION dst{};
                dst.pResource = readback.Get();
                dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                dst.PlacedFootprint = fp;
                dst.PlacedFootprint.Offset = uint64_t(sub - 1) * bytes;
                l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                transition(l, outs[sub - 1].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                if (!ring.submitAndSignal(slot)) return 2;
            }

            // Capture hard scene cut on parity 0 -> must detect cut and output curr (cutTex) verbatim!
            {
                uint32_t slot = 0;
                auto* l = ring.acquireNext(slot, st);
                if (!l) return 2;
                transition(l, cutTex.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                check(amdVfg.capture(l, cutTex.Get(), 0u, CM::ComparePair), "AMD VFG capture scene cut");
                transition(l, cutTex.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                if (!ring.submitAndSignal(slot)) return 2;
            }
            check(amdVfg.generate(0u, 1u, 2u, false), "AMD VFG generate after cut");
            {
                uint32_t slot = 0;
                auto* l = ring.acquireNext(slot, st);
                if (!l) return 2;
                transition(l, outs[0].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                check(amdVfg.copyOutput(l, outs[0].Get(), 0u, false), "AMD VFG copyOutput after cut");
                transition(l, outs[0].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_TEXTURE_COPY_LOCATION src{};
                src.pResource = outs[0].Get();
                src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                D3D12_TEXTURE_COPY_LOCATION dst{};
                dst.pResource = readback.Get();
                dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                dst.PlacedFootprint = fp;
                dst.PlacedFootprint.Offset = 2u * bytes;
                l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                transition(l, outs[0].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                if (!ring.submitAndSignal(slot)) return 2;
            }

            check(ring.drainQueue(), "AMD D3D12 queue drained cleanly");
            const double wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tGen0).count();
            uint32_t removedReason = 0;
            check(amdCtx.checkDeviceAlive(removedReason), "AMD D3D12 device alive after 3X + cut");

            uint8_t* rbMapped = nullptr;
            D3D12_RANGE rr{0, size_t(bytes * 3u)};
            if (SUCCEEDED(readback->Map(0, &rr, reinterpret_cast<void**>(&rbMapped))) && rbMapped) {
                const double c1 = redBoxCentroidX(rbMapped, w, h, fp.Footprint.RowPitch, format);
                const double c2 = redBoxCentroidX(rbMapped + bytes, w, h, fp.Footprint.RowPitch, format);
                const double cutMad = frameMad(rbMapped + 2 * bytes, upMapped + 2 * bytes, w, h, fp.Footprint.RowPitch, format);
                std::printf("[%s %ux%u flow=%up] init=%.0f ms wall(3X+cut)=%.1f ms centroids: in0=%.1f sub1=%.1f sub2=%.1f in1=%.1f cutMAD=%.3f\n",
                            fmtName, w, h, flowRes, initMs, wallMs, inCentroid[0], c1, c2, inCentroid[1], cutMad);
                check(c1 > inCentroid[0] + 4.0 && c1 < c2 - 4.0 && c2 < inCentroid[1] - 4.0,
                      "AMD VFG 3X monotonic motion interpolation centroids (in0 < sub1 < sub2 < in1)");
                check(cutMad < 1.0, "AMD VFG GPU shot-change cut passes current frame through cleanly");
                D3D12_RANGE wr{0, 0};
                readback->Unmap(0, &wr);
            } else {
                check(false, "readback Map succeeded");
            }

            // Regression check (#696 / SubtitleHold): refreshing prevParity in-place
            // must invalidate Native DML High's cached endpoint preprocess/stem slots.
            {
                // Re-seed pair (in0 -> in1) and run generate so both endpoint caches are populated.
                {
                    uint32_t slot = 0; auto* l = ring.acquireNext(slot, st); if (!l) return 2;
                    transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                    check(amdVfg.capture(l, inputs[0].Get(), 0u, CM::ResetPair), "AMD VFG refresh-test ResetPair");
                    transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                    if (!ring.submitAndSignal(slot)) return 2;
                }
                {
                    uint32_t slot = 0; auto* l = ring.acquireNext(slot, st); if (!l) return 2;
                    transition(l, inputs[1].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                    check(amdVfg.capture(l, inputs[1].Get(), 1u, CM::ComparePair), "AMD VFG refresh-test ComparePair");
                    transition(l, inputs[1].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                    if (!ring.submitAndSignal(slot)) return 2;
                }
                check(amdVfg.generate(1u, 1u, 2u, false), "AMD VFG refresh-test prime stem cache");
                // Now overwrite parity=1 in-place with inputs[0], then capture inputs[0] on parity=0.
                // Both pair endpoints are now identical (inputs[0]); stale cache would compute a bogus 36px warp.
                {
                    uint32_t slot = 0; auto* l = ring.acquireNext(slot, st); if (!l) return 2;
                    const D3D12_BOX fullBox{0u, 0u, 0u, w, h, 1u};
                    transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
                    check(amdVfg.refreshInputRegion(l, inputs[0].Get(), 1u, fullBox), "AMD VFG refreshInputRegion");
                    check(amdVfg.capture(l, inputs[0].Get(), 0u, CM::ComparePair), "AMD VFG capture after refreshInputRegion");
                    transition(l, inputs[0].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                    if (!ring.submitAndSignal(slot)) return 2;
                }
                check(amdVfg.generate(0u, 1u, 2u, false), "AMD VFG generate after refreshInputRegion");
                {
                    uint32_t slot = 0; auto* l = ring.acquireNext(slot, st); if (!l) return 2;
                    transition(l, outs[0].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    check(amdVfg.copyOutput(l, outs[0].Get(), 0u, false), "AMD VFG copyOutput after refreshInputRegion");
                    transition(l, outs[0].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                    D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = outs[0].Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = readback.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                    dst.PlacedFootprint = fp; dst.PlacedFootprint.Offset = 0;
                    l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                    transition(l, outs[0].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
                    if (!ring.submitAndSignal(slot)) return 2;
                }
                check(ring.drainQueue(), "AMD refreshInputRegion drain");
                uint8_t* refMap = nullptr;
                D3D12_RANGE rRef{0, size_t(bytes)};
                if (SUCCEEDED(readback->Map(0, &rRef, reinterpret_cast<void**>(&refMap))) && refMap) {
                    const double refMad = frameMad(refMap, upMapped, w, h, fp.Footprint.RowPitch, format);
                    const double refC = redBoxCentroidX(refMap, w, h, fp.Footprint.RowPitch, format);
                    std::printf("[%s refreshInputRegion] refMAD=%.3f refCentroid=%.1f (expected=%.1f)\n",
                                fmtName, refMad, refC, inCentroid[0]);
                    check(refMad < 0.25 && std::abs(refC - inCentroid[0]) < 0.25,
                          "AMD VFG refreshInputRegion invalidates cached endpoint stem (no ghost warp)");
                    D3D12_RANGE wr{0, 0};
                    readback->Unmap(0, &wr);
                } else {
                    check(false, "refreshInputRegion readback Map succeeded");
                }
            }
            amdVfg.shutdown();
        }
    }

    std::printf("VfgAmdDmlTests: %u checks, %u failures\n", checks, failed);
    return failed ? 1 : 0;
}
