// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "veyra/pipeline/AmdNrBackend.h"
#include <atomic>
#include <filesystem>
#include <memory>
namespace veyra::pipeline {
class Rdna3NrBackend final:public AmdNrBackend {
public:
    Rdna3NrBackend() = default;
    ~Rdna3NrBackend() override = default;
    Rdna3NrBackend(const Rdna3NrBackend&)=delete;
    Rdna3NrBackend& operator=(const Rdna3NrBackend&)=delete;
    bool open(const std::filesystem::path&,ID3D12Device*,ID3D12CommandQueue*,uint32_t,uint32_t,bool,
              const std::atomic<bool>* =nullptr) { return false; }
    bool openAsync(const std::filesystem::path&,ID3D12Device*,ID3D12CommandQueue*,uint32_t,uint32_t,bool) { return false; }
    bool waitForPreparation(const std::atomic<bool>*) { return false; }
    NrPreparation pollPreparation() override { return NrPreparation::Failed; }
    // Explicit test binary; the product never calls this or loads it by fallback.
    bool openContractTest(const std::filesystem::path&,ID3D12Device*,ID3D12CommandQueue*,uint32_t,uint32_t,bool,
                          const std::atomic<bool>* =nullptr) { return false; }
    bool openContractTestAsync(const std::filesystem::path&,ID3D12Device*,ID3D12CommandQueue*,uint32_t,uint32_t,bool,uint32_t) { return false; }
    void close() noexcept {}
    bool ready()const override { return false; }
    bool admits(uint32_t,uint32_t)const override { return false; }
    bool recordInputs(ID3D12GraphicsCommandList*,ID3D12Resource*,uint64_t,bool,float) override { return false; }
    bool enqueue() override { return false; }
    bool recordOutputs(ID3D12GraphicsCommandList*,ID3D12Resource*) override { return false; }
    bool retireSubmitted() override { return false; }
    const std::string& error()const override { static const std::string empty; return empty; }
    static bool runtimeAvailable(const std::filesystem::path&) { return false; }
    static bool nativeD3d12RuntimeAvailable(const std::filesystem::path&) { return false; }
    static bool hipRuntimeAvailable() { return false; }
    // Resolves the writable RDNA3 worker data directory and seeds the packaged
    // ZLUDA ComputeCache (zluda2.db + coverage.txt) into persistent user data
    // when present, falling back to runtimeDir/cache if seeding fails.
    static std::filesystem::path prepareDataDirectory(const std::filesystem::path&, const std::filesystem::path&) { return {}; }
    ID3D12Resource* diagnosticProxyForTest()const { return nullptr; }
};
}
