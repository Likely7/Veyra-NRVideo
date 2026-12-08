#include "veyra/beauty/FaceSwapper.h"

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>
#include <wrl/client.h>

#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"

#if defined(__has_include) && __has_include("onnxruntime_c_api.h") && __has_include("dml_provider_factory.h")
#include <DirectML.h>
#include "dml_provider_factory.h"
#include "onnxruntime_c_api.h"
#define VEYRA_FACE_SWAPPER_HAS_ORT 1
#else
#define VEYRA_FACE_SWAPPER_HAS_ORT 0
#endif

namespace veyra::beauty {
using Microsoft::WRL::ComPtr;
namespace {
constexpr const wchar_t* kModelNames[] = {L"uniface_256.onnx", L"inswapper_128.onnx", L"inswapper_128_fp16.onnx"};

// Reads the swapper's embedding-map matrix (the model's last graph
// initializer, "buff2fs" 512x512): the official INSwapper projects the
// normalized ArcFace embedding through it and renormalizes before inference.
// Minimal protobuf walk (ModelProto.graph field 7 -> GraphProto.initializer
// field 5 -> TensorProto raw/float data); float and float16 payloads handled.
bool readVarint(const uint8_t*& p, const uint8_t* end, uint64_t& value) {
    value = 0;
    int shift = 0;
    while (p < end && shift < 64) {
        const uint8_t byte = *p++;
        value |= uint64_t(byte & 0x7f) << shift;
        if (!(byte & 0x80)) return true;
        shift += 7;
    }
    return false;
}

float halfToFloat(uint16_t h) {
    const uint32_t sign = uint32_t(h & 0x8000) << 16;
    const uint32_t exp = (h >> 10) & 0x1f;
    uint32_t frac = h & 0x3ff;
    uint32_t bits;
    if (exp == 0) {
        if (!frac) return sign ? -0.0f : 0.0f;
        int e = -1;
        uint32_t f = frac;
        do { f <<= 1; --e; } while (!(f & 0x400));
        frac = f & 0x3ff;
        bits = sign | (uint32_t(127 - 15 - e) << 23) | (frac << 13);
    } else if (exp == 31) {
        bits = sign | 0x7f800000u | (frac << 13);
    } else {
        bits = sign | ((exp - 15 + 127) << 23) | (frac << 13);
    }
    float out;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

bool loadEmap(const std::filesystem::path& modelPath, std::vector<float>& out) {
    std::ifstream file(modelPath, std::ios::binary | std::ios::ate);
    if (!file) return false;
    const std::streamsize size = file.tellg();
    if (size <= 0) return false;
    file.seekg(0);
    std::vector<uint8_t> modelBytes((size_t(size)));
    if (!file.read(reinterpret_cast<char*>(modelBytes.data()), size)) return false;
    const uint8_t* begin = modelBytes.data();
    const uint8_t* end = begin + modelBytes.size();
    const auto nextField = [&](const uint8_t*& p, const uint8_t* limit, uint32_t& field, uint32_t& wire) {
        uint64_t tag = 0;
        if (!readVarint(p, limit, tag)) return false;
        field = uint32_t(tag >> 3);
        wire = uint32_t(tag & 7);
        return field != 0;
    };
    const uint8_t* graphBegin = nullptr;
    const uint8_t* graphEnd = nullptr;
    for (const uint8_t* p = begin; p < end;) {
        uint32_t field = 0, wire = 0;
        if (!nextField(p, end, field, wire)) break;
        if (wire == 2) {
            uint64_t len = 0;
            if (!readVarint(p, end, len) || p + len > end) return false;
            if (field == 7 && !graphBegin) { graphBegin = p; graphEnd = p + len; }
            p += len;
        } else if (wire == 0) {
            uint64_t skipped = 0;
            if (!readVarint(p, end, skipped)) return false;
        } else if (wire == 5) {
            if (p + 4 > end) return false;
            p += 4;
        } else if (wire == 1) {
            if (p + 8 > end) return false;
            p += 8;
        } else {
            return false;
        }
        if (graphBegin && p >= graphEnd) break;
    }
    if (!graphBegin) return false;
    const uint8_t* lastInitBegin = nullptr;
    const uint8_t* lastInitEnd = nullptr;
    for (const uint8_t* p = graphBegin; p < graphEnd;) {
        uint32_t field = 0, wire = 0;
        if (!nextField(p, graphEnd, field, wire)) break;
        if (wire == 2) {
            uint64_t len = 0;
            if (!readVarint(p, graphEnd, len) || p + len > graphEnd) return false;
            if (field == 5) { lastInitBegin = p; lastInitEnd = p + len; }
            p += len;
        } else if (wire == 0) {
            uint64_t skipped = 0;
            if (!readVarint(p, graphEnd, skipped)) return false;
        } else if (wire == 5) {
            if (p + 4 > graphEnd) return false;
            p += 4;
        } else if (wire == 1) {
            if (p + 8 > graphEnd) return false;
            p += 8;
        } else {
            return false;
        }
    }
    if (!lastInitBegin) return false;
    uint64_t dataType = 0;
    const uint8_t* rawBegin = nullptr;
    size_t rawSize = 0;
    std::vector<float> floatData;
    for (const uint8_t* p = lastInitBegin; p < lastInitEnd;) {
        uint32_t field = 0, wire = 0;
        if (!nextField(p, lastInitEnd, field, wire)) break;
        if (field == 2 && wire == 0) {
            if (!readVarint(p, lastInitEnd, dataType)) return false;
        } else if (field == 9 && wire == 2) {
            uint64_t len = 0;
            if (!readVarint(p, lastInitEnd, len) || p + len > lastInitEnd) return false;
            rawBegin = p;
            rawSize = size_t(len);
            p += len;
        } else if (field == 4 && wire == 2) {
            uint64_t len = 0;
            if (!readVarint(p, lastInitEnd, len) || p + len > lastInitEnd || (len % 4) != 0) return false;
            floatData.resize(len / 4);
            if (!floatData.empty()) std::memcpy(floatData.data(), p, size_t(len));
            p += len;
        } else if (field == 4 && wire == 5) {
            if (p + 4 > lastInitEnd) return false;
            float v;
            std::memcpy(&v, p, 4);
            floatData.push_back(v);
            p += 4;
        } else if (wire == 2) {
            uint64_t len = 0;
            if (!readVarint(p, lastInitEnd, len) || p + len > lastInitEnd) return false;
            p += len;
        } else if (wire == 0) {
            uint64_t skipped = 0;
            if (!readVarint(p, lastInitEnd, skipped)) return false;
        } else if (wire == 5) {
            if (p + 4 > lastInitEnd) return false;
            p += 4;
        } else if (wire == 1) {
            if (p + 8 > lastInitEnd) return false;
            p += 8;
        } else {
            return false;
        }
    }
    constexpr size_t kEmapFloats = 512 * 512;
    out.clear();
    if (rawBegin && rawSize) {
        if (dataType == 1 && rawSize == kEmapFloats * 4) {
            out.resize(kEmapFloats);
            std::memcpy(out.data(), rawBegin, rawSize);
        } else if (dataType == 10 && rawSize == kEmapFloats * 2) {
            out.resize(kEmapFloats);
            for (size_t i = 0; i < kEmapFloats; ++i) {
                uint16_t hv;
                std::memcpy(&hv, rawBegin + i * 2, 2);
                out[i] = halfToFloat(hv);
            }
        } else {
            return false;
        }
    } else if (floatData.size() == kEmapFloats) {
        out = floatData;
    } else {
        return false;
    }
    for (float v : out)
        if (!std::isfinite(v)) return false;
    return true;
}

std::filesystem::path exeDirectory() {
    wchar_t exe[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
    return length && length < std::size(exe) ? std::filesystem::path(exe).parent_path() : std::filesystem::current_path();
}

bool isFile(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

std::filesystem::path findOrtDll() {
    const auto root = runtime::applicationRoot();
    const std::filesystem::path dlls[] = {
        exeDirectory() / "runtime" / "vfg-dml" / L"onnxruntime.dll",
        root / "app" / "runtime" / "vfg-dml" / L"onnxruntime.dll",
        root / "runtime" / "vfg-dml" / L"onnxruntime.dll",
        root / "runtime" / "rife" / L"onnxruntime.dll",
        runtime::userDataDirectory() / "components" / "rife" / L"onnxruntime.dll",
    };
    for (const auto& candidate : dlls)
        if (isFile(candidate)) return candidate;
    return {};
}
} // namespace

std::filesystem::path locateFaceSwapperModel()
{
    const auto root = runtime::applicationRoot();
    const std::filesystem::path folders[] = {root / "runtime" / "models", root / "runtime_local" / "models", exeDirectory() / "models"};
    for (const auto& folder : folders)
        for (const auto* name : kModelNames)
            if (isFile(folder / name)) return folder / name;
    return {};
}

struct FaceSwapper::Impl {
    void* module_ = nullptr;
    const void* api_ = nullptr;
    void* env_ = nullptr;
    void* session_ = nullptr;
    std::string targetName_ = "target", sourceName_ = "source", outputName_ = "output";
    std::vector<float> emap_;   // 512x512 embedding-projection matrix from the model file (inswapper only)
    FaceSwapperKind kind_ = FaceSwapperKind::Inswapper;
    uint32_t cropSize_ = 128;
    std::string error_;
    bool dml_ = false;

    struct Job {
        std::array<uint8_t, FaceSwapper::kMaxCrop * FaceSwapper::kMaxCrop * 3> rgb{};
        std::array<uint8_t, FaceSwapper::kMaxCrop * FaceSwapper::kMaxCrop * 3> sourceFrame{};
        std::array<float, 512> embedding{};
        uint64_t seq = 0;
        bool hasSourceFrame = false;
        std::array<float, 3> liveMean{};
        std::array<float, 3> liveStd{};
        bool hasLiveStats = false;
        bool valid = false;
    };
    struct Out {
        std::array<uint8_t, FaceSwapper::kMaxCrop * FaceSwapper::kMaxCrop * 4> rgba{};
        uint64_t seq = 0;
        bool valid = false;
    };
    std::mutex mutex_;
    std::condition_variable cv_;
    Job job_;
    Out out_;
    bool busy_ = false;
    bool stop_ = false;
    std::thread worker_;

#if VEYRA_FACE_SWAPPER_HAS_ORT
    ComPtr<IDMLDevice> dmlDevice_;
    ComPtr<ID3D12CommandQueue> dmlQueue_;
    const OrtApi* api() const { return static_cast<const OrtApi*>(api_); }

    bool runSwap(const Job& job, Out& result) {
        const auto* api = this->api();
        const uint32_t size = cropSize_;
        const size_t pixels = size_t(size) * size;
        const bool uniface = kind_ == FaceSwapperKind::Uniface;
        std::vector<float> input(3 * pixels);
        for (size_t i = 0; i < pixels; ++i) {
            for (int c = 0; c < 3; ++c) {
                const float v = job.rgb[i * 3 + c] / 255.0f;
                input[c * pixels + i] = uniface ? (v - 0.5f) * 2.0f : v;
            }
        }
        const int64_t shape[] = {1, 3, int64_t(size), int64_t(size)};
        OrtAllocator* allocator = nullptr;
        OrtValue* tensor = nullptr;
        OrtValue* latentValue = nullptr;
        OrtValue* output = nullptr;
        const auto fail = [&](OrtStatusPtr status, const char* what) {
            if (status) {
                OrtStatus* s = status;
                log::warn("beauty-swap", std::string(what) + ": " + std::string(api->GetErrorMessage(s)));
                api->ReleaseStatus(s);
            }
            if (output) api->ReleaseValue(output);
            if (latentValue) api->ReleaseValue(latentValue);
            if (tensor) api->ReleaseValue(tensor);
            return false;
        };
        if (OrtStatusPtr status = api->GetAllocatorWithDefaultOptions(&allocator); status || !allocator)
            return fail(status, "getting the default allocator failed");
        const OrtMemoryInfo* memory = allocator->Info(allocator);
        if (!memory) return fail(nullptr, "getting allocator info failed");
        if (OrtStatusPtr status = api->CreateTensorWithDataAsOrtValue(memory, input.data(), input.size() * sizeof(float), shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &tensor); status || !tensor)
            return fail(status, "creating the swapper input tensor failed");
        const int64_t embShape[] = {1, 512};
        std::array<float, 512> latent{};
        std::vector<float> sourceFrame;
        const float* sourceData = nullptr;
        size_t sourceCount = 0;
        const int64_t* sourceShape = embShape;
        int64_t frameShape[4] = {1, 3, int64_t(size), int64_t(size)};
        if (uniface) {
            // UniFace conditions on the aligned source image ([0,1] RGB).
            if (!job.hasSourceFrame) return fail(nullptr, "UniFace job has no source frame");
            sourceFrame.resize(3 * pixels);
            for (size_t i = 0; i < pixels; ++i)
                for (int c = 0; c < 3; ++c) sourceFrame[c * pixels + i] = job.sourceFrame[i * 3 + c] / 255.0f;
            sourceData = sourceFrame.data();
            sourceCount = sourceFrame.size();
            sourceShape = frameShape;
        } else {
            // The swapper conditions on the embedding projected through the
            // model's embedding map and renormalized (official INSwapper.get()).
            if (emap_.size() != 512 * 512) return fail(nullptr, "swapper embedding map unavailable");
            double norm = 0.0;
            for (size_t i = 0; i < 512; ++i) {
                double sum = 0.0;
                for (size_t j = 0; j < 512; ++j) sum += double(job.embedding[j]) * double(emap_[j * 512 + i]);
                latent[i] = float(sum);
                norm += sum * sum;
            }
            if (!(norm > 1e-24)) return fail(nullptr, "swapper latent is degenerate");
            const float invNorm = float(1.0 / std::sqrt(norm));
            for (float& v : latent) v *= invNorm;
            sourceData = latent.data();
            sourceCount = latent.size();
        }
        if (OrtStatusPtr status = api->CreateTensorWithDataAsOrtValue(memory, const_cast<float*>(sourceData), sourceCount * sizeof(float), sourceShape, uniface ? 4 : 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &latentValue); status || !latentValue)
            return fail(status, "creating the swapper source tensor failed");
        const char* inputs[] = {targetName_.c_str(), sourceName_.c_str()};
        OrtValue* values[] = {tensor, latentValue};
        const char* outputs[] = {outputName_.c_str()};
        if (OrtStatusPtr status = api->Run(static_cast<OrtSession*>(session_), nullptr, inputs, values, 2, outputs, 1, &output); status || !output)
            return fail(status, "running the face swapper failed");
        float* data = nullptr;
        if (OrtStatusPtr status = api->GetTensorMutableData(output, reinterpret_cast<void**>(&data)); status || !data)
            return fail(status, "reading the swapper output failed");
        for (size_t i = 0; i < pixels; ++i) {
            for (int c = 0; c < 3; ++c) {
                float v = data[size_t(c) * pixels + i];
                if (uniface) v = v * 0.5f + 0.5f;
                v = std::clamp(v, 0.0f, 1.0f);
                result.rgba[i * 4 + c] = uint8_t(std::lround(v * 255.0f));
            }
            result.rgba[i * 4 + 3] = 255;
        }
        // Colour-match the generated crop to the live face's tone: the models
        // drift dark/red at glancing angles. Global per-channel mean/std match
        // (stats measured on the target crop we were fed, over the same centre
        // ellipse on both sides), then a local shading transfer (blurred
        // target/generated ratio) so the directional light/shadow direction
        // follows the live face.
        if (uniface) {
            double genSum[3] = {}, genSq[3] = {}, tgtSum[3] = {}, tgtSq[3] = {};
            uint32_t genCount = 0;
            const double half = double(size) * 0.5;
            for (uint32_t y = 0; y < size; ++y) {
                for (uint32_t x = 0; x < size; ++x) {
                    const double ex = (double(x) + 0.5 - half) / (0.36 * double(size));
                    const double ey = (double(y) + 0.5 - half) / (0.38 * double(size));
                    if (ex * ex + ey * ey > 1.0) continue;
                    const size_t px = size_t(y) * size + x;
                    for (int c = 0; c < 3; ++c) {
                        const double gv = result.rgba[px * 4 + c] / 255.0;
                        const double tv = job.rgb[px * 3 + c] / 255.0;
                        genSum[c] += gv;
                        genSq[c] += gv * gv;
                        tgtSum[c] += tv;
                        tgtSq[c] += tv * tv;
                    }
                    ++genCount;
                }
            }
            if (genCount > 0) {
                double gain[3], shift[3];
                for (int c = 0; c < 3; ++c) {
                    const double gm = genSum[c] / genCount;
                    const double gs = std::sqrt(std::max(0.0, genSq[c] / genCount - gm * gm));
                    const double tm = tgtSum[c] / genCount;
                    const double ts = std::sqrt(std::max(0.0, tgtSq[c] / genCount - tm * tm));
                    gain[c] = gs > 1e-4 ? std::clamp(ts / gs, 0.4, 2.5) : 1.0;
                    shift[c] = tm - gm;
                }
                for (size_t i = 0; i < pixels; ++i)
                    for (int c = 0; c < 3; ++c) {
                        const double v = result.rgba[i * 4 + c] / 255.0;
                        result.rgba[i * 4 + c] = uint8_t(std::lround(std::clamp((v * gain[c] + shift[c]) * 255.0, 0.0, 255.0)));
                    }
            }
        }
        if (uniface) {
            // Local shading transfer against the target crop we were fed:
            // multiply by blur(target)/blur(generated) per channel so the
            // directional light/shadow pattern follows the live face.
            const int r = std::max(2, int(size) / 24);
            const int w = int(size), h = int(size);
            std::vector<float> tgt(3 * pixels), gen(3 * pixels);
            for (size_t i = 0; i < pixels; ++i)
                for (int c = 0; c < 3; ++c) {
                    tgt[c * pixels + i] = job.rgb[i * 3 + c] / 255.0f;
                    gen[c * pixels + i] = result.rgba[i * 4 + c] / 255.0f;
                }
            const auto boxBlur = [&](const std::vector<float>& src) {
                std::vector<float> tmp(src.size()), dst(src.size());
                for (int c = 0; c < 3; ++c) {
                    const float* s = src.data() + size_t(c) * pixels;
                    float* t = tmp.data() + size_t(c) * pixels;
                    float* d = dst.data() + size_t(c) * pixels;
                    for (int y = 0; y < h; ++y) {
                        double acc = 0.0;
                        for (int x = -r; x <= r; ++x) acc += s[size_t(y) * w + std::clamp(x, 0, w - 1)];
                        for (int x = 0; x < w; ++x) {
                            t[size_t(y) * w + x] = float(acc / (2 * r + 1));
                            acc -= s[size_t(y) * w + std::clamp(x - r, 0, w - 1)];
                            acc += s[size_t(y) * w + std::clamp(x + r + 1, 0, w - 1)];
                        }
                    }
                    for (int x = 0; x < w; ++x) {
                        double acc = 0.0;
                        for (int y = -r; y <= r; ++y) acc += t[size_t(std::clamp(y, 0, h - 1)) * w + x];
                        for (int y = 0; y < h; ++y) {
                            d[size_t(y) * w + x] = float(acc / (2 * r + 1));
                            acc -= t[size_t(std::clamp(y - r, 0, h - 1)) * w + x];
                            acc += t[size_t(std::clamp(y + r + 1, 0, h - 1)) * w + x];
                        }
                    }
                }
                return dst;
            };
            const std::vector<float> blurTgt = boxBlur(boxBlur(tgt));
            const std::vector<float> blurGen = boxBlur(boxBlur(gen));
            for (size_t i = 0; i < pixels; ++i)
                for (int c = 0; c < 3; ++c) {
                    const double ratioRaw = double(blurTgt[c * pixels + i]) / std::max(1e-3, double(blurGen[c * pixels + i]));
                    const double ratio = std::clamp(std::pow(ratioRaw, 1.5), 0.4, 3.0);
                    result.rgba[i * 4 + c] = uint8_t(std::lround(std::clamp(result.rgba[i * 4 + c] / 255.0 * ratio * 255.0, 0.0, 255.0)));
                }
        }
        api->ReleaseValue(output);
        api->ReleaseValue(latentValue);
        api->ReleaseValue(tensor);
        result.seq = job.seq;
        result.valid = true;
        return true;
    }

    void workerLoop() {
        for (;;) {
            Job job;
            {
                std::unique_lock lock(mutex_);
                cv_.wait(lock, [&] { return stop_ || job_.valid; });
                if (stop_) return;
                job = job_;
                job_.valid = false;
            }
            Out result;
            const bool ok = runSwap(job, result);
            {
                std::lock_guard lock(mutex_);
                busy_ = false;
                if (ok) out_ = result;
            }
            cv_.notify_all();
        }
    }
#endif
};

FaceSwapper::FaceSwapper() : impl_(std::make_unique<Impl>()) {}
FaceSwapper::~FaceSwapper() { shutdown(); }

bool FaceSwapper::ready() const { return impl_ && impl_->session_ != nullptr; }
bool FaceSwapper::usingDml() const { return impl_ && impl_->dml_; }
FaceSwapperKind FaceSwapper::kind() const { return impl_ ? impl_->kind_ : FaceSwapperKind::Inswapper; }
uint32_t FaceSwapper::cropSize() const { return impl_ ? impl_->cropSize_ : 128; }
const std::string& FaceSwapper::error() const { return impl_->error_; }

bool FaceSwapper::ensure(ID3D12Device* device)
{
#if !VEYRA_FACE_SWAPPER_HAS_ORT
    (void)device;
    impl_->error_ = "onnxruntime headers not available in this build";
    return false;
#else
    if (impl_->session_) return true;
    impl_->error_.clear();
    const auto model = locateFaceSwapperModel();
    if (model.empty()) {
        impl_->error_ = "swapper model not found (uniface_256.onnx / inswapper_128.onnx)";
        return false;
    }
    const auto dll = findOrtDll();
    if (dll.empty()) {
        impl_->error_ = "onnxruntime.dll not found in runtime/vfg-dml";
        return false;
    }
    // Load DirectML first by absolute path so onnxruntime binds the shipped copy.
    const auto dmlDll = dll.parent_path() / L"DirectML.dll";
    constexpr DWORD kLoadFlags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
    HMODULE dmlModule = isFile(dmlDll) ? LoadLibraryExW(dmlDll.c_str(), nullptr, kLoadFlags) : nullptr;
    auto module = LoadLibraryExW(dll.c_str(), nullptr, kLoadFlags);
    if (!module) {
        impl_->error_ = "onnxruntime.dll failed to load";
        if (dmlModule) FreeLibrary(dmlModule);
        return false;
    }
    impl_->module_ = module;
    using GetBase = const OrtApiBase*(ORT_API_CALL*)();
    const auto getBase = reinterpret_cast<GetBase>(GetProcAddress(module, "OrtGetApiBase"));
    const auto* api = getBase ? getBase()->GetApi(ORT_API_VERSION) : nullptr;
    if (!api) {
        impl_->error_ = "OrtGetApiBase unavailable";
        shutdown();
        return false;
    }
    impl_->api_ = api;
    const auto fail = [&](OrtStatusPtr status, const char* what) {
        impl_->error_ = std::string(what);
        if (status) {
            impl_->error_ += ": ";
            impl_->error_ += api->GetErrorMessage(status);
            api->ReleaseStatus(status);
        }
        shutdown();
        return false;
    };
    OrtEnv* env = nullptr;
    if (OrtStatusPtr status = api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "veyra-face-swapper", &env)) return fail(status, "creating the ONNX Runtime environment failed");
    if (!env) return fail(nullptr, "creating the ONNX Runtime environment failed");
    impl_->env_ = env;
    OrtSessionOptions* options = nullptr;
    if (OrtStatusPtr status = api->CreateSessionOptions(&options); status || !options)
        return fail(status, "creating session options failed");
    api->SetSessionGraphOptimizationLevel(options, ORT_ENABLE_ALL);
    // Same session shape the RIFE backend uses for DirectML (proven against
    // the shipped runtime): sequential execution + no mem-pattern reuse.
    api->DisableMemPattern(options);
    api->SetSessionExecutionMode(options, ORT_SEQUENTIAL);
    // DirectML EP preferred (the shipped runtime is the DML build); CPU EP fallback.
    bool dmlOk = false;
    if (device && dmlModule) {
        using CreateDevice = decltype(&DMLCreateDevice);
        const auto createDevice = reinterpret_cast<CreateDevice>(GetProcAddress(dmlModule, "DMLCreateDevice"));
        const OrtDmlApi* dml = nullptr;
        OrtStatusPtr dmlStatus = api->GetExecutionProviderApi("DML", ORT_API_VERSION, reinterpret_cast<const void**>(&dml));
        if (dmlStatus) api->ReleaseStatus(dmlStatus);
        bool queueOk = false;
        if (!dmlStatus && createDevice && dml &&
            SUCCEEDED(createDevice(device, DML_CREATE_DEVICE_FLAG_NONE, IID_PPV_ARGS(&impl_->dmlDevice_)))) {
            D3D12_COMMAND_QUEUE_DESC qd{};
            qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
            queueOk = SUCCEEDED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&impl_->dmlQueue_)));
        }
        if (!dmlStatus && queueOk && dml) {
            OrtStatusPtr status = dml->SessionOptionsAppendExecutionProvider_DML1(options, impl_->dmlDevice_.Get(), impl_->dmlQueue_.Get());
            if (!status) dmlOk = true;
            else api->ReleaseStatus(status);
        }
    }
    impl_->dml_ = dmlOk;
    OrtSession* session = nullptr;
    OrtStatusPtr status = api->CreateSession(env, model.c_str(), options, &session);
    api->ReleaseSessionOptions(options);
    if (status || !session) return fail(status, "creating the face swapper session failed");
    impl_->session_ = session;
    OrtAllocator* allocator = nullptr;
    if (status = api->GetAllocatorWithDefaultOptions(&allocator); status || !allocator)
        return fail(status, "getting the default allocator failed");
    const auto nameAt = [&](bool input, size_t index, std::string& out) {
        char* name = nullptr;
        OrtStatusPtr s = input ? api->SessionGetInputName(session, index, allocator, &name)
                               : api->SessionGetOutputName(session, index, allocator, &name);
        if (s || !name) return fail(s, "reading the swapper input/output names failed");
        out = name;
        allocator->Free(allocator, name);
        return true;
    };
    size_t inputCount = 0;
    if (api->SessionGetInputCount(session, &inputCount) || inputCount < 2) return fail(nullptr, "unexpected swapper input count");
    // Identify target/source by name when present; fall back to order (target, source).
    std::string first, second;
    if (!nameAt(true, 0, first) || !nameAt(true, 1, second)) return false;
    if (first == "source" && second != "source") {
        impl_->sourceName_ = first;
        impl_->targetName_ = second;
    } else {
        impl_->targetName_ = first;
        impl_->sourceName_ = second;
    }
    if (!nameAt(false, 0, impl_->outputName_)) return false;
    // Model kind by filename: UniFace conditions on the source image at
    // 256px (no embedding map); inswapper on the emap-projected embedding.
    impl_->kind_ = model.filename().wstring().find(L"uniface") != std::wstring::npos ? FaceSwapperKind::Uniface : FaceSwapperKind::Inswapper;
    impl_->cropSize_ = impl_->kind_ == FaceSwapperKind::Uniface ? 256 : 128;
    if (impl_->kind_ == FaceSwapperKind::Inswapper && !loadEmap(model, impl_->emap_)) {
        impl_->error_ = "could not read the swapper embedding map from the model file";
        shutdown();
        return false;
    }
    // A previous shutdown() (graph teardown reuses this object) leaves stop_
    // set; clear the worker handshake state before (re)starting the thread.
    {
        std::lock_guard lock(impl_->mutex_);
        impl_->stop_ = false;
        impl_->busy_ = false;
        impl_->job_.valid = false;
        impl_->out_.valid = false;
    }
    impl_->worker_ = std::thread([this] { impl_->workerLoop(); });
    log::info("beauty-swap", "face swapper ready: " + runtime::pathUtf8(model.filename()) + (dmlOk ? " (DirectML)" : " (CPU EP fallback)"));
    return true;
#endif
}

bool FaceSwapper::submit(const std::array<uint8_t, kMaxCrop * kMaxCrop * 3>& rgb, const std::array<float, 512>& embedding,
                         const std::array<uint8_t, kMaxCrop * kMaxCrop * 3>& sourceFrame, bool hasSourceFrame,
                         const std::array<float, 3>& liveMean, const std::array<float, 3>& liveStd, bool hasLiveStats, uint64_t seq)
{
#if VEYRA_FACE_SWAPPER_HAS_ORT
    if (!ready()) return false;
    bool accepted = false;
    {
        std::lock_guard lock(impl_->mutex_);
        if (!impl_->busy_) {
            impl_->job_ = {rgb, sourceFrame, embedding, seq, hasSourceFrame, liveMean, liveStd, hasLiveStats, true};
            impl_->busy_ = true;
            accepted = true;
        }
    }
    if (accepted) impl_->cv_.notify_all();
    return accepted;
#else
    (void)rgb; (void)embedding; (void)sourceFrame; (void)hasSourceFrame; (void)liveMean; (void)liveStd; (void)hasLiveStats; (void)seq;
    return false;
#endif
}

bool FaceSwapper::poll(std::array<uint8_t, kMaxCrop * kMaxCrop * 4>& rgba, uint64_t& seq)
{
#if VEYRA_FACE_SWAPPER_HAS_ORT
    std::lock_guard lock(impl_->mutex_);
    if (!impl_->out_.valid) return false;
    rgba = impl_->out_.rgba;
    seq = impl_->out_.seq;
    impl_->out_.valid = false;
    return true;
#else
    (void)rgba; (void)seq;
    return false;
#endif
}

void FaceSwapper::shutdown()
{
    if (!impl_) return;
#if VEYRA_FACE_SWAPPER_HAS_ORT
    {
        std::lock_guard lock(impl_->mutex_);
        impl_->stop_ = true;
    }
    impl_->cv_.notify_all();
    if (impl_->worker_.joinable()) impl_->worker_.join();
    const auto* api = impl_->api();
    if (api) {
        if (impl_->session_) api->ReleaseSession(static_cast<OrtSession*>(impl_->session_));
        if (impl_->env_) api->ReleaseEnv(static_cast<OrtEnv*>(impl_->env_));
    }
#endif
    impl_->session_ = nullptr;
    impl_->env_ = nullptr;
    impl_->api_ = nullptr;
#if VEYRA_FACE_SWAPPER_HAS_ORT
    impl_->dmlDevice_.Reset();
    impl_->dmlQueue_.Reset();
#endif
    if (impl_->module_) {
        FreeLibrary(static_cast<HMODULE>(impl_->module_));
        impl_->module_ = nullptr;
    }
}

} // namespace veyra::beauty
