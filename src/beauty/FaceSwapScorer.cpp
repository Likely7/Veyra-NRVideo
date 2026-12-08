#include "veyra/beauty/FaceSwapScorer.h"

#include <cmath>
#include <vector>

#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"

#if defined(__has_include) && __has_include("onnxruntime_c_api.h")
#include "onnxruntime_c_api.h"
#define VEYRA_FACE_SWAP_HAS_ORT 1
#else
#define VEYRA_FACE_SWAP_HAS_ORT 0
#endif

namespace veyra::beauty {
namespace {
constexpr const wchar_t* kModelNames[] = {L"face_recognition_w600k_r50.onnx", L"face_recognition_w600k_mbf.onnx"};

std::filesystem::path exeDirectory() {
    wchar_t exe[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
    return length && length < std::size(exe) ? std::filesystem::path(exe).parent_path() : std::filesystem::current_path();
}

bool isFile(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}
} // namespace

std::filesystem::path locateFaceSwapModel()
{
    const auto root = runtime::applicationRoot();
    const std::filesystem::path folders[] = {root / "runtime" / "models", root / "runtime_local" / "models", exeDirectory() / "models"};
    for (const auto& folder : folders)
        for (const auto* name : kModelNames)
            if (isFile(folder / name)) return folder / name;
    return {};
}

FaceSwapScorer::~FaceSwapScorer() { shutdown(); }

void FaceSwapScorer::shutdown()
{
#if VEYRA_FACE_SWAP_HAS_ORT
    const auto* api = static_cast<const OrtApi*>(api_);
    if (api) {
        if (session_) api->ReleaseSession(static_cast<OrtSession*>(session_));
        if (env_) api->ReleaseEnv(static_cast<OrtEnv*>(env_));
    }
#endif
    session_ = nullptr;
    env_ = nullptr;
    api_ = nullptr;
    if (module_) {
        FreeLibrary(static_cast<HMODULE>(module_));
        module_ = nullptr;
    }
}

bool FaceSwapScorer::ensure()
{
    if (session_) return true;
#if !VEYRA_FACE_SWAP_HAS_ORT
    error_ = "onnxruntime headers not available in this build";
    return false;
#else
    shutdown();
    error_.clear();
    const auto model = locateFaceSwapModel();
    if (model.empty()) {
        error_ = "face recognition model not found (face_recognition_w600k_r50.onnx)";
        return false;
    }
    const auto root = runtime::applicationRoot();
    const std::filesystem::path dlls[] = {
        exeDirectory() / "runtime" / "vfg-dml" / L"onnxruntime.dll",
        root / "app" / "runtime" / "vfg-dml" / L"onnxruntime.dll",
        root / "runtime" / "vfg-dml" / L"onnxruntime.dll",
        root / "runtime" / "rife" / L"onnxruntime.dll",
        runtime::userDataDirectory() / "components" / "rife" / L"onnxruntime.dll",
    };
    std::filesystem::path dll;
    for (const auto& candidate : dlls)
        if (isFile(candidate)) { dll = candidate; break; }
    if (dll.empty()) {
        error_ = "onnxruntime.dll not found in runtime/vfg-dml";
        return false;
    }
    constexpr DWORD kLoadFlags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
    auto module = LoadLibraryExW(dll.c_str(), nullptr, kLoadFlags);
    if (!module) {
        error_ = "onnxruntime.dll failed to load";
        return false;
    }
    module_ = module;
    using GetBase = const OrtApiBase*(ORT_API_CALL*)();
    const auto getBase = reinterpret_cast<GetBase>(GetProcAddress(module, "OrtGetApiBase"));
    const auto* api = getBase ? getBase()->GetApi(ORT_API_VERSION) : nullptr;
    if (!api) {
        error_ = "OrtGetApiBase unavailable";
        shutdown();
        return false;
    }
    api_ = api;
    const auto fail = [&](OrtStatusPtr status, const char* what) {
        error_ = std::string(what);
        if (status) {
            error_ += ": ";
            error_ += api->GetErrorMessage(status);
            api->ReleaseStatus(status);
        }
        shutdown();
        return false;
    };
    OrtEnv* env = nullptr;
    if (OrtStatusPtr status = api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "veyra-face-swap", &env)) return fail(status, "creating the ONNX Runtime environment failed");
    if (!env) return fail(nullptr, "creating the ONNX Runtime environment failed");
    env_ = env;
    OrtSessionOptions* options = nullptr;
    if (OrtStatusPtr status = api->CreateSessionOptions(&options); status || !options)
        return fail(status, "creating session options failed");
    api->SetSessionGraphOptimizationLevel(options, ORT_ENABLE_ALL);
    OrtSession* session = nullptr;
    OrtStatusPtr status = api->CreateSession(env, model.c_str(), options, &session);
    api->ReleaseSessionOptions(options);
    if (status || !session) return fail(status, "creating the face recognition session failed");
    session_ = session;
    OrtAllocator* allocator = nullptr;
    if (status = api->GetAllocatorWithDefaultOptions(&allocator); status || !allocator)
        return fail(status, "getting the default allocator failed");
    const auto sessionName = [&](bool input, size_t index, std::string& out) {
        char* name = nullptr;
        OrtStatusPtr s = input ? api->SessionGetInputName(session, index, allocator, &name)
                               : api->SessionGetOutputName(session, index, allocator, &name);
        if (s || !name) return fail(s, "reading the model input/output names failed");
        out = name;
        allocator->Free(allocator, name);
        return true;
    };
    if (!sessionName(true, 0, inputName_) || !sessionName(false, 0, outputName_)) return false;
    log::info("beauty-swap", "face recognition ready: " + runtime::pathUtf8(model.filename()));
    return true;
#endif
}

bool FaceSwapScorer::embed(const uint8_t* rgb112, std::array<float, 512>& out)
{
#if !VEYRA_FACE_SWAP_HAS_ORT
    (void)rgb112; (void)out;
    return false;
#else
    if (!session_ && !ensure()) return false;
    const auto* api = static_cast<const OrtApi*>(api_);
    std::vector<float> input(3 * 112 * 112);
    for (size_t i = 0; i < 112u * 112u; ++i) {
        input[i] = (float(rgb112[i * 3 + 0]) - 127.5f) / 128.0f;
        input[112u * 112u + i] = (float(rgb112[i * 3 + 1]) - 127.5f) / 128.0f;
        input[2 * 112u * 112u + i] = (float(rgb112[i * 3 + 2]) - 127.5f) / 128.0f;
    }
    const int64_t shape[] = {1, 3, 112, 112};
    OrtValue* tensor = nullptr;
    OrtValue* result = nullptr;
    const auto fail = [&](OrtStatusPtr status, const char* what) {
        error_ = std::string(what);
        if (status) {
            error_ += ": ";
            error_ += api->GetErrorMessage(status);
            api->ReleaseStatus(status);
        }
        if (result) api->ReleaseValue(result);
        if (tensor) api->ReleaseValue(tensor);
        return false;
    };
    OrtAllocator* allocator = nullptr;
    if (OrtStatusPtr status = api->GetAllocatorWithDefaultOptions(&allocator); status || !allocator)
        return fail(status, "getting the default allocator failed");
    const OrtMemoryInfo* memory = allocator->Info(allocator);
    if (!memory) return fail(nullptr, "getting allocator info failed");
    if (OrtStatusPtr status = api->CreateTensorWithDataAsOrtValue(memory, input.data(), input.size() * sizeof(float), shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &tensor); status || !tensor)
        return fail(status, "creating the embedding input tensor failed");
    const char* inputs[] = {inputName_.c_str()};
    const char* outputs[] = {outputName_.c_str()};
    if (OrtStatusPtr status = api->Run(static_cast<OrtSession*>(session_), nullptr, inputs, &tensor, 1, outputs, 1, &result); status || !result)
        return fail(status, "running the face recognition model failed");
    float* data = nullptr;
    if (OrtStatusPtr status = api->GetTensorMutableData(result, reinterpret_cast<void**>(&data)); status || !data)
        return fail(status, "reading the embedding output failed");
    float norm = 0.0f;
    for (size_t i = 0; i < 512; ++i) {
        out[i] = data[i];
        norm += data[i] * data[i];
    }
    api->ReleaseValue(result);
    api->ReleaseValue(tensor);
    if (!(norm > 1e-12f) || !std::isfinite(norm)) {
        error_ = "face recognition embedding not normalized";
        return false;
    }
    const float scale = 1.0f / std::sqrt(norm);
    for (float& v : out) v *= scale;
    return true;
#endif
}

} // namespace veyra::beauty
