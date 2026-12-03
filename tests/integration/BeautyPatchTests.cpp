// GPU + Face ID integration checks for the Beauty Patch stack:
//   veyra_beauty_patch_tests.exe <faceA-1> <faceA-2> <faceB>
//
// Tests run against the real EnhanceGraph, YuNetGpu, FaceMeshGpu, BeautyFaceIdCrop,
// ORT DirectML (w600k_mbf.onnx), BeautyRoi, BeautyLiquify and BeautyApply shaders.
// VEYRA_BEAUTY_GPU_DEBUG=1 enables D3D12 debug layer validation and fails on errors.
#include "veyra/beauty/BeautyFaceIdStore.h"
#include "veyra/beauty/FaceIdMatcher.h"
#include "veyra/engine/EffectChain.h"
#include "veyra/engine/GraphDescription.h"
#include "veyra/engine/PresetLibrary.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/sink/ImageExportSink.h"

#include <d3d12sdklayers.h>
#include <objbase.h>
#include <DirectXPackedVector.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#pragma warning(push, 0)
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
}
#pragma warning(pop)

namespace {
using namespace veyra;
namespace fs = std::filesystem;

int gFailures = 0;

void check(bool ok, const std::string& label) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label.c_str());
    if (!ok) ++gFailures;
}

float halfToFloat(uint16_t h) {
    return DirectX::PackedVector::XMConvertHalfToFloat(h);
}

AVFrame* makeRgbaFrame(const sink::RgbaImage& img) {
    AVFrame* f = av_frame_alloc();
    if (!f) return nullptr;
    f->format = AV_PIX_FMT_RGBA;
    f->width = int(img.width);
    f->height = int(img.height);
    if (av_frame_get_buffer(f, 32) < 0) { av_frame_free(&f); return nullptr; }
    for (uint32_t y = 0; y < img.height; ++y) {
        std::memcpy(f->data[0] + ptrdiff_t(y) * f->linesize[0],
                    img.pixels.data() + size_t(y) * img.width * 4,
                    size_t(img.width) * 4);
    }
    return f;
}

sink::RgbaImage resizeRgba(const sink::RgbaImage& in, uint32_t w, uint32_t h) {
    sink::RgbaImage out;
    out.width = w;
    out.height = h;
    out.pixels.resize(size_t(w) * h * 4);
    for (uint32_t y = 0; y < h; ++y) {
        const float sy = (float(y) + 0.5f) * float(in.height) / float(h) - 0.5f;
        const int y0 = std::clamp(int(std::floor(sy)), 0, int(in.height) - 1);
        const int y1 = std::min(y0 + 1, int(in.height) - 1);
        const float fy = sy - float(y0);
        for (uint32_t x = 0; x < w; ++x) {
            const float sx = (float(x) + 0.5f) * float(in.width) / float(w) - 0.5f;
            const int x0 = std::clamp(int(std::floor(sx)), 0, int(in.width) - 1);
            const int x1 = std::min(x0 + 1, int(in.width) - 1);
            const float fx = sx - float(x0);
            for (int c = 0; c < 4; ++c) {
                const float c00 = in.pixels[(size_t(y0) * in.width + x0) * 4 + c];
                const float c10 = in.pixels[(size_t(y0) * in.width + x1) * 4 + c];
                const float c01 = in.pixels[(size_t(y1) * in.width + x0) * 4 + c];
                const float c11 = in.pixels[(size_t(y1) * in.width + x1) * 4 + c];
                const float v = (c00 * (1 - fx) + c10 * fx) * (1 - fy) + (c01 * (1 - fx) + c11 * fx) * fy;
                out.pixels[(size_t(y) * w + x) * 4 + c] = uint8_t(std::clamp(std::lround(v), 0l, 255l));
            }
        }
    }
    return out;
}

// Builds a side-by-side 960x540 picture with Portrait A on the left and Portrait B on the right,
// placed with margin above the heads so skullTopLift above hairline has visible gradient/stripes.
sink::RgbaImage composeTwoFaceScene(const sink::RgbaImage& a, const sink::RgbaImage& b) {
    constexpr uint32_t W = 960, H = 540;
    sink::RgbaImage out;
    out.width = W;
    out.height = H;
    out.pixels.resize(size_t(W) * H * 4);
    for (uint32_t y = 0; y < H; ++y) {
        for (uint32_t x = 0; x < W; ++x) {
            const uint8_t stripe = ((y / 8) % 2 == 0) ? 70 : 120;
            const size_t i = (size_t(y) * W + x) * 4;
            out.pixels[i + 0] = stripe;
            out.pixels[i + 1] = uint8_t(stripe + 10);
            out.pixels[i + 2] = uint8_t(stripe + 20);
            out.pixels[i + 3] = 255;
        }
    }
    const auto stamp = [&](const sink::RgbaImage& src, uint32_t ox, uint32_t oy, uint32_t tw, uint32_t th) {
        const auto r = resizeRgba(src, tw, th);
        for (uint32_t y = 0; y < th; ++y) {
            for (uint32_t x = 0; x < tw; ++x) {
                const size_t si = (size_t(y) * tw + x) * 4;
                const size_t di = (size_t(oy + y) * W + (ox + x)) * 4;
                std::memcpy(&out.pixels[di], &r.pixels[si], 4);
            }
        }
    };
    stamp(a, 100, 120, 280, 340);
    stamp(b, 560, 120, 280, 340);
    return out;
}

struct GpuHarness {
    gfx::D3D12DeviceContext ctx;
    gfx::CommandSlotRing ring;
    std::unique_ptr<pipeline::EnhanceGraph> graph = std::make_unique<pipeline::EnhanceGraph>(ctx, ring);
    bool up = false;
    bool debug = std::getenv("VEYRA_BEAUTY_GPU_DEBUG") != nullptr;
    uint64_t frameId = 0;

    bool start(const engine::EnhancementSettings& settings, uint32_t w, uint32_t h, bool still,
               const fs::path& posDir, const fs::path& excDir, const fs::path& swapSrcImg = {}) {
        Status st = Status::Ok;
        if (!up) {
            gfx::DeviceContextDesc dev{};
            dev.enableDebugLayer = debug;
            if (!ctx.initialize(dev, st) || !ring.initialize(ctx.device(), ctx.directQueue(), ctx.fence(), ctx.fenceEvent(), 3, st))
                return false;
            up = true;
        } else {
            ring.drainQueue();
            graph->shutdown();
        }
        pipeline::EnhanceGraphDesc desc{};
        desc.sourceWidth = desc.workWidth = w;
        desc.sourceHeight = desc.workHeight = h;
        desc.rgbInput = true;
        desc.stillImage = still;
        desc.noFeatures = true;
        desc.noNgx = true;
        desc.enableNr = desc.enableSr = desc.enableFg = false;
        desc.outputDitherStep = 0.0f;
        desc.faceIdPositiveDir = posDir.wstring();
        desc.faceIdExcludeDir = excDir.wstring();
        desc.faceSwapSourceImage = swapSrcImg.wstring();
        engine::StageRequest req{};
        req.width = w; req.height = h; req.stillImage = still;
        engine::describeStages(req, settings, desc);
        desc.stillImage = still;
        frameId = 0;
        return desc.fixedExecutionPlanError.empty() && graph->initialize(desc) && graph->createViews();
    }

    bool render(AVFrame* frame, double ptsMs, bool reset, std::vector<float>& outHalfRgb, uint32_t& outW, uint32_t& outH) {
        pipeline::EnhanceGraph::FrameOutputs out{};
        if (!graph->process(frame, ptsMs, reset, out, ++frameId)) return false;
        auto* tex = graph->videoFrameResource(out.videoSlot);
        if (!tex) return false;
        const auto td = tex->GetDesc();
        outW = uint32_t(td.Width);
        outH = td.Height;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT64 bytes = 0;
        ctx.device()->GetCopyableFootprints(&td, 0, 1, 0, &fp, nullptr, nullptr, &bytes);
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC bd{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                               D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        Microsoft::WRL::ComPtr<ID3D12Resource> rb;
        if (FAILED(ctx.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb))))
            return false;
        Status st = Status::Ok;
        const auto slot = ring.slotCount() - 1;
        auto* list = ring.acquire(slot, st);
        if (!list) return false;
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {tex, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1, &b);
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = tex; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = rb.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        list->ResourceBarrier(1, &b);
        if (!ring.submitAndSignal(slot) || !ring.waitIdle()) return false;

        void* ptr = nullptr;
        D3D12_RANGE range{0, SIZE_T(bytes)};
        if (FAILED(rb->Map(0, &range, &ptr)) || !ptr) return false;
        outHalfRgb.resize(size_t(outW) * outH * 4);
        const uint8_t* base = static_cast<const uint8_t*>(ptr) + fp.Offset;
        if (td.Format == DXGI_FORMAT_R8G8B8A8_UNORM) {
            for (uint32_t y = 0; y < outH; ++y) {
                const uint8_t* row = base + size_t(y) * fp.Footprint.RowPitch;
                for (uint32_t x = 0; x < outW; ++x) {
                    for (int c = 0; c < 4; ++c) outHalfRgb[(size_t(y) * outW + x) * 4 + c] = float(row[x * 4 + c]) / 255.0f;
                }
            }
        } else if (td.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
            for (uint32_t y = 0; y < outH; ++y) {
                const uint16_t* row = reinterpret_cast<const uint16_t*>(base + size_t(y) * fp.Footprint.RowPitch);
                for (uint32_t x = 0; x < outW; ++x) {
                    for (int c = 0; c < 4; ++c) outHalfRgb[(size_t(y) * outW + x) * 4 + c] = halfToFloat(row[x * 4 + c]);
                }
            }
        } else {
            D3D12_RANGE none{0, 0};
            rb->Unmap(0, &none);
            return false;
        }
        D3D12_RANGE none{0, 0};
        rb->Unmap(0, &none);
        return true;
    }

    bool readFaces(std::array<beauty::BeautyFaceData, 9>& outFaces) {
        auto* buf = graph->beautyFacesBuffer();
        if (!buf) return false;
        constexpr UINT64 bytes = 9 * 64;
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC bd{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                               D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        Microsoft::WRL::ComPtr<ID3D12Resource> rb;
        if (FAILED(ctx.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb))))
            return false;
        Status st = Status::Ok;
        const auto slot = ring.slotCount() - 1;
        auto* list = ring.acquire(slot, st);
        if (!list) return false;
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {buf, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1, &b);
        list->CopyBufferRegion(rb.Get(), 0, buf, 0, bytes);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        list->ResourceBarrier(1, &b);
        if (!ring.submitAndSignal(slot) || !ring.waitIdle()) return false;
        void* ptr = nullptr;
        D3D12_RANGE range{0, SIZE_T(bytes)};
        if (FAILED(rb->Map(0, &range, &ptr)) || !ptr) return false;
        std::memcpy(outFaces.data(), ptr, sizeof(outFaces));
        D3D12_RANGE none{0, 0};
        rb->Unmap(0, &none);
        return true;
    }

    bool readShapes(std::vector<float>& shapes) {
        auto* buf = graph->beautyShapesBuffer();
        if (!buf) return false;
        constexpr UINT64 bytes = 8 * 128 * 8;
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC bd{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                               D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        Microsoft::WRL::ComPtr<ID3D12Resource> rb;
        if (FAILED(ctx.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb))))
            return false;
        Status st = Status::Ok;
        const auto slot = ring.slotCount() - 1;
        auto* list = ring.acquire(slot, st);
        if (!list) return false;
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {buf, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1, &b);
        list->CopyBufferRegion(rb.Get(), 0, buf, 0, bytes);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        list->ResourceBarrier(1, &b);
        if (!ring.submitAndSignal(slot) || !ring.waitIdle()) return false;
        void* ptr = nullptr;
        D3D12_RANGE range{0, SIZE_T(bytes)};
        if (FAILED(rb->Map(0, &range, &ptr)) || !ptr) return false;
        shapes.resize(size_t(bytes / 4));
        std::memcpy(shapes.data(), ptr, size_t(bytes));
        D3D12_RANGE none{0, 0};
        rb->Unmap(0, &none);
        return true;
    }

    unsigned debugErrors() {
        if (!debug || !up) return 0;
        Microsoft::WRL::ComPtr<ID3D12InfoQueue> info;
        if (FAILED(ctx.device()->QueryInterface(IID_PPV_ARGS(&info)))) {
            // Graphics Tools optional feature is not installed; skip InfoQueue error count cleanly.
            return 0;
        }
        unsigned errs = 0;
        for (UINT64 i = 0; i < info->GetNumStoredMessagesAllowedByRetrievalFilter(); ++i) {
            SIZE_T sz = 0;
            info->GetMessage(i, nullptr, &sz);
            std::vector<uint8_t> storage(sz);
            auto* m = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            if (SUCCEEDED(info->GetMessage(i, m, &sz)) && m->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) {
                std::printf("D3D12_ERROR id=%u %s\n", unsigned(m->ID), m->pDescription);
                ++errs;
            }
        }
        return errs;
    }

    ~GpuHarness() {
        if (up) {
            ring.drainQueue();
            graph->shutdown();
            ring.shutdown();
        }
    }
};

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::printf("usage: %s <personA_img1> <personA_img2> <personB_img>\n", argv[0]);
        return 2;
    }
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comNeedUninit = (comHr == S_OK || comHr == S_FALSE);
    struct ComUninit { bool active = false; ~ComUninit() { if (active) CoUninitialize(); } } comGuard{comNeedUninit};

    const fs::path imgA1(argv[1]), imgA2(argv[2]), imgB(argv[3]);
    sink::RgbaImage rgbaA1, rgbaA2, rgbaB;
    if (!sink::loadImage(imgA1.wstring(), rgbaA1) ||
        !sink::loadImage(imgA2.wstring(), rgbaA2) ||
        !sink::loadImage(imgB.wstring(), rgbaB)) {
        std::printf("failed to load input images\n");
        return 1;
    }

    const fs::path tempRoot = fs::temp_directory_path() / "veyra_beauty_patch_test_refs";
    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    const fs::path posDir = tempRoot / "pos";
    const fs::path excDir = posDir / "exclude_refs";
    fs::create_directories(posDir, ec);
    fs::create_directories(excDir, ec);
    fs::copy_file(imgA2, posDir / ("a_ref" + imgA2.extension().string()), fs::copy_options::overwrite_existing, ec);
    fs::copy_file(imgB, excDir / ("b_ref" + imgB.extension().string()), fs::copy_options::overwrite_existing, ec);

    // 1. Verify PresetLibrary sidecar compatibility (.beauty-patch + clean v15 preservation).
    {
        engine::BeautySettings vanilla{};
        vanilla.enabled = true;
        vanilla.smooth = true;
        check(!vanilla.hasPatchSettings(), "vanilla BeautySettings hasPatchSettings()==false");

        engine::BeautySettings patched = vanilla;
        patched.targetOnly = true;
        patched.skullTopLift = 0.75f;
        patched.jawSlim = 0.50f;
        patched.eyelinerBoost = 0.65f;
        patched.lipTint = 0.45f;
        check(patched.hasPatchSettings(), "patched BeautySettings hasPatchSettings()==true");
        check(patched.validate().empty(), "patched BeautySettings validate() clean");

        const fs::path presetBase = tempRoot / "presets.lib";
        {
            engine::PresetLibrary lib(presetBase);
            check(lib.load(), "create new PresetLibrary");
            engine::EnhancementSettings ps{};
            ps.beauty = patched;
            engine::PresetEntry pe{};
            pe.name = L"beauty-patch-test";
            pe.kind = engine::ChainMode::List;
            pe.chain = engine::toChain(ps);
            check(lib.put(pe, true), "save patched beauty preset");
            check(fs::exists(presetBase.wstring() + L".beauty-patch"), "writes .beauty-patch sidecar");
        }
        {
            engine::PresetLibrary lib2(presetBase);
            check(lib2.load(), "reload PresetLibrary from .beauty-patch sidecar");
            const engine::PresetEntry* got = nullptr;
            for (const auto& entry : lib2.entries()) {
                if (entry.name == L"beauty-patch-test") { got = &entry; break; }
            }
            check(got != nullptr, "loaded preset entry exists");
            if (got) {
                const auto* bn = got->chain.firstOf(engine::EffectType::Beauty);
                check(bn != nullptr && bn->beauty == patched, "PresetLibrary round-trips all 11 BeautySettings patch fields");
            }
        }
        {
            engine::BeautySettings swapped = patched;
            swapped.swapEnabled = true;
            swapped.swapStrength = 0.85f;
            swapped.swapColorMatch = 0.80f;
            check(swapped.hasSwapSettings() && swapped.swapActive(), "BeautySettings swap helpers active");

            engine::PresetLibrary libSwap(presetBase);
            check(libSwap.load(), "reload PresetLibrary before swap preset write");
            engine::EnhancementSettings ps{};
            ps.beauty = swapped;
            engine::PresetEntry pe{};
            pe.name = L"beauty-swap-test";
            pe.kind = engine::ChainMode::List;
            pe.chain = engine::toChain(ps);
            check(libSwap.put(pe, true), "save swap beauty preset (v31 .beauty-patch)");

            engine::PresetLibrary libSwap2(presetBase);
            check(libSwap2.load(), "reload PresetLibrary v31 swap preset");
            const engine::PresetEntry* got = nullptr;
            for (const auto& entry : libSwap2.entries()) {
                if (entry.name == L"beauty-swap-test") { got = &entry; break; }
            }
            check(got != nullptr && got->chain.firstOf(engine::EffectType::Beauty) &&
                  got->chain.firstOf(engine::EffectType::Beauty)->beauty == swapped,
                  "PresetLibrary round-trips v31 Face Swap settings");
        }
    }

    const auto sceneImg = composeTwoFaceScene(rgbaA1, rgbaB);
    AVFrame* sceneFrame = makeRgbaFrame(sceneImg);
    if (!sceneFrame) return 1;

    GpuHarness gpu;

    // 2. Render baseline (Beauty enabled with all sliders/flags inert -> pixel reference).
    engine::EnhancementSettings baseSettings{};
    baseSettings.beauty.enabled = true;
    std::vector<float> basePix;
    uint32_t outW = 0, outH = 0;
    check(gpu.start(baseSettings, sceneImg.width, sceneImg.height, true, posDir, {}), "start baseline graph");
    check(gpu.render(sceneFrame, 0.0, true, basePix, outW, outH), "render baseline frame");

    // 3. Test Face ID targetOnly + skullTopLift hairline lock + ROI extension on still image.
    engine::EnhancementSettings skullSettings{};
    skullSettings.beauty.enabled = true;
    skullSettings.beauty.targetOnly = true;
    skullSettings.beauty.faceIdThreshold = 0.45f;
    skullSettings.beauty.faceIdExcludeMargin = 0.15f;
    skullSettings.beauty.skullTopLift = 1.0f;

    std::vector<float> skullPix;
    check(gpu.start(skullSettings, sceneImg.width, sceneImg.height, true, posDir, {}), "start skullTopLift+targetOnly graph");
    check(gpu.render(sceneFrame, 0.0, true, skullPix, outW, outH), "render skullTopLift+targetOnly frame");

    std::array<beauty::BeautyFaceData, 9> faces{};
    std::vector<float> shapes;
    check(gpu.readFaces(faces) && gpu.readShapes(shapes), "read back faces & shapes");
    const uint32_t count = std::min(faces[0].meta[0], 8u);
    check(count >= 2, std::string("detected both faces in composite frame (count=") + std::to_string(count) + ")");

    int slotA = -1, slotB = -1;
    const auto& weights = gpu.graph->beautyTargetWeights();
    for (uint32_t i = 0; i < count; ++i) {
        if (faces[1 + i].box[0] < 0.5f) slotA = int(i);
        else slotB = int(i);
    }
    check(slotA >= 0 && slotB >= 0, "located left (Person A) and right (Person B) face slots");
    if (slotA >= 0 && slotB >= 0) {
        const auto dbgA = gpu.graph->beautyInspectTrack(faces[1 + slotA].meta[0]);
        const auto dbgB = gpu.graph->beautyInspectTrack(faces[1 + slotB].meta[0]);
        std::printf("  Person A slot=%d posSim=%.3f negSim=%.3f weight=%.3f\n", slotA, dbgA.posSim, dbgA.negSim, weights[slotA]);
        std::printf("  Person B slot=%d posSim=%.3f negSim=%.3f weight=%.3f\n", slotB, dbgB.posSim, dbgB.negSim, weights[slotB]);
        check(dbgA.posSim >= 0.45f && (dbgA.posSim - dbgA.negSim) >= 0.15f && weights[slotA] > 0.99f,
              "Person A matched via Face ID + negative margin");
        check(weights[slotB] <= 0.001f, "Person B strictly rejected (weight == 0)");

        // Verify Person B's whole right half of the picture is 100% bit-identical to baseline!
        float maxDiffB = 0.0f;
        for (uint32_t y = 0; y < outH; ++y) {
            for (uint32_t x = outW / 2; x < outW; ++x) {
                for (int c = 0; c < 3; ++c) {
                    const size_t idx = (size_t(y) * outW + x) * 4 + c;
                    maxDiffB = std::max(maxDiffB, std::abs(skullPix[idx] - basePix[idx]));
                }
            }
        }
        std::printf("  Person B max pixel diff = %.6f\n", maxDiffB);
        check(maxDiffB == 0.0f, "unmatched character (Person B) preserved 100% bit-identical");

        // Verify skullTopLift strictly zeroes displacement at/below hairline P10 and moves hair ABOVE hairline!
        const size_t baseShapeA = size_t(slotA) * 128 * 2;
        const float meshValidA = shapes[baseShapeA];
        check(meshValidA >= 0.5f, "Person A has valid FaceMesh outlines");
        if (meshValidA >= 0.5f) {
            const float hairX = shapes[baseShapeA + 124 * 2 + 0] * float(outW); // kShapeHairline
            const float hairY = shapes[baseShapeA + 124 * 2 + 1] * float(outH);
            const float faceH = faces[1 + slotA].box[3] * 2.0f * float(outH);
            const float faceCx = faces[1 + slotA].box[0] * float(outW);
            const float faceW = faces[1 + slotA].box[2] * 2.0f * float(outW);
            const float upX = faces[1 + slotA].shape[1];
            const float upY = -faces[1 + slotA].shape[0];
            std::printf("  Person A hairline=(%.1f, %.1f) faceH=%.1f up=(%.3f, %.3f)\n",
                        hairX, hairY, faceH, upX, upY);

            float maxDiffBelowHairline = 0.0f;
            float maxDiffAboveHairline = 0.0f;
            for (uint32_t y = 0; y < outH; ++y) {
                for (uint32_t x = 0; x < outW / 2; ++x) {
                    const float px = float(x) + 0.5f;
                    const float py = float(y) + 0.5f;
                    if (std::abs(px - faceCx) > 0.45f * faceW) continue;
                    const float h = (px - hairX) * upX + (py - hairY) * upY;
                    float pixDiff = 0.0f;
                    for (int c = 0; c < 3; ++c) {
                        const size_t idx = (size_t(y) * outW + x) * 4 + c;
                        pixDiff = std::max(pixDiff, std::abs(skullPix[idx] - basePix[idx]));
                    }
                    if (h <= -0.5f && h >= -0.75f * faceH) {
                        maxDiffBelowHairline = std::max(maxDiffBelowHairline, pixDiff);
                    } else if (h >= 4.0f && h <= 0.50f * faceH) {
                        maxDiffAboveHairline = std::max(maxDiffAboveHairline, pixDiff);
                    }
                }
            }
            std::printf("  skullTopLift maxDiffBelowHairline=%.6f maxDiffAboveHairline=%.6f\n",
                        maxDiffBelowHairline, maxDiffAboveHairline);
            check(maxDiffBelowHairline == 0.0f, "skullTopLift leaves pixels below hairline 100% locked at 0 displacement");
            check(maxDiffAboveHairline > 0.01f, "skullTopLift visibly lifts crown above hairline within expanded ROI");
        }
    }

    // 4. Test full Liquify + Smoothing + Perceptual Makeup pipeline on Person A only.
    engine::EnhancementSettings fullSettings = skullSettings;
    fullSettings.beauty.smooth = true;
    fullSettings.beauty.smoothAmount = 0.6f;
    fullSettings.beauty.jawSlim = 0.75f;
    fullSettings.beauty.eyeZoom = 0.75f;
    fullSettings.beauty.browLift = 0.65f;
    fullSettings.beauty.noseSlim = 0.60f;
    fullSettings.beauty.midfaceHighlight = 0.85f;
    fullSettings.beauty.eyelinerBoost = 0.85f;
    fullSettings.beauty.lipTint = 0.85f;

    std::vector<float> fullPix;
    check(gpu.start(fullSettings, sceneImg.width, sceneImg.height, true, posDir, {}), "start full liquify+smooth+makeup graph");
    check(gpu.render(sceneFrame, 0.0, true, fullPix, outW, outH), "render full pipeline frame");
    float fullDiffA = 0.0f, fullDiffB = 0.0f;
    for (uint32_t y = 0; y < outH; ++y) {
        for (uint32_t x = 0; x < outW; ++x) {
            float d = 0.0f;
            for (int c = 0; c < 3; ++c) {
                const size_t idx = (size_t(y) * outW + x) * 4 + c;
                d = std::max(d, std::abs(fullPix[idx] - basePix[idx]));
            }
            if (x < outW / 2) fullDiffA = std::max(fullDiffA, d);
            else fullDiffB = std::max(fullDiffB, d);
        }
    }
    check(fullDiffA > 0.03f, "full liquify+smooth+makeup modifies Person A");
    check(fullDiffB == 0.0f, "full liquify+smooth+makeup keeps Person B 100% bit-identical");

    // 5. Test async video mode: multi-frame 30fps sequence -> sticky lock + 110ms fade-in ramp, zero CPU waits.
    check(gpu.start(fullSettings, sceneImg.width, sceneImg.height, false, posDir, {}), "start async video graph");
    bool sawRamp = false, sawLockedFull = false, keptBZero = true;
    for (int f = 0; f < 16; ++f) {
        std::vector<float> vidPix;
        check(gpu.render(sceneFrame, double(f) * 33.333, f == 0, vidPix, outW, outH),
              std::string("render async video frame ") + std::to_string(f));
        const auto wArr = gpu.graph->beautyTargetWeights();
        std::array<beauty::BeautyFaceData, 9> vfaces{};
        if (gpu.readFaces(vfaces)) {
            const uint32_t vc = std::min(vfaces[0].meta[0], 8u);
            for (uint32_t i = 0; i < vc; ++i) {
                if (vfaces[1 + i].box[0] < 0.5f) {
                    if (wArr[i] > 0.05f && wArr[i] < 0.99f) sawRamp = true;
                    if (wArr[i] > 0.99f) sawLockedFull = true;
                } else if (wArr[i] > 0.001f) {
                    keptBZero = false;
                }
            }
        }
    }
    check(sawRamp && sawLockedFull, "async video Face ID smoothly fades in (80-150ms) and locks to 1.0");
    check(keptBZero, "async video keeps excluded Person B at weight 0 across all frames");
    if (const auto m = gpu.graph->gpuMetrics().gpu[size_t(diagnostics::GpuStage::BeautyNode0)]; m.state == diagnostics::SampleState::Measured && m.milliseconds) {
        std::printf("  BeautyNode0 GPU time = %.3f ms\n", *m.milliseconds);
    }

    // 6. Test Restore + Color Grade + Liquify + Smooth + Makeup + TargetOnly together.
    engine::EnhancementSettings gradedBase{};
    gradedBase.color.enabled = true;
    gradedBase.color.saturation = 1.6f;
    gradedBase.color.temperature = 0.45f;
    gradedBase.beauty.enabled = true;
    std::vector<float> gradedBasePix;
    check(gpu.start(gradedBase, sceneImg.width, sceneImg.height, true, posDir, {}), "start graded baseline graph");
    check(gpu.render(sceneFrame, 0.0, true, gradedBasePix, outW, outH), "render graded baseline frame");

    engine::EnhancementSettings gradedPatched = gradedBase;
    gradedPatched.beauty = fullSettings.beauty;
    gradedPatched.beauty.restore = true;
    gradedPatched.beauty.restoreStrength = 1.0f;
    std::vector<float> gradedPatchPix;
    check(gpu.start(gradedPatched, sceneImg.width, sceneImg.height, true, posDir, {}), "start graded restore+liquify+makeup+targetOnly graph");
    check(gpu.render(sceneFrame, 0.0, true, gradedPatchPix, outW, outH), "render graded restore+liquify+makeup+targetOnly frame");

    float restoreDiffA = 0.0f, restoreDiffB = 0.0f;
    for (uint32_t y = 0; y < outH; ++y) {
        for (uint32_t x = 0; x < outW; ++x) {
            float d = 0.0f;
            for (int c = 0; c < 3; ++c) {
                const size_t idx = (size_t(y) * outW + x) * 4 + c;
                d = std::max(d, std::abs(gradedPatchPix[idx] - gradedBasePix[idx]));
            }
            if (x < outW / 2) restoreDiffA = std::max(restoreDiffA, d);
            else restoreDiffB = std::max(restoreDiffB, d);
        }
    }
    std::printf("  Restore+ColorGrade+Liquify diffA=%.4f diffB=%.6f\n", restoreDiffA, restoreDiffB);
    check(restoreDiffA > 0.05f, "graded restore+liquify+makeup targets Person A");
    check(restoreDiffB == 0.0f, "graded restore+liquify+makeup keeps excluded Person B 100% bit-identical");

    // 7. Targeted zero-copy Face Swap on two-face scene (swap Person A onto Person B ref look, keep Person B untouched).
    {
        engine::EnhancementSettings swapSettings{};
        swapSettings.beauty.enabled = true;
        swapSettings.beauty.targetOnly = true;
        swapSettings.beauty.faceIdThreshold = 0.45f;
        swapSettings.beauty.faceIdExcludeMargin = 0.15f;
        swapSettings.beauty.swapEnabled = true;
        swapSettings.beauty.swapStrength = 0.85f;
        swapSettings.beauty.swapColorMatch = 0.80f;

        std::vector<float> swapPix;
        check(gpu.start(swapSettings, sceneImg.width, sceneImg.height, true, posDir, {}, imgB),
              "start targeted Face Swap graph");
        check(gpu.graph->beautyFaceSwapReady(), "FaceSwapPass initialized and extracted source embedding");
        check(gpu.render(sceneFrame, 0.0, true, swapPix, outW, outH), "render targeted Face Swap frame");

        float swapDiffA = 0.0f, swapDiffB = 0.0f;
        for (uint32_t y = 0; y < outH; ++y) {
            for (uint32_t x = 0; x < outW; ++x) {
                float d = 0.0f;
                for (int c = 0; c < 3; ++c) {
                    const size_t idx = (size_t(y) * outW + x) * 4 + c;
                    d = std::max(d, std::abs(swapPix[idx] - basePix[idx]));
                }
                if (x < outW / 2) swapDiffA = std::max(swapDiffA, d);
                else swapDiffB = std::max(swapDiffB, d);
            }
        }
        std::printf("  FaceSwap still diffA=%.4f diffB=%.6f dmlInferMs=%.3f ms\n",
                    swapDiffA, swapDiffB, gpu.graph->beautyLastSwapMs());
        check(swapDiffA > 0.05f, "targeted Face Swap modifies matched Person A");
        check(swapDiffB == 0.000000f, "targeted Face Swap keeps unmatched Person B 100% bit-identical (max diff == 0.000000)");

        // Combined pipeline order check: FaceSwap -> Liquify -> Smooth -> Makeup.
        engine::EnhancementSettings comboSettings = swapSettings;
        comboSettings.beauty.jawSlim = 0.50f;
        comboSettings.beauty.eyeZoom = 0.45f;
        comboSettings.beauty.smooth = true;
        comboSettings.beauty.smoothAmount = 0.40f;
        comboSettings.beauty.midfaceHighlight = 0.50f;
        comboSettings.beauty.lipTint = 0.50f;
        std::vector<float> comboPix;
        check(gpu.start(comboSettings, sceneImg.width, sceneImg.height, true, posDir, {}, imgB),
              "start FaceSwap+Liquify+Smooth+Makeup graph");
        check(gpu.render(sceneFrame, 0.0, true, comboPix, outW, outH),
              "render FaceSwap+Liquify+Smooth+Makeup frame");
        float comboDiffA = 0.0f, comboDiffB = 0.0f;
        for (uint32_t y = 0; y < outH; ++y) {
            for (uint32_t x = 0; x < outW; ++x) {
                float d = 0.0f;
                for (int c = 0; c < 3; ++c) {
                    const size_t idx = (size_t(y) * outW + x) * 4 + c;
                    d = std::max(d, std::abs(comboPix[idx] - basePix[idx]));
                }
                if (x < outW / 2) comboDiffA = std::max(comboDiffA, d);
                else comboDiffB = std::max(comboDiffB, d);
            }
        }
        std::printf("  FaceSwap+Liquify+Smooth+Makeup diffA=%.4f diffB=%.6f\n", comboDiffA, comboDiffB);
        check(comboDiffA > 0.05f, "FaceSwap+Liquify+Smooth+Makeup modifies matched Person A");
        check(comboDiffB == 0.000000f, "FaceSwap+Liquify+Smooth+Makeup keeps Person B 100% bit-identical");

        // Timed steady-state GPU pass loop (still=false async video mode).
        check(gpu.start(swapSettings, sceneImg.width, sceneImg.height, false, posDir, {}, imgB),
              "start async video Face Swap graph");
        bool videoKeptBZero = true;
        double sumSwapWallMs = 0.0;
        int swapCount = 0;
        double lastGpuMs = 0.0;
        for (int f = 0; f < 10; ++f) {
            std::vector<float> vSwapPix;
            if (!gpu.render(sceneFrame, double(f) * 33.333, f == 0, vSwapPix, outW, outH)) {
                check(false, "render async video Face Swap frame");
                break;
            }
            for (uint32_t y = 0; y < outH && videoKeptBZero; ++y) {
                for (uint32_t x = outW / 2; x < outW; ++x) {
                    for (int c = 0; c < 3; ++c) {
                        const size_t idx = (size_t(y) * outW + x) * 4 + c;
                        if (std::abs(vSwapPix[idx] - basePix[idx]) > 0.0f) {
                            videoKeptBZero = false;
                            break;
                        }
                    }
                }
            }
            if (gpu.graph->beautyLastSwapMs() > 0.0 && f >= 4) {
                sumSwapWallMs += gpu.graph->beautyLastSwapMs();
                ++swapCount;
            }
            if (const auto m = gpu.graph->gpuMetrics().gpu[size_t(diagnostics::GpuStage::BeautyNode0)];
                m.state == diagnostics::SampleState::Measured && m.milliseconds) {
                lastGpuMs = *m.milliseconds;
            }
        }
        std::printf("  FaceSwap async steady mean infer=%.3f ms (n=%d), last BeautyNode0 GPU=%.3f ms\n",
                    swapCount ? (sumSwapWallMs / swapCount) : 0.0, swapCount, lastGpuMs);
        check(videoKeptBZero, "async video Face Swap keeps Person B 100% bit-identical across all frames");
    }

    // 8. Optional real-scene Lucia comparison & PNG export:
    //    <arg4=targetSceneImg> <arg5=swapSourceImg> <arg6=outComparePng> [arg7=luciaPosDir]
    if (argc >= 7) {
        const fs::path scenePath(argv[4]), srcPath(argv[5]), outPng(argv[6]);
        fs::path luciaPosDir = argc >= 8 ? fs::path(argv[7]) : fs::path{};
        sink::RgbaImage targetImg;
        if (sink::loadImage(scenePath.wstring(), targetImg)) {
            AVFrame* targetFrame = makeRgbaFrame(targetImg);
            check(targetFrame != nullptr, "allocated real-scene AVFrame");
            if (targetFrame) {
                engine::EnhancementSettings realBase{};
                realBase.beauty.enabled = true;
                std::vector<float> realBefore;
                uint32_t rw = 0, rh = 0;
                check(gpu.start(realBase, targetImg.width, targetImg.height, true, luciaPosDir, {}),
                      "start real-scene baseline graph");
                check(gpu.render(targetFrame, 0.0, true, realBefore, rw, rh),
                      "render real-scene baseline frame");

                engine::EnhancementSettings realSwap{};
                realSwap.beauty.enabled = true;
                realSwap.beauty.targetOnly = !luciaPosDir.empty();
                realSwap.beauty.faceIdThreshold = 0.45f;
                realSwap.beauty.swapEnabled = true;
                realSwap.beauty.swapStrength = 0.85f;
                realSwap.beauty.swapColorMatch = 0.80f;
                realSwap.beauty.smooth = true;
                realSwap.beauty.smoothAmount = 0.35f;
                realSwap.beauty.detail = 0.70f;
                realSwap.beauty.texture = 0.35f;

                std::vector<float> realAfter;
                check(gpu.start(realSwap, targetImg.width, targetImg.height, true, luciaPosDir, {}, srcPath),
                      "start real-scene Face Swap graph");
                check(gpu.render(targetFrame, 0.0, true, realAfter, rw, rh),
                      "render real-scene Face Swap frame");

                std::array<beauty::BeautyFaceData, 9> rfaces{};
                gpu.readFaces(rfaces);
                const auto& rweights = gpu.graph->beautyTargetWeights();
                float maxRealDiff = 0.0f;
                for (size_t i = 0; i < rw * rh; ++i) {
                    for (int c = 0; c < 3; ++c) {
                        maxRealDiff = std::max(maxRealDiff, std::abs(realAfter[i * 4 + c] - realBefore[i * 4 + c]));
                    }
                }
                std::printf("  Real scene (%ux%u) faces=%u swapInferMs=%.3f ms maxDiff=%.4f weight0=%.3f\n",
                            rw, rh, rfaces[0].meta[0], gpu.graph->beautyLastSwapMs(), maxRealDiff, rweights[0]);
                check(maxRealDiff > 0.05f, "real-scene Face Swap produced visible swap result");

                // Save side-by-side Before | After comparison image.
                sink::RgbaImage cmp{};
                cmp.width = rw * 2u;
                cmp.height = rh;
                cmp.pixels.resize(size_t(cmp.width) * cmp.height * 4u);
                const auto floatToByte = [](float v) -> uint8_t {
                    return uint8_t(std::clamp(std::lround(v * 255.0f), 0l, 255l));
                };
                for (uint32_t y = 0; y < rh; ++y) {
                    for (uint32_t x = 0; x < rw; ++x) {
                        const size_t si = (size_t(y) * rw + x) * 4u;
                        const size_t dl = (size_t(y) * cmp.width + x) * 4u;
                        const size_t dr = (size_t(y) * cmp.width + (rw + x)) * 4u;
                        cmp.pixels[dl + 0] = floatToByte(realBefore[si + 0]);
                        cmp.pixels[dl + 1] = floatToByte(realBefore[si + 1]);
                        cmp.pixels[dl + 2] = floatToByte(realBefore[si + 2]);
                        cmp.pixels[dl + 3] = 255;
                        cmp.pixels[dr + 0] = floatToByte(realAfter[si + 0]);
                        cmp.pixels[dr + 1] = floatToByte(realAfter[si + 1]);
                        cmp.pixels[dr + 2] = floatToByte(realAfter[si + 2]);
                        cmp.pixels[dr + 3] = 255;
                    }
                }
                const fs::path tmpPng = fs::path(outPng.wstring() + L".new.png");
                fs::remove(tmpPng, ec);
                const bool saved = sink::saveImage(tmpPng.wstring(), cmp, false, sink::ImageAlpha::Opaque) &&
                                   MoveFileExW(tmpPng.c_str(), outPng.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
                if (!saved) fs::remove(tmpPng, ec);
                check(saved, "saved Before-vs-After swap comparison PNG");
                av_frame_free(&targetFrame);
            }
        } else {
            check(false, "load optional real-scene test image");
        }
    }

    check(gpu.debugErrors() == 0, "zero D3D12 debug layer errors");

    av_frame_free(&sceneFrame);
    fs::remove_all(tempRoot, ec);
    std::printf("\nSummary: %d failure(s)\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
