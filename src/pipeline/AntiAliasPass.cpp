#include "veyra/pipeline/AntiAliasPass.h"
namespace veyra::pipeline {
bool AntiAliasPass::initialize(ID3D12Device*, const engine::AntiAliasSettings&, uint32_t, uint32_t) { return false; }
void AntiAliasPass::refresh(const engine::AntiAliasSettings&) {}
void AntiAliasPass::createViews(ID3D12Device*, DescriptorStager&, ID3D12Resource*, ID3D12Resource*) {}
bool AntiAliasPass::dispatch(ID3D12GraphicsCommandList*, StateTracker&, bool, bool) { return false; }
std::string AntiAliasPass::describe() const { return {}; }
}
