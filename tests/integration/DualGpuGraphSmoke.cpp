// SPDX-License-Identifier: GPL-3.0-only
// Integration check for a build with veyra_pipeline, NV VFG and FFmpeg enabled.
// Input comes from generated NV12 or YUY2 frames. No camera, settings or window.
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include "veyra/diagnostics/DualGpuOverlap.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/pipeline/DualGpuPlan.h"
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
}
#include <chrono>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

using namespace veyra;
constexpr unsigned iw = 1920, ih = 1080;
constexpr unsigned pairs = 16;
#define CHECK(x)                                                                                                 \
    do {                                                                                                         \
        if (!(x))                                                                                                \
            throw std::runtime_error(std::format("line {}: {}", __LINE__, #x));                                  \
    } while (0)

struct FreeFrame {
    void operator()(AVFrame *f) const { av_frame_free(&f); }
};
std::unique_ptr<AVFrame, FreeFrame> draw(unsigned n, bool yuy2) {
    std::unique_ptr<AVFrame, FreeFrame> f(av_frame_alloc());
    CHECK(f);
    f->width = iw;
    f->height = ih;
    f->format = yuy2 ? AV_PIX_FMT_YUYV422 : AV_PIX_FMT_NV12;
    f->colorspace = AVCOL_SPC_BT709;
    f->color_range = AVCOL_RANGE_MPEG;
    CHECK(av_frame_get_buffer(f.get(), 64) == 0);
    unsigned left = 608 + 12 * n;
    for (unsigned y = 0; y < ih; y++) {
        auto row = f->data[0] + y * f->linesize[0];
        for (unsigned x = 0; x < iw; x++) {
            bool inside = x >= left && x < left + 400 && y >= 380 && y < 700;
            auto luma = inside ? 176 + (((x - left) / 18 + y / 23) % 2) * 50 : 34 + ((x / 26 + y / 37) % 2) * 17;
            if (yuy2) {
                row[2 * x] = uint8_t(luma);
                row[2 * x + 1] = 128;
            } else
                row[x] = uint8_t(luma);
        }
        if (!yuy2 && y < ih / 2)
            std::memset(f->data[1] + y * f->linesize[1], 128, iw);
    }
    return f;
}
// Only the diagnostic performs a CPU readback. Copy a rectangle containing
// the moving marker from each leased texture, returning the texture to COMMON.
struct MarkerCheck {
    const unsigned left, top, width, height;
    const size_t pixels;
    const double scale;
    Microsoft::WRL::ComPtr<ID3D12Resource> read;
    double maxError = 0;
    MarkerCheck(ID3D12Device *device, unsigned w, unsigned h)
        : left(w / 5), top(3 * h / 10), width(3 * w / 5), height(2 * h / 5),
          pixels(size_t(width) * height), scale(double(w) / iw) {
        CHECK((width * 4) % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0);
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        heap.VisibleNodeMask = heap.CreationNodeMask = 1;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = 4 * pixels * 4;
        d.Height = d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        CHECK(SUCCEEDED(device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&read))));
    }
    void verify(gfx::CommandSlotRing &ring, const pipeline::FrameBatch &batch, unsigned frame) {
        Status status = Status::Ok;
        uint32_t slot = 0;
        auto list = ring.acquireNext(slot, status);
        CHECK(list);
        for (unsigned i = 0; i < batch.count; ++i) {
            auto image = batch.frames[i].lease->texture.Get();
            D3D12_RESOURCE_BARRIER bar{};
            bar.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            bar.Transition = {image, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE};
            list->ResourceBarrier(1, &bar);
            D3D12_TEXTURE_COPY_LOCATION buffer{}, pic{};
            buffer.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            buffer.pResource = read.Get();
            buffer.PlacedFootprint.Offset = 4 * pixels * i;
            buffer.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, width, height, 1, width * 4};
            pic.pResource = image;
            pic.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            D3D12_BOX box{left, top, 0, left + width, top + height, 1};
            list->CopyTextureRegion(&buffer, 0, 0, 0, &pic, &box);
            std::swap(bar.Transition.StateBefore, bar.Transition.StateAfter);
            list->ResourceBarrier(1, &bar);
        }
        CHECK(ring.submitAndSignal(slot));
        CHECK(ring.waitIdle());
        void *p = nullptr;
        CHECK(SUCCEEDED(read->Map(0, nullptr, &p)));
        std::array<double, 4> centers{};
        for (unsigned i = 0; i < batch.count; ++i) {
            const auto data = static_cast<const uint32_t *>(p) + pixels * i;
            uint64_t sum = 0, weighted = 0;
            for (unsigned y = 0; y < height; y += 3) {
                for (unsigned x = 0; x < width; x++) {
                    const auto value = data[y * width + x] & 255u;
                    if (value > 112) {
                        sum += value - 112;
                        weighted += uint64_t(x + left) * (value - 112);
                    }
                }
            }
            if (sum > 1000000)
                centers[i] = double(weighted) / sum;
        }
        D3D12_RANGE empty{};
        read->Unmap(0, &empty);
        for (unsigned i = 0; i < batch.count; ++i) {
            double expected = (608. + 12. * frame + 200. - 3. * (batch.count - 1 - i)) * scale - .5;
            maxError = std::max(maxError, std::abs(expected - centers[i]));
            std::cout << std::format(" {:.2f}", centers[i]);
            CHECK(std::abs(expected - centers[i]) < 2.);
            if (i > 0)
                CHECK(centers[i] > centers[i - 1] + .5);
        }
        std::cout << '\n';
    }
};
// Compare unpaced throughput on the same two devices. Both modes run only
// one VFG batch at a time. The only change is where we wait for that batch.
void comparePipeline(pipeline::EnhanceGraph &graph, gfx::CommandSlotRing &ring, MarkerCheck &marker,
                     bool yuy2, uint64_t revision, bool sustained) {
    using namespace pipeline;
    using Clock = std::chrono::steady_clock;
    constexpr unsigned warm = 8;
    const unsigned measured = sustained ? 188 : 32, total = warm + measured;
    std::array<std::unique_ptr<AVFrame, FreeFrame>, 40> inputs;
    // Move back and forth without a cut. Both tests finish on position 39.
    const auto position=[](unsigned n){const auto x=n%78;return x<40?x:78-x;};
    for (unsigned n = 0; n < inputs.size(); ++n)
        inputs[n] = draw(n, yuy2);

    const auto run = [&](bool pipelined) {
        const unsigned base = pairs + 1 + (pipelined ? total : 0);
        std::array<EnhanceGraph::FrameOutputs, 2> slots;
        diagnostics::DualGpuOverlap meter;
        std::vector<double> producerMs, consumerMs, vfgMs;
        for (auto *samples : {&producerMs, &consumerMs, &vfgMs})
            samples->reserve(measured);
        graph.recordGpuTimings();
        const auto collect = [&] {
            // The next producer sample may already be available when VFG finishes.
            for (const auto &sample : graph.takeProducerGpuTimings())
                if (sample.identity.sourceFrameId > base + warm) {
                    meter.record(sample, true);
                    if (auto span = diagnostics::graphExecutionSpanMs(sample))
                        producerMs.push_back(*span);
                }
            for (const auto &sample : graph.takeGpuTimings())
                if (sample.identity.sourceFrameId > base + warm) {
                    meter.record(sample, false);
                    if (auto span = diagnostics::graphExecutionSpanMs(sample))
                        consumerMs.push_back(*span);
                    if (auto fg = sample.gpu[size_t(diagnostics::GpuStage::FgBatch)].milliseconds)
                        vfgMs.push_back(*fg);
                }
        };
        unsigned generated = 0, handoffs = 0, previousBusy = 0;
        int64_t lastPts = -1;
        const auto finish = [&](unsigned n) {
            auto &out = slots[n % 2];
            const auto deadline = Clock::now() + std::chrono::seconds(3);
            while (!graph.resolveGeneration(out)) {
                CHECK(Clock::now() < deadline);
                std::this_thread::yield();
            }
            const auto &batch = out.batch;
            CHECK(!out.passthrough && out.historyReset == (n == 0));
            CHECK(batch.identity.sourceFrameId == base + n + 1 && batch.identity.settingsRevision == revision);
            CHECK(batch.batchId == out.realFrameIndex && batch.count == (n ? 4u : 1u));
            CHECK(!n || (batch.a100ns == lastPts && out.fgEvaluated == 3));
            for (unsigned i = 0; i < batch.count; ++i) {
                const auto &f = batch.frames[i];
                CHECK(f.identity == batch.identity && f.lease && f.lease->ready());
                CHECK(f.pts100ns > lastPts);
                lastPts = f.pts100ns;
                if (i + 1 == batch.count) {
                    CHECK(f.kind == FrameKind::Real && f.pts100ns == batch.b100ns);
                } else {
                    CHECK(f.kind == FrameKind::Generated && f.validity == GenerationValidity::Valid);
                    CHECK(f.subframe == i + 1);
                    CHECK(f.pts100ns == FrameBatch::interpolate(batch.a100ns, batch.b100ns, i + 1, 4));
                    if (n >= warm)
                        ++generated;
                }
            }
            if (n + 1 < total)
                out = {};
        };
        const auto block = [&](unsigned first, unsigned end) {
            for (unsigned n = first; n < end; ++n) {
                std::function<bool()> beforeConsumer;
                bool joined = false;
                if (pipelined && n > first) {
                    // Mirror the capture controller: the previous original must
                    // be complete before we can begin the independent producer.
                    const auto& old=slots[(n-1)%2];
                    const auto until=Clock::now()+std::chrono::seconds(3);
                    while(!fenceComplete(old.videoFenceObject.Get(),old.videoFenceValue)){
                        CHECK(Clock::now()<until);
                        std::this_thread::yield();
                    }
                    beforeConsumer = [&] {
                        CHECK(!joined);
                        joined = true;
                        if (n >= warm) {
                            ++handoffs;
                            // Submission overlap, not evidence of simultaneous kernel execution.
                            if (!slots[(n - 1) % 2].gpuComplete())
                                ++previousBusy;
                        }
                        finish(n - 1);
                        return true;
                    };
                }
                CHECK(graph.nextFrameSlotAvailable());
                CHECK(graph.process(inputs[position(n)].get(), (base + n) * 1000. / 60., n == 0, slots[n % 2],
                                    base + n + 1, nullptr, nullptr, false, {}, 0, false, {}, nullptr,
                                    nullptr, true, beforeConsumer));
                CHECK(joined == bool(beforeConsumer));
                if (!pipelined)
                    finish(n);
                // Collect outside process(), never from its handoff callback.
                collect();
                if((n+1)%20==0)meter.calibrate(graph.producerQueue(), ring.queue());
            }
            if (pipelined) {
                finish(end - 1);
                collect();
            }
        };
        block(0, warm);
        meter.calibrate(graph.producerQueue(), ring.queue());
        const auto tickMs=[]{
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
        };
        const auto wallStart=tickMs();
        const auto start = Clock::now();
        block(warm, total);
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        const auto wallEnd=tickMs();
        std::cout<<std::format("sampleWindow={} beginMs={} endMs={}\n",pipelined?"pipeline":"serial",wallStart,wallEnd);
        CHECK(ms > 0 && generated == measured * 3);
        CHECK(handoffs == (pipelined ? measured - 1 : 0));
        CHECK(graph.dualGpuActive() && ring.waitIdle());
        const auto overlap = meter.snapshot();
        for (auto *samples : {&producerMs, &consumerMs, &vfgMs})
            std::sort(samples->begin(), samples->end());
        const auto pct = [](const std::vector<double> &samples, unsigned p) {
            return samples.empty() ? -1. : samples[(samples.size() * p + 99) / 100 - 1];
        };
        std::cout << std::format("gpuSpans={} producerSamples={} producerP50Ms={:.3f} producerP95Ms={:.3f} "
                                 "consumerSamples={} consumerP50Ms={:.3f} consumerP95Ms={:.3f} "
                                 "vfgSamples={} vfgP95Ms={:.3f}\n",
                                 pipelined ? "pipeline" : "serial", producerMs.size(), pct(producerMs, 50),
                                 pct(producerMs, 95), consumerMs.size(), pct(consumerMs, 50), pct(consumerMs, 95),
                                 vfgMs.size(), pct(vfgMs, 95));
        std::cout << std::format("mode={} real={} generated={} elapsedMs={:.3f} msPerInput={:.3f} "
                                 "inputsPerSec={:.2f} previousBusy={} handoffs={} pairs={} overlapping={} "
                                 "overlapTotalMs={:.3f} overlapMaxMs={:.3f} lastMarkerX=",
                                 pipelined ? "pipeline" : "serial", measured, generated, ms, ms / measured,
                                 measured * 1000. / ms, previousBusy, handoffs, overlap.pairs, overlap.overlapping,
                                 overlap.totalMs, overlap.maxMs);
        // Keep only the final batch leased for a pixel check outside the timed block.
        marker.verify(ring, slots[(total - 1) % 2].batch, position(total - 1));
        return ms;
    };
    const auto serial = run(false);
    const auto pipelined = run(true);
    std::cout << std::format("pipelineThroughputRatio={:.3f} (unpaced, no presentation)\n", serial / pipelined);
}
void verify(bool yuy2, bool nr, bool compare, bool high, bool mixed, bool sustained, bool native4k,
            bool nr1080, const wchar_t *runtime) {
    using namespace pipeline;
    const unsigned w = native4k ? 3840 : 2560, h = native4k ? 2160 : 1440;
    auto early=EnhanceGraph::prepareDualGpuProducer();
    CHECK(early);
    gfx::D3D12DeviceContext context;
    gfx::DeviceContextDesc request{};
    request.requiredVendorId = 0x10de;
    Status status = Status::Ok;
    CHECK(context.initialize(request, status));
    gfx::CommandSlotRing ring;
    CHECK(ring.initialize(context.device(), context.directQueue(), context.fence(), context.fenceEvent(), 4,
                          status));
    Microsoft::WRL::ComPtr<ID3D12Fence> startupFence;
    CHECK(SUCCEEDED(context.device()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&startupFence))));
    struct StartupEvent {
        HANDLE value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        ~StartupEvent() {
            if (value)
                CloseHandle(value);
        }
    } startupEvent;
    CHECK(startupEvent.value);
    gfx::CommandSlotRing startup;
    CHECK(startup.initialize(context.device(), context.directQueue(), startupFence.Get(), startupEvent.value, 4,
                             status));
    EnhanceGraphDesc d{};
    d.sourceWidth = iw;
    d.sourceHeight = ih;
    d.workWidth = d.nrWidth = w;
    d.workHeight = d.nrHeight = h;
    d.yuy2Input = yuy2;
    d.liveSource = d.dualGpuCapture = true;
    d.enableSr = d.enableFg = true;
    d.enableNr = nr;
    d.enableNvofStandalone = nr;
    d.videoSrQuality = 16;
    if (nr) {
        d.videoSrQuality = 2;
        d.nrRuntime = engine::NrRuntime::NvidiaOriginal;
        if (!native4k || nr1080) {
            d.nrWidth = iw;
            d.nrHeight = ih;
        }
        d.model.performance = false;
    }
    d.frameGenerationBackend = engine::FrameGenerationBackend::Vfg;
    d.fgMultiplier = 4;
    d.vfgQuality = mixed ? 3 : high ? 2 : 1;
    if (mixed || native4k) {
        d.videoSrQuality = 19;
        d.vfgFlowResolution = 1080;
    }
    d.vfgPerfOptimized = false;
    d.vfgAsyncSubmission = true;
    d.settingsRevision = 57;
    d.runtimeAbsPath = runtime;
    std::cout << std::format("work={}x{} nr={}x{} srQuality={} vfgQuality={} flow={} multiplier={}\n",
                             w, h, nr ? d.nrWidth : 0, nr ? d.nrHeight : 0, d.videoSrQuality,
                             d.vfgQuality, d.vfgFlowResolution, d.fgMultiplier);
    auto why = dual_gpu::ineligible(d);
    if (!why.empty())
        throw std::runtime_error(std::string(why));
    EnhanceGraph graph(context, startup);
    CHECK(graph.initialize(d));
    CHECK(graph.dualGpuActive());
    MarkerCheck marker(context.device(), w, h);
    CHECK(graph.createViews());
    CHECK(graph.warmCapture());
    CHECK(startup.waitIdle());
    CHECK(graph.useRenderRing(ring));
    CHECK(graph.srEnabled() && graph.fgEnabled() && graph.nrEnabled() == nr);
    unsigned generated = 0;
    std::array<EnhanceGraph::FrameOutputs, 2> pending;
    auto inspect = [&](unsigned n) {
        auto &out = pending[n % 2];
        CHECK(!out.passthrough);
        CHECK(out.batch.identity.sourceFrameId == n + 1);
        CHECK(out.batch.identity.settingsRevision == d.settingsRevision);
        CHECK(ring.waitIdle());
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (!graph.resolveGeneration(out)) {
            CHECK(std::chrono::steady_clock::now() < deadline);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        std::cout << std::format("frame={} batch={} evaluated={} reset={} x=", n, out.batch.count,
                                 out.fgEvaluated, out.historyReset);
        CHECK(out.batch.count == (n ? 4u : 1u));
        for (unsigned i = 0; i < out.batch.count; ++i) {
            const auto &frame = out.batch.frames[i];
            CHECK(frame.identity == out.batch.identity);
            CHECK(frame.lease && frame.lease->ready() && frame.lease->texture);
            if (i + 1 == out.batch.count) {
                CHECK(frame.kind == FrameKind::Real);
            } else {
                CHECK(frame.kind == FrameKind::Generated && frame.validity == GenerationValidity::Valid);
                CHECK(frame.subframe == i + 1);
                CHECK(frame.pts100ns == FrameBatch::interpolate(out.batch.a100ns, out.batch.b100ns, i + 1, 4));
                ++generated;
            }
            auto tex = frame.lease->texture.Get();
            auto desc = tex->GetDesc();
            CHECK(desc.Width == w && desc.Height == h && desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM);
            Microsoft::WRL::ComPtr<ID3D12Device> owner;
            CHECK(SUCCEEDED(tex->GetDevice(IID_PPV_ARGS(&owner))));
            CHECK(owner.Get() == context.device());
        }
        marker.verify(ring, out.batch, n);
        out = {};
    };
    for (unsigned n = 0; n <= pairs; ++n) {
        if (n >= 2)
            inspect(n - 2);
        auto input = draw(n, yuy2);
        auto &out = pending[n % 2];
        CHECK(graph.nextFrameSlotAvailable());
        CHECK(graph.process(input.get(), n * 1000. / 60., n == 0, out, n + 1, nullptr, nullptr, false));
    }
    inspect(pairs - 1);
    inspect(pairs);
    CHECK(generated == pairs * 3);
    CHECK(graph.metrics().srEvaluateCount >= pairs + 1);
    if (nr)
        CHECK(graph.metrics().nrEvaluateCount >= pairs + 1);
    if (compare)
        comparePipeline(graph, ring, marker, yuy2, d.settingsRevision, sustained);
    CHECK(SUCCEEDED(context.device()->GetDeviceRemovedReason()));
    graph.shutdown();
    CHECK(ring.waitIdle());
    std::cout << std::format(
        "PASS EnhanceGraph {} SR{} -> transfer -> VFG: {} real + {} generated, max marker error {:.3f} px\n",
        yuy2 ? "YUY2" : "NV12", nr ? "+NR" : "", pairs + 1, generated, marker.maxError);
}
int wmain(int argc, wchar_t **argv) {
    if (argc < 2)
        return 2;
    bool yuy2 = false, nr = false, compare = false, high = false, mixed = false, sustained = false;
    bool native4k = false, nr1080 = false;
    for (int i = 2; i < argc; i++) {
        auto arg = std::wstring_view(argv[i]);
        if (arg == L"--yuy2")
            yuy2 = true;
        else if (arg == L"--nr")
            nr = true;
        else if (arg == L"--pipeline")
            compare = true;
        else if (arg == L"--high")
            high = true;
        else if (arg == L"--mixed1080")
            mixed = true;
        else if (arg == L"--sustained")
            sustained = compare = true;
        else if (arg == L"--native4k")
            native4k = yuy2 = nr = sustained = compare = true;
        else if (arg == L"--nr1080")
            nr1080 = true;
        else
            return 2;
    }
    if ((nr1080 && !native4k) || (native4k && (high || mixed)))
        return 2;
    try {
        CHECK(SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32 |
                                       LOAD_LIBRARY_SEARCH_USER_DIRS));
        verify(yuy2, nr, compare, high, mixed, sustained, native4k, nr1080, argv[1]);
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
