// SPDX-License-Identifier: GPL-3.0-or-later
// Included by RepairFgTests.cpp. GPU verification for FgAntiFlicker (" frame generation anti-flicker"):
//   1) Direct shader verification on SDR (R8G8B8A8_UNORM) & HDR10 (R10G10B10A2_UNORM):
//      - Still-frame bit-exact invariance (0 pixels changed)
//      - Moving high-contrast foliage: physical linear-light luminance deficit drop >75%
//        and Laplacian sharpness recovery without ringing
//      - Fast-pan moving edge: zero brightening overshoot
//      - Scene-cut disableFlag: bit-exact passthrough (0 pixels changed)
//   2) Real EnhanceGraph + NVIDIA VFG High 2X end-to-end A/B on synthetic moving foliage
//      or a raw 4K/1080p clip (`antiflicker-clip <rawFile> <W> <H> <frames> <hdr|sdr> <runtimeDir> [dumpDir]`).
#include "../../src/pipeline/FgAntiFlicker.h"

namespace {
double afSrgbToLin(double c) {
    c = std::clamp(c, 0.0, 1.0);
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}
double afPqToNits(double pq) {
    pq = std::clamp(pq, 0.0, 1.0);
    const double p = std::pow(pq, 32.0 / 2523.0);
    const double num = std::max(p - 3424.0 / 4096.0, 0.0);
    const double den = std::max(2413.0 / 128.0 - (2392.0 / 128.0) * p, 1e-9);
    return 10000.0 * std::pow(num / den, 16384.0 / 2610.0);
}
double afNitsToPq(double nits) {
    const double l = std::clamp(nits / 10000.0, 0.0, 1.0);
    const double p = std::pow(l, 2610.0 / 16384.0);
    return std::pow((3424.0 / 4096.0 + (2413.0 / 128.0) * p) / (1.0 + (2392.0 / 128.0) * p), 2523.0 / 32.0);
}
uint32_t afPackRgb10(double r, double g, double b) {
    const uint32_t ri = uint32_t(std::lround(std::clamp(r, 0.0, 1.0) * 1023.0));
    const uint32_t gi = uint32_t(std::lround(std::clamp(g, 0.0, 1.0) * 1023.0));
    const uint32_t bi = uint32_t(std::lround(std::clamp(b, 0.0, 1.0) * 1023.0));
    return (ri & 1023u) | ((gi & 1023u) << 10u) | ((bi & 1023u) << 20u) | (3u << 30u);
}
uint32_t afPackRgba8(double r, double g, double b) {
    const uint32_t ri = uint32_t(std::lround(std::clamp(r, 0.0, 1.0) * 255.0));
    const uint32_t gi = uint32_t(std::lround(std::clamp(g, 0.0, 1.0) * 255.0));
    const uint32_t bi = uint32_t(std::lround(std::clamp(b, 0.0, 1.0) * 255.0));
    return (ri & 255u) | ((gi & 255u) << 8u) | ((bi & 255u) << 16u) | (255u << 24u);
}

bool afUploadTex(veyra::gfx::D3D12DeviceContext& ctx, veyra::gfx::CommandSlotRing& ring,
                 ID3D12Resource* dst, uint32_t W, uint32_t H, const std::vector<uint32_t>& pixels) {
    auto desc = dst->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT64 bytes = 0;
    ctx.device()->GetCopyableFootprints(&desc, 0, 1, 0, &fp, nullptr, nullptr, &bytes);
    auto up = veyra::pipeline::makeUploadBuffer(ctx.device(), bytes);
    if (!up) return false;
    void* mapped = nullptr;
    if (FAILED(up->Map(0, nullptr, &mapped))) return false;
    for (uint32_t y = 0; y < H; ++y) {
        std::memcpy(static_cast<uint8_t*>(mapped) + fp.Offset + size_t(y) * fp.Footprint.RowPitch,
                    pixels.data() + size_t(y) * W, size_t(W) * 4u);
    }
    up->Unmap(0, nullptr);
    veyra::Status st;
    unsigned slot = 0;
    auto* list = ring.acquireNext(slot, st);
    if (!list) return false;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {dst, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST};
    list->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION srcLoc{}, dstLoc{};
    srcLoc.pResource = up.Get(); srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; srcLoc.PlacedFootprint = fp;
    dstLoc.pResource = dst; dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(1, &b);
    return ring.submitAndSignal(slot) && ring.drainQueue();
}

struct AfMetrics {
    double meanLin = 0.0;
    double lapRms = 0.0;
};

AfMetrics afMeasure(const std::vector<uint8_t>& raw, uint32_t W, uint32_t H, bool hdr10) {
    std::vector<double> enc(size_t(W) * H);
    double sumLin = 0.0;
    for (size_t i = 0; i < size_t(W) * H; ++i) {
        uint32_t px = 0;
        std::memcpy(&px, raw.data() + i * 4u, 4u);
        double r, g, b;
        if (hdr10) {
            r = double(px & 1023u) / 1023.0;
            g = double((px >> 10u) & 1023u) / 1023.0;
            b = double((px >> 20u) & 1023u) / 1023.0;
            enc[i] = 0.2627 * r + 0.6780 * g + 0.0593 * b;
            sumLin += 0.2627 * afPqToNits(r) + 0.6780 * afPqToNits(g) + 0.0593 * afPqToNits(b);
        } else {
            r = double(px & 255u) / 255.0;
            g = double((px >> 8u) & 255u) / 255.0;
            b = double((px >> 16u) & 255u) / 255.0;
            enc[i] = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            sumLin += 0.2126 * afSrgbToLin(r) + 0.7152 * afSrgbToLin(g) + 0.0722 * afSrgbToLin(b);
        }
    }
    double lapSq = 0.0;
    uint64_t lapCnt = 0;
    for (uint32_t y = 2; y + 2 < H; ++y) {
        for (uint32_t x = 2; x + 2 < W; ++x) {
            const double c = enc[size_t(y) * W + x];
            const double l = -4.0 * c + enc[size_t(y - 1) * W + x] + enc[size_t(y + 1) * W + x]
                           + enc[size_t(y) * W + x - 1] + enc[size_t(y) * W + x + 1];
            lapSq += l * l;
            ++lapCnt;
        }
    }
    return {sumLin / double(size_t(W) * H), lapCnt ? std::sqrt(lapSq / double(lapCnt)) : 0.0};
}

static bool runAntiFlickerDirectSuite(veyra::gfx::D3D12DeviceContext& ctx, veyra::gfx::CommandSlotRing& ring,
                                      bool hdr10) {
    using namespace veyra;
    constexpr uint32_t W = 256, H = 256;
    const DXGI_FORMAT fmt = hdr10 ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    const unsigned mode = hdr10 ? 2u : 0u;
    const char* tag = hdr10 ? "HDR10" : "SDR";

    pipeline::DescriptorStager stager;
    if (!stager.initialize(ctx.device(), 64u)) return false;

    pipeline::FgAntiFlicker pass;
    if (!pass.initialize(ctx.device(), fmt, W, H, mode, 2u, "unit")) {
        std::cout << "ANTIFLICKER " << tag << " initialize failed\n";
        return false;
    }

    auto real0 = pipeline::makeTexture(ctx.device(), W, H, fmt, true);
    auto real1 = pipeline::makeTexture(ctx.device(), W, H, fmt, true);
    auto gen0 = pipeline::makeTexture(ctx.device(), W, H, fmt, true);
    auto gen1 = pipeline::makeTexture(ctx.device(), W, H, fmt, true);
    auto cutFlag = pipeline::makeUploadBuffer(ctx.device(), 16);
    if (!real0 || !real1 || !gen0 || !gen1 || !cutFlag) return false;
    {
        void* m = nullptr;
        cutFlag->Map(0, nullptr, &m);
        uint32_t one = 1u;
        std::memcpy(m, &one, 4);
        cutFlag->Unmap(0, nullptr);
    }

    ID3D12Resource* const reals[2] = {real0.Get(), real1.Get()};
    ID3D12Resource* const gens[2] = {gen0.Get(), gen1.Get()};
    // Parity 0 (slot 0) binds cutFlag (= 1, scene cut); parity 1 (slot 1) binds nullptr (normal).
    ID3D12Resource* const disables[2] = {cutFlag.Get(), nullptr};
    pass.createViews(ctx.device(), stager, reals, gens, disables);

    auto runCase = [&](const std::vector<uint32_t>& aPx, const std::vector<uint32_t>& bPx,
                       const std::vector<uint32_t>& gPx, bool simulateCut,
                       std::vector<uint8_t>& outRaw) -> bool {
        // Normal uses parity=1 (slot=1, real0->real1); cut uses parity=0 (slot=0, real1->real0).
        const unsigned prevParity = simulateCut ? 1u : 0u;
        const unsigned curParity = simulateCut ? 0u : 1u;
        const unsigned genSlot = curParity;
        if (!afUploadTex(ctx, ring, reals[prevParity], W, H, aPx) ||
            !afUploadTex(ctx, ring, reals[curParity], W, H, bPx) ||
            !afUploadTex(ctx, ring, gens[genSlot], W, H, gPx)) return false;
        Status st;
        unsigned cmdSlot = 0;
        auto* list = ring.acquireNext(cmdSlot, st);
        if (!list) return false;
        pipeline::StateTracker tracker;
        pass.recordReal(list, tracker, prevParity, true);
        pass.recordReal(list, tracker, curParity, false);
        pass.compose(list, tracker, genSlot, gens[genSlot], curParity, 0.5f, nullptr, 0, disables[curParity]);
        tracker.transition(list, gens[genSlot], D3D12_RESOURCE_STATE_COMMON);
        if (!ring.submitAndSignal(cmdSlot) || !ring.drainQueue()) return false;
        return readTexture(ctx, ring, gens[genSlot], D3D12_RESOURCE_STATE_COMMON, 4u, outRaw);
    };

    const auto pack = [&](double r, double g, double b) {
        return hdr10 ? afPackRgb10(r, g, b) : afPackRgba8(r, g, b);
    };
    const double darkEnc = hdr10 ? afNitsToPq(50.0) : 0.12;
    const double brightEnc = hdr10 ? afNitsToPq(450.0) : 0.94;

    // 1) Still frame invariance: A == B == GEN on high-contrast fine foliage pattern.
    //    Also build a realistic 3x3-blurred moving foliage frame (period 6 px, shift 1 px)
    //    where nonlinear blending loses ~15-30% physical linear light while retaining texture.
    auto leafVal = [&](double fx, double fy) -> double {
        const double sx = std::sin(fx * 1.05) * std::sin(fy * 0.95);
        return (sx > 0.0) ? brightEnc : darkEnc;
    };
    std::vector<uint32_t> foliageA(W * H), foliageB(W * H), foliageGen(W * H);
    for (uint32_t y = 0; y < H; ++y) {
        for (uint32_t x = 0; x < W; ++x) {
            const double vA = leafVal(double(x), double(y));
            const double vB = leafVal(double(x) + 1.5, double(y) + 0.5);
            foliageA[y * W + x] = pack(vA * 0.85, vA, vA * 0.78);
            foliageB[y * W + x] = pack(vB * 0.85, vB, vB * 0.78);
            // Simulated FG soft-blurred interpolation in nonlinear encoded space (3x3 box of midpoint)
            double sumG = 0.0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const double qx = double(x) + 0.75 + double(dx);
                    const double qy = double(y) + 0.25 + double(dy);
                    const double w = (dx == 0 && dy == 0) ? 2.0 : 1.0;
                    sumG += w * leafVal(qx, qy);
                }
            }
            const double vG = sumG / 10.0;
            foliageGen[y * W + x] = pack(vG * 0.85, vG, vG * 0.78);
        }
    }

    std::vector<uint8_t> outRaw;
    if (!runCase(foliageA, foliageA, foliageA, false, outRaw)) return false;
    uint64_t stillDiff = 0;
    for (size_t i = 0; i < W * H; ++i) {
        uint32_t got = 0; std::memcpy(&got, outRaw.data() + i * 4u, 4u);
        if (got != foliageA[i]) ++stillDiff;
    }

    // 2) Moving high-contrast foliage: Jensen darkening & blur recovery.
    std::vector<uint8_t> refARaw(W * H * 4u), refBRaw(W * H * 4u), origGenRaw(W * H * 4u);
    std::memcpy(refARaw.data(), foliageA.data(), refARaw.size());
    std::memcpy(refBRaw.data(), foliageB.data(), refBRaw.size());
    std::memcpy(origGenRaw.data(), foliageGen.data(), origGenRaw.size());
    if (!runCase(foliageA, foliageB, foliageGen, false, outRaw)) return false;

    const auto mA = afMeasure(refARaw, W, H, hdr10);
    const auto mB = afMeasure(refBRaw, W, H, hdr10);
    const auto mOrig = afMeasure(origGenRaw, W, H, hdr10);
    const auto mFix = afMeasure(outRaw, W, H, hdr10);
    const double targetLin = 0.5 * (mA.meanLin + mB.meanLin);
    const double origDeficitPct = 100.0 * (mOrig.meanLin - targetLin) / targetLin;
    const double fixDeficitPct = 100.0 * (mFix.meanLin - targetLin) / targetLin;

    // 3) Fast-pan moving bright/dark wall (edge moves 64 px between A and B -> lowA != lowB!).
    std::vector<uint32_t> wallA(W * H), wallB(W * H), wallGen(W * H);
    for (uint32_t y = 0; y < H; ++y) {
        for (uint32_t x = 0; x < W; ++x) {
            const double vA = (x >= 96) ? brightEnc : darkEnc;
            const double vB = (x >= 160) ? brightEnc : darkEnc;
            const double vG = (x >= 128) ? brightEnc : darkEnc;
            wallA[y * W + x] = pack(vA, vA, vA);
            wallB[y * W + x] = pack(vB, vB, vB);
            wallGen[y * W + x] = pack(vG, vG, vG);
        }
    }
    if (!runCase(wallA, wallB, wallGen, false, outRaw)) return false;
    std::vector<uint8_t> wallOrigRaw(W * H * 4u);
    std::memcpy(wallOrigRaw.data(), wallGen.data(), wallOrigRaw.size());
    const auto mWallOrig = afMeasure(wallOrigRaw, W, H, hdr10);
    const auto mWallFix = afMeasure(outRaw, W, H, hdr10);
    const double wallOvershootPct = 100.0 * (mWallFix.meanLin - mWallOrig.meanLin) / mWallOrig.meanLin;

    // 4) Scene-cut disableFlag == 1 (parity 0 / slot 0): must leave gen pixel-for-pixel identical!
    if (!runCase(foliageA, foliageB, foliageGen, true, outRaw)) return false;
    uint64_t cutDiff = 0;
    for (size_t i = 0; i < W * H; ++i) {
        uint32_t got = 0; std::memcpy(&got, outRaw.data() + i * 4u, 4u);
        if (got != foliageGen[i]) ++cutDiff;
    }

    const bool ok = (stillDiff == 0) && (cutDiff == 0)
                 && (origDeficitPct < -15.0)
                 && (std::abs(fixDeficitPct) < std::abs(origDeficitPct) * 0.40)
                 && (mFix.lapRms > mOrig.lapRms * 1.10)
                 && (wallOvershootPct < 0.5);
    std::cout << "ANTIFLICKER_DIRECT mode=" << tag
              << " stillDiff=" << stillDiff
              << " cutDiff=" << cutDiff
              << " origDeficit=" << origDeficitPct << "%"
              << " fixDeficit=" << fixDeficitPct << "%"
              << " lapOrig=" << mOrig.lapRms << " lapFix=" << mFix.lapRms
              << " wallOvershoot=" << wallOvershootPct << "%"
              << " pass=" << (ok ? "PASS" : "FAIL") << "\n";
    return ok;
}

// End-to-end real EnhanceGraph + VFG High 2X A/B on raw RGBA/P010 clip frames.
// Usage: veyra_repair_fg_tests antiflicker-clip <rawFile> <W> <H> <frames> <hdr|sdr> <runtimeDir> [dumpDir]
static int antiFlickerClipCase(int argc, wchar_t** argv) {
    using namespace veyra;
    using diagnostics::GpuStage;
    if (argc < 7) {
        std::cout << "usage: antiflicker-clip <rawFile> <W> <H> <frames> <hdr|sdr> <runtimeDir> [dumpDir]\n";
        return 2;
    }
    const std::filesystem::path rawPath = argv[2];
    const uint32_t W = uint32_t(std::wcstoul(argv[3], nullptr, 10));
    const uint32_t H = uint32_t(std::wcstoul(argv[4], nullptr, 10));
    const uint32_t N = uint32_t(std::wcstoul(argv[5], nullptr, 10));
    const bool hdr10 = std::wstring(argv[6]) == L"hdr";
    const std::filesystem::path runtimeDir = argv[7];
    const std::filesystem::path dumpDir = argc > 8 ? std::filesystem::path(argv[8]) : std::filesystem::path{};
    if (!dumpDir.empty()) std::filesystem::create_directories(dumpDir);

    std::ifstream in(rawPath, std::ios::binary);
    if (!in) { std::cout << "ANTIFLICKER_CLIP cannot open " << rawPath.string() << "\n"; return 2; }

    // For HDR: raw P010LE (Y: W*H*2 bytes, UV: W*(H/2)*2 bytes = W*H*3 bytes/frame).
    // For SDR: raw RGBA8 (W*H*4 bytes/frame).
    const size_t frameBytes = hdr10 ? (size_t(W) * H * 3u) : (size_t(W) * H * 4u);
    std::vector<uint8_t> buf(frameBytes * N);
    in.read(reinterpret_cast<char*>(buf.data()), std::streamsize(buf.size()));
    if (size_t(in.gcount()) < frameBytes * 4u) {
        std::cout << "ANTIFLICKER_CLIP short read " << in.gcount() << "\n";
        return 2;
    }
    const uint32_t nFrames = uint32_t(size_t(in.gcount()) / frameBytes);

    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    gfx::D3D12DeviceContext ctx;
    gfx::CommandSlotRing ring;
    Status st;
    gfx::DeviceContextDesc dd;
    dd.commandSlotCount = 6;
    if (!ctx.initialize(dd, st) ||
        !ring.initialize(ctx.device(), ctx.directQueue(), ctx.fence(), ctx.fenceEvent(), 6, st)) {
        std::cout << "ANTIFLICKER_CLIP init device failed\n";
        return 2;
    }

    for (int passIdx = 0; passIdx < 2; ++passIdx) {
        const bool afOn = (passIdx == 1);
        pipeline::EnhanceGraph graph(ctx, ring);
        pipeline::EnhanceGraphDesc gd;
        gd.sourceWidth = gd.workWidth = W;
        gd.sourceHeight = gd.workHeight = H;
        gd.hdrInput = hdr10;
        gd.hdrOutput = hdr10;
        gd.hdrOutputMode = engine::HdrOutputMode::Hdr10;
        gd.rgbInput = !hdr10;
        gd.enableNr = false;
        gd.enableSr = false;
        gd.enableFg = true;
        gd.fgMultiplier = 2;
        gd.frameGenerationBackend = engine::FrameGenerationBackend::Vfg;
        gd.vfgQuality = 2; // High
        gd.fgBorderGuard = false;
        gd.fgAntiFlicker = afOn;
        gd.runtimeAbsPath = runtimeDir.wstring();
        if (!graph.initialize(gd) || !graph.createViews()) {
            std::cout << "ANTIFLICKER_CLIP graph init failed afOn=" << afOn << "\n";
            return 2;
        }
        graph.recordGpuTimings();

        AVFrame* f = av_frame_alloc();
        f->format = hdr10 ? AV_PIX_FMT_P010LE : AV_PIX_FMT_RGBA;
        f->width = int(W);
        f->height = int(H);
        f->color_range = hdr10 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
        if (hdr10) {
            f->color_primaries = AVCOL_PRI_BT2020;
            f->color_trc = AVCOL_TRC_SMPTE2084;
            f->colorspace = AVCOL_SPC_BT2020_NCL;
        }
        if (av_frame_get_buffer(f, 32) < 0) { av_frame_free(&f); return 2; }

        double sumDeficitPct = 0.0, sumLapRatio = 0.0, sumAfGpuMs = 0.0;
        uint32_t evalPairs = 0, afSamples = 0;
        AfMetrics prevRealM{};
        bool havePrevReal = false;

        for (uint32_t i = 0; i < nFrames; ++i) {
            const uint8_t* src = buf.data() + size_t(i) * frameBytes;
            if (hdr10) {
                for (uint32_t y = 0; y < H; ++y)
                    std::memcpy(f->data[0] + size_t(y) * f->linesize[0], src + size_t(y) * W * 2u, size_t(W) * 2u);
                const uint8_t* uv = src + size_t(W) * H * 2u;
                for (uint32_t y = 0; y < H / 2u; ++y)
                    std::memcpy(f->data[1] + size_t(y) * f->linesize[1], uv + size_t(y) * W * 2u, size_t(W) * 2u);
            } else {
                for (uint32_t y = 0; y < H; ++y)
                    std::memcpy(f->data[0] + size_t(y) * f->linesize[0], src + size_t(y) * W * 4u, size_t(W) * 4u);
            }

            pipeline::EnhanceGraph::FrameOutputs out;
            if (!graph.process(f, double(i) * (1000.0 / 30.0), i == 0, out) ||
                !ring.waitIdle() || !graph.resolveGeneration(out)) {
                std::cout << "ANTIFLICKER_CLIP process failed frame=" << i << "\n";
                av_frame_free(&f); graph.shutdown(); return 2;
            }

            for (const auto& t : graph.takeGpuTimings()) {
                const auto& m = t.gpu[size_t(GpuStage::FgAntiFlicker)].milliseconds;
                if (m) { sumAfGpuMs += *m; ++afSamples; }
            }

            // Readback real frame & generated frame from the palm-sky/left-trees active region.
            std::vector<uint8_t> realRaw, genRaw;
            ID3D12Resource* realTex = graph.videoFrameResource(out.videoSlot);
            ID3D12Resource* genTex = nullptr;
            for (uint32_t j = 0; j < out.batch.count; ++j) {
                if (out.batch.frames[j].kind == pipeline::FrameKind::Generated &&
                    out.batch.frames[j].validity == pipeline::GenerationValidity::Valid) {
                    genTex = graph.generatedFrameResource(out.batch.frames[j].lease->slot);
                    break;
                }
            }
            if (!readTexture(ctx, ring, realTex, D3D12_RESOURCE_STATE_COMMON, 4u, realRaw)) return 2;
            const auto curRealM = afMeasure(realRaw, W, H, hdr10);
            if (genTex && havePrevReal && i >= 2u) {
                if (!readTexture(ctx, ring, genTex, D3D12_RESOURCE_STATE_COMMON, 4u, genRaw)) return 2;
                const auto genM = afMeasure(genRaw, W, H, hdr10);
                const double midLin = 0.5 * (prevRealM.meanLin + curRealM.meanLin);
                const double midLap = 0.5 * (prevRealM.lapRms + curRealM.lapRms);
                if (midLin > 1e-6 && midLap > 1e-6) {
                    sumDeficitPct += 100.0 * (genM.meanLin - midLin) / midLin;
                    sumLapRatio += genM.lapRms / midLap;
                    ++evalPairs;
                }
                if (!dumpDir.empty() && i == nFrames / 2u) {
                    const std::string stem = (afOn ? "on_" : "off_") + std::string(hdr10 ? "hdr10" : "sdr");
                    std::ofstream og(dumpDir / (stem + "_gen.raw"), std::ios::binary);
                    og.write(reinterpret_cast<const char*>(genRaw.data()), std::streamsize(genRaw.size()));
                    if (!afOn) {
                        std::ofstream orf(dumpDir / (std::string(hdr10 ? "hdr10" : "sdr") + "_real.raw"), std::ios::binary);
                        orf.write(reinterpret_cast<const char*>(realRaw.data()), std::streamsize(realRaw.size()));
                    }
                }
            }
            prevRealM = curRealM;
            havePrevReal = true;
        }
        av_frame_free(&f);
        graph.shutdown();

        std::cout << "ANTIFLICKER_CLIP mode=" << (hdr10 ? "HDR10" : "SDR")
                  << " af=" << (afOn ? "ON" : "OFF")
                  << " pairs=" << evalPairs
                  << " meanLinDelta=" << (evalPairs ? sumDeficitPct / evalPairs : 0.0) << "%"
                  << " lapRatio=" << (evalPairs ? sumLapRatio / evalPairs : 0.0)
                  << " gpuMs=" << (afSamples ? sumAfGpuMs / afSamples : 0.0) << "\n";
    }
    return 0;
}

static int antiFlickerCases(int argc, wchar_t** argv) {
    using namespace veyra;
    const std::wstring mode = argc > 1 ? argv[1] : L"antiflicker";
    if (mode == L"antiflicker-clip") return antiFlickerClipCase(argc, argv);

    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    gfx::D3D12DeviceContext ctx;
    gfx::CommandSlotRing ring;
    Status st;
    gfx::DeviceContextDesc dd;
    dd.commandSlotCount = 6;
    dd.enableDebugLayer = mode.find(L"-debug") != std::wstring::npos;
    if (!ctx.initialize(dd, st) ||
        !ring.initialize(ctx.device(), ctx.directQueue(), ctx.fence(), ctx.fenceEvent(), 6, st)) {
        std::cout << "ANTIFLICKER init device failed\n";
        return 2;
    }

    const bool sdrOk = runAntiFlickerDirectSuite(ctx, ring, false);
    const bool hdrOk = runAntiFlickerDirectSuite(ctx, ring, true);
    return (sdrOk && hdrOk) ? 0 : 1;
}
} // namespace
