#pragma once
#include <d3d12.h>
#include <nvsdk_ngx.h>
#include <filesystem>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace veyra::pipeline { class NrInstance; }

namespace veyra::ngx {
// A session per D3D12 device. The owner drains its GPU queue before releasing
// layers and before shutdown. Layers must outlive the session or be released.
class NativeNrSdk {
public:
    NativeNrSdk() = default;
    NativeNrSdk(const NativeNrSdk&) = delete;
    NativeNrSdk& operator=(const NativeNrSdk&) = delete;
    ~NativeNrSdk();
    NVSDK_NGX_Result start(ID3D12Device* device, const std::filesystem::path& dllDirectory,
                          const std::filesystem::path& cacheDirectory, const char* projectId,
                          const char* projectVersion);
    NVSDK_NGX_Result create(ID3D12GraphicsCommandList*, pipeline::NrInstance&, unsigned preset);
    NVSDK_NGX_Result evaluate(ID3D12GraphicsCommandList*, pipeline::NrInstance&);
    NVSDK_NGX_Result release(pipeline::NrInstance&);
    NVSDK_NGX_Result shutdown();
    const std::filesystem::path& loadedPath() const { return loaded_; }
private:
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    std::filesystem::path runtimeDir_, cacheDir_, loaded_;
    const wchar_t* search_[1]{};
    NVSDK_NGX_FeatureCommonInfo common_{};
    NVSDK_NGX_Parameter* capabilities_ = nullptr;
    std::vector<pipeline::NrInstance*> layers_;
};
}
