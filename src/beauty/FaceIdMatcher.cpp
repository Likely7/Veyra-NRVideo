#include "veyra/beauty/FaceIdMatcher.h"

#include "OrtDmlShared.h"
#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"
#include "veyra/gfx/CommandSlotRing.h"

#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <unordered_map>

namespace veyra::beauty {
using Microsoft::WRL::ComPtr;

namespace {

constexpr const wchar_t* kModelNames[] = {
    L"arcface_w600k_r50.onnx",
    L"w600k_mbf.onnx",
    L"face_recognition_sface_2021dec.onnx",
};
constexpr UINT kCropConstants = 20;
constexpr UINT kCropSetSize = 4; // t0 Source, t1 Faces, t2 Shapes, u0 OutTensor

uint32_t bitsOf(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

} // namespace

std::filesystem::path locateFaceIdModel() {
    std::error_code ec;
    for (const auto& folder : detail::candidateModelDirectories())
        for (const auto* name : kModelNames)
            if (std::filesystem::is_regular_file(folder / name, ec)) return folder / name;
    return {};
}

float FaceIdMatcher::cosineSimilarity(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.empty() || a.size() != b.size()) return -1.0f;
    double dot = 0.0, na = 0.0, nb = 0.0;
    for (size_t i = 0; i < a.size(); ++i) {
        dot += double(a[i]) * double(b[i]);
        na += double(a[i]) * double(a[i]);
        nb += double(b[i]) * double(b[i]);
    }
    if (na <= 1e-12 || nb <= 1e-12) return -1.0f;
    return float(dot / (std::sqrt(na) * std::sqrt(nb)));
}

struct FaceIdMatcher::Impl {
    struct TrackState {
        bool verified = false;
        bool matched = false;
        bool pending = false;
        uint32_t lastVerifiedFrame = 0;
        uint32_t lastScheduledFrame = 0;
        float posSim = 0.0f;
        float negSim = -1.0f;
        float weight = 0.0f;
        uint32_t lastSeenFrame = 0;
        uint32_t missStreak = 0;
        uint64_t lastVerifiedSeq = 0;
    };

    struct PendingReadback {
        bool active = false;
        uint32_t trackId = 0;
        uint32_t frameCounter = 0;
        uint64_t seq = 0;
    };

#ifdef VEYRA_HAS_FACE_ID_DML
    const detail::OrtDmlRuntime* rt = nullptr;
    ComPtr<IDMLDevice> dmlDevice;
    OrtSessionOptions* options = nullptr;
    OrtSession* session = nullptr;
    OrtMemoryInfo* memory = nullptr;
    OrtIoBinding* ioBinding = nullptr;
    std::string inputName, outputName;

    detail::DmlTensor inputTensor, outputTensor;

    bool checkOrt(OrtStatus* st, const char* what) const {
        return detail::checkOrt(rt, "face-id", st, what);
    }

    bool allocDmlTensor(detail::DmlTensor& t, const int64_t* shape, size_t dims) {
        return detail::allocDmlTensor(rt, device, memory, t, shape, dims);
    }

    void freeDmlTensor(detail::DmlTensor& t) {
        detail::freeDmlTensor(rt, t);
    }
#endif

    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    uint32_t ringSlots = 0;
    uint32_t embedDim = 512;
    std::filesystem::path yunetModelPath;
    std::string modelDescription;
    bool ready = false;

    pipeline::ComputePass cropPass;
    pipeline::DescriptorStager stager;
    ComPtr<ID3D12Resource> dummyFaces, dummyShapes;
    std::vector<ComPtr<ID3D12Resource>> readbacks;
    std::vector<PendingReadback> pending;

    FaceIdReferenceConfig galleryConfig{};
    std::vector<std::vector<float>> positiveGallery;
    std::vector<std::vector<float>> excludeGallery;

    std::unordered_map<uint32_t, TrackState> tracks;
    uint32_t currentFrameCounter = 0;
    uint64_t readbackSeq = 0;
    float currentThreshold = 0.45f;
    float currentExcludeMargin = 0.15f;
    bool hasSliderBaseline = false;

    bool enrollImage(YuNetGpu& detector, ID3D12CommandAllocator* alloc, ID3D12GraphicsCommandList* list,
                     ID3D12Fence* fence, HANDLE fenceEvent, uint64_t& nextFence,
                     const std::filesystem::path& imgPath, std::vector<float>& outEmbed) {
#ifdef VEYRA_HAS_FACE_ID_DML
        uint32_t imgW = 0, imgH = 0;
        std::vector<uint8_t> rgba;
        if (!detail::loadRgbaImageWic(imgPath, imgW, imgH, rgba)) return false;

        // First try without padding, then retry with 25% neutral padding if tight headshot misses detection.
        for (int attempt = 0; attempt < 2; ++attempt) {
            const uint32_t padX = attempt == 0 ? 0u : std::max(32u, imgW / 4u);
            const uint32_t padY = attempt == 0 ? 0u : std::max(32u, imgH / 4u);
            const uint32_t texW = imgW + padX * 2u;
            const uint32_t texH = imgH + padY * 2u;

            if (FAILED(alloc->Reset()) || FAILED(list->Reset(alloc, nullptr))) return false;
            ComPtr<ID3D12Resource> uploadBuf;
            auto tex = detail::uploadPaddedLinearTexture(device, list, rgba, imgW, imgH, padX, padY, uploadBuf);
            if (!tex) return false;

            const double scale = 640.0 / double(std::max(texW, texH));
            const uint32_t detW = std::clamp(uint32_t(std::lround(texW * scale)), 32u, 640u);
            const uint32_t detH = std::clamp(uint32_t(std::lround(texH * scale)), 32u, 640u);
            YuNetGpu::Source src{};
            src.texture = tex.Get();
            src.width = texW;
            src.height = texH;
            if (!detector.record(list, 0, src, detW, detH)) return false;
            if (FAILED(list->Close())) return false;
            ID3D12CommandList* lists[] = {list};
            queue->ExecuteCommandLists(1, lists);
            const uint64_t f1 = ++nextFence;
            if (FAILED(queue->Signal(fence, f1)) || FAILED(fence->SetEventOnCompletion(f1, fenceEvent))) return false;
            WaitForSingleObject(fenceEvent, 10000);

            std::vector<FaceBox> faces;
            if (!detector.collect(0, faces) || faces.empty()) continue;

            // Choose the largest/highest-confidence primary portrait face.
            const auto bestIt = std::max_element(faces.begin(), faces.end(), [](const FaceBox& a, const FaceBox& b) {
                return (a.w * a.h) * a.score < (b.w * b.h) * b.score;
            });
            const FaceBox& best = *bestIt;

            const float sx = float(texW) / float(detW);
            const float sy = float(texH) / float(detH);
            if (FAILED(alloc->Reset()) || FAILED(list->Reset(alloc, nullptr))) return false;

            // Bind tex into enrollment manual-points set (index `ringSlots`).
            const UINT enrollSet = ringSlots;
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = tex->GetDesc().Format;
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MipLevels = 1;
            stager.stageSrv(tex.Get(), &srv, cropPass.heap.Get(), enrollSet * kCropSetSize + 0);

            uint32_t c[kCropConstants]{};
            c[0] = texW; c[1] = texH; c[2] = 0; c[3] = 0; c[4] = 1; // manual points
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

            const auto srvBase = pipeline::gpuHandleOf(cropPass, enrollSet * kCropSetSize).ptr;
            const auto uavBase = pipeline::gpuHandleOf(cropPass, enrollSet * kCropSetSize + 3).ptr;
            cropPass.bind(list, reinterpret_cast<const float*>(c), srvBase, uavBase);
            list->Dispatch((kCropSize + 7) / 8, (kCropSize + 7) / 8, 1);

            D3D12_RESOURCE_BARRIER uav{};
            uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            uav.UAV.pResource = inputTensor.buffer.Get();
            list->ResourceBarrier(1, &uav);
            if (FAILED(list->Close())) return false;
            queue->ExecuteCommandLists(1, lists);

            if (!checkOrt(rt->api->RunWithBinding(session, nullptr, ioBinding), "RunWithBinding(enroll)"))
                return false;

            if (FAILED(alloc->Reset()) || FAILED(list->Reset(alloc, nullptr))) return false;
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition = {outputTensor.buffer.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE};
            list->ResourceBarrier(1, &b);
            list->CopyBufferRegion(readbacks[0].Get(), 0, outputTensor.buffer.Get(), 0, size_t(embedDim) * sizeof(float));
            std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
            list->ResourceBarrier(1, &b);
            if (FAILED(list->Close())) return false;
            queue->ExecuteCommandLists(1, lists);

            const uint64_t f2 = ++nextFence;
            if (FAILED(queue->Signal(fence, f2)) || FAILED(fence->SetEventOnCompletion(f2, fenceEvent))) return false;
            WaitForSingleObject(fenceEvent, 10000);

            void* ptr = nullptr;
            const size_t bytes = size_t(embedDim) * sizeof(float);
            D3D12_RANGE range{0, bytes};
            if (FAILED(readbacks[0]->Map(0, &range, &ptr)) || !ptr) return false;
            outEmbed.resize(embedDim);
            std::memcpy(outEmbed.data(), ptr, bytes);
            D3D12_RANGE none{0, 0};
            readbacks[0]->Unmap(0, &none);
            detail::l2Normalize(outEmbed);
            return true;
        }
        return false;
#else
        (void)detector; (void)alloc; (void)list; (void)fence; (void)fenceEvent; (void)nextFence; (void)imgPath; (void)outEmbed;
        return false;
#endif
    }
};

FaceIdMatcher::FaceIdMatcher() : impl_(std::make_unique<Impl>()) {}
FaceIdMatcher::~FaceIdMatcher() { shutdown(); }

bool FaceIdMatcher::initialize(ID3D12Device* device, ID3D12CommandQueue* queue, uint32_t ringSlots,
                               const std::filesystem::path& explicitModel,
                               const std::filesystem::path& yunetModel,
                               std::string& error) {
    shutdown();
#ifndef VEYRA_HAS_FACE_ID_DML
    (void)device; (void)queue; (void)ringSlots; (void)explicitModel; (void)yunetModel;
    error = "ONNX Runtime DirectML headers unavailable in build";
    return false;
#else
    if (!device || !queue || !ringSlots) {
        error = "invalid FaceIdMatcher arguments";
        return false;
    }
    const auto modelPath = explicitModel.empty() ? locateFaceIdModel() : explicitModel;
    if (modelPath.empty() || !std::filesystem::is_regular_file(modelPath)) {
        error = "Face ID recognition model not found (w600k_mbf.onnx)";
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
    p.yunetModelPath = yunetModel.empty() ? locateFaceModel() : yunetModel;

    if (FAILED(p.rt->createDevice(device, DML_CREATE_DEVICE_FLAG_NONE, IID_PPV_ARGS(&p.dmlDevice)))) {
        error = "DMLCreateDevice failed for Face ID";
        shutdown();
        return false;
    }
    const auto* api = p.rt->api;
    if (!p.checkOrt(api->CreateSessionOptions(&p.options), "CreateSessionOptions") ||
        !p.checkOrt(api->DisableMemPattern(p.options), "DisableMemPattern") ||
        !p.checkOrt(api->SetSessionExecutionMode(p.options, ORT_SEQUENTIAL), "SetSessionExecutionMode") ||
        !p.checkOrt(api->SetSessionGraphOptimizationLevel(p.options, ORT_ENABLE_ALL), "SetSessionGraphOptimizationLevel") ||
        !p.checkOrt(p.rt->dml->SessionOptionsAppendExecutionProvider_DML1(p.options, p.dmlDevice.Get(), queue), "AppendDML1") ||
        !p.checkOrt(api->CreateSession(p.rt->env, modelPath.c_str(), p.options, &p.session), "CreateSession") ||
        !p.checkOrt(api->CreateMemoryInfo("DML", OrtDeviceAllocator, 0, OrtMemTypeDefault, &p.memory), "CreateMemoryInfo")) {
        error = "Face ID ONNX Runtime DirectML session setup failed";
        shutdown();
        return false;
    }

    OrtAllocator* allocator = nullptr;
    if (!p.checkOrt(api->GetAllocatorWithDefaultOptions(&allocator), "GetAllocatorWithDefaultOptions")) {
        error = "ORT allocator query failed";
        shutdown();
        return false;
    }
    char* inRaw = nullptr;
    char* outRaw = nullptr;
    if (!p.checkOrt(api->SessionGetInputName(p.session, 0, allocator, &inRaw), "SessionGetInputName") ||
        !p.checkOrt(api->SessionGetOutputName(p.session, 0, allocator, &outRaw), "SessionGetOutputName")) {
        if (inRaw) (void)api->AllocatorFree(allocator, inRaw);
        if (outRaw) (void)api->AllocatorFree(allocator, outRaw);
        error = "Face ID tensor name query failed";
        shutdown();
        return false;
    }
    p.inputName = inRaw;
    p.outputName = outRaw;
    (void)api->AllocatorFree(allocator, inRaw);
    (void)api->AllocatorFree(allocator, outRaw);

    OrtTypeInfo* outTypeInfo = nullptr;
    if (p.checkOrt(api->SessionGetOutputTypeInfo(p.session, 0, &outTypeInfo), "SessionGetOutputTypeInfo") && outTypeInfo) {
        const OrtTensorTypeAndShapeInfo* tensorInfo = nullptr;
        size_t dimCount = 0;
        if (p.checkOrt(api->CastTypeInfoToTensorInfo(outTypeInfo, &tensorInfo), "CastTypeInfoToTensorInfo") &&
            tensorInfo &&
            p.checkOrt(api->GetDimensionsCount(tensorInfo, &dimCount), "GetDimensionsCount") && dimCount >= 2) {
            std::vector<int64_t> dims(dimCount, 0);
            if (p.checkOrt(api->GetDimensions(tensorInfo, dims.data(), dimCount), "GetDimensions") &&
                dims.back() > 0 && dims.back() <= int64_t(kMaxEmbedDim)) {
                p.embedDim = uint32_t(dims.back());
            }
        }
        api->ReleaseTypeInfo(outTypeInfo);
    }

    const int64_t inShape[4] = {1, 3, int64_t(kCropSize), int64_t(kCropSize)};
    const int64_t outShape[2] = {1, int64_t(p.embedDim)};
    if (!p.allocDmlTensor(p.inputTensor, inShape, 4) ||
        !p.allocDmlTensor(p.outputTensor, outShape, 2) ||
        !p.checkOrt(api->CreateIoBinding(p.session, &p.ioBinding), "CreateIoBinding") ||
        !p.checkOrt(api->BindInput(p.ioBinding, p.inputName.c_str(), p.inputTensor.value), "BindInput") ||
        !p.checkOrt(api->BindOutput(p.ioBinding, p.outputName.c_str(), p.outputTensor.value), "BindOutput")) {
        error = "Face ID zero-copy GPU tensor binding failed";
        shutdown();
        return false;
    }

    std::vector<uint8_t> cs;
    const UINT totalCropSets = ringSlots + 1u;
    if (!p.cropPass.loadShader("BeautyFaceIdCrop.dxil", cs) ||
        !p.cropPass.create(device, cs, totalCropSets * kCropSetSize, 3, 1, kCropConstants) ||
        !p.stager.initialize(device, totalCropSets * 4u + 8u)) {
        error = "Face ID crop pass creation failed";
        shutdown();
        return false;
    }

    p.dummyFaces = detail::makeD3D12Buffer(device, FaceTracker::kFaceEntries * 64, D3D12_HEAP_TYPE_DEFAULT,
                              D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    p.dummyShapes = detail::makeD3D12Buffer(device, FaceMeshGpu::kShapeBytes, D3D12_HEAP_TYPE_DEFAULT,
                               D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    if (!p.dummyFaces || !p.dummyShapes) {
        error = "Face ID fallback descriptor buffer creation failed";
        shutdown();
        return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC facesSrv{};
    facesSrv.Format = DXGI_FORMAT_UNKNOWN;
    facesSrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    facesSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    facesSrv.Buffer.NumElements = FaceTracker::kFaceEntries;
    facesSrv.Buffer.StructureByteStride = 64;

    D3D12_SHADER_RESOURCE_VIEW_DESC shapesSrv = facesSrv;
    shapesSrv.Buffer.NumElements = FaceMeshGpu::kMaxFaces * FaceMeshGpu::kShapeEntries;
    shapesSrv.Buffer.StructureByteStride = 8;

    D3D12_UNORDERED_ACCESS_VIEW_DESC outUav{};
    outUav.Format = DXGI_FORMAT_UNKNOWN;
    outUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    outUav.Buffer.NumElements = 3u * kCropSize * kCropSize;
    outUav.Buffer.StructureByteStride = 4;

    for (UINT set = 0; set < totalCropSets; ++set) {
        p.stager.stageSrv(p.dummyFaces.Get(), &facesSrv, p.cropPass.heap.Get(), set * kCropSetSize + 1);
        p.stager.stageSrv(p.dummyShapes.Get(), &shapesSrv, p.cropPass.heap.Get(), set * kCropSetSize + 2);
        device->CreateUnorderedAccessView(p.inputTensor.buffer.Get(), nullptr, &outUav,
                                          pipeline::cpuHandleOf(p.cropPass, set * kCropSetSize + 3));
    }

    p.readbacks.resize(ringSlots);
    p.pending.resize(ringSlots);
    for (uint32_t s = 0; s < ringSlots; ++s) {
        p.readbacks[s] = detail::makeD3D12Buffer(device, uint64_t(kMaxEmbedDim) * sizeof(float), D3D12_HEAP_TYPE_READBACK,
                                    D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        if (!p.readbacks[s]) {
            error = "Face ID readback buffer allocation failed";
            shutdown();
            return false;
        }
    }

    p.modelDescription = std::format("{} ({}-D, ORT-DML)", modelPath.filename().string(), p.embedDim);
    p.ready = true;
    log::info("face-id", std::format("matcher ready: {}; in={} out={} slots={}",
                                     p.modelDescription, p.inputName, p.outputName, ringSlots));
    return true;
#endif
}

void FaceIdMatcher::shutdown() {
    auto& p = *impl_;
    p.ready = false;
    p.tracks.clear();
    p.positiveGallery.clear();
    p.excludeGallery.clear();
    p.galleryConfig = {};
    p.readbacks.clear();
    p.pending.clear();
    p.dummyFaces.Reset();
    p.dummyShapes.Reset();
    p.cropPass = {};
    p.stager = {};
#ifdef VEYRA_HAS_FACE_ID_DML
    if (p.rt && p.rt->api) {
        if (p.ioBinding) p.rt->api->ReleaseIoBinding(p.ioBinding);
        p.freeDmlTensor(p.inputTensor);
        p.freeDmlTensor(p.outputTensor);
        if (p.session) p.rt->api->ReleaseSession(p.session);
        if (p.options) p.rt->api->ReleaseSessionOptions(p.options);
        if (p.memory) p.rt->api->ReleaseMemoryInfo(p.memory);
    }
    p.ioBinding = nullptr;
    p.session = nullptr;
    p.options = nullptr;
    p.memory = nullptr;
    p.dmlDevice.Reset();
#endif
    p.device = nullptr;
    p.queue = nullptr;
    p.ringSlots = 0;
}

bool FaceIdMatcher::ready() const { return impl_->ready; }
uint32_t FaceIdMatcher::embeddingDim() const { return impl_->embedDim; }
const std::string& FaceIdMatcher::modelDescription() const { return impl_->modelDescription; }
size_t FaceIdMatcher::positiveCount() const { return impl_->positiveGallery.size(); }
size_t FaceIdMatcher::excludeCount() const { return impl_->excludeGallery.size(); }
const FaceIdReferenceConfig& FaceIdMatcher::galleryConfig() const { return impl_->galleryConfig; }

bool FaceIdMatcher::syncGallery(const FaceIdReferenceConfig& config, std::string& error) {
    auto& p = *impl_;
    if (!p.ready) { error = "Face ID matcher not initialized"; return false; }
    FaceIdReferenceConfig normalized = config;
    const auto effectiveExclude = BeautyFaceIdStore::effectiveExcludeDir(config);
    normalized.excludeDir = effectiveExclude;
    if (normalized == p.galleryConfig && (!p.positiveGallery.empty() || normalized.positiveDir.empty()))
        return true;

    p.galleryConfig = normalized;
    p.positiveGallery.clear();
    p.excludeGallery.clear();
    resetTracks();

    const auto posFiles = BeautyFaceIdStore::listImages(normalized.positiveDir);
    const auto negFiles = BeautyFaceIdStore::listImages(normalized.excludeDir);
    if (posFiles.empty() && negFiles.empty()) return true;
    if (p.yunetModelPath.empty()) {
        error = "YuNet face detection model missing for reference folder enrollment";
        return false;
    }

    // Short-lived detector & command list: freed as soon as gallery embeddings finish.
    YuNetGpu detector;
    YuNetConfig cfg{};
    cfg.ringSlots = 1;
    cfg.readback = true;
    cfg.scoreThreshold = 0.45f;
    if (!detector.initialize(p.device, p.yunetModelPath, cfg, error)) return false;

    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    const auto queueType = p.queue->GetDesc().Type;
    if (FAILED(p.device->CreateCommandAllocator(queueType, IID_PPV_ARGS(&alloc))) ||
        FAILED(p.device->CreateCommandList(0, queueType, alloc.Get(), nullptr, IID_PPV_ARGS(&list))) ||
        FAILED(list->Close()) ||
        FAILED(p.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
        error = "enrollment D3D12 helper allocation failed";
        return false;
    }
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event) { error = "enrollment event creation failed"; return false; }
    struct EventCloser { HANDLE h = nullptr; ~EventCloser() { if (h) CloseHandle(h); } } closer{event};
    uint64_t nextFence = 0;

    for (const auto& img : posFiles) {
        std::vector<float> emb;
        if (p.enrollImage(detector, alloc.Get(), list.Get(), fence.Get(), event, nextFence, img, emb)) {
            p.positiveGallery.push_back(std::move(emb));
        } else {
            log::warn("face-id", std::format("no face detected in positive reference {}", img.filename().string()));
        }
    }
    for (const auto& img : negFiles) {
        std::vector<float> emb;
        if (p.enrollImage(detector, alloc.Get(), list.Get(), fence.Get(), event, nextFence, img, emb)) {
            p.excludeGallery.push_back(std::move(emb));
        } else {
            log::warn("face-id", std::format("no face detected in exclude reference {}", img.filename().string()));
        }
    }
    log::info("face-id", std::format("gallery synced: positive={}/{} exclude={}/{}",
                                     p.positiveGallery.size(), posFiles.size(),
                                     p.excludeGallery.size(), negFiles.size()));
    return true;
}

void FaceIdMatcher::collect(uint32_t slot) {
    auto& p = *impl_;
    if (!p.ready || slot >= p.ringSlots || !p.pending[slot].active) return;
    const auto info = p.pending[slot];
    p.pending[slot] = {};

    auto& state = p.tracks[info.trackId];
    state.pending = false;
    if (state.verified && info.seq < state.lastVerifiedSeq) return;

    void* ptr = nullptr;
    const size_t bytes = size_t(p.embedDim) * sizeof(float);
    D3D12_RANGE range{0, bytes};
    if (SUCCEEDED(p.readbacks[slot]->Map(0, &range, &ptr)) && ptr) {
        std::vector<float> emb(p.embedDim);
        std::memcpy(emb.data(), ptr, bytes);
        D3D12_RANGE none{0, 0};
        p.readbacks[slot]->Unmap(0, &none);
        detail::l2Normalize(emb);

        float posBest = -1.0f;
        for (const auto& ref : p.positiveGallery) posBest = std::max(posBest, cosineSimilarity(emb, ref));
        float negBest = -1.0f;
        for (const auto& neg : p.excludeGallery) negBest = std::max(negBest, cosineSimilarity(emb, neg));

        state.posSim = posBest;
        state.negSim = negBest;
        state.verified = true;
        state.lastVerifiedFrame = info.frameCounter;
        state.lastVerifiedSeq = info.seq;

        const bool strictMatch = !p.positiveGallery.empty() &&
                                 posBest >= p.currentThreshold &&
                                 (p.excludeGallery.empty() || (posBest - negBest) >= p.currentExcludeMargin);
        if (!state.matched) {
            if (strictMatch) {
                state.matched = true;
                state.missStreak = 0;
            }
        } else {
            // Sticky hysteresis: once a Track ID is locked, tolerate pose/glasses dips
            // unless an exclusion face clearly wins or 3 consecutive reverifications fail.
            const bool strongExclude = !p.excludeGallery.empty() &&
                                       negBest >= p.currentThreshold &&
                                       negBest > posBest + 0.05f;
            const float keepThreshold = std::max(0.20f, p.currentThreshold - 0.16f);
            if (p.positiveGallery.empty() || strongExclude) {
                state.matched = false;
                state.missStreak = 0;
            } else if (posBest >= keepThreshold) {
                state.missStreak = 0;
            } else {
                ++state.missStreak;
                if (state.missStreak >= 3u) {
                    state.matched = false;
                    state.missStreak = 0;
                }
            }
        }
    }
}

int FaceIdMatcher::chooseSlotToVerify(const std::array<BeautyFaceData, 9>& latestFaces,
                                      float minConfidence, uint32_t frameCounter) {
    auto& p = *impl_;
    if (!p.ready || p.positiveGallery.empty()) return -1;
    p.currentFrameCounter = frameCounter;

    const uint32_t count = std::min(latestFaces[0].meta[0], 8u);
    int newTrackSlot = -1;
    float bestNewPriority = -1.0f;
    int oldestDueSlot = -1;
    uint32_t maxAge = 0;

    for (uint32_t i = 0; i < count; ++i) {
        const auto& f = latestFaces[1 + i];
        if (f.shape[2] < minConfidence || f.shape[3] <= 0.0f) continue;
        const uint32_t trackId = f.meta[0];
        if (trackId == 0) continue;

        auto& st = p.tracks[trackId];
        st.lastSeenFrame = frameCounter;
        if (st.pending && frameCounter >= st.lastScheduledFrame && (frameCounter - st.lastScheduledFrame) < (p.ringSlots + 2u))
            continue;

        if (!st.verified) {
            // Prioritize the largest / highest-confidence foreground face first.
            const float prio = std::max(0.0f, f.box[2] * f.box[3]) * std::max(0.01f, f.shape[2]);
            if (newTrackSlot < 0 || prio > bestNewPriority) {
                newTrackSlot = int(i);
                bestNewPriority = prio;
            }
            continue;
        }
        const uint32_t age = frameCounter >= st.lastVerifiedFrame ? (frameCounter - st.lastVerifiedFrame) : kReverifyIntervalFrames;
        if (age >= kReverifyIntervalFrames && age >= maxAge) {
            maxAge = age;
            oldestDueSlot = int(i);
        }
    }

    const int chosen = newTrackSlot >= 0 ? newTrackSlot : oldestDueSlot;
    if (chosen >= 0) {
        const uint32_t tid = latestFaces[1 + chosen].meta[0];
        auto& st = p.tracks[tid];
        st.pending = true;
        st.lastScheduledFrame = frameCounter;
    }
    return chosen;
}

bool FaceIdMatcher::recordCrop(ID3D12GraphicsCommandList* list, pipeline::StateTracker& tracker, const FrameSchedule& req) {
    auto& p = *impl_;
#ifndef VEYRA_HAS_FACE_ID_DML
    (void)list; (void)tracker; (void)req; return false;
#else
    if (!p.ready || !list || !req.source || !req.width || !req.height || req.faceSlot >= 8 || req.slot >= p.ringSlots)
        return false;

    const UINT setBase = req.slot * kCropSetSize;
    D3D12_SHADER_RESOURCE_VIEW_DESC srcSrv{};
    srcSrv.Format = req.source->GetDesc().Format;
    srcSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srcSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srcSrv.Texture2D.MipLevels = 1;
    p.stager.stageSrv(req.source, &srcSrv, p.cropPass.heap.Get(), setBase + 0);

    D3D12_SHADER_RESOURCE_VIEW_DESC facesSrv{};
    facesSrv.Format = DXGI_FORMAT_UNKNOWN;
    facesSrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    facesSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    facesSrv.Buffer.NumElements = FaceTracker::kFaceEntries;
    facesSrv.Buffer.StructureByteStride = 64;
    p.stager.stageSrv(req.faces ? req.faces : p.dummyFaces.Get(), &facesSrv, p.cropPass.heap.Get(), setBase + 1);

    D3D12_SHADER_RESOURCE_VIEW_DESC shapesSrv = facesSrv;
    shapesSrv.Buffer.NumElements = FaceMeshGpu::kMaxFaces * FaceMeshGpu::kShapeEntries;
    shapesSrv.Buffer.StructureByteStride = 8;
    p.stager.stageSrv(req.shapes ? req.shapes : p.dummyShapes.Get(), &shapesSrv, p.cropPass.heap.Get(), setBase + 2);

    tracker.transition(list, req.source, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if (req.faces) tracker.transition(list, req.faces, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if (req.shapes) tracker.transition(list, req.shapes, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    uint32_t c[kCropConstants]{};
    c[0] = req.width;
    c[1] = req.height;
    c[2] = req.hdr ? 1u : 0u;
    c[3] = req.faceSlot;
    c[4] = 0u;

    const auto srvBase = pipeline::gpuHandleOf(p.cropPass, setBase).ptr;
    const auto uavBase = pipeline::gpuHandleOf(p.cropPass, setBase + 3).ptr;
    p.cropPass.bind(list, reinterpret_cast<const float*>(c), srvBase, uavBase);
    list->Dispatch((kCropSize + 7) / 8, (kCropSize + 7) / 8, 1);

    D3D12_RESOURCE_BARRIER uav{};
    uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    uav.UAV.pResource = p.inputTensor.buffer.Get();
    list->ResourceBarrier(1, &uav);
    return true;
#endif
}

bool FaceIdMatcher::runInference() {
    auto& p = *impl_;
#ifndef VEYRA_HAS_FACE_ID_DML
    return false;
#else
    if (!p.ready) return false;
    return p.checkOrt(p.rt->api->RunWithBinding(p.session, nullptr, p.ioBinding), "RunWithBinding");
#endif
}

bool FaceIdMatcher::recordReadback(ID3D12GraphicsCommandList* list, uint32_t slot, uint32_t trackId, uint32_t frameCounter) {
    auto& p = *impl_;
#ifndef VEYRA_HAS_FACE_ID_DML
    (void)list; (void)slot; (void)trackId; (void)frameCounter; return false;
#else
    if (!p.ready || !list || slot >= p.ringSlots) return false;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {p.outputTensor.buffer.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1, &b);
    list->CopyBufferRegion(p.readbacks[slot].Get(), 0, p.outputTensor.buffer.Get(), 0, size_t(p.embedDim) * sizeof(float));
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(1, &b);
    p.pending[slot] = {true, trackId, frameCounter, ++p.readbackSeq};
    return true;
#endif
}

bool FaceIdMatcher::inferImmediate(const FrameSchedule& req, ID3D12GraphicsCommandList* list,
                                   pipeline::StateTracker& tracker, gfx::CommandSlotRing& ring,
                                   uint32_t& slot, std::vector<float>& embedding) {
    auto& p = *impl_;
#ifndef VEYRA_HAS_FACE_ID_DML
    (void)req; (void)list; (void)tracker; (void)ring; (void)slot; (void)embedding; return false;
#else
    if (!recordCrop(list, tracker, req)) return false;
    if (!ring.submitAndSignal(slot)) return false;
    if (!runInference()) return false;
    Status st = Status::Ok;
    list = ring.acquireNext(slot, st);
    if (!list) return false;
    if (!recordReadback(list, slot, req.trackId, 0)) return false;
    if (!ring.submitAndSignal(slot) || !ring.waitIdle()) return false;
    p.pending[slot].active = false;

    void* ptr = nullptr;
    const size_t bytes = size_t(p.embedDim) * sizeof(float);
    D3D12_RANGE range{0, bytes};
    if (FAILED(p.readbacks[slot]->Map(0, &range, &ptr)) || !ptr) return false;
    embedding.resize(p.embedDim);
    std::memcpy(embedding.data(), ptr, bytes);
    D3D12_RANGE none{0, 0};
    p.readbacks[slot]->Unmap(0, &none);
    detail::l2Normalize(embedding);
    return true;
#endif
}

bool FaceIdMatcher::resolveStillFrame(ID3D12GraphicsCommandList*& list, pipeline::StateTracker& tracker,
                                      gfx::CommandSlotRing& ring, uint32_t& slot,
                                      FaceTracker& faceTracker, ID3D12Resource* source,
                                      uint32_t width, uint32_t height, bool hdr, float minConfidence) {
    auto& p = *impl_;
    if (!p.ready || !list || !source || p.positiveGallery.empty()) return true;
    // Wait for FaceTracker's detection & mesh dispatches already recorded in `list`.
    if (!ring.submitAndSignal(slot) || !ring.waitIdle()) return false;
    faceTracker.collect(slot);

    const auto& latest = faceTracker.latestFaces();
    const uint32_t count = std::min(latest[0].meta[0], 8u);
    Status st = Status::Ok;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& f = latest[1 + i];
        if (f.shape[2] < minConfidence || f.shape[3] <= 0.0f || f.meta[0] == 0) continue;
        ID3D12GraphicsCommandList* cropList = ring.acquireNext(slot, st);
        if (!cropList) return false;
        FrameSchedule req{};
        req.source = source;
        req.width = width;
        req.height = height;
        req.hdr = hdr;
        req.slot = slot;
        req.faces = faceTracker.faces();
        req.shapes = faceTracker.shapes();
        req.faceSlot = i;
        req.trackId = f.meta[0];
        std::vector<float> emb;
        if (!inferImmediate(req, cropList, tracker, ring, slot, emb)) return false;

        float posBest = -1.0f;
        for (const auto& ref : p.positiveGallery) posBest = std::max(posBest, cosineSimilarity(emb, ref));
        float negBest = -1.0f;
        for (const auto& neg : p.excludeGallery) negBest = std::max(negBest, cosineSimilarity(emb, neg));

        auto& state = p.tracks[req.trackId];
        state.posSim = posBest;
        state.negSim = negBest;
        state.verified = true;
        state.pending = false;
        state.lastVerifiedFrame = faceTracker.frameCounter();
        state.matched = posBest >= p.currentThreshold &&
                        (p.excludeGallery.empty() || (posBest - negBest) >= p.currentExcludeMargin);
    }
    list = ring.acquireNext(slot, st);
    return list != nullptr;
}

void FaceIdMatcher::resetTracks() {
    auto& p = *impl_;
    p.tracks.clear();
    for (auto& pr : p.pending) pr = {};
}

std::array<float, 8> FaceIdMatcher::stepWeights(const std::array<BeautyFaceData, 9>& latestFaces,
                                                float minConfidence, float threshold, float excludeMargin,
                                                float dtMs, bool instant) {
    auto& p = *impl_;
    const bool sliderChanged = p.hasSliderBaseline &&
                               (std::abs(threshold - p.currentThreshold) > 1e-4f ||
                                std::abs(excludeMargin - p.currentExcludeMargin) > 1e-4f);
    p.currentThreshold = threshold;
    p.currentExcludeMargin = excludeMargin;
    p.hasSliderBaseline = true;

    std::array<float, 8> weights{};
    if (!p.ready || p.positiveGallery.empty()) return weights;

    const float stepIn = (instant || dtMs <= 0.0f) ? (instant ? 1.0f : 0.0f) : std::clamp(dtMs / kFadeInMs, 0.0f, 1.0f);
    const float stepOut = (instant || dtMs <= 0.0f) ? (instant ? 1.0f : 0.0f) : std::clamp(dtMs / kFadeOutMs, 0.0f, 1.0f);
    const uint32_t count = std::min(latestFaces[0].meta[0], 8u);
    for (uint32_t i = 0; i < count; ++i) {
        const auto& f = latestFaces[1 + i];
        if (f.shape[2] < minConfidence || f.shape[3] <= 0.0f || f.meta[0] == 0) continue;
        const uint32_t tid = f.meta[0];
        auto it = p.tracks.find(tid);
        if (it == p.tracks.end() || !it->second.verified) {
            weights[i] = 0.0f;
            continue;
        }
        auto& st = it->second;
        // Only re-evaluate strictly when the user moves threshold/margin sliders;
        // otherwise preserve the sticky hysteresis decision from collect().
        if (sliderChanged) {
            st.matched = st.posSim >= threshold &&
                         (p.excludeGallery.empty() || (st.posSim - st.negSim) >= excludeMargin);
            st.missStreak = 0;
        }
        const float target = st.matched ? 1.0f : 0.0f;
        if (instant) st.weight = target;
        else if (st.weight < target) st.weight = std::min(target, st.weight + stepIn);
        else if (st.weight > target) st.weight = std::max(target, st.weight - stepOut);
        weights[i] = st.weight;
    }

    // Prune stale tracks well after disappearance to bound memory.
    for (auto it = p.tracks.begin(); it != p.tracks.end();) {
        if (p.currentFrameCounter > it->second.lastSeenFrame + 300u && !it->second.pending)
            it = p.tracks.erase(it);
        else
            ++it;
    }
    return weights;
}

FaceIdMatcher::TrackDebug FaceIdMatcher::inspectTrack(uint32_t trackId) const {
    const auto it = impl_->tracks.find(trackId);
    if (it == impl_->tracks.end()) return {};
    return {it->second.verified, it->second.matched, it->second.posSim, it->second.negSim, it->second.weight};
}

std::wstring FaceIdMatcher::statusNotice(bool targetOnlyActive) const {
    if (!targetOnlyActive) return {};
    const auto& p = *impl_;
    if (!p.ready) return L"定向美颜：Face ID 识别引擎未就绪（缺少 w600k_mbf.onnx 或 ORT DirectML）";
    if (p.positiveGallery.empty()) return L"定向美颜：请先选择包含目标人物正样本图片的文件夹";
    return {};
}

} // namespace veyra::beauty
