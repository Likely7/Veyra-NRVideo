// SPDX-License-Identifier: GPL-3.0-only
// Replay Veyra's decoded 4K RGB10A2 working textures through the AMD VFG backend.
#include "veyra/Log.h"
#include "veyra/FileIdentity.h"
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/pipeline/VfgAmdDmlBackend.h"
#include "veyra/source/MediaFileSource.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace veyra;
using Microsoft::WRL::ComPtr;
using pipeline::VfgAmdDmlBackend;
constexpr unsigned kWidth = 3840, kHeight = 2160, kRowBytes = kWidth * 4;
constexpr size_t kFrameBytes = size_t(kRowBytes) * kHeight;
constexpr auto kFormat = DXGI_FORMAT_R10G10B10A2_UNORM;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct FrameError {
    uint64_t absolute = 0, squared = 0;
    unsigned maximum = 0;
};

FrameError compareRgb10(const uint32_t* actual, const std::vector<uint32_t>& reference) {
    FrameError error;
    for (size_t pixel = 0; pixel < reference.size(); ++pixel) {
        for (unsigned shift : {0u, 10u, 20u}) {
            const int delta = int((actual[pixel] >> shift) & 1023u) - int((reference[pixel] >> shift) & 1023u);
            const unsigned value = unsigned(std::abs(delta));
            error.absolute += value;
            error.squared += value * value;
            error.maximum = std::max(error.maximum, value);
        }
    }
    return error;
}

class ReplayTimer {
public:
    using Clock = std::chrono::steady_clock;
    explicit ReplayTimer(bool paced) {
        if (paced) {
            handle_.reset(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                 TIMER_MODIFY_STATE | SYNCHRONIZE));
            std::cerr << "replay_timer=" << (handle_ ? "high_resolution" : "standard_sleep") << '\n';
        }
    }
    void waitUntil(Clock::time_point deadline) const {
        if (!handle_) {
            std::this_thread::sleep_until(deadline);
            return;
        }
        using TimerTick = std::chrono::duration<LONGLONG, std::ratio<1, 10'000'000>>;
        auto ticks = std::chrono::ceil<TimerTick>(deadline - Clock::now()).count();
        if (ticks <= 0) return;
        LARGE_INTEGER due{};
        due.QuadPart = -ticks;
        require(SetWaitableTimer(handle_.get(), &due, 0, nullptr, nullptr, FALSE) &&
                WaitForSingleObject(handle_.get(), INFINITE) == WAIT_OBJECT_0, "waiting for source PTS");
    }
private:
    std::unique_ptr<void, decltype(&CloseHandle)> handle_{nullptr, &CloseHandle};
};

unsigned number(std::wstring_view input, unsigned low, unsigned high) {
    unsigned value = 0;
    require(!input.empty(), "missing numeric argument");
    for (wchar_t c : input) {
        require(c >= L'0' && c <= L'9' && value <= high, "invalid numeric argument");
        value = value * 10 + unsigned(c - L'0');
    }
    require(value >= low && value <= high, "argument outside supported range");
    return value;
}

pipeline::EnhanceGraphDesc graphDescription(const std::wstring& runtime, unsigned quality,
                                            unsigned flow, unsigned multiplier, engine::FrameGenerationBackend backend) {
    pipeline::EnhanceGraphDesc desc;
    desc.sourceWidth = desc.workWidth = desc.nrWidth = desc.flowWidth = kWidth;
    desc.sourceHeight = desc.workHeight = desc.nrHeight = desc.flowHeight = kHeight;
    desc.enableNr = desc.enableSr = false;
    desc.enableFg = true;
    desc.frameGenerationBackend = backend;
    desc.fgMultiplier = multiplier;
    desc.vfgQuality = quality;
    if (quality == 1) desc.vfgFlowResolution = flow;
    else desc.vfgHighFlowResolution = flow;
    desc.runtimeAbsPath = runtime;
    desc.hdrInput = desc.hdrOutput = true;
    desc.captureBitDepth = 10;
    return desc;
}

struct Replay {
    gfx::D3D12DeviceContext device;
    gfx::CommandSlotRing ring;
    VfgAmdDmlBackend backend;
    Status status;
    unsigned slot = 0;
    UINT64 frequency = 0;
    ComPtr<ID3D12QueryHeap> queries;
    ComPtr<ID3D12Resource> timestamps;
    std::vector<ComPtr<ID3D12Resource>> frames, generated;
    std::array<ComPtr<ID3D12Resource>, 2> history;
    std::array<ComPtr<ID3D12Resource>, 2> streamFrames;
    std::ifstream stream;
    ComPtr<ID3D12Resource> streamStaging;

    ID3D12GraphicsCommandList* next() {
        auto* list = ring.acquireNext(slot, status);
        require(list != nullptr, "acquiring command list");
        return list;
    }

    void submit() { require(ring.submitAndSignal(slot), "submitting command list"); }
    void wait() { require(ring.drainQueue(), "waiting for benchmark sample"); }

    static void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* res,
                           D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {res, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        list->ResourceBarrier(1, &barrier);
    }

    ComPtr<ID3D12Resource> readback(UINT64 bytes) {
        D3D12_HEAP_PROPERTIES props{};
        props.Type = D3D12_HEAP_TYPE_READBACK;
        props.CreationNodeMask = props.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = bytes;
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> result;
        require(SUCCEEDED(device.device()->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &buffer,
                    D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&result))), "allocating readback buffer");
        return result;
    }

    void initializeDevice() {
        gfx::DeviceContextDesc desc;
        desc.requiredVendorId = 0x1002;
        require(device.initialize(desc, status), "creating AMD D3D12 device");
        require(ring.initialize(device.device(), device.directQueue(), device.fence(), device.fenceEvent(), 8, status),
                "initializing queue");
    }

    void initializeBackend(const std::wstring& runtime, unsigned quality, unsigned flow, unsigned multiplier) {
        wchar_t flag[4]{};
        if (GetEnvironmentVariableW(L"VEYRA_BENCH_AMD_GRAPH_SLOTS", flag, 4) == 1 && flag[0] == L'1') {
            for (auto& texture : history) {
                texture = pipeline::makeTexture(device.device(), kWidth, kHeight, kFormat, true);
                require(texture != nullptr, "allocating graph history");
            }
        }
        require(backend.initialize(device, ring.queue(), runtime, kWidth, kHeight, kFormat, multiplier, flow, quality,
                                   {history[0].Get(), history[1].Get()}),
                "initializing Veyra AMD VFG");
        if (history[0]) std::cerr << "shared_graph_history=" << backend.usesGraphInputHistory() << '\n';
        for (unsigned i = 1; i < multiplier; ++i) {
            auto target = pipeline::makeTexture(device.device(), kWidth, kHeight, kFormat, true);
            require(target != nullptr, "allocating generated texture");
            generated.push_back(std::move(target));
        }
        D3D12_QUERY_HEAP_DESC queryDesc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0};
        require(SUCCEEDED(device.device()->CreateQueryHeap(&queryDesc, IID_PPV_ARGS(&queries))) &&
                SUCCEEDED(ring.queue()->GetTimestampFrequency(&frequency)) && frequency, "initializing timestamps");
        timestamps = readback(sizeof(UINT64) * 2);
    }

    void checkRawSize(const std::filesystem::path& path, unsigned count) {
        const auto fileSize = std::filesystem::file_size(path);
        require(fileSize >= kFrameBytes * count && fileSize % kFrameBytes == 0, "expected complete 3840x2160 RGB10A2 frames");
    }

    void uploadFrame(std::ifstream& input, ID3D12Resource* staging, ID3D12Resource* texture) {
        D3D12_RANGE empty{};
        void* ptr = nullptr;
        require(SUCCEEDED(staging->Map(0, &empty, &ptr)), "mapping upload buffer");
        input.read(static_cast<char*>(ptr), kFrameBytes);
        staging->Unmap(0, nullptr);
        require(input.good(), "reading input frame");
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = staging;
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Footprint = {kFormat, kWidth, kHeight, 1, kRowBytes};
        dst.pResource = texture;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        auto* list = next();
        transition(list, texture, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        transition(list, texture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
        submit();
        wait();  // The next CPU upload reuses the staging buffer.
    }

    void upload(const std::filesystem::path& path, unsigned count) {
        std::ifstream input(path, std::ios::binary);
        require(input.good(), "opening RGB10A2 input");
        checkRawSize(path, count);
        auto staging = pipeline::makeUploadBuffer(device.device(), kFrameBytes);
        require(staging != nullptr, "allocating upload buffer");
        for (unsigned i = 0; i < count; ++i) {
            auto texture = pipeline::makeTexture(device.device(), kWidth, kHeight, kFormat, false);
            require(texture != nullptr, "allocating source texture");
            uploadFrame(input, staging.Get(), texture.Get());
            frames.push_back(std::move(texture));
        }
    }

    void openStream(const std::filesystem::path& path, unsigned count) {
        checkRawSize(path, count);
        stream.open(path, std::ios::binary);
        require(stream.good(), "opening streaming RGB10A2 input");
        streamStaging = pipeline::makeUploadBuffer(device.device(), kFrameBytes);
        require(streamStaging != nullptr, "allocating streaming upload buffer");
        for (unsigned i = 0; i < streamFrames.size(); ++i) {
            streamFrames[i] = history[i] ? history[i] : pipeline::makeTexture(device.device(), kWidth, kHeight, kFormat, false);
            require(streamFrames[i] != nullptr, "allocating streaming source texture");
        }
    }

    ID3D12Resource* uploadStreamFrame(unsigned i) {
        if (!i) stream.seekg(0);
        auto* texture = streamFrames[i % streamFrames.size()].Get();
        uploadFrame(stream, streamStaging.Get(), texture);
        return texture;
    }

    void decode(const std::filesystem::path& path, unsigned count, const std::wstring& runtime) {
        source::MediaFileSource source;
        source::SourceOpenDesc open;
        open.path = path.wstring();
        open.preferHardwareDecode = false;
        require(source.open(open), "opening reference video");
        require(source.info().width == kWidth && source.info().height == kHeight, "expected 3840x2160 video");
        pipeline::FramePacket packet;
        const AVFrame* frame = nullptr;
        auto read = [&] {
            require(source.read(packet, &frame) == source::SourceReadStatus::Frame && frame, "reading reference frame");
            require(packet.colorInfo.isHdrPath(), "expected HDR reference video");
        };
        read();
        pipeline::EnhanceGraph graph(device, ring);
        // Use the reference recording's FG graph to obtain the exact real branch.
        // Its intermediate frames are discarded before benchmark initialization.
        const auto desc = graphDescription(runtime, 2, 540, 2, engine::FrameGenerationBackend::AmdVfg);
        require(graph.initialize(desc) && graph.createViews() && graph.amdVfgActive(), "creating reference graph");
        for (unsigned i = 0; i < count; ++i) {
            if (i) read();
            pipeline::EnhanceGraph::FrameOutputs out;
            require(graph.process(frame, packet.pts.toDouble() * 1000.0, i == 0, out, packet.sequence,
                                  &packet.colorInfo), "converting reference video");
            ID3D12Resource* src = nullptr;
            for (unsigned j = 0; j < out.batch.count; ++j) {
                const auto& item = out.batch.frames[j];
                if (item.kind == pipeline::FrameKind::Real) {
                    require(!src && item.lease, "expected one real working texture");
                    src = item.lease->texture.Get();
                }
            }
            require(src && src->GetDesc().Format == kFormat, "expected RGB10A2 working texture");
            auto owned = pipeline::makeTexture(device.device(), kWidth, kHeight, kFormat, false);
            require(owned != nullptr, "allocating decoded frame");
            auto* list = next();
            transition(list, src, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
            transition(list, owned.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(owned.Get(), src);
            transition(list, src, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
            transition(list, owned.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
            submit();
            wait();
            frames.push_back(std::move(owned));
        }
    }

    void runVideoGraph(const std::filesystem::path& path, const pipeline::EnhanceGraphDesc& desc,
                       unsigned count, unsigned warmFrames, bool paced) {
        using Clock = std::chrono::steady_clock;
        using Stage = diagnostics::GpuStage;
        source::MediaFileSource source;
        source::SourceOpenDesc open;
        open.path = path.wstring();
        open.preferHardwareDecode = false;
        require(source.open(open) && source.info().width == kWidth && source.info().height == kHeight,
                "opening 4K recording");
        pipeline::EnhanceGraph graph(device, ring);
        require(graph.initialize(desc) && graph.createViews() && graph.amdVfgActive(), "creating AMD file playback graph");
        Logger::instance().closeFile();
        graph.recordGpuTimings();
        auto printCalibration = [&](const char* label) {
            UINT64 gpu = 0, qpc = 0, gpuHz = 0;
            LARGE_INTEGER qpcHz{};
            if (SUCCEEDED(ring.queue()->GetClockCalibration(&gpu, &qpc)) &&
                SUCCEEDED(ring.queue()->GetTimestampFrequency(&gpuHz)) && QueryPerformanceFrequency(&qpcHz))
                std::cerr << label << " gpu=" << gpu << " qpc=" << qpc << " gpu_hz=" << gpuHz << " qpc_hz=" << qpcHz.QuadPart << '\n';
        };
        printCalibration("clock_start");
        struct Sample {
            unsigned generated = 0;
            double ptsMs = 0, arrivalMs = 0;
            diagnostics::GpuSample timing;
        };
        std::vector<Sample> samples(count);
        std::deque<pipeline::EnhanceGraph::FrameOutputs> pending;
        auto collect = [&] {
            for (const auto& timing : graph.takeGpuTimings())
                samples.at(timing.identity.sourceFrameId - 1).timing = timing.gpu[size_t(Stage::FgBatch)];
            while (!pending.empty() && pending.front().gpuComplete()) {
                auto& batch = pending.front();
                require(graph.resolveGeneration(batch), "resolving file playback outputs");
                auto& sample = samples.at(batch.batch.identity.sourceFrameId - 1);
                unsigned real = 0;
                for (unsigned j = 0; j < batch.batch.count; ++j) {
                    const auto& frame = batch.batch.frames[j];
                    if (frame.kind == pipeline::FrameKind::Real) {
                        require(frame.lease && frame.lease->texture->GetDesc().Format == kFormat, "checking working format");
                        ++real;
                    } else if (frame.kind == pipeline::FrameKind::Generated) {
                        require(frame.validity == pipeline::GenerationValidity::Valid && frame.lease &&
                                frame.subframe == sample.generated + 1, "checking generated frame status and order");
                        ++sample.generated;
                    }
                }
                require(real == 1, "checking real frame count");
                pending.pop_front();
            }
        };
        ReplayTimer timer(paced);
        Clock::time_point epoch, previousArrival;
        Clock::duration scheduleOffset{};
        const auto ms = [](double value) {
            return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(value));
        };
        for (unsigned i = 0; i < count; ++i) {
            pipeline::FramePacket packet;
            const AVFrame* frame = nullptr;
            require(source.read(packet, &frame) == source::SourceReadStatus::Frame && frame && packet.colorInfo.isHdrPath(),
                    "decoding HDR input");
            auto& sample = samples[i];
            sample.ptsMs = packet.pts.toDouble() * 1000.0;
            require(!i || sample.ptsMs > samples[i - 1].ptsMs, "checking source timestamps");
            if (!i) epoch = Clock::now();
            collect();
            if (!graph.nextFrameSlotAvailable()) { wait(); collect(); }
            require(graph.nextFrameSlotAvailable(), "retiring prior frame lease");
            if (paced) {
                const auto base = epoch + ms(sample.ptsMs - samples.front().ptsMs);
                if (i && i == warmFrames) {
                    // First-use GPU compilation can delay warmup. Begin the measurement at
                    // source cadence without compressing later intervals to catch up.
                    scheduleOffset = std::max({base, Clock::now(), previousArrival + ms(sample.ptsMs - samples[i - 1].ptsMs)}) - base;
                    std::cerr << "post_warmup_offset_ms=" << std::chrono::duration<double, std::milli>(scheduleOffset).count() << '\n';
                }
                timer.waitUntil(base + scheduleOffset);
            }
            previousArrival = Clock::now();
            sample.arrivalMs = std::chrono::duration<double, std::milli>(previousArrival - epoch).count();
            auto& result = pending.emplace_back();
            require(graph.process(frame, sample.ptsMs, !i, result, i + 1, &packet.colorInfo), "executing file playback graph");
        }
        wait();
        collect();
        require(pending.empty(), "retiring all generated frames");
        printCalibration("clock_end");
        std::cout << "frame generated gpu_ms pts_ms arrival_ms gpu_begin gpu_end gpu_frequency\n" << std::fixed << std::setprecision(6);
        for (unsigned i = warmFrames; i < count; ++i) {
            const auto& s = samples[i];
            require(s.generated == desc.fgMultiplier - 1 && s.timing.state == diagnostics::SampleState::Measured &&
                    s.timing.milliseconds.value_or(0) > 0, "checking generated frame count and FG batch GPU timestamp");
            std::cout << i << ' ' << s.generated << ' ' << *s.timing.milliseconds << ' ' << s.ptsMs << ' '
                      << s.arrivalMs << ' ' << s.timing.begin << ' ' << s.timing.end << ' ' << s.timing.frequency << '\n';
        }
        std::cerr << "pairs=" << count - warmFrames << " generated=" << (count - warmFrames) * (desc.fgMultiplier - 1)
                  << " measured_input_hz=" << 1000.0 * (count - warmFrames - 1) / (samples.back().arrivalMs - samples[warmFrames].arrivalMs) << '\n';
    }

    void readWorkingTexture(ID3D12Resource* texture, ID3D12Resource* buffer) {
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = texture;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = buffer;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint = {kFormat, kWidth, kHeight, 1, kRowBytes};
        auto* list = next();
        transition(list, texture, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        transition(list, texture, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
        submit();
        wait();
    }

    void verifyInput(const std::filesystem::path& path, unsigned count) {
        std::ifstream reference(path, std::ios::binary);
        require(reference.good(), "opening expected working textures");
        auto buffer = readback(kFrameBytes);
        std::vector<char> expected(kFrameBytes);
        for (unsigned i = 0; i < count; ++i) {
            reference.read(expected.data(), kFrameBytes);
            require(reference.good(), "reading expected working texture");
            readWorkingTexture(stream.is_open() ? uploadStreamFrame(i) : frames.at(i).Get(), buffer.Get());
            void* mapped = nullptr;
            D3D12_RANGE read{0, kFrameBytes}, unchanged{};
            require(SUCCEEDED(buffer->Map(0, &read, &mapped)), "reading working texture");
            const bool equal = std::memcmp(mapped, expected.data(), kFrameBytes) == 0;
            if (!equal) {
                size_t changed = 0, first = 0;
                uint32_t actualPixel = 0, expectedPixel = 0;
                const auto* actual = static_cast<const uint32_t*>(mapped);
                for (size_t pixel = 0; pixel < kWidth * kHeight; ++pixel) {
                    uint32_t wanted;
                    std::memcpy(&wanted, expected.data() + pixel * sizeof(wanted), sizeof(wanted));
                    if (actual[pixel] == wanted) continue;
                    if (changed++ == 0) { first = pixel; expectedPixel = wanted; actualPixel = actual[pixel]; }
                }
                std::cerr << "frame=" << i << " changed_pixels=" << changed << " first_xy=" << first % kWidth
                          << ',' << first / kWidth << " expected_rgb10a2=" << std::hex << expectedPixel
                          << " actual_rgb10a2=" << actualPixel << std::dec << '\n';
            }
            buffer->Unmap(0, &unchanged);
            if (!equal) throw std::runtime_error("checking working texture " + std::to_string(i));
        }
        std::cerr << "verified_working_frames=" << count << '\n';
    }

    void runHeldout(const std::filesystem::path& path, unsigned multiplier, std::wstring_view action,
                    const std::filesystem::path& referencePath) {
        constexpr std::array<unsigned, 4> offsets{0, 140, 280, 420};
        constexpr unsigned pairsPerClip = 4;
        openStream(path, offsets.back() + pairsPerClip * multiplier + 1);
        auto buffer = readback(kFrameBytes);
        std::vector<uint32_t> truth(kWidth * kHeight);
        std::ofstream save;
        std::ifstream compare;
        std::vector<uint32_t> original;
        if (action == L"--save-reference") {
            require(!std::filesystem::exists(referencePath), "reference destination already exists");
            save.open(referencePath, std::ios::binary);
            require(save.good(), "opening generated reference destination");
        } else if (action == L"--compare-reference") {
            const auto count = offsets.size() * pairsPerClip * (multiplier - 1);
            require(std::filesystem::file_size(referencePath) == count * kFrameBytes, "checking generated reference size");
            compare.open(referencePath, std::ios::binary);
            require(compare.good(), "opening generated reference");
            original.resize(kWidth * kHeight);
        }
        std::cout << "left right target phase samples absolute_error squared_error max_error sha256";
        if (compare.is_open()) std::cout << " reference_absolute_error reference_squared_error reference_max_error reference_sha256";
        std::cout << '\n';
        for (unsigned start : offsets) {
            for (unsigned i = 0; i <= pairsPerClip; ++i) {
                const unsigned right = start + i * multiplier;
                stream.seekg(std::streamoff(kFrameBytes) * right);
                auto* input = streamFrames[i % 2].Get();
                uploadFrame(stream, streamStaging.Get(), input);
                runPair(i, multiplier, input);
                if (!i) continue;
                const unsigned left = right - multiplier;
                for (unsigned phase = 1; phase < multiplier; ++phase) {
                    const unsigned target = left + phase;
                    stream.seekg(std::streamoff(kFrameBytes) * target);
                    stream.read(reinterpret_cast<char*>(truth.data()), kFrameBytes);
                    require(stream.good(), "reading held-out video frame");
                    readWorkingTexture(generated[phase - 1].Get(), buffer.Get());
                    D3D12_RANGE read{0, kFrameBytes}, unchanged{};
                    void* mapped = nullptr;
                    require(SUCCEEDED(buffer->Map(0, &read, &mapped)), "mapping generated video frame");
                    const auto* actual = static_cast<const uint32_t*>(mapped);
                    const auto error = compareRgb10(actual, truth);
                    const auto hash = sha256Hex(static_cast<const uint8_t*>(mapped), kFrameBytes);
                    require(hash.size() == 64, "hashing generated frame");
                    std::cout << left << ' ' << right << ' ' << target << ' ' << phase << ' ' << 3 * truth.size()
                              << ' ' << error.absolute << ' ' << error.squared << ' ' << error.maximum << ' ' << hash;
                    if (save.is_open()) {
                        save.write(static_cast<const char*>(mapped), kFrameBytes);
                        require(save.good(), "writing generated reference frame");
                    } else if (compare.is_open()) {
                        compare.read(reinterpret_cast<char*>(original.data()), kFrameBytes);
                        require(compare.good(), "reading generated reference frame");
                        const auto diff = compareRgb10(actual, original);
                        const auto referenceHash = sha256Hex(reinterpret_cast<const uint8_t*>(original.data()), kFrameBytes);
                        require(referenceHash.size() == 64, "hashing generated reference frame");
                        std::cout << ' ' << diff.absolute << ' ' << diff.squared << ' ' << diff.maximum << ' ' << referenceHash;
                    }
                    buffer->Unmap(0, &unchanged);
                    std::cout << '\n';
                }
            }
        }
        if (save.is_open()) {
            save.close();
            require(save.good(), "finishing generated reference file");
        }
    }

    double runPair(unsigned i, unsigned multiplier, ID3D12Resource* source = nullptr) {
        const unsigned parity = i % 2;
        if (!source) source = stream.is_open() ? uploadStreamFrame(i) : frames.at(i).Get();
        auto* list = next();
        if (history[parity] && source != history[parity].Get()) {
            // Reproduce the two destinations that EnhanceGraph writes before FG.
            // Both A/B paths use the same producer step outside the timing span.
            auto* destination = history[parity].Get();
            transition(list, source, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
            transition(list, destination, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(destination, source);
            transition(list, source, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
            transition(list, destination, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
            submit();
            wait();
            list = next();
            source = destination;
        }
        auto historyState = [&](D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
            for (const auto& texture : history) transition(list, texture.Get(), from, to);
        };
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        const bool shared = backend.usesGraphInputHistory();
        if (shared) historyState(D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        else transition(list, source, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
        require(backend.capture(list, source, parity, i ? VfgAmdDmlBackend::CaptureMode::ComparePair :
                                                       VfgAmdDmlBackend::CaptureMode::ResetPair), "capturing source");
        if (shared) historyState(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
        else transition(list, source, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
        submit();
        if (!i) return 0;
        for (unsigned j = 1; j < multiplier; ++j) {
            require(backend.generate(parity, j, multiplier, false), "generating intermediate frame");
            list = next();
            auto* target = generated[j - 1].Get();
            transition(list, target, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if (shared) historyState(D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            require(backend.copyOutput(list, target, parity, false), "writing intermediate frame");
            if (shared) historyState(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
            if (j + 1 == multiplier) {
                list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
                list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, timestamps.Get(), 0);
            }
            transition(list, target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
            submit();
        }
        wait();
        void* mapped = nullptr;
        D3D12_RANGE read{0, 2 * sizeof(UINT64)}, unchanged{};
        require(SUCCEEDED(timestamps->Map(0, &read, &mapped)), "reading timestamp pair");
        const auto* ticks = static_cast<const UINT64*>(mapped);
        auto begin = ticks[0], end = ticks[1];
        timestamps->Unmap(0, &unchanged);
        require(end > begin, "incomplete timestamp pair");
        return double(end - begin) * 1000.0 / double(frequency);
    }
};
} // namespace

int wmain(int argc, wchar_t** argv) {
    const bool pacedGraph = argc > 1 && std::wstring_view(argv[1]) == L"--graph";
    const bool videoGraph = pacedGraph || (argc > 1 && std::wstring_view(argv[1]) == L"--graph-unpaced");
    const bool heldout = argc > 1 && std::wstring_view(argv[1]) == L"--quality";
    if (videoGraph || heldout) { --argc; ++argv; }
    if (argc < 6 || argc > (heldout || videoGraph ? 8 : 9) ||
        (heldout && argc != 6 && (argc != 8 || (std::wstring_view(argv[6]) != L"--save-reference" &&
                                                std::wstring_view(argv[6]) != L"--compare-reference")))) {
        std::wcerr << L"Usage: veyra_amd_vfg_replay_bench <runtime-dir> <4k-hdr-video | 4k.rgb10a2> "
                      L"<quality 1|2> <flow-short-edge> <multiplier 2|3|4> [frames=80] [warmup-passes=4] "
                      L"[expected-working-frames.rgb10a2]\n";
        std::wcerr << L"For two-texture RGB10A2 replay set VEYRA_BENCH_AMD_STREAM_HZ to 0 (unpaced) or the input rate.\n";
        std::wcerr << L"For held-out PS5 frames: --quality <runtime-dir> <4k.rgb10a2> <quality> <flow-short-edge> <multiplier> "
                      L"[--save-reference file | --compare-reference file]\n";
        std::wcerr << L"For the full file playback graph: --graph | --graph-unpaced <runtime-dir> <4k-hdr-video> "
                      L"<quality> <flow-short-edge> <multiplier> [frames=160] [warmup-frames=20]\n";
        return 2;
    }
    try {
        const auto quality = number(argv[3], 1, 2), flow = number(argv[4], 384, 1080);
        const auto multiplier = number(argv[5], 2, 4);
        const auto count = !heldout && argc >= 7 ? number(argv[6], videoGraph ? 24 : 12, videoGraph ? 450 : 100) : (videoGraph ? 160 : 80);
        const auto warm = !heldout && argc >= 8 ? number(argv[7], videoGraph ? 1 : 0, videoGraph ? count - 2 : 24) : (videoGraph ? 20 : 4);
        require(quality == 1 ? engine::validVfgMediumFlowResolution(flow) : engine::validVfgHighFlowResolution(flow),
                "flow resolution unavailable for this quality");
        Logger::instance().setConsoleEnabled(false);
        std::array<wchar_t, 32768> initLog{};
        const DWORD logLength = GetEnvironmentVariableW(L"VEYRA_BENCH_AMD_INIT_LOG", initLog.data(), DWORD(initLog.size()));
        if (logLength) {
            require(logLength < initLog.size() && Logger::instance().openFile(initLog.data()), "opening initialization log");
        }
        Replay replay;
        replay.initializeDevice();
        const auto runtime = std::filesystem::absolute(argv[1]).lexically_normal().wstring();
        const std::filesystem::path input = argv[2];
        if (heldout) {
            require(_wcsicmp(input.extension().c_str(), L".rgb10a2") == 0, "held-out quality requires frozen RGB10A2 working frames");
            replay.initializeBackend(runtime, quality, flow, multiplier);
            if (logLength) Logger::instance().closeFile();
            replay.runHeldout(input, multiplier, argc == 8 ? argv[6] : L"", argc == 8 ? argv[7] : L"");
            return 0;
        }
        if (videoGraph) {
            // Unified VFG selects the DirectML implementation on this AMD device for both quality tiers.
            replay.runVideoGraph(input, graphDescription(runtime, quality, flow, multiplier, engine::FrameGenerationBackend::Vfg),
                                 count, warm, pacedGraph);
            return 0;
        }
        wchar_t rateText[8]{};
        const auto rateLength = GetEnvironmentVariableW(L"VEYRA_BENCH_AMD_STREAM_HZ", rateText, 8);
        require(rateLength < 8, "invalid streaming rate");
        const auto rate = rateLength ? number(rateText, 0, 240) : 0;
        if (rateLength) {
            require(input.extension() == L".rgb10a2", "stream mode requires frozen RGB10A2 working frames");
            replay.initializeBackend(runtime, quality, flow, multiplier);
            replay.openStream(input, count);
            if (argc == 9) replay.verifyInput(argv[8], count);
            std::cerr << "stream_input_slots=2 requested_hz=" << rate << '\n';
        } else {
            if (input.extension() == L".rgb10a2") replay.upload(input, count);
            else replay.decode(input, count, runtime);
            if (argc == 9) replay.verifyInput(argv[8], count);
            replay.initializeBackend(runtime, quality, flow, multiplier);
        }
        if (logLength) Logger::instance().closeFile();
        std::vector<double> measured;
        std::cout << "frame generated gpu_ms\n" << std::fixed << std::setprecision(5);
        ReplayTimer timer(rate != 0);
        for (unsigned pass = 0; pass <= warm; ++pass) {
            const auto epoch = std::chrono::steady_clock::now();
            std::chrono::steady_clock::time_point firstMeasured{};
            for (unsigned i = 0; i < count; ++i) {
                if (rate) timer.waitUntil(epoch + std::chrono::duration_cast<ReplayTimer::Clock::duration>(
                                              std::chrono::duration<double>(double(i) / rate)));
                const auto arrival = std::chrono::steady_clock::now();
                if (pass == warm && i == 10) firstMeasured = arrival;
                if (rateLength && pass == warm && i + 1 == count) {
                    const double seconds = std::chrono::duration<double>(arrival - firstMeasured).count();
                    std::cerr << "measured_input_hz=" << (i - 10) / seconds << '\n';
                }
                const double ms = replay.runPair(i, multiplier);
                if (pass == warm && i > 10) {
                    measured.push_back(ms);
                    std::cout << i << ' ' << (multiplier - 1) << ' ' << ms << '\n';
                }
            }
        }
        std::sort(measured.begin(), measured.end());
        const auto n = measured.size();
        std::cerr << "pairs=" << n << " generated=" << n * (multiplier - 1)
                  << " p50_ms=" << (measured[(n - 1) / 2] + measured[n / 2]) / 2
                  << " p95_ms=" << measured[size_t(std::ceil(double(n) * 0.95)) - 1] << '\n';
    } catch (const std::exception& error) {
        std::cerr << "AMD VFG replay failed while " << error.what() << '\n';
        return 1;
    }
    return 0;
}
