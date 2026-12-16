// SPDX-License-Identifier: GPL-3.0-only
// Zero-disk GPU benchmark and A/B pixel-parity harness for VfgAmdDmlBackend.
// Supports:
//   --sustained <raw> <runtime> <quality> <flow> <mult> <warmup> <pairs>
//   --paced     <raw> <runtime> <quality> <flow> <mult> <warmup> <pairs>
//   --ab-parity <raw> <runtime> <quality> <flow> <mult>
//   --truth     <raw> <runtime> <quality> <flow> <mult>
#include "veyra/FileIdentity.h"
#include "veyra/Log.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/pipeline/VfgAmdDmlBackend.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace veyra;
using Microsoft::WRL::ComPtr;
using pipeline::VfgAmdDmlBackend;

constexpr unsigned kWidth = 3840u;
constexpr unsigned kHeight = 2160u;
constexpr unsigned kRowBytes = kWidth * 4u;
constexpr size_t kFrameBytes = size_t(kRowBytes) * kHeight;
constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R10G10B10A2_UNORM;

void require(bool cond, const char* msg) {
    if (!cond) throw std::runtime_error(msg);
}

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* res,
                D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {res, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &b);
}

struct Rgb10Err {
    double mae = 0.0;
    double psnr = 99.99;
    unsigned maxDiff = 0u;
};

Rgb10Err compareRgb10(const uint32_t* a, const uint32_t* b, size_t pixels) {
    uint64_t absSum = 0;
    double sqSum = 0.0;
    unsigned maxD = 0u;
    for (size_t i = 0; i < pixels; ++i) {
        const uint32_t pa = a[i], pb = b[i];
        if (pa == pb) continue;
        const int dr = std::abs(int(pa & 1023u) - int(pb & 1023u));
        const int dg = std::abs(int((pa >> 10) & 1023u) - int((pb >> 10) & 1023u));
        const int db = std::abs(int((pa >> 20) & 1023u) - int((pb >> 20) & 1023u));
        absSum += uint64_t(dr + dg + db);
        sqSum += double(dr * dr + dg * dg + db * db);
        maxD = std::max(maxD, unsigned(std::max({dr, dg, db})));
    }
    const double n = double(pixels) * 3.0;
    const double mse = sqSum / n;
    Rgb10Err out{};
    out.mae = double(absSum) / n;
    out.psnr = (mse <= 1e-12) ? 99.99 : (10.0 * std::log10((1023.0 * 1023.0) / mse));
    out.maxDiff = maxD;
    return out;
}

struct HighResTimer {
    HANDLE handle = nullptr;
    HighResTimer() {
        handle = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_MODIFY_STATE | SYNCHRONIZE);
    }
    ~HighResTimer() {
        if (handle) CloseHandle(handle);
    }
    void waitUntil(std::chrono::steady_clock::time_point deadline) const {
        const auto now = std::chrono::steady_clock::now();
        if (deadline <= now) return;
        if (!handle) {
            std::this_thread::sleep_until(deadline);
            return;
        }
        const auto ticks = std::chrono::duration_cast<std::chrono::duration<LONGLONG, std::ratio<1, 10'000'000>>>(deadline - now).count();
        if (ticks <= 0) return;
        LARGE_INTEGER due{};
        due.QuadPart = -ticks;
        if (SetWaitableTimer(handle, &due, 0, nullptr, nullptr, FALSE)) {
            WaitForSingleObject(handle, INFINITE);
        }
    }
};

struct BenchContext {
    gfx::D3D12DeviceContext device;
    gfx::CommandSlotRing ring;
    Status status;
    unsigned slot = 0;
    UINT64 freq = 0;
    ComPtr<ID3D12QueryHeap> queryHeap;
    ComPtr<ID3D12Resource> queryReadback;
    ComPtr<ID3D12Resource> stagingUpload;
    ComPtr<ID3D12Resource> frameReadback;

    void init() {
        gfx::DeviceContextDesc desc;
        desc.requiredVendorId = GetEnvironmentVariableW(L"VEYRA_TEST_BENCH_NVIDIA", nullptr, 0) ? 0x10deu : 0x1002u;
        require(device.initialize(desc, status), "D3D12 benchmark device init failed");
        require(ring.initialize(device.device(), device.directQueue(), device.fence(), device.fenceEvent(), 8, status),
                "CommandSlotRing init failed");
        D3D12_QUERY_HEAP_DESC qd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0};
        require(SUCCEEDED(device.device()->CreateQueryHeap(&qd, IID_PPV_ARGS(&queryHeap))), "CreateQueryHeap failed");
        require(SUCCEEDED(ring.queue()->GetTimestampFrequency(&freq)) && freq > 0, "GetTimestampFrequency failed");
        queryReadback = makeReadback(sizeof(UINT64) * 2);
        stagingUpload = pipeline::makeUploadBuffer(device.device(), kFrameBytes);
        require(stagingUpload != nullptr, "upload buffer alloc failed");
    }

    ComPtr<ID3D12Resource> makeReadback(uint64_t bytes) {
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = bytes; rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1;
        rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> buf;
        require(SUCCEEDED(device.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&buf))), "readback alloc failed");
        return buf;
    }

    ID3D12GraphicsCommandList* acquire() {
        auto* list = ring.acquireNext(slot, status);
        require(list != nullptr, "acquireNext failed");
        return list;
    }
    void submit() { require(ring.submitAndSignal(slot), "submitAndSignal failed"); }
    void drain() { require(ring.drainQueue(), "drainQueue failed"); }

    void uploadRawFrame(std::ifstream& in, uint64_t frameIndex, ID3D12Resource* tex) {
        in.clear();
        in.seekg(std::streamoff(frameIndex) * std::streamoff(kFrameBytes), std::ios::beg);
        void* ptr = nullptr;
        D3D12_RANGE empty{};
        require(SUCCEEDED(stagingUpload->Map(0, &empty, &ptr)), "staging Map failed");
        in.read(static_cast<char*>(ptr), std::streamsize(kFrameBytes));
        stagingUpload->Unmap(0, nullptr);
        require(in.good(), "reading raw RGB10A2 frame failed");

        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = stagingUpload.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Footprint = {kFormat, kWidth, kHeight, 1, kRowBytes};
        dst.pResource = tex;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;

        auto* list = acquire();
        transition(list, tex, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        transition(list, tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
        submit();
        drain();
    }

    void readbackTex(ID3D12Resource* tex, std::vector<uint32_t>& outPixels) {
        if (!frameReadback) frameReadback = makeReadback(kFrameBytes);
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = tex;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = frameReadback.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint = {kFormat, kWidth, kHeight, 1, kRowBytes};

        auto* list = acquire();
        transition(list, tex, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        transition(list, tex, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
        submit();
        drain();

        outPixels.resize(size_t(kWidth) * kHeight);
        D3D12_RANGE rd{0, kFrameBytes}, wr{};
        void* ptr = nullptr;
        require(SUCCEEDED(frameReadback->Map(0, &rd, &ptr)), "readback Map failed");
        std::memcpy(outPixels.data(), ptr, kFrameBytes);
        frameReadback->Unmap(0, &wr);
    }

    double runPairMeasured(VfgAmdDmlBackend& backend, ID3D12Resource* inputTex,
                           const std::vector<ComPtr<ID3D12Resource>>& outputs,
                           unsigned pairIdx, unsigned mult) {
        const unsigned parity = pairIdx & 1u;
        const auto mode = (pairIdx == 0u) ? VfgAmdDmlBackend::CaptureMode::HistoryOnly
                                          : VfgAmdDmlBackend::CaptureMode::ComparePair;
        {
            auto* list = acquire();
            list->EndQuery(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
            transition(list, inputTex, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
            require(backend.capture(list, inputTex, parity, mode), "capture failed");
            transition(list, inputTex, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
            if (pairIdx == 0u) {
                list->EndQuery(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
                list->ResolveQueryData(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, queryReadback.Get(), 0);
            }
            submit();
        }
        if (pairIdx == 0u) {
            drain();
            return 0.0;
        }
        for (unsigned sub = 1u; sub < mult; ++sub) {
            require(backend.generate(parity, sub, mult, false), "generate failed");
            auto* list = acquire();
            auto* outTex = outputs[sub - 1u].Get();
            transition(list, outTex, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            require(backend.copyOutput(list, outTex, parity, false), "copyOutput failed");
            transition(list, outTex, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
            if (sub + 1u == mult) {
                list->EndQuery(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
                list->ResolveQueryData(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, queryReadback.Get(), 0);
            }
            submit();
        }
        drain();

        D3D12_RANGE rd{0, sizeof(UINT64) * 2}, wr{};
        UINT64* ts = nullptr;
        require(SUCCEEDED(queryReadback->Map(0, &rd, reinterpret_cast<void**>(&ts))), "timestamp Map failed");
        const UINT64 dt = (ts[1] > ts[0]) ? (ts[1] - ts[0]) : 0ull;
        queryReadback->Unmap(0, &wr);
        return double(dt) * 1000.0 / double(freq);
    }
};

double percentile(std::vector<double> vals, double p) {
    if (vals.empty()) return 0.0;
    std::sort(vals.begin(), vals.end());
    const double idx = p * double(vals.size() - 1u);
    const size_t lo = size_t(std::floor(idx));
    const size_t hi = std::min(lo + 1u, vals.size() - 1u);
    const double frac = idx - double(lo);
    return vals[lo] * (1.0 - frac) + vals[hi] * frac;
}

void runPerf(BenchContext& ctx, const std::filesystem::path& rawPath, const std::wstring& runtimeDir,
             unsigned quality, unsigned flow, unsigned mult, unsigned warmup, unsigned pairs, bool paced) {
    const uint64_t totalFileFrames = std::filesystem::file_size(rawPath) / kFrameBytes;
    const unsigned ringFrames = std::min<unsigned>(24u, unsigned(totalFileFrames));
    require(ringFrames >= 4u, "raw input must have at least 4 frames");

    std::ifstream in(rawPath, std::ios::binary);
    require(in.good(), "cannot open raw input");
    std::vector<ComPtr<ID3D12Resource>> gpuFrames(ringFrames);
    for (unsigned i = 0; i < ringFrames; ++i) {
        gpuFrames[i] = pipeline::makeTexture(ctx.device.device(), kWidth, kHeight, kFormat, false);
        require(gpuFrames[i] != nullptr, "input texture alloc failed");
        ctx.uploadRawFrame(in, i, gpuFrames[i].Get());
    }

    VfgAmdDmlBackend backend;
    const auto tInit0 = std::chrono::steady_clock::now();
    require(backend.initialize(ctx.device, ctx.ring.queue(), runtimeDir, kWidth, kHeight, kFormat, mult, flow, quality),
            "VfgAmdDmlBackend::initialize failed");
    const double initMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tInit0).count();

    std::vector<ComPtr<ID3D12Resource>> outputs(mult - 1u);
    for (auto& tex : outputs) {
        tex = pipeline::makeTexture(ctx.device.device(), kWidth, kHeight, kFormat, true);
        require(tex != nullptr, "output texture alloc failed");
    }

    HighResTimer timer;
    std::vector<double> samples;
    samples.reserve(pairs);
    const unsigned totalSteps = 1u + warmup + pairs;
    auto nextTick = std::chrono::steady_clock::now();
    constexpr auto kFramePeriod = std::chrono::microseconds(33333);

    for (unsigned step = 0; step < totalSteps; ++step) {
        if (paced && step > 0u) {
            nextTick += kFramePeriod;
            timer.waitUntil(nextTick);
            const auto now = std::chrono::steady_clock::now();
            if (now > nextTick + kFramePeriod) nextTick = now;
        }
        const unsigned idx = step % ringFrames;
        const double ms = ctx.runPairMeasured(backend, gpuFrames[idx].Get(), outputs, step, mult);
        if (step > warmup) {
            samples.push_back(ms);
        }
        if (paced && step == warmup) {
            nextTick = std::chrono::steady_clock::now();
        }
    }

    backend.shutdown();
    const double mean = std::accumulate(samples.begin(), samples.end(), 0.0) / double(samples.size());
    const double p50 = percentile(samples, 0.50);
    const double p95 = percentile(samples, 0.95);
    const double mn = *std::min_element(samples.begin(), samples.end());
    const double mx = *std::max_element(samples.begin(), samples.end());
    std::printf(
        "{\"mode\":\"%s\",\"quality\":%u,\"flow\":%u,\"mult\":%u,\"pairs\":%u,"
        "\"init_ms\":%.1f,\"p50_ms\":%.3f,\"p95_ms\":%.3f,\"mean_ms\":%.3f,\"min_ms\":%.3f,\"max_ms\":%.3f}\n",
        paced ? "paced30" : "sustained", quality, flow, mult, pairs,
        initMs, p50, p95, mean, mn, mx);
}

struct HeldoutRun {
    std::vector<std::vector<uint32_t>> frames;
    std::vector<std::string> hashes;
    double meanTruthMae = 0.0;
    double meanTruthPsnr = 0.0;
    unsigned maxTruthDiff = 0u;
};

HeldoutRun runHeldoutPass(BenchContext& ctx, const std::filesystem::path& rawPath, const std::wstring& runtimeDir,
                          unsigned quality, unsigned flow, unsigned mult, bool keepFrames) {
    constexpr std::array<unsigned, 4> kOffsets{0u, 140u, 280u, 420u};
    constexpr unsigned kPairsPerClip = 4u;
    std::ifstream in(rawPath, std::ios::binary);
    require(in.good(), "cannot open raw input");

    VfgAmdDmlBackend backend;
    require(backend.initialize(ctx.device, ctx.ring.queue(), runtimeDir, kWidth, kHeight, kFormat, mult, flow, quality),
            "VfgAmdDmlBackend::initialize failed");

    std::array<ComPtr<ID3D12Resource>, 2> inTex;
    for (auto& t : inTex) {
        t = pipeline::makeTexture(ctx.device.device(), kWidth, kHeight, kFormat, false);
        require(t != nullptr, "heldout input alloc failed");
    }
    std::vector<ComPtr<ID3D12Resource>> outputs(mult - 1u);
    for (auto& t : outputs) {
        t = pipeline::makeTexture(ctx.device.device(), kWidth, kHeight, kFormat, true);
        require(t != nullptr, "heldout output alloc failed");
    }

    HeldoutRun res;
    std::vector<uint32_t> truth(size_t(kWidth) * kHeight);
    std::vector<uint32_t> actual;
    double maeSum = 0.0, psnrSum = 0.0;
    unsigned count = 0u;

    for (unsigned start : kOffsets) {
        backend.reset();
        for (unsigned i = 0; i <= kPairsPerClip; ++i) {
            const unsigned right = start + i * mult;
            ctx.uploadRawFrame(in, right, inTex[i & 1u].Get());
            ctx.runPairMeasured(backend, inTex[i & 1u].Get(), outputs, i, mult);
            if (i == 0u) continue;
            const unsigned left = right - mult;
            for (unsigned sub = 1u; sub < mult; ++sub) {
                const unsigned target = left + sub;
                in.clear();
                in.seekg(std::streamoff(target) * std::streamoff(kFrameBytes), std::ios::beg);
                in.read(reinterpret_cast<char*>(truth.data()), std::streamsize(kFrameBytes));
                require(in.good(), "reading truth frame failed");

                ctx.readbackTex(outputs[sub - 1u].Get(), actual);
                const auto err = compareRgb10(actual.data(), truth.data(), truth.size());
                maeSum += err.mae;
                psnrSum += err.psnr;
                res.maxTruthDiff = std::max(res.maxTruthDiff, err.maxDiff);
                res.hashes.push_back(sha256Hex(reinterpret_cast<const uint8_t*>(actual.data()), kFrameBytes));
                if (keepFrames) res.frames.push_back(actual);
                ++count;
            }
        }
    }

    backend.shutdown();
    res.meanTruthMae = maeSum / double(count);
    res.meanTruthPsnr = psnrSum / double(count);
    return res;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        Logger::instance().setConsoleEnabled(false);
        if (const auto path = _wgetenv(L"VEYRA_LOG_FILE"); path && *path)
            Logger::instance().openFile(path);
        if (argc < 7) {
            std::fprintf(stderr, "Usage: veyra_vfg_dml_bench <--sustained|--paced|--ab-parity|--truth> <raw> <runtime> <quality> <flow> <mult> [warmup] [pairs]\n");
            return 2;
        }
        const std::wstring_view mode = argv[1];
        const std::filesystem::path rawPath = argv[2];
        const std::wstring runtimeDir = argv[3];
        const unsigned quality = unsigned(_wtoi(argv[4]));
        const unsigned flow = unsigned(_wtoi(argv[5]));
        const unsigned mult = unsigned(_wtoi(argv[6]));

        SetEnvironmentVariableW(L"VEYRA_AMD_VFG_RUNTIME", runtimeDir.c_str());

        BenchContext ctx;
        ctx.init();

        if (mode == L"--sustained" || mode == L"--paced") {
            const unsigned warmup = argc > 7 ? unsigned(_wtoi(argv[7])) : 10u;
            const unsigned pairs = argc > 8 ? unsigned(_wtoi(argv[8])) : 60u;
            runPerf(ctx, rawPath, runtimeDir, quality, flow, mult, warmup, pairs, mode == L"--paced");
            return 0;
        }
        if (mode == L"--truth") {
            const auto run = runHeldoutPass(ctx, rawPath, runtimeDir, quality, flow, mult, false);
            std::string allH;
            for (const auto& h : run.hashes) allH += h;
            const std::string digest = sha256Hex(reinterpret_cast<const uint8_t*>(allH.data()), allH.size());
            std::printf(
                "{\"mode\":\"truth\",\"quality\":%u,\"flow\":%u,\"mult\":%u,\"frames\":%zu,"
                "\"truth_mae\":%.5f,\"truth_psnr\":%.4f,\"truth_max\":%u,\"sha256\":\"%s\"}\n",
                quality, flow, mult, run.hashes.size(),
                run.meanTruthMae, run.meanTruthPsnr, run.maxTruthDiff, digest.c_str());
            return 0;
        }
        if (mode == L"--ab-parity") {
            // Save caller's VEYRA_VFG_DML_FORCE_ORT, run ORT baseline first, then restore for candidate.
            wchar_t savedEnv[32]{};
            const DWORD savedLen = GetEnvironmentVariableW(L"VEYRA_VFG_DML_FORCE_ORT", savedEnv, 32);
            SetEnvironmentVariableW(L"VEYRA_VFG_DML_FORCE_ORT", L"1");
            auto ref = runHeldoutPass(ctx, rawPath, runtimeDir, quality, flow, mult, true);
            if (savedLen > 0) SetEnvironmentVariableW(L"VEYRA_VFG_DML_FORCE_ORT", savedEnv);
            else SetEnvironmentVariableW(L"VEYRA_VFG_DML_FORCE_ORT", nullptr);

            auto cand = runHeldoutPass(ctx, rawPath, runtimeDir, quality, flow, mult, true);
            require(ref.frames.size() == cand.frames.size() && !ref.frames.empty(), "A/B frame count mismatch");

            double vsMae = 0.0, vsPsnr = 0.0;
            unsigned vsMax = 0u, exactHashes = 0u;
            for (size_t i = 0; i < ref.frames.size(); ++i) {
                if (ref.hashes[i] == cand.hashes[i]) ++exactHashes;
                const auto e = compareRgb10(cand.frames[i].data(), ref.frames[i].data(), ref.frames[i].size());
                vsMae += e.mae;
                vsPsnr += e.psnr;
                vsMax = std::max(vsMax, e.maxDiff);
            }
            vsMae /= double(ref.frames.size());
            vsPsnr /= double(ref.frames.size());
            std::printf(
                "{\"mode\":\"ab-parity\",\"quality\":%u,\"flow\":%u,\"mult\":%u,\"frames\":%zu,"
                "\"ort_truth_psnr\":%.5f,\"cand_truth_psnr\":%.5f,\"delta_truth_psnr\":%.5f,"
                "\"vs_ort_mae\":%.5f,\"vs_ort_max\":%u,\"vs_ort_psnr\":%.3f,\"exact_hash\":%u}\n",
                quality, flow, mult, ref.frames.size(),
                ref.meanTruthPsnr, cand.meanTruthPsnr, cand.meanTruthPsnr - ref.meanTruthPsnr,
                vsMae, vsMax, vsPsnr, exactHashes);
            return 0;
        }
        std::fprintf(stderr, "Unknown mode\n");
        return 2;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "ERROR: %s\n", ex.what());
        return 1;
    }
}
