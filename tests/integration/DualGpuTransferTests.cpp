// Standalone Windows test. No player, model DLLs, capture card or desktop required.
#include "veyra/gfx/DualGpuTransfer.h"

#include <dxgi1_6.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;
using veyra::gfx::DualGpuTransfer;
void check(HRESULT hr, int line) {
    if (FAILED(hr)) {
        std::fprintf(stderr, "failure line %d, HRESULT 0x%08X\n", line, static_cast<unsigned>(hr));
        throw hr;
    }
}
#define HR_CALL(call) check((call), __LINE__)
#define MUST(test) check((test) ? S_OK : E_FAIL, __LINE__)
using Device = ID3D12Device;
using Queue = ID3D12CommandQueue;
using Resource = ID3D12Resource;
constexpr auto rgba = DXGI_FORMAT_R8G8B8A8_UNORM;
ComPtr<Queue> createQueue(Device* dev, D3D12_COMMAND_LIST_TYPE type) {
    D3D12_COMMAND_QUEUE_DESC d{};
    d.Type = type;
    ComPtr<Queue> q;
    HR_CALL(dev->CreateCommandQueue(&d, IID_PPV_ARGS(&q)));
    return q;
}
void finish(Device* dev, Queue* q) {
    ComPtr<ID3D12Fence> f;
    HR_CALL(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&f)));
    HR_CALL(q->Signal(f.Get(), 1));
    HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    MUST(e);
    const HRESULT hr = f->SetEventOnCompletion(1, e);
    const DWORD result = SUCCEEDED(hr) ? WaitForSingleObject(e, 5000) : WAIT_FAILED;
    CloseHandle(e);
    MUST(result == WAIT_OBJECT_0 && f->GetCompletedValue() == 1);
}
ComPtr<Resource> resource(Device* dev, const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE type) {
    D3D12_HEAP_PROPERTIES props{};
    props.Type = type;
    props.CreationNodeMask = props.VisibleNodeMask = 1;
    const auto state = type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ :
                       type == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST :
                       D3D12_RESOURCE_STATE_COMMON;
    ComPtr<Resource> result;
    HR_CALL(dev->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                         IID_PPV_ARGS(&result)));
    return result;
}
// The upload/readback passes intentionally use the application's queue, so
// source and destination ordering is exercised without CPU waits between pairs.
struct Stage {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> commands;
    ComPtr<Resource> buffer;
    void submit(Device* dev, Queue* queue, Resource* texture, D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp,
                bool upload) {
        const auto type = queue->GetDesc().Type;
        HR_CALL(dev->CreateCommandAllocator(type, IID_PPV_ARGS(&allocator)));
        HR_CALL(dev->CreateCommandList(0, type, allocator.Get(), nullptr, IID_PPV_ARGS(&commands)));
        D3D12_TEXTURE_COPY_LOCATION image{}, linear{};
        image.pResource = texture;
        image.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        linear.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        linear.pResource = buffer.Get();
        linear.PlacedFootprint = fp;
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = texture;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
        barrier.Transition.StateAfter = upload ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE;
        commands->ResourceBarrier(1, &barrier);
        commands->CopyTextureRegion(upload ? &image : &linear, 0, 0, 0, upload ? &linear : &image, nullptr);
        barrier.Transition.StateBefore = barrier.Transition.StateAfter;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
        commands->ResourceBarrier(1, &barrier);
        HR_CALL(commands->Close());
        ID3D12CommandList* list[]{commands.Get()};
        queue->ExecuteCommandLists(1, list);
    }
};

void run(Device* src, Device* dst, UINT w, UINT h, DXGI_FORMAT format) {
    D3D12_RESOURCE_DESC tex{};
    tex.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex.Width = w;
    tex.Height = h;
    tex.DepthOrArraySize = tex.MipLevels = 1;
    tex.SampleDesc.Count = 1;
    tex.Format = format;
    tex.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    src->GetCopyableFootprints(&tex, 0, 1, 0, &fp, nullptr, nullptr, nullptr);
    const auto pitch = fp.Footprint.RowPitch;
    const auto size = UINT64(pitch) * h;
    D3D12_RESOURCE_DESC buf{};
    buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buf.Width = size;
    buf.Height = buf.DepthOrArraySize = buf.MipLevels = 1;
    buf.SampleDesc.Count = 1;
    buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    std::array<ComPtr<Resource>,2> send, receive;
    for (unsigned i=0;i<2;++i) {
        send[i] = resource(src,tex,D3D12_HEAP_TYPE_DEFAULT);
        receive[i] = resource(dst,tex,D3D12_HEAP_TYPE_DEFAULT);
    }
    DualGpuTransfer bridge;
    MUST(!bridge.initialize(src,src,w,h,format));
    MUST(!bridge.initialize(src,dst,0,h,format));
    MUST(!bridge.initialize(src,dst,w,h,DXGI_FORMAT_NV12));
    if (!bridge.initialize(src,dst,w,h,format)) HR_CALL(bridge.error());
    if (w==257) {
        // Hold only our own destination queue. Keep all resources live until
        // the pending copies finish, even when a test assertion throws.
        auto source = createQueue(src,D3D12_COMMAND_LIST_TYPE_DIRECT);
        auto dest = createQueue(dst,D3D12_COMMAND_LIST_TYPE_DIRECT);
        ComPtr<ID3D12Fence> gate;
        HR_CALL(dst->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&gate)));
        HR_CALL(dest->Wait(gate.Get(),1));
        struct Release {
            ID3D12Fence* gate;
            ~Release() { if (gate) gate->Signal(1); }
        } release{gate.Get()};
        for (unsigned i=0;i<3;++i)
            MUST(bridge.transfer(source.Get(),send[i%2].Get(),dest.Get(),receive[i%2].Get()));
        const auto start=GetTickCount64();
        MUST(!bridge.transfer(source.Get(),send[1].Get(),dest.Get(),receive[1].Get()));
        MUST(bridge.error()==HRESULT_FROM_WIN32(ERROR_TIMEOUT));
        MUST(!bridge.initialize(src,dst,w,h,format));
        MUST(bridge.error()==HRESULT_FROM_WIN32(ERROR_BUSY));
        const auto elapsed=GetTickCount64()-start;
        HR_CALL(gate->Signal(1));
        release.gate=nullptr;
        finish(dst,dest.Get());
        finish(src,source.Get());
        MUST(bridge.initialize(src,dst,w,h,format));
        MUST(elapsed<4000);
        std::printf("PASS destination stall, deferred release and reinitialization (%llu ms)\n",elapsed);

        // Cancel with live source work and no destination submitted. All
        // three slots should accept a source, without waiting on cancellation.
        ComPtr<ID3D12Fence> held;
        HR_CALL(src->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&held)));
        HR_CALL(source->Wait(held.Get(),1));
        Release unhold{held.Get()};
        MUST(!bridge.finishDestination(dest.Get(),receive[0].Get()));
        for (unsigned i=0;i<3;++i) {
            MUST(bridge.stageSource(source.Get(),send[i%2].Get()));
            MUST(!bridge.stageSource(source.Get(),send[0].Get()));
            MUST(bridge.error()==HRESULT_FROM_WIN32(ERROR_BUSY));
            if (i==1) {
                MUST(!bridge.finishDestination(dest.Get(),send[0].Get()));
                MUST(bridge.error()==E_INVALIDARG);
            } else bridge.cancelSource();
            bridge.cancelSource();
            MUST(!bridge.finishDestination(dest.Get(),receive[0].Get()));
        }
        finish(dst,dest.Get());
        HR_CALL(held->Signal(1));
        unhold.gate=nullptr;
        MUST(bridge.stageSource(source.Get(),send[0].Get()));
        MUST(bridge.finishDestination(dest.Get(),receive[0].Get()));
        MUST(!bridge.finishDestination(dest.Get(),receive[1].Get()));
        finish(dst,dest.Get());
        MUST(bridge.stageSource(source.Get(),send[1].Get()));
        MUST(bridge.initialize(src,dst,w,h,format));
        MUST(!bridge.finishDestination(dest.Get(),receive[1].Get()));
        std::puts("PASS staged copy, cancellation with live source work, wrap and reinitialization");
    }
    constexpr UINT frames = 8;
    for (UINT batch=0;batch<3;++batch) {
        auto source = createQueue(src, batch == 1 ? D3D12_COMMAND_LIST_TYPE_COMPUTE : D3D12_COMMAND_LIST_TYPE_DIRECT);
        auto destination = createQueue(dst, batch == 0 ? D3D12_COMMAND_LIST_TYPE_COMPUTE : D3D12_COMMAND_LIST_TYPE_DIRECT);
        auto wrongDesc = tex;
        --wrongDesc.Width;
        auto wrong = resource(src,wrongDesc,D3D12_HEAP_TYPE_DEFAULT);
        MUST(!bridge.transfer(source.Get(),wrong.Get(),destination.Get(),receive[0].Get()));
        MUST(!bridge.transfer(destination.Get(),send[0].Get(),source.Get(),receive[0].Get()));
        MUST(!bridge.transfer(source.Get(),send[0].Get(),destination.Get(),send[1].Get()));
        MUST(!bridge.transfer(source.Get(),nullptr,destination.Get(),receive[1].Get()));
        std::array<Stage,frames> uploads, reads;
        std::array<std::vector<UINT>,frames> expected;
        UINT seed = 0x73426ac1u + batch;
        for (UINT i=0;i<frames;++i) {
            expected[i].resize(size_t(w)*h);
            for (auto& pixel:expected[i]) {
                seed ^= seed << 13;
                seed ^= seed >> 17;
                seed ^= seed << 5;
                pixel = seed;
            }
            uploads[i].buffer = resource(src,buf,D3D12_HEAP_TYPE_UPLOAD);
            reads[i].buffer = resource(dst,buf,D3D12_HEAP_TYPE_READBACK);
            void* p = nullptr;
            const D3D12_RANGE empty{};
            HR_CALL(uploads[i].buffer->Map(0,&empty,&p));
            for (UINT y=0;y<h;++y)
                std::memcpy(static_cast<BYTE*>(p)+size_t(y)*pitch, expected[i].data()+size_t(y)*w, size_t(w)*4);
            uploads[i].buffer->Unmap(0,nullptr);
        }
        for (UINT i=0;i<frames;++i) {
            auto* a=send[i%2].Get();
            auto* b=receive[i%2].Get();
            uploads[i].submit(src,source.Get(),a,fp,true);
            if (i%3==0) {
                if (!bridge.transfer(source.Get(),a,destination.Get(),b)) HR_CALL(bridge.error());
            } else {
                MUST(bridge.stageSource(source.Get(),a));
                MUST(!bridge.transfer(source.Get(),a,destination.Get(),b));
                MUST(bridge.error()==HRESULT_FROM_WIN32(ERROR_BUSY));
                MUST(bridge.finishDestination(destination.Get(),b));
            }
            reads[i].submit(dst,destination.Get(),b,fp,false);
        }
        // Reinitializing a busy bridge exercises the same drain used by teardown.
        if (batch == 2 && !bridge.initialize(src,dst,w,h,format)) HR_CALL(bridge.error());
        finish(dst,destination.Get());
        finish(src,source.Get());
        for (UINT i=0;i<frames;++i) {
            void* p=nullptr;
            HR_CALL(reads[i].buffer->Map(0,nullptr,&p));
            for (UINT y=0;y<h;++y)
                MUST(!std::memcmp(static_cast<BYTE*>(p)+size_t(y)*pitch,expected[i].data()+size_t(y)*w,size_t(w)*4));
            const D3D12_RANGE empty{};
            reads[i].buffer->Unmap(0,&empty);
        }
        HR_CALL(src->GetDeviceRemovedReason());
        HR_CALL(dst->GetDeviceRemovedReason());
        std::printf("PASS %ux%u format=%d pitch=%u frames=%u queue=%s full-frame byte comparisons\n",
                    w,h,int(format),pitch,frames,
                    batch == 0 ? "direct->compute" : (batch == 1 ? "compute->direct" : "direct->direct"));
    }
}
} // namespace

int main() {
    try {
        ComPtr<IDXGIFactory6> factory;
        HR_CALL(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)));
        std::array<ComPtr<Device>,2> devices;
        UINT n=0;
        for (UINT i=0;n<2;++i) {
            ComPtr<IDXGIAdapter1> adapter;
            const HRESULT hr = factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter));
            if (hr==DXGI_ERROR_NOT_FOUND) break;
            HR_CALL(hr);
            DXGI_ADAPTER_DESC1 desc{};
            HR_CALL(adapter->GetDesc1(&desc));
            if (desc.VendorId!=0x10de || (desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
            if (FAILED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&devices[n])))) continue;
            std::printf("DXGI #%u %04x:%04x:%08x\n",i,desc.VendorId,desc.DeviceId,desc.SubSysId);
            ++n;
        }
        if (n!=2) {std::puts("SKIP: needs two D3D12 NVIDIA graphics adapters");return 77;}
        run(devices[1].Get(),devices[0].Get(),257,73,rgba);
        run(devices[1].Get(),devices[0].Get(),2560,1440,rgba);
        run(devices[1].Get(),devices[0].Get(),3840,2160,rgba);
        run(devices[0].Get(),devices[1].Get(),1920,1080,DXGI_FORMAT_R10G10B10A2_UNORM);
        std::puts("PASS negative cases, three-slot wraparound, two image parities and both directions");
        return 0;
    } catch (HRESULT) {return 1;}
}
