// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <Windows.h>
#include <cstdint>
#include <memory>
#include <string>

namespace veyra::pipeline {
namespace detail { struct VfgFlowScaleState; }

// Reversible, SHA-256 + opcode-verified process-local runtime override for the
// dim32 (VFG High, Mode=2) hardcoded 540p flow short-edge immediate at RVA 0x25019.
// Never modifies any DLL bytes on disk; when targetResolution == 540 (default),
// no memory write occurs. Fails safe (keeps native 540p) if DLL identity changes.
class VfgFlowScalePatch {
public:
    static constexpr uint32_t kDefaultResolution = 540;
    static constexpr uint32_t kPatchRva = 0x25019;
    VfgFlowScalePatch() = default;
    ~VfgFlowScalePatch();
    VfgFlowScalePatch(const VfgFlowScalePatch&) = delete;
    VfgFlowScalePatch& operator=(const VfgFlowScalePatch&) = delete;

    bool apply(HMODULE vfgModule, uint32_t targetResolution, std::string& reason);
    bool reset();
    bool active() const { return bool(state_); }
    uint32_t activeResolution() const { return activeResolution_; }
    static bool restoreUncertain();

private:
    std::shared_ptr<detail::VfgFlowScaleState> state_;
    uint32_t activeResolution_ = kDefaultResolution;
};
} // namespace veyra::pipeline
