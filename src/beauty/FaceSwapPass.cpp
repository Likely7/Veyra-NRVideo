#include "veyra/beauty/FaceSwapPass.h"

#include "OrtDmlShared.h"
#include "veyra/Log.h"
#include "veyra/beauty/YuNetGpu.h"
#include "veyra/gfx/CommandSlotRing.h"

#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <vector>

namespace veyra::beauty {
using Microsoft::WRL::ComPtr;

namespace {

constexpr const wchar_t* kSwapModelNames[] = {
    L"hyperswap_1b_256.onnx",
    L"hyperswap_1a_256.onnx",
    L"hyperswap_1c_256.onnx",
};
constexpr const wchar_t* kEmbedModelNames[] = {
    L"arcface_w600k_r50.onnx",
    L"w600k_r50.onnx",
};
constexpr const wchar_t* kXsegModelNames[] = {
    L"xseg_3.onnx",
    L"xseg_2.onnx",
    L"xseg_1.onnx",
};

constexpr UINT kCropConstants = 8;
constexpr UINT kCropSetSize = 5;    // t0 Source, t1 Faces, t2 Shapes, u0 OutTensor, u1 OutXsegTensor
constexpr UINT kStatsConstants = 8;
constexpr UINT kStatsSetSize = 4;   // t0 Target, t1 SwapOut, t2 SwapMask, u0 SwapStats
constexpr UINT kBlendConstants = 12;
constexpr UINT kBlendSetSize = 8;   // t0 Input, t1 Faces, t2 Shapes, t3 SwapOut, t4 SwapMask, t5 SwapStats, t6 XsegMask, u0 Output
constexpr UINT kArcCropConstants = 20;
constexpr UINT kArcCropSetSize = 4;

uint32_t bitsOf(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

std::filesystem::path locateFromCandidates(const wchar_t* const* names, size_t count) {
    std::error_code ec;
    for (const auto& folder : detail::candidateModelDirectories()) {
        for (size_t i = 0; i < count; ++i) {
            if (std::filesystem::is_regular_file(folder / names[i], ec))
                return folder / names[i];
        }
    }
    return {};
}

} // namespace

std::filesystem::path locateFaceSwapModel() {
    return locateFromCandidates(kSwapModelNames, std::size(kSwapModelNames));
}

std::filesystem::path locateSwapEmbedModel() {
    return locateFromCandidates(kEmbedModelNames, std::size(kEmbedModelNames));
}

struct FaceSwapPass::Impl {
#ifdef VEYRA_HAS_FACE_ID_DML
    const detail::OrtDmlRuntime* rt = nullptr;
    ComPtr<IDMLDevice> dmlDevice;
    OrtSessionOptions* options = nullptr;
    OrtSession* session = nullptr;
    OrtMemoryInfo* memory = nullptr;
    OrtIoBinding* ioBinding = nullptr;

    std::string sourceName = "source";
    std::string targetName = "target";
    std::string outputName = "output";
    std::string maskName = "mask";

    detail::DmlTensor sourceTensor, targetTensor, outputTensor, maskTensor;

    OrtSession* xsegSession = nullptr;
    OrtIoBinding* xsegIoBinding = nullptr;
    std::string xsegInputName = "input";
    std::string xsegOutputName = "output";
    detail::DmlTensor xsegInputTensor, xsegMaskTensor;
    bool xsegReady = false;
#endif

    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    uint32_t ringSlots = 0;
    uint32_t totalSets = 0;
    uint32_t cropCursor = 0;
    uint32_t blendCursor = 0;

    std::filesystem::path swapModelPath;
    std::filesystem::path embedModelPath;
    std::filesystem::path yunetModelPath;
    std::string modelDescription;
    bool ready = false;

    pipeline::ComputePass cropPass;
    pipeline::ComputePass statsPass;
    pipeline::ComputePass blendPass;
    pipeline::DescriptorStager stager;

    ComPtr<ID3D12Resource> statsBuffer;
    ComPtr<ID3D12Resource> sourceUploadBuf;
    ComPtr<ID3D12Resource> dummyFaces, dummyShapes, dummyXseg;

    bool hasSourceEmbedding = false;
    std::filesystem::path cachedSourcePath;
    std::filesystem::file_time_type cachedMtime{};
    std::string sourceError;
    double lastInferenceMs = 0.0;

    bool checkOrt(OrtStatus* st, const char* what) const {
#ifdef VEYRA_HAS_FACE_ID_DML
        return detail::checkOrt(rt, "face-swap", st, what);
#else
        (void)st; (void)what; return false;
#endif
    }

    static void transitionResource(ID3D12GraphicsCommandList* list, ID3D12Resource* res,
                                   D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        if (!res || before == after) return;
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {res, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
        list->ResourceBarrier(1, &b);
    }

    static void uavBarrier(ID3D12GraphicsCommandList* list, ID3D12Resource* res) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        b.UAV.pResource = res;
        list->ResourceBarrier(1, &b);
    }
};

FaceSwapPass::FaceSwapPass() : impl_(std::make_unique<Impl>()) {}
FaceSwapPass::~FaceSwapPass() { shutdown(); }

bool FaceSwapPass::initialize(ID3D12Device* device, ID3D12CommandQueue* queue, uint32_t ringSlots,
                              const std::filesystem::path& explicitSwapModel,
                              const std::filesystem::path& explicitEmbedModel,
                              const std::filesystem::path& explicitYunetModel,
                              std::string& error) {
    shutdown();
#ifndef VEYRA_HAS_FACE_ID_DML
    (void)device; (void)queue; (void)ringSlots; (void)explicitSwapModel;
    (void)explicitEmbedModel; (void)explicitYunetModel;
    error = "ONNX Runtime DirectML headers unavailable in build";
    return false;
#else
    if (!device || !queue || !ringSlots) {
        error = "invalid FaceSwapPass arguments";
        return false;
    }
    const auto swapModel = explicitSwapModel.empty() ? locateFaceSwapModel() : explicitSwapModel;
    if (swapModel.empty() || !std::filesystem::is_regular_file(swapModel)) {
        error = "Face swap model not found (hyperswap_1b_256.onnx)";
        return false;
    }
    const auto embedModel = explicitEmbedModel.empty() ? locateSwapEmbedModel() : explicitEmbedModel;
    if (embedModel.empty() || !std::filesystem::is_regular_file(embedModel)) {
        error = "Face swap recognition model not found (arcface_w600k_r50.onnx)";
        return false;
    }

    auto& p = *impl_;
    p.rt = &detail::sharedOrtRuntime();
    if (!p.rt->api) {
        error = p.rt->error;
        return false;
    }
    p.device = device;
    p.queue = queue;
    p.ringSlots = ringSlots;
    p.totalSets = std::max(ringSlots * 8u, 16u);
    p.swapModelPath = swapModel;
    p.embedModelPath = embedModel;
    p.yunetModelPath = explicitYunetModel.empty() ? locateFaceModel() : explicitYunetModel;

    if (FAILED(p.rt->createDevice(device, DML_CREATE_DEVICE_FLAG_NONE, IID_PPV_ARGS(&p.dmlDevice)))) {
        error = "DMLCreateDevice failed for Face Swap";
        shutdown();
        return false;
    }
    const auto* api = p.rt->api;
    if (!p.checkOrt(api->CreateSessionOptions(&p.options), "CreateSessionOptions") ||
        !p.checkOrt(api->DisableMemPattern(p.options), "DisableMemPattern") ||
        !p.checkOrt(api->SetSessionExecutionMode(p.options, ORT_SEQUENTIAL), "SetSessionExecutionMode") ||
        !p.checkOrt(api->SetSessionGraphOptimizationLevel(p.options, ORT_ENABLE_ALL), "SetSessionGraphOptimizationLevel") ||
        !p.checkOrt(p.rt->dml->SessionOptionsAppendExecutionProvider_DML1(p.options, p.dmlDevice.Get(), queue), "AppendDML1") ||
        !p.checkOrt(api->CreateSession(p.rt->env, swapModel.c_str(), p.options, &p.session), "CreateSession") ||
        !p.checkOrt(api->CreateMemoryInfo("DML", OrtDeviceAllocator, 0, OrtMemTypeDefault, &p.memory), "CreateMemoryInfo")) {
        error = "Face Swap ONNX Runtime DirectML session setup failed";
        shutdown();
        return false;
    }

    OrtAllocator* alloc = nullptr;
    if (!p.checkOrt(api->GetAllocatorWithDefaultOptions(&alloc), "GetAllocatorWithDefaultOptions")) {
        error = "ORT allocator query failed";
        shutdown();
        return false;
    }
    size_t inCount = 0, outCount = 0;
    (void)api->SessionGetInputCount(p.session, &inCount);
    (void)api->SessionGetOutputCount(p.session, &outCount);
    if (inCount < 2 || outCount < 2) {
        error = std::format("unexpected swap model I/O count ({}/{})", inCount, outCount);
        shutdown();
        return false;
    }
    for (size_t i = 0; i < inCount; ++i) {
        char* raw = nullptr;
        if (p.checkOrt(api->SessionGetInputName(p.session, i, alloc, &raw), "SessionGetInputName") && raw) {
            const std::string name(raw);
            (void)api->AllocatorFree(alloc, raw);
            if (name.find("source") != std::string::npos || i == 0) {
                if (name.find("target") == std::string::npos) p.sourceName = name;
            }
            if (name.find("target") != std::string::npos || (i == 1 && name != p.sourceName)) {
                p.targetName = name;
            }
        }
    }
    for (size_t i = 0; i < outCount; ++i) {
        char* raw = nullptr;
        if (p.checkOrt(api->SessionGetOutputName(p.session, i, alloc, &raw), "SessionGetOutputName") && raw) {
            const std::string name(raw);
            (void)api->AllocatorFree(alloc, raw);
            if (name.find("mask") != std::string::npos) p.maskName = name;
            else if (i == 0 || name.find("out") != std::string::npos) p.outputName = name;
        }
    }

    const int64_t sourceShape[2] = {1, int64_t(kEmbedDim)};
    const int64_t imageShape[4] = {1, 3, int64_t(kCropSize), int64_t(kCropSize)};
    const int64_t maskShape[4] = {1, 1, int64_t(kCropSize), int64_t(kCropSize)};
    if (!detail::allocDmlTensor(p.rt, device, p.memory, p.sourceTensor, sourceShape, 2) ||
        !detail::allocDmlTensor(p.rt, device, p.memory, p.targetTensor, imageShape, 4) ||
        !detail::allocDmlTensor(p.rt, device, p.memory, p.outputTensor, imageShape, 4) ||
        !detail::allocDmlTensor(p.rt, device, p.memory, p.maskTensor, maskShape, 4) ||
        !p.checkOrt(api->CreateIoBinding(p.session, &p.ioBinding), "CreateIoBinding") ||
        !p.checkOrt(api->BindInput(p.ioBinding, p.sourceName.c_str(), p.sourceTensor.value), "BindInput(source)") ||
        !p.checkOrt(api->BindInput(p.ioBinding, p.targetName.c_str(), p.targetTensor.value), "BindInput(target)") ||
        !p.checkOrt(api->BindOutput(p.ioBinding, p.outputName.c_str(), p.outputTensor.value), "BindOutput(output)") ||
        !p.checkOrt(api->BindOutput(p.ioBinding, p.maskName.c_str(), p.maskTensor.value), "BindOutput(mask)")) {
        error = "Face Swap zero-copy GPU tensor binding failed";
        shutdown();
        return false;
    }

    // Optional XSeg occlusion mask (xseg_3.onnx / xseg_1.onnx) on the same DML device & queue.
    const auto xsegModel = locateFromCandidates(kXsegModelNames, std::size(kXsegModelNames));
    if (!xsegModel.empty()) {
        const int64_t xsegInShape[4] = {1, int64_t(kCropSize), int64_t(kCropSize), 3};
        const int64_t xsegOutShape[4] = {1, int64_t(kCropSize), int64_t(kCropSize), 1};
        if (p.checkOrt(api->CreateSession(p.rt->env, xsegModel.c_str(), p.options, &p.xsegSession), "CreateSession(xseg)")) {
            char* xin = nullptr;
            char* xout = nullptr;
            if (p.checkOrt(api->SessionGetInputName(p.xsegSession, 0, alloc, &xin), "XSegInputName") && xin) {
                p.xsegInputName = xin;
                (void)api->AllocatorFree(alloc, xin);
            }
            if (p.checkOrt(api->SessionGetOutputName(p.xsegSession, 0, alloc, &xout), "XSegOutputName") && xout) {
                p.xsegOutputName = xout;
                (void)api->AllocatorFree(alloc, xout);
            }
            if (detail::allocDmlTensor(p.rt, device, p.memory, p.xsegInputTensor, xsegInShape, 4) &&
                detail::allocDmlTensor(p.rt, device, p.memory, p.xsegMaskTensor, xsegOutShape, 4) &&
                p.checkOrt(api->CreateIoBinding(p.xsegSession, &p.xsegIoBinding), "CreateIoBinding(xseg)") &&
                p.checkOrt(api->BindInput(p.xsegIoBinding, p.xsegInputName.c_str(), p.xsegInputTensor.value), "BindInput(xseg)") &&
                p.checkOrt(api->BindOutput(p.xsegIoBinding, p.xsegOutputName.c_str(), p.xsegMaskTensor.value), "BindOutput(xseg)")) {
                p.xsegReady = true;
                log::info("face-swap", std::format("occlusion mask ready: {} (256x256, ORT-DML)", xsegModel.filename().string()));
            } else {
                log::warn("face-swap", "XSeg tensor binding failed; continuing without occlusion mask");
                if (p.xsegIoBinding) { api->ReleaseIoBinding(p.xsegIoBinding); p.xsegIoBinding = nullptr; }
                detail::freeDmlTensor(p.rt, p.xsegInputTensor);
                detail::freeDmlTensor(p.rt, p.xsegMaskTensor);
                api->ReleaseSession(p.xsegSession);
                p.xsegSession = nullptr;
            }
        }
    }

    std::vector<uint8_t> cropCs, statsCs, blendCs;
    if (!p.cropPass.loadShader("BeautySwapCrop.dxil", cropCs) ||
        !p.cropPass.create(device, cropCs, p.totalSets * kCropSetSize, 3, 2, kCropConstants) ||
        !p.statsPass.loadShader("BeautySwapStats.dxil", statsCs) ||
        !p.statsPass.create(device, statsCs, kStatsSetSize, 3, 1, kStatsConstants) ||
        !p.blendPass.loadShader("BeautySwapBlend.dxil", blendCs) ||
        !p.blendPass.create(device, blendCs, p.totalSets * kBlendSetSize, 7, 1, kBlendConstants) ||
        !p.stager.initialize(device, p.totalSets * 12u + 32u)) {
        error = "Face Swap compute shader pass creation failed";
        shutdown();
        return false;
    }

    p.statsBuffer = detail::makeD3D12Buffer(device, 64, D3D12_HEAP_TYPE_DEFAULT,
                                          D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                          D3D12_RESOURCE_STATE_COMMON);
    p.sourceUploadBuf = pipeline::makeUploadBuffer(device, size_t(kEmbedDim) * sizeof(float));
    p.dummyFaces = detail::makeD3D12Buffer(device, FaceTracker::kFaceEntries * 64, D3D12_HEAP_TYPE_DEFAULT,
                                         D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    p.dummyShapes = detail::makeD3D12Buffer(device, FaceMeshGpu::kShapeBytes, D3D12_HEAP_TYPE_DEFAULT,
                                          D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    p.dummyXseg = detail::makeD3D12Buffer(device, 64, D3D12_HEAP_TYPE_DEFAULT,
                                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (!p.statsBuffer || !p.sourceUploadBuf || !p.dummyFaces || !p.dummyShapes || !p.dummyXseg) {
        error = "Face Swap GPU buffer allocation failed";
        shutdown();
        return false;
    }

    const auto makeStructSrv = [&](ID3D12Resource* res, UINT count, UINT stride, ID3D12DescriptorHeap* heap, UINT slot) {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format = DXGI_FORMAT_UNKNOWN;
        d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Buffer.NumElements = count;
        d.Buffer.StructureByteStride = stride;
        p.stager.stageSrv(res, &d, heap, slot);
    };
    const auto makeStructUav = [&](ID3D12Resource* res, UINT count, UINT stride, const pipeline::ComputePass& pass, UINT slot) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC d{};
        d.Format = DXGI_FORMAT_UNKNOWN;
        d.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        d.Buffer.NumElements = count;
        d.Buffer.StructureByteStride = stride;
        device->CreateUnorderedAccessView(res, nullptr, &d, pipeline::cpuHandleOf(pass, slot));
    };

    constexpr UINT imageElems = 3u * kCropSize * kCropSize;
    constexpr UINT maskElems = kCropSize * kCropSize;

    // Crop pass: u0 points to targetTensor, u1 points to xsegInputTensor (or dummyXseg).
    for (UINT s = 0; s < p.totalSets; ++s) {
        makeStructUav(p.targetTensor.buffer.Get(), imageElems, 4, p.cropPass, s * kCropSetSize + 3);
        makeStructUav(p.xsegReady ? p.xsegInputTensor.buffer.Get() : p.dummyXseg.Get(),
                      p.xsegReady ? imageElems : 16u, 4, p.cropPass, s * kCropSetSize + 4);
    }

    // Stats pass (1 fixed set): t0 targetTensor, t1 outputTensor, t2 maskTensor, u0 statsBuffer.
    makeStructSrv(p.targetTensor.buffer.Get(), imageElems, 4, p.statsPass.heap.Get(), 0);
    makeStructSrv(p.outputTensor.buffer.Get(), imageElems, 4, p.statsPass.heap.Get(), 1);
    makeStructSrv(p.maskTensor.buffer.Get(), maskElems, 4, p.statsPass.heap.Get(), 2);
    makeStructUav(p.statsBuffer.Get(), 4, 16, p.statsPass, 3);

    // Blend pass: t3..t6 point to persistent DML tensors + statsBuffer + xsegMaskTensor.
    for (UINT s = 0; s < p.totalSets; ++s) {
        makeStructSrv(p.outputTensor.buffer.Get(), imageElems, 4, p.blendPass.heap.Get(), s * kBlendSetSize + 3);
        makeStructSrv(p.maskTensor.buffer.Get(), maskElems, 4, p.blendPass.heap.Get(), s * kBlendSetSize + 4);
        makeStructSrv(p.statsBuffer.Get(), 4, 16, p.blendPass.heap.Get(), s * kBlendSetSize + 5);
        makeStructSrv(p.xsegReady ? p.xsegMaskTensor.buffer.Get() : p.maskTensor.buffer.Get(),
                      maskElems, 4, p.blendPass.heap.Get(), s * kBlendSetSize + 6);
    }

    p.modelDescription = std::format("{} ({}, ORT-DML)", swapModel.filename().string(), embedModel.filename().string());
    p.ready = true;
    log::info("face-swap", std::format("ready: {}; in=({},{}) out=({},{}) sets={}",
                                       p.modelDescription, p.sourceName, p.targetName, p.outputName, p.maskName, p.totalSets));
    return true;
#endif
}

void FaceSwapPass::shutdown() {
    auto& p = *impl_;
    p.ready = false;
    p.hasSourceEmbedding = false;
    p.cachedSourcePath.clear();
    p.cachedMtime = {};
    p.sourceError.clear();
    p.statsBuffer.Reset();
    p.sourceUploadBuf.Reset();
    p.dummyFaces.Reset();
    p.dummyShapes.Reset();
    p.dummyXseg.Reset();
    p.cropPass = {};
    p.statsPass = {};
    p.blendPass = {};
    p.stager = {};
#ifdef VEYRA_HAS_FACE_ID_DML
    if (p.rt && p.rt->api) {
        if (p.xsegIoBinding) p.rt->api->ReleaseIoBinding(p.xsegIoBinding);
        detail::freeDmlTensor(p.rt, p.xsegInputTensor);
        detail::freeDmlTensor(p.rt, p.xsegMaskTensor);
        if (p.xsegSession) p.rt->api->ReleaseSession(p.xsegSession);
        if (p.ioBinding) p.rt->api->ReleaseIoBinding(p.ioBinding);
        detail::freeDmlTensor(p.rt, p.sourceTensor);
        detail::freeDmlTensor(p.rt, p.targetTensor);
        detail::freeDmlTensor(p.rt, p.outputTensor);
        detail::freeDmlTensor(p.rt, p.maskTensor);
        if (p.session) p.rt->api->ReleaseSession(p.session);
        if (p.options) p.rt->api->ReleaseSessionOptions(p.options);
        if (p.memory) p.rt->api->ReleaseMemoryInfo(p.memory);
    }
    p.xsegIoBinding = nullptr;
    p.xsegSession = nullptr;
    p.xsegReady = false;
    p.ioBinding = nullptr;
    p.session = nullptr;
    p.options = nullptr;
    p.memory = nullptr;
    p.dmlDevice.Reset();
#endif
    p.device = nullptr;
    p.queue = nullptr;
    p.ringSlots = 0;
    p.totalSets = 0;
    p.cropCursor = 0;
    p.blendCursor = 0;
}

bool FaceSwapPass::ready() const { return impl_->ready; }
bool FaceSwapPass::hasSourceEmbedding() const { return impl_->hasSourceEmbedding; }
const std::string& FaceSwapPass::modelDescription() const { return impl_->modelDescription; }
const std::filesystem::path& FaceSwapPass::sourceImagePath() const { return impl_->cachedSourcePath; }
const std::string& FaceSwapPass::sourceError() const { return impl_->sourceError; }
double FaceSwapPass::lastInferenceMs() const { return impl_->lastInferenceMs; }

bool FaceSwapPass::syncSourceImage(const std::filesystem::path& path, std::string& error) {
    auto& p = *impl_;
    error.clear();
    if (!p.ready) {
        error = "FaceSwapPass not initialized";
        p.sourceError = error;
        return false;
    }
    if (path.empty()) {
        p.hasSourceEmbedding = false;
        p.cachedSourcePath.clear();
        p.cachedMtime = {};
        p.sourceError.clear();
        return true;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        error = "换脸源图片文件不存在";
        p.hasSourceEmbedding = false;
        p.cachedSourcePath = path;
        p.cachedMtime = {};
        p.sourceError = error;
        return false;
    }
    const auto mtime = std::filesystem::last_write_time(path, ec);
    if (p.hasSourceEmbedding && p.cachedSourcePath == path && mtime == p.cachedMtime) {
        return true;
    }
    p.hasSourceEmbedding = false;
    p.cachedSourcePath = path;
    p.cachedMtime = {};
    p.sourceError.clear();

#ifndef VEYRA_HAS_FACE_ID_DML
    error = "ONNX Runtime DirectML unavailable";
    p.sourceError = error;
    return false;
#else
    if (p.yunetModelPath.empty()) {
        error = "YuNet model missing for swap source extraction";
        p.sourceError = error;
        return false;
    }
    uint32_t imgW = 0, imgH = 0;
    std::vector<uint8_t> rgba;
    if (!detail::loadRgbaImageWic(path, imgW, imgH, rgba)) {
        error = "无法读取换脸源图片";
        p.sourceError = error;
        return false;
    }

    YuNetGpu detector;
    YuNetConfig ycfg{};
    ycfg.ringSlots = 1;
    ycfg.readback = true;
    ycfg.scoreThreshold = 0.45f;
    if (!detector.initialize(p.device, p.yunetModelPath, ycfg, error)) {
        p.sourceError = error;
        return false;
    }

    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    const auto queueType = p.queue->GetDesc().Type;
    if (FAILED(p.device->CreateCommandAllocator(queueType, IID_PPV_ARGS(&alloc))) ||
        FAILED(p.device->CreateCommandList(0, queueType, alloc.Get(), nullptr, IID_PPV_ARGS(&list))) ||
        FAILED(list->Close()) ||
        FAILED(p.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
        error = "swap source D3D12 helper creation failed";
        p.sourceError = error;
        return false;
    }
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event) {
        error = "swap source event creation failed";
        p.sourceError = error;
        return false;
    }

    const auto* api = p.rt->api;
    OrtSessionOptions* arcOpts = nullptr;
    OrtSession* arcSess = nullptr;
    OrtMemoryInfo* arcMem = nullptr;
    OrtIoBinding* arcIo = nullptr;
    detail::DmlTensor arcIn, arcOut;

    struct Cleanup {
        const detail::OrtDmlRuntime* rt = nullptr;
        HANDLE ev = nullptr;
        OrtIoBinding* io = nullptr;
        detail::DmlTensor* inT = nullptr;
        detail::DmlTensor* outT = nullptr;
        OrtSession* sess = nullptr;
        OrtSessionOptions* opts = nullptr;
        OrtMemoryInfo* mem = nullptr;
        ~Cleanup() {
            if (rt && rt->api) {
                if (io) rt->api->ReleaseIoBinding(io);
                if (inT) detail::freeDmlTensor(rt, *inT);
                if (outT) detail::freeDmlTensor(rt, *outT);
                if (sess) rt->api->ReleaseSession(sess);
                if (opts) rt->api->ReleaseSessionOptions(opts);
                if (mem) rt->api->ReleaseMemoryInfo(mem);
            }
            if (ev) CloseHandle(ev);
        }
    } cleanup{p.rt, event, nullptr, &arcIn, &arcOut, nullptr, nullptr, nullptr};

    if (!p.checkOrt(api->CreateSessionOptions(&arcOpts), "arc CreateSessionOptions")) {
        error = "ArcFace R50 options failed"; p.sourceError = error; return false;
    }
    cleanup.opts = arcOpts;
    if (!p.checkOrt(api->DisableMemPattern(arcOpts), "arc DisableMemPattern") ||
        !p.checkOrt(api->SetSessionExecutionMode(arcOpts, ORT_SEQUENTIAL), "arc ExecutionMode") ||
        !p.checkOrt(api->SetSessionGraphOptimizationLevel(arcOpts, ORT_ENABLE_ALL), "arc GraphOpt") ||
        !p.checkOrt(p.rt->dml->SessionOptionsAppendExecutionProvider_DML1(arcOpts, p.dmlDevice.Get(), p.queue), "arc AppendDML1") ||
        !p.checkOrt(api->CreateSession(p.rt->env, p.embedModelPath.c_str(), arcOpts, &arcSess), "arc CreateSession")) {
        error = "ArcFace R50 DirectML session creation failed"; p.sourceError = error; return false;
    }
    cleanup.sess = arcSess;
    if (!p.checkOrt(api->CreateMemoryInfo("DML", OrtDeviceAllocator, 0, OrtMemTypeDefault, &arcMem), "arc CreateMemoryInfo")) {
        error = "ArcFace memory info failed"; p.sourceError = error; return false;
    }
    cleanup.mem = arcMem;

    OrtAllocator* ortAlloc = nullptr;
    if (!p.checkOrt(api->GetAllocatorWithDefaultOptions(&ortAlloc), "arc Allocator")) {
        error = "ORT allocator failed"; p.sourceError = error; return false;
    }
    char* arcInRaw = nullptr;
    char* arcOutRaw = nullptr;
    if (!p.checkOrt(api->SessionGetInputName(arcSess, 0, ortAlloc, &arcInRaw), "arc GetInputName") ||
        !p.checkOrt(api->SessionGetOutputName(arcSess, 0, ortAlloc, &arcOutRaw), "arc GetOutputName")) {
        if (arcInRaw) (void)api->AllocatorFree(ortAlloc, arcInRaw);
        if (arcOutRaw) (void)api->AllocatorFree(ortAlloc, arcOutRaw);
        error = "ArcFace tensor name query failed"; p.sourceError = error; return false;
    }
    const std::string arcInName(arcInRaw), arcOutName(arcOutRaw);
    (void)api->AllocatorFree(ortAlloc, arcInRaw);
    (void)api->AllocatorFree(ortAlloc, arcOutRaw);

    const int64_t arcInShape[4] = {1, 3, 112, 112};
    const int64_t arcOutShape[2] = {1, int64_t(kEmbedDim)};
    if (!detail::allocDmlTensor(p.rt, p.device, arcMem, arcIn, arcInShape, 4) ||
        !detail::allocDmlTensor(p.rt, p.device, arcMem, arcOut, arcOutShape, 2) ||
        !p.checkOrt(api->CreateIoBinding(arcSess, &arcIo), "arc CreateIoBinding")) {
        error = "ArcFace GPU tensor allocation failed"; p.sourceError = error; return false;
    }
    cleanup.io = arcIo;
    if (!p.checkOrt(api->BindInput(arcIo, arcInName.c_str(), arcIn.value), "arc BindInput") ||
        !p.checkOrt(api->BindOutput(arcIo, arcOutName.c_str(), arcOut.value), "arc BindOutput")) {
        error = "ArcFace I/O binding failed"; p.sourceError = error; return false;
    }

    pipeline::ComputePass arcCrop;
    pipeline::DescriptorStager arcStager;
    std::vector<uint8_t> arcCropCs;
    if (!arcCrop.loadShader("BeautyFaceIdCrop.dxil", arcCropCs) ||
        !arcCrop.create(p.device, arcCropCs, kArcCropSetSize, 3, 1, kArcCropConstants) ||
        !arcStager.initialize(p.device, 8)) {
        error = "ArcFace crop pass setup failed"; p.sourceError = error; return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC facesSrv{};
    facesSrv.Format = DXGI_FORMAT_UNKNOWN;
    facesSrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    facesSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    facesSrv.Buffer.NumElements = FaceTracker::kFaceEntries;
    facesSrv.Buffer.StructureByteStride = 64;
    arcStager.stageSrv(p.dummyFaces.Get(), &facesSrv, arcCrop.heap.Get(), 1);

    D3D12_SHADER_RESOURCE_VIEW_DESC shapesSrv = facesSrv;
    shapesSrv.Buffer.NumElements = FaceMeshGpu::kMaxFaces * FaceMeshGpu::kShapeEntries;
    shapesSrv.Buffer.StructureByteStride = 8;
    arcStager.stageSrv(p.dummyShapes.Get(), &shapesSrv, arcCrop.heap.Get(), 2);

    D3D12_UNORDERED_ACCESS_VIEW_DESC arcUav{};
    arcUav.Format = DXGI_FORMAT_UNKNOWN;
    arcUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    arcUav.Buffer.NumElements = 3u * 112u * 112u;
    arcUav.Buffer.StructureByteStride = 4;
    p.device->CreateUnorderedAccessView(arcIn.buffer.Get(), nullptr, &arcUav, pipeline::cpuHandleOf(arcCrop, 3));

    auto readback = detail::makeD3D12Buffer(p.device, size_t(kEmbedDim) * sizeof(float),
                                          D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE,
                                          D3D12_RESOURCE_STATE_COPY_DEST);
    if (!readback) {
        error = "ArcFace readback allocation failed"; p.sourceError = error; return false;
    }

    uint64_t nextFence = 0;
    std::vector<float> embed;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const uint32_t padX = attempt == 0 ? 0u : std::max(32u, imgW / 4u);
        const uint32_t padY = attempt == 0 ? 0u : std::max(32u, imgH / 4u);
        const uint32_t texW = imgW + padX * 2u;
        const uint32_t texH = imgH + padY * 2u;

        if (FAILED(alloc->Reset()) || FAILED(list->Reset(alloc.Get(), nullptr))) {
            error = "swap source command list reset failed"; p.sourceError = error; return false;
        }
        ComPtr<ID3D12Resource> uploadBuf;
        auto tex = detail::uploadPaddedLinearTexture(p.device, list.Get(), rgba, imgW, imgH, padX, padY, uploadBuf);
        if (!tex) {
            error = "swap source texture upload failed"; p.sourceError = error; return false;
        }
        const double scale = 640.0 / double(std::max(texW, texH));
        const uint32_t detW = std::clamp(uint32_t(std::lround(texW * scale)), 32u, 640u);
        const uint32_t detH = std::clamp(uint32_t(std::lround(texH * scale)), 32u, 640u);
        YuNetGpu::Source ysrc{};
        ysrc.texture = tex.Get();
        ysrc.width = texW;
        ysrc.height = texH;
        if (!detector.record(list.Get(), 0, ysrc, detW, detH) || FAILED(list->Close())) {
            error = "swap source detection failed"; p.sourceError = error; return false;
        }
        ID3D12CommandList* lists[] = {list.Get()};
        p.queue->ExecuteCommandLists(1, lists);
        const uint64_t f1 = ++nextFence;
        if (FAILED(p.queue->Signal(fence.Get(), f1)) || FAILED(fence->SetEventOnCompletion(f1, event))) {
            error = "swap source GPU sync failed"; p.sourceError = error; return false;
        }
        WaitForSingleObject(event, 10000);

        std::vector<FaceBox> faces;
        if (!detector.collect(0, faces) || faces.empty()) continue;

        const auto bestIt = std::max_element(faces.begin(), faces.end(), [](const FaceBox& a, const FaceBox& b) {
            return (a.w * a.h) * a.score < (b.w * b.h) * b.score;
        });
        const FaceBox& best = *bestIt;
        const float sx = float(texW) / float(detW);
        const float sy = float(texH) / float(detH);

        if (FAILED(alloc->Reset()) || FAILED(list->Reset(alloc.Get(), nullptr))) {
            error = "swap source crop command list reset failed"; p.sourceError = error; return false;
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC srcSrv{};
        srcSrv.Format = tex->GetDesc().Format;
        srcSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srcSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srcSrv.Texture2D.MipLevels = 1;
        arcStager.stageSrv(tex.Get(), &srcSrv, arcCrop.heap.Get(), 0);

        uint32_t c[kArcCropConstants]{};
        c[0] = texW; c[1] = texH; c[2] = 0; c[3] = 0; c[4] = 1;
        c[8]  = bitsOf(best.landmarks[0] * sx);
        c[9]  = bitsOf(best.landmarks[1] * sy);
        c[10] = bitsOf(best.landmarks[2] * sx);
        c[11] = bitsOf(best.landmarks[3] * sy);
        c[12] = bitsOf(best.landmarks[4] * sx);
        c[13] = bitsOf(best.landmarks[5] * sy);
        c[14] = bitsOf(best.landmarks[6] * sx);
        c[15] = bitsOf(best.landmarks[7] * sy);
        c[16] = bitsOf(best.landmarks[8] * sx);
        c[17] = bitsOf(best.landmarks[9] * sy);

        arcCrop.bind(list.Get(), reinterpret_cast<const float*>(c),
                     pipeline::gpuHandleOf(arcCrop, 0).ptr, pipeline::gpuHandleOf(arcCrop, 3).ptr);
        list->Dispatch((112u + 7u) / 8u, (112u + 7u) / 8u, 1);
        Impl::uavBarrier(list.Get(), arcIn.buffer.Get());
        if (FAILED(list->Close())) {
            error = "swap source crop close failed"; p.sourceError = error; return false;
        }
        p.queue->ExecuteCommandLists(1, lists);

        if (!p.checkOrt(api->RunWithBinding(arcSess, nullptr, arcIo), "arc RunWithBinding")) {
            error = "ArcFace R50 inference failed"; p.sourceError = error; return false;
        }

        if (FAILED(alloc->Reset()) || FAILED(list->Reset(alloc.Get(), nullptr))) {
            error = "swap source readback list failed"; p.sourceError = error; return false;
        }
        Impl::transitionResource(list.Get(), arcOut.buffer.Get(),
                                 D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(readback.Get(), 0, arcOut.buffer.Get(), 0, size_t(kEmbedDim) * sizeof(float));
        Impl::transitionResource(list.Get(), arcOut.buffer.Get(),
                                 D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if (FAILED(list->Close())) {
            error = "swap source readback close failed"; p.sourceError = error; return false;
        }
        p.queue->ExecuteCommandLists(1, lists);
        const uint64_t f2 = ++nextFence;
        if (FAILED(p.queue->Signal(fence.Get(), f2)) || FAILED(fence->SetEventOnCompletion(f2, event))) {
            error = "swap source readback sync failed"; p.sourceError = error; return false;
        }
        WaitForSingleObject(event, 10000);

        void* ptr = nullptr;
        const size_t bytes = size_t(kEmbedDim) * sizeof(float);
        D3D12_RANGE range{0, bytes};
        if (FAILED(readback->Map(0, &range, &ptr)) || !ptr) {
            error = "ArcFace readback map failed"; p.sourceError = error; return false;
        }
        embed.resize(kEmbedDim);
        std::memcpy(embed.data(), ptr, bytes);
        D3D12_RANGE none{0, 0};
        readback->Unmap(0, &none);
        detail::l2Normalize(embed);
        break;
    }

    if (embed.empty()) {
        error = "换脸源图片中未检测到清晰正脸";
        p.sourceError = error;
        return false;
    }

    // Upload normalized 512-D embedding into persistent HyperSwap source tensor buffer.
    void* upPtr = nullptr;
    const size_t bytes = size_t(kEmbedDim) * sizeof(float);
    if (FAILED(p.sourceUploadBuf->Map(0, nullptr, &upPtr)) || !upPtr) {
        error = "swap source upload map failed"; p.sourceError = error; return false;
    }
    std::memcpy(upPtr, embed.data(), bytes);
    D3D12_RANGE upRange{0, bytes};
    p.sourceUploadBuf->Unmap(0, &upRange);

    if (FAILED(alloc->Reset()) || FAILED(list->Reset(alloc.Get(), nullptr))) {
        error = "swap source upload list failed"; p.sourceError = error; return false;
    }
    Impl::transitionResource(list.Get(), p.sourceTensor.buffer.Get(),
                             D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(p.sourceTensor.buffer.Get(), 0, p.sourceUploadBuf.Get(), 0, bytes);
    Impl::transitionResource(list.Get(), p.sourceTensor.buffer.Get(),
                             D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (FAILED(list->Close())) {
        error = "swap source upload close failed"; p.sourceError = error; return false;
    }
    ID3D12CommandList* lists[] = {list.Get()};
    p.queue->ExecuteCommandLists(1, lists);
    const uint64_t f3 = ++nextFence;
    if (FAILED(p.queue->Signal(fence.Get(), f3)) || FAILED(fence->SetEventOnCompletion(f3, event))) {
        error = "swap source upload GPU sync failed"; p.sourceError = error; return false;
    }
    WaitForSingleObject(event, 10000);

    p.hasSourceEmbedding = true;
    p.cachedSourcePath = path;
    p.cachedMtime = mtime;
    p.sourceError.clear();
    log::info("face-swap", std::format("source embedding extracted ({}-D) from {}", embed.size(), path.filename().string()));
    return true;
#endif
}

bool FaceSwapPass::execute(ID3D12GraphicsCommandList*& list, pipeline::StateTracker& tracker,
                           gfx::CommandSlotRing& ring, const SubmitFn& submit, uint32_t& slot,
                           const ExecuteRequest& req, bool& outSwapped) {
    outSwapped = false;
    auto& p = *impl_;
#ifndef VEYRA_HAS_FACE_ID_DML
    (void)list; (void)tracker; (void)ring; (void)submit; (void)slot; (void)req;
    return true;
#else
    if (!p.ready || !p.hasSourceEmbedding || !list || !submit || !req.input || !req.output ||
        !req.width || !req.height || req.swapStrength <= 0.001f) {
        return true;
    }

    struct TargetFace {
        uint32_t faceSlot = 0;
        uint32_t trackId = 0;
        float weight = 0.0f;
    };
    std::vector<TargetFace> targets;
    if (req.targetOnly) {
        if (!req.hasLatestFaces) return true;
        const uint32_t count = std::min(req.latestFaces[0].meta[0], 8u);
        for (uint32_t i = 0; i < count; ++i) {
            const auto& f = req.latestFaces[1 + i];
            if (f.shape[2] < req.minConfidence || f.shape[3] <= 0.0f || f.meta[0] == 0) continue;
            if (req.targetWeights[i] <= 0.001f) continue;
            targets.push_back({i, f.meta[0], req.targetWeights[i]});
        }
    } else if (req.hasLatestFaces) {
        const uint32_t count = std::min(req.latestFaces[0].meta[0], 8u);
        for (uint32_t i = 0; i < count; ++i) {
            const auto& f = req.latestFaces[1 + i];
            if (f.shape[2] < req.minConfidence || f.shape[3] <= 0.0f) continue;
            targets.push_back({i, f.meta[0], 1.0f});
        }
    } else {
        // First video frame before initial FaceTracker 64-byte readback arrives.
        targets.push_back({0u, 0u, 1.0f});
    }
    if (targets.empty()) return true;

    ID3D12Resource* facesBuf = req.faces ? req.faces : p.dummyFaces.Get();
    ID3D12Resource* shapesBuf = req.shapes ? req.shapes : p.dummyShapes.Get();

    D3D12_SHADER_RESOURCE_VIEW_DESC facesSrv{};
    facesSrv.Format = DXGI_FORMAT_UNKNOWN;
    facesSrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    facesSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    facesSrv.Buffer.NumElements = FaceTracker::kFaceEntries;
    facesSrv.Buffer.StructureByteStride = 64;

    D3D12_SHADER_RESOURCE_VIEW_DESC shapesSrv = facesSrv;
    shapesSrv.Buffer.NumElements = FaceMeshGpu::kMaxFaces * FaceMeshGpu::kShapeEntries;
    shapesSrv.Buffer.StructureByteStride = 8;

    constexpr UINT imageElems = 3u * kCropSize * kCropSize;
    constexpr UINT maskElems = kCropSize * kCropSize;

    for (size_t k = 0; k < targets.size(); ++k) {
        if (k > 0 && !req.scratch) break;
        const TargetFace& tf = targets[k];

        // On multi-face swap, snapshot accumulated output into scratch so each blend reads clean background + prior swaps.
        ID3D12Resource* blendInput = (k == 0) ? req.input : req.scratch;
        if (k == 0) {
            tracker.transition(list, req.input, D3D12_RESOURCE_STATE_COPY_SOURCE);
            tracker.transition(list, req.output, D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(req.output, req.input);
        } else {
            tracker.transition(list, req.output, D3D12_RESOURCE_STATE_COPY_SOURCE);
            tracker.transition(list, req.scratch, D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(req.scratch, req.output);
        }

        // 1. Crop & align face into targetTensor [1, 3, 256, 256] RGB [-1, 1].
        const UINT cropSet = p.cropCursor;
        p.cropCursor = (p.cropCursor + 1u) % p.totalSets;
        const UINT cropBase = cropSet * kCropSetSize;

        D3D12_SHADER_RESOURCE_VIEW_DESC srcSrv{};
        srcSrv.Format = blendInput->GetDesc().Format;
        srcSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srcSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srcSrv.Texture2D.MipLevels = 1;
        p.stager.stageSrv(blendInput, &srcSrv, p.cropPass.heap.Get(), cropBase + 0);
        p.stager.stageSrv(facesBuf, &facesSrv, p.cropPass.heap.Get(), cropBase + 1);
        p.stager.stageSrv(shapesBuf, &shapesSrv, p.cropPass.heap.Get(), cropBase + 2);

        tracker.transition(list, blendInput, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if (req.faces) tracker.transition(list, req.faces, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if (req.shapes) tracker.transition(list, req.shapes, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

        uint32_t cc[kCropConstants]{};
        cc[0] = req.width;
        cc[1] = req.height;
        cc[2] = req.hdrWorking ? 1u : 0u;
        cc[3] = tf.faceSlot;
        cc[4] = tf.trackId;
        cc[5] = p.xsegReady ? 1u : 0u;
        p.cropPass.bind(list, reinterpret_cast<const float*>(cc),
                        pipeline::gpuHandleOf(p.cropPass, cropBase).ptr,
                        pipeline::gpuHandleOf(p.cropPass, cropBase + 3).ptr);
        list->Dispatch((kCropSize + 7u) / 8u, (kCropSize + 7u) / 8u, 1);
        Impl::uavBarrier(list, p.targetTensor.buffer.Get());
        if (p.xsegReady) Impl::uavBarrier(list, p.xsegInputTensor.buffer.Get());

        // 2. Submit command list, execute ORT-DML zero-copy HyperSwap (+ optional XSeg) on same queue, re-acquire open list.
        if (!submit(slot)) return false;
        const auto t0 = std::chrono::steady_clock::now();
        bool inferOk = p.checkOrt(p.rt->api->RunWithBinding(p.session, nullptr, p.ioBinding), "RunWithBinding");
        if (inferOk && p.xsegReady) {
            inferOk = p.checkOrt(p.rt->api->RunWithBinding(p.xsegSession, nullptr, p.xsegIoBinding), "RunWithBinding(xseg)");
        }
        const auto t1 = std::chrono::steady_clock::now();
        p.lastInferenceMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        Status st = Status::Ok;
        list = ring.acquireNext(slot, st);
        if (!list || !inferOk) return false;

        // 3. Stats pass: interior YCbCr mean/std for Reinhard skin tone alignment.
        Impl::transitionResource(list, p.targetTensor.buffer.Get(),
                                 D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        Impl::transitionResource(list, p.outputTensor.buffer.Get(),
                                 D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        Impl::transitionResource(list, p.maskTensor.buffer.Get(),
                                 D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if (p.xsegReady) {
            Impl::transitionResource(list, p.xsegMaskTensor.buffer.Get(),
                                     D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        tracker.transition(list, p.statsBuffer.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        uint32_t sc[kStatsConstants]{};
        sc[0] = 20u;
        p.statsPass.bind(list, reinterpret_cast<const float*>(sc),
                         pipeline::gpuHandleOf(p.statsPass, 0).ptr,
                         pipeline::gpuHandleOf(p.statsPass, 3).ptr);
        list->Dispatch(1, 1, 1);
        tracker.uavBarrier(list, p.statsBuffer.Get());
        tracker.transition(list, p.statsBuffer.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

        // 4. Inverse warp & feather blend into req.output (only writing inside face contour/mask).
        const UINT blendSet = p.blendCursor;
        p.blendCursor = (p.blendCursor + 1u) % p.totalSets;
        const UINT blendBase = blendSet * kBlendSetSize;

        p.stager.stageSrv(blendInput, &srcSrv, p.blendPass.heap.Get(), blendBase + 0);
        p.stager.stageSrv(facesBuf, &facesSrv, p.blendPass.heap.Get(), blendBase + 1);
        p.stager.stageSrv(shapesBuf, &shapesSrv, p.blendPass.heap.Get(), blendBase + 2);
        pipeline::makeUav(p.device, req.output, req.output->GetDesc().Format,
                          pipeline::cpuHandleOf(p.blendPass, blendBase + 7));

        tracker.transition(list, blendInput, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if (req.faces) tracker.transition(list, req.faces, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if (req.shapes) tracker.transition(list, req.shapes, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker.transition(list, req.output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        uint32_t bc[kBlendConstants]{};
        bc[0] = req.width;
        bc[1] = req.height;
        bc[2] = req.hdrWorking ? 1u : 0u;
        bc[3] = tf.faceSlot;
        bc[4] = bitsOf(req.swapStrength);
        bc[5] = bitsOf(req.colorMatch);
        bc[6] = bitsOf(tf.weight);
        bc[7] = bitsOf(req.minConfidence);
        bc[8] = tf.trackId;
        bc[9] = p.xsegReady ? 1u : 0u;
        p.blendPass.bind(list, reinterpret_cast<const float*>(bc),
                         pipeline::gpuHandleOf(p.blendPass, blendBase).ptr,
                         pipeline::gpuHandleOf(p.blendPass, blendBase + 7).ptr);
        list->Dispatch((req.width + 15u) / 16u, (req.height + 15u) / 16u, 1);
        tracker.uavBarrier(list, req.output);

        // Return persistent ORT-DML tensors to UNORDERED_ACCESS for next face / frame.
        Impl::transitionResource(list, p.targetTensor.buffer.Get(),
                                 D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        Impl::transitionResource(list, p.outputTensor.buffer.Get(),
                                 D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        Impl::transitionResource(list, p.maskTensor.buffer.Get(),
                                 D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if (p.xsegReady) {
            Impl::transitionResource(list, p.xsegMaskTensor.buffer.Get(),
                                     D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        }
        (void)imageElems; (void)maskElems;
        outSwapped = true;
    }

    if (outSwapped) {
        tracker.transition(list, req.output, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    return true;
#endif
}

std::wstring FaceSwapPass::statusNotice(bool swapActive) const {
    if (!swapActive) return {};
    const auto& p = *impl_;
    if (!p.ready) return L"实时换脸：换脸引擎未就绪（缺少 hyperswap_1b_256.onnx / arcface_w600k_r50.onnx 或 ORT DirectML）";
    if (!p.sourceError.empty()) {
        const int needed = MultiByteToWideChar(CP_UTF8, 0, p.sourceError.data(), int(p.sourceError.size()), nullptr, 0);
        if (needed > 0) {
            std::wstring w(size_t(needed), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, p.sourceError.data(), int(p.sourceError.size()), w.data(), needed);
            return L"实时换脸：" + w;
        }
    }
    if (!p.hasSourceEmbedding) return L"实时换脸：请先选择一张清晰的换脸源人物正面图片";
    return {};
}

} // namespace veyra::beauty
