// SPDX-License-Identifier: GPL-3.0-or-later
// Included by RepairFgTests.cpp. Synthetic analytic truth verification for
// BorderGuard ("screen edge patching") across pan, exiting bar, radial zoom, static HUD
// + letterbox, and scene cut scenarios.
#include "../../src/pipeline/BorderGuard.h"

namespace {
double borderLattice2D(double x, double y) {
    const double cx = std::floor(x / 8.0), cy = std::floor(y / 8.0);
    const unsigned ix = unsigned(int(cx) + 4096), iy = unsigned(int(cy) + 4096);
    const double tx = (x - cx * 8.0) / 8.0, ty = (y - cy * 8.0) / 8.0;
    const double a = latticeValue(ix, iy) * (1.0 - tx) + latticeValue(ix + 1, iy) * tx;
    const double b = latticeValue(ix, iy + 1) * (1.0 - tx) + latticeValue(ix + 1, iy + 1) * tx;
    return a * (1.0 - ty) + b * ty;
}

struct BorderScenarioResult {
    double offBandErr = 0.0;
    double onBandErr = 0.0;
    double dropPct = 0.0;
    uint64_t outsideDiffPx = 0;
    uint64_t staticDiffPx = 0;
    uint64_t cutDiffPx = 0;
    double gpuMsP95 = 0.0;
    bool ok = false;
};

static int borderGuardCases(int argc, wchar_t** argv) {
    using namespace veyra;
    using diagnostics::GpuStage;
    const std::wstring mode = argc > 1 ? argv[1] : L"border";
    const auto has = [&](std::wstring_view tok) { return mode.find(tok) != std::wstring::npos; };
    const unsigned mult = has(L"-4x") ? 4u : 2u;
    const std::filesystem::path runtimeDir = argc > 2 ? std::filesystem::path(argv[2])
        : (std::filesystem::path(VEYRA_PROJECT_ROOT) / "runtime_local/nvidia");
    const std::wstring provider = argc > 3 ? std::wstring(argv[3]) : L"vfg";

    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    gfx::D3D12DeviceContext ctx;
    gfx::CommandSlotRing ring;
    Status st;
    gfx::DeviceContextDesc dd;
    dd.commandSlotCount = 6;
    dd.enableDebugLayer = has(L"-debug");
    if (!ctx.initialize(dd, st) ||
        !ring.initialize(ctx.device(), ctx.directQueue(), ctx.fence(), ctx.fenceEvent(), 6, st)) {
        std::cout << "BORDER init device/ring failed\n";
        return 2;
    }

    constexpr unsigned W = 1280, H = 720;
    const unsigned Wb = pipeline::BorderGuard::computeBandWidth(W);
    const unsigned Hb = pipeline::BorderGuard::computeBandHeight(H);

    auto makeDesc = [&](bool borderGuardOn) {
        pipeline::EnhanceGraphDesc gd;
        gd.sourceWidth = gd.workWidth = W;
        gd.sourceHeight = gd.workHeight = H;
        gd.rgbInput = true;
        gd.enableNr = false; gd.enableSr = false; gd.enableFg = true;
        gd.fgMultiplier = mult;
        gd.fgBorderGuard = borderGuardOn;
        gd.vfgQuality = 2; // High
        gd.runtimeAbsPath = runtimeDir.wstring();
        if (provider == L"vfg") {
            gd.frameGenerationBackend = engine::FrameGenerationBackend::Vfg;
            gd.vfgPerfOptimized = false; // DirectML VFG handles border repair natively in final merge
            if (borderGuardOn) { gd.flowWidth = W / 2; gd.flowHeight = H / 2; gd.borderGuardOwnHalfFlow = true; }
        } else if (provider == L"fsr") {
            gd.frameGenerationBackend = engine::FrameGenerationBackend::Fsr;
        } else if (provider == L"anr") {
            gd.frameGenerationBackend = engine::FrameGenerationBackend::Anr;
        } else {
            gd.frameGenerationBackend = engine::FrameGenerationBackend::Dlss;
        }
        return gd;
    };

    using FrameGenFn = std::function<void(AVFrame* f, double frameTime)>;
    auto runPair = [&](const char* name, unsigned totalFrames, unsigned evalStart,
                       bool checkStatic, bool checkCut, const FrameGenFn& gen) -> BorderScenarioResult {
        BorderScenarioResult res{};
        std::vector<sink::RgbaImage> offImgs, onImgs;
        std::vector<double> evalTimes;
        std::vector<double> gpuSamples;

        for (int pass = 0; pass < 2; ++pass) {
            const bool on = pass == 1;
            pipeline::EnhanceGraph graph(ctx, ring);
            auto gd = makeDesc(on);
            if (!graph.initialize(gd) || !graph.createViews()) {
                std::cout << "BORDER scenario=" << name << " pass=" << pass << " graph init failed\n";
                return res;
            }
            graph.recordGpuTimings();
            AVFrame* f = av_frame_alloc();
            f->format = AV_PIX_FMT_RGBA; f->width = W; f->height = H; f->color_range = AVCOL_RANGE_JPEG;
            if (av_frame_get_buffer(f, 32) < 0) { av_frame_free(&f); return res; }
            for (unsigned i = 0; i < totalFrames; ++i) {
                gen(f, double(i));
                pipeline::EnhanceGraph::FrameOutputs out;
                if (!graph.process(f, i * (1000.0 / 30.0), i == 0, out) ||
                    !ring.waitIdle() || !graph.resolveGeneration(out)) {
                    av_frame_free(&f); graph.shutdown(); return res;
                }
                if (on && i >= evalStart) {
                    for (const auto& t : graph.takeGpuTimings()) {
                        for (unsigned s = 0; s < mult - 1; ++s) {
                            const auto& m = t.gpu[size_t(GpuStage::BorderGuard1) + s].milliseconds;
                            if (m) gpuSamples.push_back(*m);
                        }
                    }
                }
                if (i >= evalStart) {
                    for (uint32_t j = 0; j < out.batch.count; ++j) {
                        const auto& item = out.batch.frames[j];
                        if (item.kind != pipeline::FrameKind::Generated) continue;
                        sink::RgbaImage img;
                        if (!readImage(ctx, ring, graph.generatedFrameResource(item.lease->slot), img)) {
                            av_frame_free(&f); graph.shutdown(); return res;
                        }
                        if (on) onImgs.push_back(std::move(img));
                        else {
                            offImgs.push_back(std::move(img));
                            evalTimes.push_back(double(i) - 1.0 + double(item.subframe) / double(mult));
                        }
                    }
                }
            }
            av_frame_free(&f);
            graph.shutdown();
        }

        if (checkCut && offImgs.empty() && onImgs.empty()) {
            res.ok = true;
            std::cout << "BORDER_CASE name=" << name << " cutSuppressedByGraph=true outsideDiff=0 staticDiff=0 cutDiff=0\n";
            return res;
        }
        if (offImgs.empty() || offImgs.size() != onImgs.size()) return res;
        AVFrame* truth = av_frame_alloc();
        truth->format = AV_PIX_FMT_RGBA; truth->width = W; truth->height = H; truth->color_range = AVCOL_RANGE_JPEG;
        av_frame_get_buffer(truth, 32);

        double offSum = 0.0, onSum = 0.0, offOuterSum = 0.0, onOuterSum = 0.0;
        uint64_t bandPx = 0, outerPx = 0, changedPx = 0;
        for (size_t k = 0; k < offImgs.size(); ++k) {
            gen(truth, evalTimes[k]);
            const auto& a = offImgs[k];
            const auto& b = onImgs[k];
            for (unsigned y = 0; y < H; ++y) {
                const uint8_t* tRow = truth->data[0] + size_t(y) * truth->linesize[0];
                for (unsigned x = 0; x < W; ++x) {
                    const size_t idx = (size_t(y) * W + x) * 4;
                    const bool inBand = (x < Wb || x >= W - Wb || y < Hb || y >= H - Hb);
                    if (!inBand) {
                        if (a.pixels[idx] != b.pixels[idx] || a.pixels[idx + 1] != b.pixels[idx + 1] ||
                            a.pixels[idx + 2] != b.pixels[idx + 2]) {
                            ++res.outsideDiffPx;
                        }
                        continue;
                    }
                    if (a.pixels[idx] != b.pixels[idx] || a.pixels[idx + 1] != b.pixels[idx + 1] ||
                        a.pixels[idx + 2] != b.pixels[idx + 2]) {
                        ++changedPx;
                    }
                    if (checkStatic) {
                        const bool letterbox = (y < 48 || y >= H - 48);
                        const bool leftHud = (x >= 16 && x < 80 && y >= 180 && y < 320);
                        if (letterbox || leftHud) {
                            if (a.pixels[idx] != b.pixels[idx] || a.pixels[idx + 1] != b.pixels[idx + 1] ||
                                a.pixels[idx + 2] != b.pixels[idx + 2]) {
                                ++res.staticDiffPx;
                            }
                        }
                    }
                    if (checkCut) {
                        if (a.pixels[idx] != b.pixels[idx] || a.pixels[idx + 1] != b.pixels[idx + 1] ||
                            a.pixels[idx + 2] != b.pixels[idx + 2]) {
                            ++res.cutDiffPx;
                        }
                    }
                    const double errOff = (std::abs(int(a.pixels[idx]) - int(tRow[x * 4])) +
                                           std::abs(int(a.pixels[idx + 1]) - int(tRow[x * 4 + 1])) +
                                           std::abs(int(a.pixels[idx + 2]) - int(tRow[x * 4 + 2]))) / 3.0;
                    const double errOn = (std::abs(int(b.pixels[idx]) - int(tRow[x * 4])) +
                                          std::abs(int(b.pixels[idx + 1]) - int(tRow[x * 4 + 1])) +
                                          std::abs(int(b.pixels[idx + 2]) - int(tRow[x * 4 + 2]))) / 3.0;
                    offSum += errOff;
                    onSum += errOn;
                    ++bandPx;
                    if (x < 32 || x >= W - 32) { offOuterSum += errOff; onOuterSum += errOn; ++outerPx; }
                }
            }
        }
        av_frame_free(&truth);

        res.offBandErr = bandPx ? offSum / double(bandPx) : 0.0;
        res.onBandErr = bandPx ? onSum / double(bandPx) : 0.0;
        res.dropPct = res.offBandErr > 1e-6 ? 100.0 * (res.offBandErr - res.onBandErr) / res.offBandErr : 0.0;
        if (!gpuSamples.empty()) {
            std::sort(gpuSamples.begin(), gpuSamples.end());
            res.gpuMsP95 = gpuSamples[size_t(0.95 * double(gpuSamples.size() - 1))];
        }
        res.ok = true;
        // FNV-1a over every evaluated generated frame: lets two runs of the same
        // scenario (e.g. G6 placement A/B) prove bit-identical output.
        auto imagesHash = [](const std::vector<sink::RgbaImage>& images) {
            uint64_t h = 1469598103934665603ull;
            for (const auto& img : images)
                for (const uint8_t b : img.pixels) { h ^= b; h *= 1099511628211ull; }
            return h;
        };
        std::cout << "BORDER_CASE name=" << name
                  << " offHash=" << std::hex << imagesHash(offImgs) << " onHash=" << imagesHash(onImgs) << std::dec
                  << " offErr=" << res.offBandErr << " onErr=" << res.onBandErr
                  << " outerOff=" << (outerPx ? offOuterSum / outerPx : 0.0)
                  << " outerOn=" << (outerPx ? onOuterSum / outerPx : 0.0)
                  << " changedPx=" << changedPx
                  << " dropPct=" << res.dropPct << " outsideDiff=" << res.outsideDiffPx
                  << " staticDiff=" << res.staticDiffPx << " cutDiff=" << res.cutDiffPx
                  << " gpuMsP95=" << res.gpuMsP95 << std::endl;
        return res;
    };

    int failures = 0;
    const bool isVfg = (provider == L"vfg");

    // 1. Horizontal pan right (+64 px/frame) & left (-64 px/frame)
    for (double speed : {64.0, -64.0}) {
        const char* tag = speed > 0 ? "pan-right-64" : "pan-left-64";
        auto r = runPair(tag, 7, 4, false, false, [speed](AVFrame* f, double ft) {
            for (unsigned y = 0; y < H; ++y) {
                uint8_t* row = f->data[0] + size_t(y) * f->linesize[0];
                for (unsigned x = 0; x < W; ++x) {
                    const uint8_t v = uint8_t(std::clamp(std::lround(borderLattice2D(double(x) - ft * speed, double(y))), 0l, 255l));
                    row[x * 4 + 0] = v;
                    row[x * 4 + 1] = uint8_t(std::clamp(int(v) * 7 / 8 + 16, 0, 255));
                    row[x * 4 + 2] = uint8_t(255 - v / 2);
                    row[x * 4 + 3] = 255;
                }
            }
        });
        if (!r.ok || r.outsideDiffPx != 0 || (isVfg ? r.dropPct < 40.0 : r.onBandErr > r.offBandErr + 1.0)) {
            std::cout << "FAIL " << tag << std::endl; ++failures;
        }
    }

    // 2. Fast near vertical bar exiting left (-120 px/frame) over slow background (-12 px/frame)
    {
        auto r = runPair("exit-bar-120", 7, 4, false, false, [](AVFrame* f, double ft) {
            const double barLeft = 560.0 - ft * 120.0;
            const double barRight = barLeft + 44.0;
            for (unsigned y = 0; y < H; ++y) {
                uint8_t* row = f->data[0] + size_t(y) * f->linesize[0];
                for (unsigned x = 0; x < W; ++x) {
                    const bool inBar = double(x) >= barLeft && double(x) < barRight;
                    const uint8_t v = inBar ? uint8_t(235)
                        : uint8_t(std::clamp(std::lround(borderLattice2D(double(x) + ft * 12.0, double(y))), 0l, 255l));
                    row[x * 4 + 0] = v;
                    row[x * 4 + 1] = inBar ? uint8_t(60) : v;
                    row[x * 4 + 2] = inBar ? uint8_t(40) : v;
                    row[x * 4 + 3] = 255;
                }
            }
        });
        if (!r.ok || r.outsideDiffPx != 0 || r.onBandErr > r.offBandErr + 0.5) {
            std::cout << "FAIL exit-bar-120" << std::endl; ++failures;
        }
    }

    // 3. Radial zoom outward (all 4 borders have content exiting)
    {
        auto r = runPair("radial-zoom", 7, 4, false, false, [](AVFrame* f, double ft) {
            const double scale = std::pow(1.12, ft);
            for (unsigned y = 0; y < H; ++y) {
                uint8_t* row = f->data[0] + size_t(y) * f->linesize[0];
                for (unsigned x = 0; x < W; ++x) {
                    const double wx = (double(x) - W * 0.5) / scale + W * 0.5;
                    const double wy = (double(y) - H * 0.5) / scale + H * 0.5;
                    const uint8_t v = uint8_t(std::clamp(std::lround(borderLattice2D(wx, wy)), 0l, 255l));
                    row[x * 4 + 0] = v; row[x * 4 + 1] = v; row[x * 4 + 2] = v; row[x * 4 + 3] = 255;
                }
            }
        });
        if (!r.ok || r.outsideDiffPx != 0 || r.onBandErr > r.offBandErr + 0.5) {
            std::cout << "FAIL radial-zoom" << std::endl; ++failures;
        }
    }

    // 4. Static HUD + Top/Bottom letterbox over moving background
    {
        auto r = runPair("static-hud-letterbox", 7, 4, true, false, [](AVFrame* f, double ft) {
            for (unsigned y = 0; y < H; ++y) {
                uint8_t* row = f->data[0] + size_t(y) * f->linesize[0];
                const bool letterbox = (y < 48 || y >= H - 48);
                for (unsigned x = 0; x < W; ++x) {
                    const bool leftHud = (x >= 16 && x < 80 && y >= 180 && y < 320);
                    if (letterbox) {
                        row[x * 4 + 0] = 0; row[x * 4 + 1] = 0; row[x * 4 + 2] = 0; row[x * 4 + 3] = 255;
                    } else if (leftHud) {
                        row[x * 4 + 0] = 220; row[x * 4 + 1] = 210; row[x * 4 + 2] = 40; row[x * 4 + 3] = 255;
                    } else {
                        const uint8_t v = uint8_t(std::clamp(std::lround(borderLattice2D(double(x) - ft * 48.0, double(y))), 0l, 255l));
                        row[x * 4 + 0] = v; row[x * 4 + 1] = v; row[x * 4 + 2] = v; row[x * 4 + 3] = 255;
                    }
                }
            }
        });
        if (!r.ok || r.outsideDiffPx != 0 || r.staticDiffPx != 0) {
            std::cout << "FAIL static-hud-letterbox" << std::endl; ++failures;
        }
    }

    // 5. Scene cut on frame 5 (predication / disable-flag must leave cut pair untouched)
    if (isVfg) {
        auto r = runPair("scene-cut", 6, 5, false, true, [](AVFrame* f, double ft) {
            const bool afterCut = ft >= 4.5;
            for (unsigned y = 0; y < H; ++y) {
                uint8_t* row = f->data[0] + size_t(y) * f->linesize[0];
                for (unsigned x = 0; x < W; ++x) {
                    if (afterCut) {
                        row[x * 4 + 0] = 20; row[x * 4 + 1] = 190; row[x * 4 + 2] = 230; row[x * 4 + 3] = 255;
                    } else {
                        const uint8_t v = uint8_t(std::clamp(std::lround(borderLattice2D(double(x) - ft * 64.0, double(y))), 0l, 255l));
                        row[x * 4 + 0] = v; row[x * 4 + 1] = uint8_t(v / 3); row[x * 4 + 2] = 30; row[x * 4 + 3] = 255;
                    }
                }
            }
        });
        if (!r.ok || r.outsideDiffPx != 0 || r.cutDiffPx != 0) {
            std::cout << "FAIL scene-cut" << std::endl; ++failures;
        }
    }

    std::cout << (failures ? "BORDER_GUARD FAILURES=" : "BORDER_GUARD PASS failures=") << failures << std::endl;
    return failures ? 1 : 0;
}
} // namespace
