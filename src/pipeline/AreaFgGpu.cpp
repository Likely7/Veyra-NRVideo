#include "AreaFgGpu.h"

#include <atomic>
#include <format>

#include "veyra/ngx/NgxCoreHost.h"
#include "veyra/pipeline/VfgAmdDmlBackend.h"

namespace veyra::pipeline {
namespace {
constexpr UINT kHeapHalf = 16384;            // a full half makes way for the other one, long unused by then
std::atomic<uint64_t> frameIds{ 1000000 };   // never the same for two instances
}

bool AreaFgGpu::create(ID3D12Device* device)
{
    device_ = device;
    D3D12_DESCRIPTOR_RANGE1 ranges[2]{};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; ranges[0].NumDescriptors = kSrvs;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV; ranges[1].NumDescriptors = kUavs;
    for (auto& r : ranges) r.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE | D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE;
    D3D12_ROOT_PARAMETER1 p[4]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = kConstants;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[1].Descriptor.ShaderRegister = 1;
    for (int i = 0; i < 2; ++i) {
        p[2 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[2 + i].DescriptorTable.NumDescriptorRanges = 1; p[2 + i].DescriptorTable.pDescriptorRanges = &ranges[i];
    }
    D3D12_STATIC_SAMPLER_DESC samplers[2]{};
    for (UINT i = 0; i < 2; ++i) {
        samplers[i].Filter = i ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
        samplers[i].AddressU = samplers[i].AddressV = samplers[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samplers[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER; samplers[i].MaxLOD = D3D12_FLOAT32_MAX;
        samplers[i].ShaderRegister = i;
    }
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
    desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    desc.Desc_1_1.NumParameters = 4; desc.Desc_1_1.pParameters = p;
    desc.Desc_1_1.NumStaticSamplers = 2; desc.Desc_1_1.pStaticSamplers = samplers;
    ComPtr<ID3DBlob> blob, error;
    if (FAILED(D3D12SerializeVersionedRootSignature(&desc, &blob, &error)) ||
        FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_)))) {
        log::error("area-fg", "root signature creation failed");
        return false;
    }
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 2 * kHeapHalf; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap_))) || !stager_.initialize(device, 64)) {
        log::error("area-fg", "descriptor heap creation failed");
        return false;
    }
    increment_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return true;
}

ComPtr<ID3D12PipelineState> AreaFgGpu::pipeline(const char* shader)
{
    std::vector<uint8_t> bytes;
    ComPtr<ID3D12PipelineState> state;
    if (!loadShaderBytes(shader, bytes)) return state;
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root_.Get(); desc.CS = { bytes.data(), bytes.size() };
    const HRESULT hr = device_->CreateComputePipelineState(&desc, IID_PPV_ARGS(&state));
    if (FAILED(hr)) log::error("area-fg", std::format("pipeline {} failed hr=0x{:X}", shader, unsigned(hr)));
    return state;
}

ComPtr<ID3D12Resource> AreaFgGpu::texture(UINT w, UINT h, DXGI_FORMAT format, UINT slices)
{
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h;
    d.DepthOrArraySize = UINT16(slices ? slices : 1); d.MipLevels = 1; d.Format = format; d.SampleDesc.Count = 1;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ComPtr<ID3D12Resource> r;
    const HRESULT hr = device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&r));
    if (FAILED(hr)) { log::error("area-fg", std::format("texture {}x{}x{} failed hr=0x{:X}", w, h, slices, unsigned(hr))); return nullptr; }
    if (slices) arrays_.insert(r.Get());
    states_.set(r.Get(), D3D12_RESOURCE_STATE_COMMON);
    return r;
}

ComPtr<ID3D12Resource> AreaFgGpu::buffer(uint64_t bytes, D3D12_HEAP_TYPE heap, bool uav)
{
    D3D12_HEAP_PROPERTIES hp{}; hp.Type = heap;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = bytes; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1;
    d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (uav) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    const auto state = heap == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ :
        heap == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON;
    ComPtr<ID3D12Resource> r;
    const HRESULT hr = device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r));
    if (FAILED(hr)) { log::error("area-fg", std::format("buffer of {} bytes failed hr=0x{:X}", bytes, unsigned(hr))); return nullptr; }
    states_.set(r.Get(), state);
    return r;
}

uint64_t AreaFgGpu::table(const std::vector<ID3D12Resource*>& views, bool uav)
{
    auto& cache = uav ? uavTables_ : srvTables_;
    if (const auto it = cache.find(views); it != cache.end()) return it->second;
    const UINT count = uav ? kUavs : kSrvs, end = used_ < kHeapHalf ? kHeapHalf : 2 * kHeapHalf;
    if (used_ + count > end) { used_ = end % (2 * kHeapHalf); uavTables_.clear(); srvTables_.clear(); }
    for (UINT i = 0; i < views.size(); ++i) {
        const auto d = views[i]->GetDesc();
        const bool array = arrays_.contains(views[i]);
        if (uav) {
            D3D12_UNORDERED_ACCESS_VIEW_DESC v{};
            v.Format = d.Format;
            if (array) { v.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY; v.Texture2DArray.ArraySize = d.DepthOrArraySize; }
            else v.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            device_->CreateUnorderedAccessView(views[i], nullptr, &v,
                { heap_->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(used_ + i) * increment_ });
        } else {
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Format = d.Format; v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            if (array) { v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; v.Texture2DArray.MipLevels = 1; v.Texture2DArray.ArraySize = d.DepthOrArraySize; }
            else { v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; v.Texture2D.MipLevels = 1; }
            stager_.stageSrv(views[i], &v, heap_.Get(), used_ + i);
        }
    }
    const uint64_t gpu = heap_->GetGPUDescriptorHandleForHeapStart().ptr + uint64_t(used_) * increment_;
    used_ += count;
    return cache[views] = gpu;
}

void AreaFgGpu::begin(ID3D12GraphicsCommandList* list)
{
    ID3D12DescriptorHeap* heaps[] = { heap_.Get() };
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
}

bool AreaFgGpu::dispatch(ID3D12GraphicsCommandList* list, const Dispatch& d, bool barriers)
{
    const std::vector<ID3D12Resource*> read(d.read), write(d.write);
    if (!d.pipeline || read.size() > kSrvs || write.empty() || write.size() > kUavs || d.constantCount > kConstants) return false;
    if (barriers) {
        for (auto* r : read) states_.queueTransition(list, r, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        for (auto* r : write) states_.queueUavAccess(list, r);
        states_.flushBarriers(list);
    }
    const uint64_t uav = table(write, true), srv = read.empty() ? 0 : table(read, false);
    if (!uav || (!srv && !read.empty())) return false;
    list->SetPipelineState(d.pipeline);
    if (d.constantCount) list->SetComputeRoot32BitConstants(0, d.constantCount, d.constants, 0);
    if (d.cbv) list->SetComputeRootConstantBufferView(1, d.cbv);
    if (srv) list->SetComputeRootDescriptorTable(2, { srv });
    list->SetComputeRootDescriptorTable(3, { uav });
    list->Dispatch(d.x, d.y, d.z);
    return true;
}

AreaFgDlss::~AreaFgDlss()
{
    fg_.release();
    if (params_ && shared_.core) shared_.core->destroyParameters(params_);
}

bool AreaFgDlss::create(ID3D12GraphicsCommandList* list, const Shared& shared)
{
    shared_ = shared;
    Status status = Status::Ok;
    params_ = shared.core->allocateParameters(status);
    if (!params_) return false;
    ngx::DlssFgBackend::CreateDesc d{};
    d.width = d.renderWidth = shared.width; d.height = d.renderHeight = shared.height;
    d.backbufferFormat = shared.format;
    return fg_.create(list, params_, d, status) && fg_.created();
}

bool AreaFgDlss::evaluate(ID3D12GraphicsCommandList* list, AreaFgGpu& gpu, ID3D12Resource* picture, bool reset,
                          unsigned count, unsigned index, ID3D12Resource* out)
{
    auto& s = gpu.states();
    for (auto* r : { picture, shared_.depth, shared_.motion }) s.queueTransition(list, r, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    s.queueUavAccess(list, out);
    s.flushBarriers(list);
    ngx::DlssFgBackend::EvalDesc e{};
    e.backbuffer = picture; e.depth = shared_.depth; e.mvecs = shared_.motion; e.outputInterpolated = out;
    e.reset = reset; e.hdr = shared_.hdr; e.frameId = frame_;
    e.mvecScaleX = 1.0f / float(shared_.width); e.mvecScaleY = 1.0f / float(shared_.height);
    e.multiFrameCount = count; e.multiFrameIndex = index;
    Status status = Status::Ok;
    ++evaluations_;
    return fg_.evaluate(list, params_, e, status);
}

bool AreaFgDlss::between(AreaFgList& list, AreaFgGpu& gpu, ID3D12Resource* a, uint64_t keyA,
                         ID3D12Resource* b, uint64_t keyB, unsigned count, unsigned index, ID3D12Resource* out)
{
    if (first_ != keyA || last_ != keyB) {
        if (last_ != keyA) {
            ++primings_;
            // After a finished pair the first picture of another one is enough.
            if (!open_ && last_) { frame_ = ++frameIds; if (!evaluate(list, gpu, a, false, 1, 1, shared_.scratch)) return false; }
            // Else twice: after a single one the pair before still shows through from the second place on.
            else for (const bool reset : { true, false }) { frame_ = ++frameIds; if (!evaluate(list, gpu, a, reset, 1, 1, shared_.scratch)) return false; }
        } else if (open_ && !evaluate(list, gpu, a, false, open_, open_, shared_.scratch)) return false;
        frame_ = ++frameIds; first_ = keyA; last_ = keyB;
    }
    // DLSS moves on to the second picture with the last place of a pair, and only with that one: before
    // it the next pair cannot begin, after it this pair is over.
    open_ = index == count ? 0 : count;
    if (!open_) first_ = 0;
    return evaluate(list, gpu, b, false, count, index, out);
}

bool AreaFgVfg::between(AreaFgList& list, AreaFgGpu& gpu, ID3D12Resource* a, uint64_t keyA,
                        ID3D12Resource* b, uint64_t keyB, unsigned count, unsigned index, ID3D12Resource* out)
{
    auto& s = gpu.states();
    if (first_ != keyA || last_ != keyB) {
        using Mode = VfgAmdDmlBackend::CaptureMode;
        auto take = [&](ID3D12Resource* picture, Mode mode) {
            s.transition(list, picture, D3D12_RESOURCE_STATE_COPY_SOURCE);
            return vfg_.capture(list, picture, parity_ ^= 1, mode);
        };
        ++primings_;
        const bool goesOn = last_ == keyA; first_ = last_ = 0;
        if ((!goesOn && !take(a, Mode::HistoryOnly)) || !take(b, Mode::GivenPair)) return false;
        first_ = keyA; last_ = keyB;
    }
    // Its results are overwritten by the next picture: what was recorded of the one before goes first.
    const float time = float(index) / float(count + 1);
    ++evaluations_;
    if (!list.run([&] { return vfg_.generate(parity_, 1, 2, false, list.pause, time); })) return false;
    s.transition(list, out, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    return vfg_.copyOutput(list, out, parity_, false);
}

} // namespace veyra::pipeline
