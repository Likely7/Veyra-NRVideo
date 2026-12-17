// SPDX-License-Identifier: GPL-3.0-only
// Test-only GPU readback. Exercise the same packed texture copy used by EnhanceGraph.
#include "veyra/source/CaptureCompressedDecoder.h"
#include "veyra/pipeline/CaptureUploadFrame.h"
#include "MjpegDetail.h"
#include "../../src/source/CaptureMjpegTargets.h"
#include <thread>
#include <dxgi1_6.h>
#include <cstdio>
#include <cuda_runtime_api.h>
#include <stdexcept>
#include <source_location>
#include <string>

using Microsoft::WRL::ComPtr;
using namespace veyra;
namespace {
void check(bool ok, std::source_location here = std::source_location::current()) {
    if (!ok)
        throw std::runtime_error("resident decode assertion failed at line " + std::to_string(here.line()));
}
void hr(HRESULT status) {
    if (FAILED(status))
        throw std::runtime_error("D3D12 failure");
}
void verify(ID3D12Device* d, pipeline::CaptureUploadFrame& frame, unsigned char* expected) {
    const unsigned pitch = frame.pitch, height = frame.height, width = frame.width;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width / 2;
    desc.Height = height;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.MipLevels = 1;
    desc.DepthOrArraySize = 1;
    desc.SampleDesc.Count = 1;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> tex, read;
    hr(d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                  IID_PPV_ARGS(&tex)));
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = pitch * height;
    desc.Height = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr(d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                  IID_PPV_ARGS(&read)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    hr(d->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> a;
    ComPtr<ID3D12GraphicsCommandList> list;
    hr(d->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&a)));
    hr(d->CreateCommandList(0, q.Type, a.Get(), nullptr, IID_PPV_ARGS(&list)));
    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    src.pResource = frame.resident.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, width / 2, height, 1, pitch};
    dst.pResource = tex.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {tex.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1, &barrier);
    src.pResource = read.Get();
    list->CopyTextureRegion(&src, 0, 0, 0, &dst, nullptr);
    hr(list->Close());
    ComPtr<ID3D12Fence> fence;
    hr(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    ID3D12CommandList* cmds[] = {list.Get()};
    queue->ExecuteCommandLists(1, cmds);
    frame.gpuRead(fence.Get(), 1);
    hr(queue->Signal(fence.Get(), 1));
    hr(fence->SetEventOnCompletion(1, nullptr));
    check(!frame.gpuBusy() && fence->GetCompletedValue() == 1);
    void* data = nullptr;
    hr(read->Map(0, nullptr, &data));
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (unsigned i = 0; i < pitch * height; ++i)
        if (i % pitch < width * 2 && abs(int(bytes[i]) - expected[i]) > 1) {
            printf("Picture %llu byte %u CUDA=%u expected=%u\n", (unsigned long long)frame.pictureId, i, bytes[i], expected[i]);
            check(false);
        }
    for (unsigned j = 0; j < 36; ++j)
        for (unsigned x = 0; x < 64; ++x)
            check(!memcmp(frame.proxy + (64 * j + x) * 2, bytes + pitch * (j * height / 36) + 2 * (x * width / 64),
                          2));
    read->Unmap(0, nullptr);
}
void run(ID3D12Device* device, int width, int height) {
    const int pitch = (width * 2 + 255) & ~255;
    source::CaptureCompressedDecoder cpu, gpu;
    using Hardware = source::CaptureCompressedDecoder::HardwareMode;
    SetEnvironmentVariableW(L"VEYRA_MJPEG_CUDA", L"1");
    SetEnvironmentVariableW(L"VEYRA_MJPEG_BANDS", L"1");
    check(cpu.open(source::CaptureCodec::Mjpeg, width, height, nullptr, 0, nullptr, nullptr,
                   Hardware::Default, source::MjpegDecoderMode::Stock));
    SetEnvironmentVariableW(L"VEYRA_MJPEG_CUDA", nullptr);
    SetEnvironmentVariableW(L"VEYRA_MJPEG_BANDS", nullptr);
    check(gpu.open(source::CaptureCodec::Mjpeg, width, height, nullptr, 0, device, nullptr,
                   Hardware::Default, source::MjpegDecoderMode::Gpu));
    auto* target = pipeline::allocCaptureUploadFrame(device, AV_PIX_FMT_YUYV422, width, height);
    auto* ref = av_frame_alloc();
    check(target && ref);
    ref->format = AV_PIX_FMT_YUYV422;
    ref->width = width;
    ref->height = height;
    check(av_frame_get_buffer(ref, 256) == 0 && ref->linesize[0] == pitch);
    auto* info = pipeline::captureUploadFrame(target);
    check(info != nullptr);
    using Mode = source::MjpegDecoderMode;
    auto packet = mjpeg_fixture::detail(width, height);
    auto different = mjpeg_fixture::detail(width, height, 12);
    auto comment = mjpeg_fixture::detail(width, height, 16);
    comment.insert(comment.begin() + 2, {255, 254, 0, 5, 'a', 'b', 'c'});
    int index = 0;
    auto decode = [&](AVFrame* dst, const auto& bytes, Mode expected) {
        AVFrame* out = nullptr;
        bool hw = false;
        check(cpu.decode(bytes.data(), bytes.size(), index, ref, &out, hw) && out == ref && !hw);
        check(gpu.decode(bytes.data(), bytes.size(), index, dst, &out, hw) && out == dst && !hw);
        check(out->pts == index && ref->colorspace == out->colorspace && ref->color_range == out->color_range);
        check(gpu.mjpegBackend() == expected);
        auto* upload = pipeline::captureUploadFrame(dst);
        if (expected == Mode::Gpu) {
            check(upload->residentReady && upload->resident && upload->pictureValid && upload->proxyValid);
            verify(device, *upload, ref->data[0]);
        } else {
            check(!upload->residentReady && !upload->pictureValid);
            check(dst->linesize[0] == pitch);
            for (int row = 0; row < height; ++row)
                check(!memcmp(dst->data[0] + row * pitch, ref->data[0] + row * pitch, width * 2));
        }
        ++index;
    };

    // A kept picture is cloned for pause. A skipped duplicate returns its
    // predecessor to the free list, but it must stay pinned across regrade.
    auto* spare = pipeline::allocCaptureUploadFrame(device, AV_PIX_FMT_YUYV422, width, height);
    check(spare != nullptr);
    decode(target, packet, Mode::Gpu);
    const auto firstId = info->pictureId;
    auto* cached = av_frame_clone(target);
    check(cached != nullptr);
    std::vector<uint8_t> firstPixels(ref->data[0], ref->data[0] + pitch * height);
    decode(spare, packet, Mode::Gpu);
    check(pipeline::captureUploadFrame(spare)->pictureRepeat);
    std::vector<AVFrame*> pool{spare, target};
    check(source::takeMjpegTarget(pool) == spare && !source::takeMjpegTarget(pool));
    decode(spare, different, Mode::Gpu);
    check(!pipeline::captureUploadFrame(spare)->pictureRepeat);
    check(cached->pts == 0 && pipeline::captureUploadFrame(cached)->pictureId == firstId);
    verify(device, *pipeline::captureUploadFrame(cached), firstPixels.data());
    av_frame_free(&cached);
    check(source::takeMjpegTarget(pool) == target && pool.empty());

    // One blocked fence must not retire CUDA or compare against stale history.
    ComPtr<ID3D12Fence> hold;
    hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&hold)));
    info->gpuRead(hold.Get(), 1);
    pool = {spare, target};
    check(source::takeMjpegTarget(pool) == spare && source::takeMjpegTarget(pool) == target);
    decode(target, packet, std::thread::hardware_concurrency() >= 4 ? Mode::CpuFast : Mode::Stock);
    check(!info->direct && info->gpuBusy());
    hr(hold->Signal(1));
    decode(target, different, Mode::Gpu);
    check(!info->pictureRepeat && info->pictureId > pipeline::captureUploadFrame(spare)->pictureId);
    decode(target, different, Mode::Gpu);
    check(info->pictureRepeat);

    // No caller-side reset between packets. A real format failure must
    // publish the changed software pixels and clear all resident metadata.
    const auto beforeResync = info->pictureId;
    decode(target, comment, Mode::Stock);
    decode(target, comment, Mode::Stock);
    decode(target, different, Mode::Gpu);
    check(!info->pictureRepeat && info->pictureId > beforeResync);
    decode(target, different, Mode::Gpu);
    check(info->pictureRepeat);
    // A restarted encoder can supply a different valid set of Huffman tables.
    if (width == 1280) {
        auto swapped = mjpeg_fixture::detail(width, height, 8, true);
        auto truncated = swapped;
        truncated.resize(truncated.size() / 2);
        truncated.insert(truncated.end(), {255, 217});
        AVFrame* out = nullptr;
        bool hw = false;
        gpu.decode(truncated.data(), truncated.size(), index, target, &out, hw);
        check(!info->residentReady);
        decode(target, swapped, Mode::Gpu);
        check(!info->pictureRepeat);
        decode(target, packet, Mode::Gpu);
        check(info->pictureRepeat);
    }
    // Exaggerating the stuffed AC coefficient exceeds the 8-bit transform
    // range. A resident result would disagree with the software IDCT.
    gpu.close();
    check(gpu.open(source::CaptureCodec::Mjpeg, width, height, nullptr, 0, device, nullptr,
                   Hardware::Default, Mode::Gpu));
    decode(target, packet, Mode::Gpu);
    auto extreme = different;
    extreme[8] = 12;
    decode(target, extreme, std::thread::hardware_concurrency() >= 4 ? Mode::CpuFast : Mode::Stock);
    decode(target, packet, Mode::Gpu);
    check(!info->pictureRepeat);
    av_frame_free(&spare);
    gpu.close();
    cpu.close();
    av_frame_free(&target);
    av_frame_free(&ref);
}
} // namespace
int main() {
    try {
        ComPtr<IDXGIFactory4> factory;
        hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        unsigned count = 0;
        for (unsigned i = 0;; ++i) {
            ComPtr<IDXGIAdapter1> adapter;
            if (FAILED(factory->EnumAdapters1(i, &adapter)))
                break;
            DXGI_ADAPTER_DESC1 desc{};
            hr(adapter->GetDesc1(&desc));
            if (desc.VendorId != 0x10DE)
                continue;
            int n = 0;
            bool match = false;
            if (cudaGetDeviceCount(&n) != cudaSuccess)
                n = 0;
            for (int k = 0; k < n; k++) {
                cudaDeviceProp props{};
                if (cudaGetDeviceProperties(&props, k) == cudaSuccess && props.major >= 8 &&
                    !memcmp(props.luid, &desc.AdapterLuid, sizeof(desc.AdapterLuid)))
                    match = true;
            }
            if (!match) {
                printf("Skipping %ls with no eligible CUDA LUID (%08x)\n", desc.Description,
                       desc.AdapterLuid.LowPart);
                continue;
            }
            ComPtr<ID3D12Device> d;
            if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&d))))
                continue;
            printf("Testing %ls\n", desc.Description);
            for (auto [width, height] : mjpeg_fixture::testSizes) {
                printf("CUDA %dx%d\n", width, height);
                run(d.Get(), width, height);
            }
            ++count;
        }
        printf("%u adapters passed\n", count);
        return count ? 0 : 77;
    } catch (const std::exception& e) {
        puts(e.what());
        return 1;
    }
}
