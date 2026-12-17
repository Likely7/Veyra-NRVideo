// SPDX-License-Identifier: GPL-3.0-only
// Test-only GPU readback. Exercise the same packed texture copy used by EnhanceGraph.
#include "veyra/source/CaptureCompressedDecoder.h"
#include "veyra/pipeline/CaptureUploadFrame.h"
#include "MjpegFixture.h"
#include <dxgi1_6.h>
#include <cstdio>
#include <cuda_runtime_api.h>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
using namespace veyra;
namespace {
void check(bool ok) {
    if (!ok)
        throw std::runtime_error("resident decode assertion failed");
}
void hr(HRESULT status) {
    if (FAILED(status))
        throw std::runtime_error("D3D12 failure");
}
void verify(ID3D12Device* d, pipeline::CaptureUploadFrame& frame, unsigned char* expected) {
    constexpr unsigned pitch = 7680, height = 2160;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = 1920;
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
    src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, 1920, height, 1, pitch};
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
        check(abs(int(bytes[i]) - expected[i]) <= 1);
    for (unsigned j = 0; j < 36; ++j)
        for (unsigned x = 0; x < 64; ++x)
            check(!memcmp(frame.proxy + (64 * j + x) * 2, bytes + pitch * (j * height / 36) + 2 * (x * 3840 / 64),
                          2));
    read->Unmap(0, nullptr);
}
void run(ID3D12Device* device) {
    source::CaptureCompressedDecoder cpu, gpu;
    using Hardware = source::CaptureCompressedDecoder::HardwareMode;
    SetEnvironmentVariableW(L"VEYRA_MJPEG_CUDA", L"1");
    SetEnvironmentVariableW(L"VEYRA_MJPEG_BANDS", L"1");
    check(cpu.open(source::CaptureCodec::Mjpeg, 3840, 2160, nullptr, 0, nullptr, nullptr,
                   Hardware::Default, source::MjpegDecoderMode::Stock));
    SetEnvironmentVariableW(L"VEYRA_MJPEG_CUDA", nullptr);
    SetEnvironmentVariableW(L"VEYRA_MJPEG_BANDS", nullptr);
    check(gpu.open(source::CaptureCodec::Mjpeg, 3840, 2160, nullptr, 0, device, nullptr,
                   Hardware::Default, source::MjpegDecoderMode::Gpu));
    auto* target = pipeline::allocCaptureUploadFrame(device, AV_PIX_FMT_YUYV422, 3840, 2160);
    auto* ref = av_frame_alloc();
    check(target && ref);
    ref->format = AV_PIX_FMT_YUYV422;
    ref->width = 3840;
    ref->height = 2160;
    check(av_frame_get_buffer(ref, 256) == 0 && ref->linesize[0] == 7680);
    auto* info = pipeline::captureUploadFrame(target);
    check(info != nullptr);
    auto packet = mjpeg_fixture::frame();
    auto different = packet;
    different[7] = 16; // double the Y DC quantizer on alternate MCU rows
    auto comment = packet;
    comment.insert(comment.begin() + 2, {255, 254, 0, 5, 'a', 'b', 'c'});
    int index = 0;
    for (auto* bytes : {&packet, &packet, &different, &comment, &packet}) {
        pipeline::selectCaptureUploadTarget(*target);
        AVFrame* out = nullptr;
        bool hw = false;
        check(cpu.decode(bytes->data(), bytes->size(), index, ref, &out, hw) && out == ref && !hw);
        check(gpu.decode(bytes->data(), bytes->size(), index, target, &out, hw) && out == target && !hw);
        check(out->pts == index && ref->colorspace == out->colorspace && ref->color_range == out->color_range);
        check(info->proxyValid && info->direct);
        if (index < 3) {
            check(info->residentReady && info->resident && info->pictureValid);
            check(info->pictureRepeat == (index == 1));
            verify(device, *info, ref->data[0]);
        } else
            check(!info->residentReady && !info->pictureValid);
        ++index;
    }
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
            run(d.Get());
            ++count;
        }
        printf("%u adapters passed\n", count);
        return count ? 0 : 77;
    } catch (const std::exception& e) {
        puts(e.what());
        return 1;
    }
}
