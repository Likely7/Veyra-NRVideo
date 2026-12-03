#pragma once
#include "veyra/pipeline/GpuPassUtils.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#ifdef VEYRA_HAS_FACE_ID_DML
#include <DirectML.h>
#include <onnxruntime_c_api.h>
#include <dml_provider_factory.h>
#endif

namespace veyra::beauty::detail {

std::filesystem::path executableDirectory();
std::vector<std::filesystem::path> candidateModelDirectories();

Microsoft::WRL::ComPtr<ID3D12Resource> makeD3D12Buffer(
    ID3D12Device* device, UINT64 bytes, D3D12_HEAP_TYPE heap,
    D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state);

bool loadRgbaImageWic(const std::filesystem::path& path, uint32_t& outW, uint32_t& outH,
                      std::vector<uint8_t>& outRgba);

void l2Normalize(std::vector<float>& v);

Microsoft::WRL::ComPtr<ID3D12Resource> uploadPaddedLinearTexture(
    ID3D12Device* device, ID3D12GraphicsCommandList* list,
    const std::vector<uint8_t>& rgba, uint32_t imgW, uint32_t imgH,
    uint32_t padX, uint32_t padY, Microsoft::WRL::ComPtr<ID3D12Resource>& uploadBuf);

#ifdef VEYRA_HAS_FACE_ID_DML
struct OrtDmlRuntime {
    const OrtApi* api = nullptr;
    const OrtDmlApi* dml = nullptr;
    OrtEnv* env = nullptr;
    decltype(&DMLCreateDevice) createDevice = nullptr;
    std::string error;
};

struct DmlTensor {
    Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
    void* allocation = nullptr;
    OrtValue* value = nullptr;
    size_t bytes = 0;
};

const OrtDmlRuntime& sharedOrtRuntime();

bool checkOrt(const OrtDmlRuntime* rt, const char* domain, OrtStatus* st, const char* what);

bool allocDmlTensor(const OrtDmlRuntime* rt, ID3D12Device* device, OrtMemoryInfo* memory,
                    DmlTensor& t, const int64_t* shape, size_t dims);

void freeDmlTensor(const OrtDmlRuntime* rt, DmlTensor& t);
#endif

} // namespace veyra::beauty::detail
