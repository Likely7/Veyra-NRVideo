// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/pipeline/VfgFlowScalePatch.h"
#include "veyra/pipeline/VfgAmpereCompat.h"
#include "veyra/FileIdentity.h"
#include "veyra/Log.h"

#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <mutex>

namespace veyra::pipeline {
namespace detail {
struct VfgFlowScaleState {
    HMODULE module = nullptr;
    uint8_t* immAddr = nullptr;
    uint32_t originalValue = VfgFlowScalePatch::kDefaultResolution;
    uint32_t appliedValue = VfgFlowScalePatch::kDefaultResolution;
    unsigned leases = 0;
    ~VfgFlowScaleState() {
        if (module) FreeLibrary(module);
    }
};
} // namespace detail

namespace {
std::mutex patchMutex;
std::atomic<std::shared_ptr<detail::VfgFlowScaleState>> activePatch;
std::atomic<bool> patchPoisoned = false;

bool fail(std::string& why, const char* msg) {
    why = msg;
    return false;
}

bool validHighRes(uint32_t res) {
    return res == 540u || res == 480u || res == 448u || res == 416u || res == 384u;
}

bool writeImmediate(uint8_t* immAddr, uint32_t expected, uint32_t desired) {
    uint32_t current = 0;
    std::memcpy(&current, immAddr, sizeof(current));
    if (current != expected) return false;
    DWORD prior = 0;
    if (!VirtualProtect(immAddr, sizeof(uint32_t), PAGE_EXECUTE_READWRITE, &prior)) return false;
    std::memcpy(immAddr, &desired, sizeof(desired));
    DWORD ignored = 0;
    bool restored = false;
    for (unsigned attempt = 0; attempt < 3 && !restored; ++attempt) {
        restored = VirtualProtect(immAddr, sizeof(uint32_t), prior, &ignored) != FALSE;
    }
    FlushInstructionCache(GetCurrentProcess(), immAddr - 4, 8);
    uint32_t verify = 0;
    std::memcpy(&verify, immAddr, sizeof(verify));
    if (!restored) patchPoisoned = true;
    return restored && verify == desired;
}
} // namespace

VfgFlowScalePatch::~VfgFlowScalePatch() { reset(); }

bool VfgFlowScalePatch::restoreUncertain() { return patchPoisoned.load(); }

bool VfgFlowScalePatch::apply(HMODULE vfgModule, uint32_t targetResolution, std::string& reason) {
    reason.clear();
    if (!validHighRes(targetResolution)) {
        return fail(reason, "unsupported VFG High flow resolution");
    }
    if (targetResolution == kDefaultResolution) {
        reset();
        activeResolution_ = kDefaultResolution;
        return true;
    }
    if (state_) {
        if (activeResolution_ == targetResolution) return true;
        if (!reset()) return fail(reason, "failed to reset prior VFG High flow scale patch");
    }
    std::lock_guard lock(patchMutex);
    if (patchPoisoned) return fail(reason, "previous VFG High flow patch restoration failed; restart required");

    if (auto existing = activePatch.load()) {
        if (existing->module != vfgModule || existing->appliedValue != targetResolution) {
            return fail(reason, "another VFG High session holds a different flow resolution");
        }
        ++existing->leases;
        state_ = std::move(existing);
        activeResolution_ = targetResolution;
        return true;
    }

    std::array<wchar_t, 32768> path{};
    if (!vfgModule || !GetModuleFileNameW(vfgModule, path.data(), DWORD(path.size()))) {
        return fail(reason, "VFG module path unavailable");
    }
    FileIdentity identity;
    IdentityError error{};
    if (!computeFileIdentity(path.data(), identity, error) ||
        identity.sizeBytes != VfgAmpereCompat::knownSize ||
        identity.sha256Upper != VfgAmpereCompat::knownSha256) {
        return fail(reason, "VFG High flow scale does not recognize this DLL version; keeping default 540p");
    }

    auto* base = reinterpret_cast<uint8_t*>(vfgModule);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return fail(reason, "invalid DOS header");
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        uint64_t(kPatchRva) + 8u > nt->OptionalHeader.SizeOfImage) {
        return fail(reason, "VFG High patch RVA out of mapped image bounds");
    }

    // Verify exact instruction bytes: C7 44 24 54 1C 02 00 00 (mov dword ptr [rsp+54h], 21Ch)
    static constexpr uint8_t kExpectedInstr[8] = {0xC7, 0x44, 0x24, 0x54, 0x1C, 0x02, 0x00, 0x00};
    uint8_t* instrAddr = base + kPatchRva;
    if (std::memcmp(instrAddr, kExpectedInstr, sizeof(kExpectedInstr)) != 0) {
        return fail(reason, "VFG High instruction signature mismatch; keeping default 540p");
    }

    auto state = std::make_shared<detail::VfgFlowScaleState>();
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(vfgModule), &state->module)) {
        return fail(reason, "cannot retain VFG module ownership");
    }
    state->immAddr = instrAddr + 4;
    state->originalValue = kDefaultResolution;
    state->appliedValue = targetResolution;
    if (!writeImmediate(state->immAddr, kDefaultResolution, targetResolution)) {
        return fail(reason, "failed to apply process-local VFG High flow resolution override");
    }
    state->leases = 1;
    activePatch.store(state);
    state_ = std::move(state);
    activeResolution_ = targetResolution;
    log::info("vfg-flow-scale", std::format(
        "applied VFG High flow short-edge={}p (default=540p; audited runtime identity={}; disk DLL untouched)",
        targetResolution, identity.sha256Upper));
    return true;
}

bool VfgFlowScalePatch::reset() {
    if (!state_) {
        activeResolution_ = kDefaultResolution;
        return !patchPoisoned;
    }
    std::lock_guard lock(patchMutex);
    auto state = std::move(state_);
    activeResolution_ = kDefaultResolution;
    if (--state->leases) return !patchPoisoned;
    const bool ok = writeImmediate(state->immAddr, state->appliedValue, state->originalValue);
    if (!ok) {
        patchPoisoned = true;
        log::error("vfg-flow-scale", "failed to restore VFG High flow short-edge to 540p");
    } else {
        activePatch.store({});
        log::info("vfg-flow-scale", "restored VFG High flow short-edge to 540p");
    }
    return ok && !patchPoisoned;
}
} // namespace veyra::pipeline
