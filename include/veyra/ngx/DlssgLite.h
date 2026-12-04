#pragma once
// DLSS Frame Generation performance mode (NVIDIA App 11.0.9 "Model C", beta).
//
// NVIDIA delivers it as DLSS-G 310.9.16 (driver OTA download, nvapp_override
// build). That runtime adds "FG Lite" candidate blending behind the
// create-time parameter DLSSG.LiteCandidateBlendingEnabled; the 310.9.1 copy
// Veyra keeps as its default ignores the parameter. Measured 2026-10-14 on an
// RTX 5070 (2K60 NV12 + NR): DLSS-G GPU time P95 4X 5.6 -> 2.8 ms, 6X 8.0 ->
// 3.3 ms; setting it per evaluate has no effect, only at create.
//
// The runtime ships beside the default one in runtime/experimental/dlssg-lite
// (user decision 2026-10-14) and is used only while the mode is on: NGX then
// searches that directory before the default runtime directory.
//
// RTX 30, and RTX 40 above 2x, keep the stock DLL. Their multi-frame unlock is
// audited against that DLL and does not apply to 310.9.16. RTX 40 frame
// generation at 2x is the official Ada path and does not need the unlock, so
// the performance runtime is allowed there. The switch stays off unless the
// user turns it on. Export never sets it.
#include <cstdint>
#include <filesystem>
#include <system_error>

namespace veyra::ngx {

inline constexpr const char* kDlssgLiteParameter = "DLSSG.LiteCandidateBlendingEnabled";

// EnhanceGraph::dlssgLiteState / the player snapshot use these values.
inline constexpr uint32_t kDlssgLiteNotRequested = 0;
inline constexpr uint32_t kDlssgLiteActive = 1;
inline constexpr uint32_t kDlssgLiteRuntimeMissing = 2;
inline constexpr uint32_t kDlssgLiteUnlockKeepsStock = 3;
inline constexpr uint32_t kDlssgLiteRejectedUseStock = 4;

// `compatibilityRequested` is FgCompatibilitySession::requested (Ampere, Ada,
// or a test force). `adaNative2x` is a real Ada adapter whose requested
// multiplier is 2. A forced unlock on some other GPU is not adaNative2x, so
// the test hook still keeps the stock runtime.
inline uint32_t admitDlssgLite(bool enabled, bool runtimePresent, bool compatibilityRequested, bool adaNative2x) {
    if (!enabled) return kDlssgLiteNotRequested;
    if (compatibilityRequested && !adaNative2x) return kDlssgLiteUnlockKeepsStock;
    if (!runtimePresent) return kDlssgLiteRuntimeMissing;
    return kDlssgLiteActive;
}

inline const char* dlssgLiteStateName(uint32_t state) {
    switch (state) {
    case kDlssgLiteActive: return "active";
    case kDlssgLiteRuntimeMissing: return "runtime missing";
    case kDlssgLiteUnlockKeepsStock: return "GPU keeps the default runtime";
    case kDlssgLiteRejectedUseStock: return "performance runtime rejected; standard runtime";
    default: return "not requested";
    }
}

inline std::filesystem::path dlssgLiteDirectory(const std::filesystem::path& runtimeDirectory) {
    return runtimeDirectory / L"dlssg-lite";
}

inline bool dlssgLiteRuntimePresent(const std::filesystem::path& runtimeDirectory) {
    std::error_code ec;
    return std::filesystem::is_regular_file(dlssgLiteDirectory(runtimeDirectory) / L"nvngx_dlssg.dll", ec);
}

} // namespace veyra::ngx
