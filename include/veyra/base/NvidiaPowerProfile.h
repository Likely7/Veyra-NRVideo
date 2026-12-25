// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace veyra::base {

// Minimal NVIDIA NVAPI DRS subset checked against NVIDIA/nvapi (MIT)
// nvapi.h, nvapi_interface.h and NvApiDriverSettings.h. No vendor SDK is bundled.
//
// Why this exists:
// Starting in 2.2.5, fixed-refresh DisplayLockedPacing (Present(1,0) via keepSlot)
// and G-SYNC vrrSyncWanted keep frame pacing locked on the display grid with clean
// inter-pair GPU idle intervals (~30-40% GPU duty cycle on 30->60 fps FG). Under
// NVIDIA's default Power Management Mode ("Normal" / "Optimal Power"), PowerMizer
// interprets refresh-paced moderate GPU duty as excess headroom and drops GPU core
// clocks after ~3-5 s, inflating SR / VFG / Blit GPU times by 1.5-1.8x. Setting
// per-application PREFERRED_PSTATE = PREFER_MAX on an isolated single-app DRS
// profile for Veyra's exact executable path keeps clocks steady while Veyra runs,
// without altering global power settings, desktop idle power, or user overrides.
//
// G-SYNC partitioning (#707):
// On G-SYNC / G-SYNC Compatible displays (any active monitor with vrrLevel >= 3),
// creating a bare per-app DRS profile while Veyra VRR is off can cause windowed
// G-SYNC cadence drops, whereas pinning VRR_APP_OVERRIDE = FIXED_REFRESH(4) causes
// black-screen mode renegotiation whenever MPO / Independent Flip enters or exits
// (e.g. hover tooltips or floating bars). Therefore Veyra NEVER writes
// FIXED_REFRESH(4), automatically cleans up any legacy Beta 1 FIXED_REFRESH(4)
// residue, and in Auto mode only enables the isolated PREFER_MAX profile on
// non-G-SYNC setups or when Veyra VRR / NvidiaVrrProfile is enabled.
inline constexpr uint32_t kNvidiaPreferredPstateId = 0x1057EB71u; // PREFERRED_PSTATE_ID
inline constexpr uint32_t kNvidiaPreferredPstatePreferMax = 0x00000001u; // PREFERRED_PSTATE_PREFER_MAX
inline constexpr uint32_t kNvidiaVrrModeId = 0x1194F158u; // VRR_MODE_ID
inline constexpr uint32_t kNvidiaVrrRequestStateId = 0x1094F1F7u; // VRRREQUESTSTATE_ID
inline constexpr uint32_t kNvidiaVrrAppOverrideId = 0x10A879CFu; // VRR_APP_OVERRIDE_ID ("Monitor Technology")
inline constexpr uint32_t kNvidiaVrrAppOverrideRequestStateId = 0x10A879ACu; // VRR_APP_OVERRIDE_REQUEST_STATE_ID
inline constexpr uint32_t kNvidiaVrrAppOverrideFixedRefresh = 0x00000004u; // VRR_APP_OVERRIDE_FIXED_REFRESH (legacy cleanup only)
inline constexpr int kNvidiaDrsAccessDenied = -175;

enum class NvidiaPowerProfileMode {
    Auto = 0,
    Always = 1,
    Off = 2,
};

inline constexpr NvidiaPowerProfileMode parseNvidiaPowerProfileMode(std::string_view value) noexcept {
    if (value == "always") return NvidiaPowerProfileMode::Always;
    if (value == "off") return NvidiaPowerProfileMode::Off;
    return NvidiaPowerProfileMode::Auto;
}

inline constexpr const char* nvidiaPowerProfileModeName(NvidiaPowerProfileMode mode) noexcept {
    switch (mode) {
    case NvidiaPowerProfileMode::Auto: return "auto";
    case NvidiaPowerProfileMode::Always: return "always";
    case NvidiaPowerProfileMode::Off: return "off";
    }
    return "auto";
}

enum class NvidiaPowerProfileStatus {
    Applied,
    NeedsConfiguration,
    AlreadyConfigured,
    UserOverridePreserved,
    SharedProfileSkipped,
    DisabledByEnv,
    Unavailable,
    AccessDenied,
    InvalidPath,
    DriverError,
    VerificationFailed,
};

struct NvidiaPowerProfileState {
    std::wstring executable;
    std::wstring profileName;
    bool exists = false;
    // True only for an exact normalized full-path association in a custom,
    // single-app profile, or for a missing association that can get its own.
    bool isolated = false;
    uint32_t settingCount = 0;
    std::optional<uint32_t> appValue;
    bool appLocal = false;
    std::optional<uint32_t> globalValue;
    bool globalLocal = false;
    // Policy inputs for G-SYNC partitioned DRS management (#707).
    NvidiaPowerProfileMode mode = NvidiaPowerProfileMode::Auto;
    bool displayHasVrr = false;
    bool wantVrr = false;
    std::optional<uint32_t> vrrModeValue;
    bool vrrModeLocal = false;
    std::optional<uint32_t> vrrRequestValue;
    bool vrrRequestLocal = false;
    std::optional<uint32_t> vrrAppOverrideValue;
    bool vrrAppOverrideLocal = false;
    std::optional<uint32_t> vrrAppOverrideRequestValue;
    bool vrrAppOverrideRequestLocal = false;

    bool vrrProfileConfiguredLocally() const noexcept {
        return (vrrModeLocal && vrrModeValue == 2u) || (vrrRequestLocal && vrrRequestValue == 2u);
    }
};

struct NvidiaPowerProfilePlan {
    NvidiaPowerProfileStatus status = NvidiaPowerProfileStatus::InvalidPath;
    bool createProfile = false;
    bool removeProfile = false;
    bool setPreferMax = false;
    bool clearPreferMax = false;
    bool clearFixedRefresh = false;
    bool changes() const noexcept {
        return createProfile || removeProfile || setPreferMax || clearPreferMax || clearFixedRefresh;
    }
};

struct NvidiaPowerProfileResult {
    NvidiaPowerProfileStatus status = NvidiaPowerProfileStatus::Unavailable;
    NvidiaPowerProfileState state;
    bool createdProfile = false;
    bool removedProfile = false;
    bool changed = false;
    int driverStatus = 0;

    bool effectivePreferMax() const noexcept {
        return state.exists && state.appLocal && state.appValue == kNvidiaPreferredPstatePreferMax
            && (status == NvidiaPowerProfileStatus::Applied
                || status == NvidiaPowerProfileStatus::AlreadyConfigured);
    }
};

// Pure policy decision (no I/O, exhaustively unit-tested).
// Never mutates global/base/predefined/shared/basename profiles, never writes
// VRR_APP_OVERRIDE = FIXED_REFRESH(4), always cleans up legacy Beta 1
// FIXED_REFRESH(4) residue, and never overwrites explicit user overrides.
inline NvidiaPowerProfilePlan planNvidiaPowerProfile(const NvidiaPowerProfileState& state) noexcept {
    NvidiaPowerProfilePlan plan;
    if (state.executable.empty() || state.profileName.empty() || state.profileName.size() >= 2048) {
        plan.status = NvidiaPowerProfileStatus::InvalidPath;
        return plan;
    }

    const bool pstateHasLocal = state.exists && state.appLocal && state.appValue.has_value();
    const bool pstateIsPreferMax = pstateHasLocal && *state.appValue == kNvidiaPreferredPstatePreferMax;
    const bool pstateIsUserOverride = pstateHasLocal && *state.appValue != kNvidiaPreferredPstatePreferMax;
    const bool hasFixedApp = state.exists && state.vrrAppOverrideLocal
        && state.vrrAppOverrideValue == kNvidiaVrrAppOverrideFixedRefresh;
    const bool hasFixedReq = state.exists && state.vrrAppOverrideRequestLocal
        && state.vrrAppOverrideRequestValue == kNvidiaVrrAppOverrideFixedRefresh;
    const bool hasVeyraFixedRefresh = hasFixedApp || hasFixedReq;
    const bool vrrOverrideIsUserOverride = state.exists && state.vrrAppOverrideLocal
        && state.vrrAppOverrideValue != kNvidiaVrrAppOverrideFixedRefresh;
    const bool vrrOverrideReqIsUserOverride = state.exists && state.vrrAppOverrideRequestLocal
        && state.vrrAppOverrideRequestValue != kNvidiaVrrAppOverrideFixedRefresh;

    bool wantPowerProfile = false;
    switch (state.mode) {
    case NvidiaPowerProfileMode::Off:
        wantPowerProfile = false;
        break;
    case NvidiaPowerProfileMode::Always:
        wantPowerProfile = true;
        break;
    case NvidiaPowerProfileMode::Auto:
        wantPowerProfile = (!state.displayHasVrr) || state.wantVrr || state.vrrProfileConfiguredLocally();
        break;
    }

    if (!state.isolated) {
        if (pstateIsUserOverride) {
            plan.status = NvidiaPowerProfileStatus::UserOverridePreserved;
        } else if (wantPowerProfile && pstateIsPreferMax) {
            plan.status = NvidiaPowerProfileStatus::AlreadyConfigured;
        } else {
            plan.status = NvidiaPowerProfileStatus::SharedProfileSkipped;
        }
        return plan;
    }

    if (wantPowerProfile) {
        if (pstateIsUserOverride) {
            // Preserve the user's explicit PREFERRED_PSTATE, while still cleaning
            // legacy Beta 1 FIXED_REFRESH(4) residue if present.
            if (hasVeyraFixedRefresh) {
                plan.status = NvidiaPowerProfileStatus::NeedsConfiguration;
                plan.clearFixedRefresh = true;
                return plan;
            }
            plan.status = NvidiaPowerProfileStatus::UserOverridePreserved;
            return plan;
        }
        const bool needPstate = !pstateIsPreferMax;
        if (!needPstate && !hasVeyraFixedRefresh) {
            plan.status = NvidiaPowerProfileStatus::AlreadyConfigured;
            return plan;
        }
        plan.status = NvidiaPowerProfileStatus::NeedsConfiguration;
        plan.createProfile = !state.exists;
        plan.setPreferMax = needPstate;
        plan.clearFixedRefresh = hasVeyraFixedRefresh;
        return plan;
    }

    // wantPowerProfile == false: do not create a profile; if an isolated profile
    // already exists, remove it cleanly when it only holds Veyra-managed settings,
    // or remove only Veyra's settings if the user added other 3D overrides.
    if (!state.exists) {
        plan.status = NvidiaPowerProfileStatus::AlreadyConfigured;
        return plan;
    }

    const uint32_t ownLocalSettingCount =
        uint32_t(pstateIsPreferMax ? 1u : 0u) +
        uint32_t(hasFixedApp ? 1u : 0u) +
        uint32_t(hasFixedReq ? 1u : 0u);
    if (ownLocalSettingCount == 0u) {
        plan.status = pstateIsUserOverride
            ? NvidiaPowerProfileStatus::UserOverridePreserved
            : NvidiaPowerProfileStatus::AlreadyConfigured;
        return plan;
    }

    const bool hasOtherKnownLocal = pstateIsUserOverride
        || state.vrrModeLocal || state.vrrRequestLocal
        || vrrOverrideIsUserOverride || vrrOverrideReqIsUserOverride;
    const bool canRemoveProfile = !hasOtherKnownLocal
        && !state.vrrProfileConfiguredLocally()
        && state.settingCount == ownLocalSettingCount;
    if (canRemoveProfile) {
        plan.status = NvidiaPowerProfileStatus::NeedsConfiguration;
        plan.removeProfile = true;
        return plan;
    }

    plan.status = NvidiaPowerProfileStatus::NeedsConfiguration;
    plan.clearPreferMax = pstateIsPreferMax;
    plan.clearFixedRefresh = hasVeyraFixedRefresh;
    return plan;
}

inline const char* nvidiaPowerProfileStatusName(NvidiaPowerProfileStatus status) noexcept {
    switch (status) {
    case NvidiaPowerProfileStatus::Applied: return "applied";
    case NvidiaPowerProfileStatus::NeedsConfiguration: return "needs-configuration";
    case NvidiaPowerProfileStatus::AlreadyConfigured: return "already-configured";
    case NvidiaPowerProfileStatus::UserOverridePreserved: return "user-override-preserved";
    case NvidiaPowerProfileStatus::SharedProfileSkipped: return "shared-profile-skipped";
    case NvidiaPowerProfileStatus::DisabledByEnv: return "disabled-by-env";
    case NvidiaPowerProfileStatus::Unavailable: return "unavailable";
    case NvidiaPowerProfileStatus::AccessDenied: return "access-denied";
    case NvidiaPowerProfileStatus::InvalidPath: return "invalid-path";
    case NvidiaPowerProfileStatus::DriverError: return "driver-error";
    case NvidiaPowerProfileStatus::VerificationFailed: return "verification-failed";
    }
    return "unknown";
}

inline std::string nvidiaPreferredPstateDescription(const std::optional<uint32_t>& value) {
    if (!value) return "unset";
    switch (*value) {
    case 0u: return "adaptive(0)";
    case 1u: return "prefer-max(1)";
    case 2u: return "driver-controlled(2)";
    case 3u: return "consistent-perf(3)";
    case 4u: return "prefer-min(4)";
    case 5u: return "optimal-power(5)";
    default: return std::format("unknown(0x{:X})", *value);
    }
}

inline std::string nvidiaVrrOverrideDescription(const std::optional<uint32_t>& value, bool local) {
    if (!value) return "unset";
    const char* name = "unknown";
    switch (*value) {
    case 0u: name = "allow"; break;
    case 1u: name = "force-off"; break;
    case 2u: name = "disallow"; break;
    case 3u: name = "ulmb"; break;
    case 4u: name = "fixed-refresh"; break;
    }
    return std::format("{}({},{})", name, *value, local ? "local" : "inherited");
}

inline std::string formatNvidiaPowerProfileDiagnostic(const NvidiaPowerProfileResult& result) {
    return std::format(
        "status={} mode={} displayVrr={} created={} removed={} changed={} isolated={} settings={} wantVrr={} app={} appLocal={} global={} vrrOverride={} vrrOverrideReq={} driverStatus={}",
        nvidiaPowerProfileStatusName(result.status),
        nvidiaPowerProfileModeName(result.state.mode),
        result.state.displayHasVrr ? 1 : 0,
        result.createdProfile ? 1 : 0,
        result.removedProfile ? 1 : 0,
        result.changed ? 1 : 0,
        result.state.isolated ? 1 : 0,
        result.state.settingCount,
        result.state.wantVrr ? 1 : 0,
        nvidiaPreferredPstateDescription(result.state.appValue),
        result.state.appLocal ? 1 : 0,
        nvidiaPreferredPstateDescription(result.state.globalValue),
        nvidiaVrrOverrideDescription(result.state.vrrAppOverrideValue, result.state.vrrAppOverrideLocal),
        nvidiaVrrOverrideDescription(result.state.vrrAppOverrideRequestValue, result.state.vrrAppOverrideRequestLocal),
        result.driverStatus);
}

// Lightweight dependency-free reader for top-level nvidiaPowerProfileMode inside
// qml-preferences.v1.json, used by the Win32 portable launcher before launching veyra_qml_ui.exe.
inline NvidiaPowerProfileMode readSavedNvidiaPowerProfileMode(const std::filesystem::path& dataDir) noexcept {
    if (dataDir.empty()) return NvidiaPowerProfileMode::Auto;
    try {
        std::ifstream file(dataDir / L"qml-preferences.v1.json", std::ios::binary);
        if (!file) return NvidiaPowerProfileMode::Auto;
        std::string text;
        text.resize(262144);
        file.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<size_t>(file.gcount()));

        auto skipWs = [&](size_t pos) {
            while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n'))
                ++pos;
            return pos;
        };
        auto readJsonString = [&](size_t& pos, std::string& out) -> bool {
            if (pos >= text.size() || text[pos] != '"') return false;
            ++pos;
            out.clear();
            bool escaped = false;
            while (pos < text.size()) {
                const char ch = text[pos++];
                if (escaped) {
                    out.push_back(ch);
                    escaped = false;
                    continue;
                }
                if (ch == '\\') { escaped = true; continue; }
                if (ch == '"') return true;
                out.push_back(ch);
            }
            return false;
        };

        int depth = 0;
        for (size_t i = 0; i < text.size();) {
            const char ch = text[i];
            if (ch == '"') {
                std::string token;
                if (!readJsonString(i, token)) break;
                if (depth == 1) {
                    const size_t next = skipWs(i);
                    if (next < text.size() && text[next] == ':') {
                        i = skipWs(next + 1);
                        if (token == "nvidiaPowerProfileMode") {
                            std::string value;
                            if (readJsonString(i, value)) return parseNvidiaPowerProfileMode(value);
                            return NvidiaPowerProfileMode::Auto;
                        }
                        continue;
                    }
                }
                continue;
            }
            if (ch == '{' || ch == '[') ++depth;
            else if ((ch == '}' || ch == ']') && depth > 0) --depth;
            ++i;
        }
        return NvidiaPowerProfileMode::Auto;
    } catch (...) {
        return NvidiaPowerProfileMode::Auto;
    }
}

// Lightweight dependency-free reader for presentation.vrr inside qml-preferences.v1.json,
// used by the Win32 portable launcher before launching veyra_qml_ui.exe.
inline bool readSavedVrrPreference(const std::filesystem::path& dataDir) noexcept {
    if (dataDir.empty()) return false;
    try {
        std::ifstream file(dataDir / L"qml-preferences.v1.json", std::ios::binary);
        if (!file) return false;
        std::string text;
        text.resize(262144);
        file.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<size_t>(file.gcount()));
        const auto presPos = text.find("\"presentation\"");
        if (presPos == std::string::npos) return false;
        const auto braceStart = text.find('{', presPos);
        if (braceStart == std::string::npos) return false;
        int depth = 0;
        bool inString = false;
        bool escaped = false;
        size_t braceEnd = std::string::npos;
        for (size_t i = braceStart; i < text.size(); ++i) {
            const char ch = text[i];
            if (inString) {
                if (escaped) escaped = false;
                else if (ch == '\\') escaped = true;
                else if (ch == '"') inString = false;
                continue;
            }
            if (ch == '"') { inString = true; continue; }
            if (ch == '{') ++depth;
            else if (ch == '}' && --depth == 0) { braceEnd = i; break; }
        }
        if (braceEnd == std::string::npos) return false;
        const auto block = std::string_view(text).substr(braceStart, braceEnd - braceStart + 1);
        const auto vrrPos = block.find("\"vrr\"");
        if (vrrPos == std::string_view::npos) return false;
        const auto colon = block.find(':', vrrPos + 5);
        if (colon == std::string_view::npos) return false;
        size_t val = colon + 1;
        while (val < block.size() && (block[val] == ' ' || block[val] == '\t' || block[val] == '\r' || block[val] == '\n'))
            ++val;
        return block.substr(val, 4) == "true";
    } catch (...) {
        return false;
    }
}

namespace detail {

using DrsHandle = void*;
using DrsU32 = uint32_t;
inline constexpr int kDrsSettingNotFound = -160;
inline constexpr int kDrsExecutableNotFound = -166;

#pragma pack(push, 4)
union DrsValue {
    DrsU32 dword;
    struct {
        DrsU32 length;
        unsigned char bytes[4096];
    } binary;
    wchar_t text[2048];
    uint64_t qword;
};
struct DrsSetting {
    DrsU32 version;
    wchar_t name[2048];
    DrsU32 id, type, location, predefined, predefinedValid;
    DrsValue defaultValue, current;
};
struct DrsApplication {
    DrsU32 version, predefined;
    wchar_t name[2048], friendly[2048], launcher[2048];
};
struct DrsProfile {
    DrsU32 version;
    wchar_t name[2048];
    DrsU32 gpuSupport, predefined, applications, settings;
};
#pragma pack(pop)

static_assert(sizeof(DrsSetting) == 12320 && sizeof(DrsApplication) == 12296 && sizeof(DrsProfile) == 4116);
static_assert(sizeof(wchar_t) == 2);

template <class T>
std::unique_ptr<T> makeVersionedDrs() {
    auto v = std::make_unique<T>();
    v->version = DrsU32(sizeof(T)) | (1u << 16);
    return v;
}

template <size_t N>
bool copyWideString(wchar_t (&to)[N], const std::wstring& from) noexcept {
    if (from.size() >= N) return false;
    std::copy(from.begin(), from.end(), to);
    to[from.size()] = L'\0';
    return true;
}

// Matches NvidiaVrrProfile.cpp normalization verbatim so profiles created here
// are always recognized as exact single-app isolated profiles by VRR repair/restore.
inline std::wstring normalizeDrsExecutablePath(std::wstring name) {
    std::replace(name.begin(), name.end(), L'/', L'\\');
    if (name.size() < 3 || !((name[1] == L':' && name[2] == L'\\')
        || (name[0] == L'\\' && name[1] == L'\\'))) {
        return {};
    }
    const DWORD length = GetFullPathNameW(name.c_str(), 0, nullptr, nullptr);
    if (!length || length >= 2048) return {};
    std::wstring absolute(length, L'\0');
    const DWORD written = GetFullPathNameW(name.c_str(), length, absolute.data(), nullptr);
    if (!written || written >= length) return {};
    absolute.resize(written);
    std::transform(absolute.begin(), absolute.end(), absolute.begin(),
                   [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return absolute;
}

inline bool nvidiaPowerProfileDisabledByEnv() noexcept {
    wchar_t buf[32]{};
    const DWORD len = GetEnvironmentVariableW(L"VEYRA_NO_NVIDIA_POWER_PROFILE", buf, DWORD(std::size(buf)));
    if (len == 0) return false;
    if (len == 1 && buf[0] == L'0') return false;
    return true;
}

struct DrsFailure {
    NvidiaPowerProfileStatus status = NvidiaPowerProfileStatus::DriverError;
    int code = 0;
};

struct DrsApi {
    using Query = void*(__cdecl*)(DrsU32);
    Query query = nullptr;
    int status = -2;

    DrsApi() {
        wchar_t system[MAX_PATH]{};
        const auto length = GetSystemDirectoryW(system, MAX_PATH);
        if (!length || length >= MAX_PATH) return;
        const auto path = std::wstring(system) + L"\\nvapi64.dll";
        auto module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) return;
        HMODULE pinned = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(module), &pinned);
        query = reinterpret_cast<Query>(GetProcAddress(module, "nvapi_QueryInterface"));
        if (!query) return;
        auto init = reinterpret_cast<int(__cdecl*)()>(query(0x0150E828u));
        status = init ? init() : -3;
        // Keep NVAPI initialized and pinned for process life (matching NvidiaVrrProfile.cpp
        // and ReflexSession.h) so unloading never invalidates other NVAPI consumers.
    }

    template <class F>
    F function(DrsU32 id) const {
        auto pointer = query ? query(id) : nullptr;
        if (!pointer) throw DrsFailure{NvidiaPowerProfileStatus::Unavailable, -3};
        return reinterpret_cast<F>(pointer);
    }
};

inline const DrsApi& drsApi() {
    static const auto* const instance = new DrsApi;
    return *instance;
}

} // namespace detail

// Shared process-lifetime mutex serializing all NVAPI DRS sessions across
// NvidiaPowerProfile and NvidiaVrrProfile so concurrent VRR toggles and
// VRR repair/restore calls never open overlapping DRS sessions (#707).
inline std::mutex& nvidiaDrsMutex() {
    static auto* const mutex = new std::mutex;
    return *mutex;
}

namespace detail {

inline std::mutex& drsPowerProfileMutex() {
    return veyra::base::nvidiaDrsMutex();
}

inline void checkDrs(int code) {
    if (code == 0) return;
    if (code == kNvidiaDrsAccessDenied) throw DrsFailure{NvidiaPowerProfileStatus::AccessDenied, code};
    throw DrsFailure{NvidiaPowerProfileStatus::DriverError, code};
}

class DrsSession {
    const DrsApi& api_ = drsApi();

public:
    DrsHandle session = nullptr;
    DrsHandle profile = nullptr;
    DrsHandle global = nullptr;
    DrsHandle base = nullptr;

    DrsSession() {
        if (api_.status != 0) throw DrsFailure{NvidiaPowerProfileStatus::Unavailable, api_.status};
        checkDrs(call<DrsHandle*>(0x0694D52Eu, &session));
        try {
            checkDrs(call<DrsHandle>(0x375DBD6Bu, session));
            checkDrs(call<DrsHandle, DrsHandle*>(0x617BFF9Fu, session, &global));
            checkDrs(call<DrsHandle, DrsHandle*>(0xDA8466A0u, session, &base));
        } catch (...) {
            destroy();
            throw;
        }
    }

    DrsSession(const DrsSession&) = delete;
    DrsSession& operator=(const DrsSession&) = delete;
    ~DrsSession() { destroy(); }

    void destroy() noexcept {
        if (!session) return;
        try {
            (void)call<DrsHandle>(0xDAD9CFF8u, session);
        } catch (...) {}
        session = nullptr;
    }

    template <class... A>
    int call(DrsU32 id, A... args) const {
        return api_.function<int(__cdecl*)(A...)>(id)(args...);
    }

    struct DwordEntry {
        std::optional<uint32_t> value;
        bool local = false;
        bool typeMismatch = false;
    };

    DwordEntry readDword(DrsHandle target, DrsU32 settingId) const {
        auto setting = makeVersionedDrs<DrsSetting>();
        const int code = call<DrsHandle, DrsHandle, DrsU32, DrsSetting*>(
            0x73BF8338u, session, target, settingId, setting.get());
        if (code == kDrsSettingNotFound) return {};
        checkDrs(code);
        if (setting->type != 0u) return {std::nullopt, false, true};
        return {setting->current.dword, setting->location == 0u, false};
    }

    bool findApplication(const std::wstring& executable, DrsApplication& app) {
        auto nameBuf = std::make_unique<wchar_t[]>(2048);
        if (executable.size() >= 2048) throw DrsFailure{NvidiaPowerProfileStatus::InvalidPath, 0};
        std::copy(executable.begin(), executable.end(), nameBuf.get());
        nameBuf[executable.size()] = L'\0';

        app = {};
        app.version = DrsU32(sizeof(DrsApplication)) | (1u << 16);
        int code = call<DrsHandle, wchar_t*, DrsHandle*, DrsApplication*>(
            0xEEE566B2u, session, nameBuf.get(), &profile, &app);
        if (code == kDrsExecutableNotFound) {
            const auto slash = executable.find_last_of(L'\\');
            const auto basename = slash == std::wstring::npos ? executable : executable.substr(slash + 1);
            if (basename.size() >= 2048) throw DrsFailure{NvidiaPowerProfileStatus::InvalidPath, 0};
            std::copy(basename.begin(), basename.end(), nameBuf.get());
            nameBuf[basename.size()] = L'\0';
            app = {};
            app.version = DrsU32(sizeof(DrsApplication)) | (1u << 16);
            code = call<DrsHandle, wchar_t*, DrsHandle*, DrsApplication*>(
                0xEEE566B2u, session, nameBuf.get(), &profile, &app);
        }
        if (code == kDrsExecutableNotFound) {
            profile = nullptr;
            return false;
        }
        checkDrs(code);
        return true;
    }

    NvidiaPowerProfileState readState(const std::wstring& executablePath,
                                      bool wantVrr,
                                      NvidiaPowerProfileMode mode,
                                      bool displayHasVrr) {
        NvidiaPowerProfileState state;
        state.mode = mode;
        state.displayHasVrr = displayHasVrr;
        state.wantVrr = wantVrr;
        state.executable = normalizeDrsExecutablePath(executablePath);
        if (state.executable.empty()) throw DrsFailure{NvidiaPowerProfileStatus::InvalidPath, 0};
        state.profileName = L"Veyra - " + state.executable;
        if (state.profileName.size() >= 2048) throw DrsFailure{NvidiaPowerProfileStatus::InvalidPath, 0};

        const auto globalEntry = readDword(global, kNvidiaPreferredPstateId);
        if (!globalEntry.typeMismatch) {
            state.globalValue = globalEntry.value;
            state.globalLocal = globalEntry.local;
        }

        auto app = makeVersionedDrs<DrsApplication>();
        if (!findApplication(state.executable, *app)) {
            state.exists = false;
            state.isolated = true;
            return state;
        }

        auto info = makeVersionedDrs<DrsProfile>();
        checkDrs(call<DrsHandle, DrsHandle, DrsProfile*>(0x61CD6FD6u, session, profile, info.get()));
        state.exists = true;
        state.profileName = info->name;
        state.settingCount = info->settings;
        state.isolated = (profile != global) && (profile != base) && (info->predefined == 0u)
            && (info->applications == 1u)
            && (normalizeDrsExecutablePath(app->name) == state.executable);

        const auto appEntry = readDword(profile, kNvidiaPreferredPstateId);
        if (appEntry.typeMismatch) {
            state.isolated = false;
            return state;
        }
        state.appValue = appEntry.value;
        state.appLocal = appEntry.local;

        const auto vrrMode = readDword(profile, kNvidiaVrrModeId);
        if (!vrrMode.typeMismatch) {
            state.vrrModeValue = vrrMode.value;
            state.vrrModeLocal = vrrMode.local;
        }
        const auto vrrReq = readDword(profile, kNvidiaVrrRequestStateId);
        if (!vrrReq.typeMismatch) {
            state.vrrRequestValue = vrrReq.value;
            state.vrrRequestLocal = vrrReq.local;
        }
        const auto vrrOverride = readDword(profile, kNvidiaVrrAppOverrideId);
        if (!vrrOverride.typeMismatch) {
            state.vrrAppOverrideValue = vrrOverride.value;
            state.vrrAppOverrideLocal = vrrOverride.local;
        }
        const auto vrrOverrideReq = readDword(profile, kNvidiaVrrAppOverrideRequestStateId);
        if (!vrrOverrideReq.typeMismatch) {
            state.vrrAppOverrideRequestValue = vrrOverrideReq.value;
            state.vrrAppOverrideRequestLocal = vrrOverrideReq.local;
        }
        return state;
    }

    void setDword(DrsU32 settingId, uint32_t value) {
        auto setting = makeVersionedDrs<DrsSetting>();
        setting->id = settingId;
        setting->type = 0u; // NVDRS_DWORD_TYPE
        setting->current.dword = value;
        checkDrs(call<DrsHandle, DrsHandle, DrsSetting*>(0x577DD202u, session, profile, setting.get()));
    }

    void deleteSetting(DrsU32 settingId) {
        const int code = call<DrsHandle, DrsHandle, DrsU32>(0xE4A26362u, session, profile, settingId);
        if (code != kDrsSettingNotFound) checkDrs(code);
    }

    void applyPlan(const NvidiaPowerProfileState& state, const NvidiaPowerProfilePlan& plan) {
        if (!plan.changes()) return;
        if (plan.removeProfile) {
            checkDrs(call<DrsHandle, DrsHandle>(0x17093206u, session, profile));
            checkDrs(call<DrsHandle>(0xFCBC7E14u, session));
            return;
        }
        if (plan.createProfile) {
            auto info = makeVersionedDrs<DrsProfile>();
            if (!copyWideString(info->name, state.profileName)) {
                throw DrsFailure{NvidiaPowerProfileStatus::InvalidPath, 0};
            }
            checkDrs(call<DrsHandle, DrsProfile*, DrsHandle*>(0xCC176068u, session, info.get(), &profile));

            auto app = makeVersionedDrs<DrsApplication>();
            if (!copyWideString(app->name, state.executable) || !copyWideString(app->friendly, L"Veyra")) {
                throw DrsFailure{NvidiaPowerProfileStatus::InvalidPath, 0};
            }
            checkDrs(call<DrsHandle, DrsHandle, DrsApplication*>(0x4347A9DEu, session, profile, app.get()));
        }
        if (plan.setPreferMax) {
            setDword(kNvidiaPreferredPstateId, kNvidiaPreferredPstatePreferMax);
        } else if (plan.clearPreferMax) {
            deleteSetting(kNvidiaPreferredPstateId);
        }
        if (plan.clearFixedRefresh) {
            if (state.vrrAppOverrideLocal && state.vrrAppOverrideValue == kNvidiaVrrAppOverrideFixedRefresh) {
                deleteSetting(kNvidiaVrrAppOverrideId);
            }
            if (state.vrrAppOverrideRequestLocal && state.vrrAppOverrideRequestValue == kNvidiaVrrAppOverrideFixedRefresh) {
                deleteSetting(kNvidiaVrrAppOverrideRequestStateId);
            }
        }
        checkDrs(call<DrsHandle>(0xFCBC7E14u, session));
    }
};

} // namespace detail

// Read-only multi-monitor NVIDIA VRR probe (~8 ms, zero DRS writes).
// Enumerates all active monitors via EnumDisplayMonitors, reuses System32 nvapi64.dll
// to read NvAPI_DISP_GetVRRInfo + NvAPI_DISP_GetMonitorCapabilities, and returns true
// if any active display reports vrrLevel >= 3. Respects VEYRA_TEST_VRR_LEVEL=0..4.
inline bool anyMonitorHasNvidiaVrr() noexcept {
    wchar_t envBuf[16]{};
    const DWORD envLen = GetEnvironmentVariableW(L"VEYRA_TEST_VRR_LEVEL", envBuf, DWORD(std::size(envBuf)));
    if (envLen > 0 && envLen < std::size(envBuf)) {
        return std::clamp(_wtoi(envBuf), 0, 4) >= 3;
    }
    try {
        const auto& api = detail::drsApi();
        if (api.status != 0 || !api.query) return false;
        struct VrrInfo {
            uint32_t version;
            uint32_t flags;
            uint32_t reservedEx[4];
        };
        static_assert(sizeof(VrrInfo) == 24);
        struct MonitorCaps {
            uint32_t version;
            uint16_t size;
            uint32_t infoType;
            uint32_t connectorType;
            uint8_t valid;
            uint8_t data[49];
        };
        static_assert(sizeof(MonitorCaps) == 68);
        using IdByName = int(__cdecl*)(const char*, uint32_t*);
        using GetVrr = int(__cdecl*)(uint32_t, VrrInfo*);
        using GetCaps = int(__cdecl*)(uint32_t, MonitorCaps*);
        struct Context {
            IdByName idByName = nullptr;
            GetVrr getVrr = nullptr;
            GetCaps getCaps = nullptr;
            bool foundVrr = false;
        } ctx;
        ctx.idByName = reinterpret_cast<IdByName>(api.query(0xAE457190u));
        ctx.getVrr = reinterpret_cast<GetVrr>(api.query(0xDF8FDA57u));
        ctx.getCaps = reinterpret_cast<GetCaps>(api.query(0x3B05C7E1u));
        if (!ctx.idByName || (!ctx.getVrr && !ctx.getCaps)) return false;

        auto callback = [](HMONITOR monitor, HDC, LPRECT, LPARAM lParam) -> BOOL {
            auto* state = reinterpret_cast<Context*>(lParam);
            MONITORINFOEXW mi{};
            mi.cbSize = sizeof(mi);
            if (!GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO*>(&mi))) return TRUE;
            char name[CCHDEVICENAME * 2]{};
            if (!WideCharToMultiByte(CP_ACP, 0, mi.szDevice, -1, name, int(sizeof(name)), nullptr, nullptr))
                return TRUE;
            uint32_t displayId = 0;
            if (state->idByName(name, &displayId) != 0) return TRUE;
            if (state->getVrr) {
                VrrInfo info{};
                info.version = uint32_t(sizeof(VrrInfo)) | (1u << 16);
                if (state->getVrr(displayId, &info) == 0) {
                    const bool enabled = (info.flags & 1u) != 0;
                    const bool possible = (info.flags & 2u) != 0;
                    const bool requested = (info.flags & 4u) != 0;
                    const bool inVrrMode = (info.flags & 16u) != 0;
                    if (enabled || possible || requested || inVrrMode) {
                        state->foundVrr = true;
                        return FALSE;
                    }
                }
            }
            if (state->getCaps) {
                MonitorCaps caps{};
                caps.version = uint32_t(sizeof(MonitorCaps)) | (1u << 16);
                caps.size = uint16_t(sizeof(MonitorCaps));
                caps.infoType = 0x1002u; // NV_MONITOR_CAPS_TYPE_GENERIC
                if (state->getCaps(displayId, &caps) == 0 && (caps.valid & 1u)) {
                    const bool supportsVrr = (caps.data[0] & 1u) != 0;
                    const bool currentlyCapable = (caps.data[0] & 16u) != 0;
                    if (supportsVrr && currentlyCapable) {
                        state->foundVrr = true;
                        return FALSE;
                    }
                }
            }
            return TRUE;
        };
        EnumDisplayMonitors(nullptr, nullptr, callback, reinterpret_cast<LPARAM>(&ctx));
        return ctx.foundVrr;
    } catch (...) {
        return false;
    }
}

// Read-only DRS inspection (never mutates NVIDIA driver profiles).
inline NvidiaPowerProfileResult inspectNvidiaPowerProfile(
    const std::wstring& executablePath,
    bool wantVrr = false,
    NvidiaPowerProfileMode mode = NvidiaPowerProfileMode::Auto,
    std::optional<bool> displayHasVrrOverride = std::nullopt) noexcept {
    NvidiaPowerProfileResult result;
    const bool displayHasVrr = displayHasVrrOverride.has_value()
        ? *displayHasVrrOverride : anyMonitorHasNvidiaVrr();
    const std::lock_guard lock(detail::drsPowerProfileMutex());
    try {
        detail::DrsSession session;
        result.state = session.readState(executablePath, wantVrr, mode, displayHasVrr);
        const auto plan = planNvidiaPowerProfile(result.state);
        result.status = plan.status;
        return result;
    } catch (const detail::DrsFailure& failure) {
        result.status = failure.status;
        result.driverStatus = failure.code;
        return result;
    } catch (...) {
        result.status = NvidiaPowerProfileStatus::DriverError;
        return result;
    }
}

// Synchronizes Veyra's exact executable path against the G-SYNC partitioned NVIDIA
// DRS power-profile policy (#707): never writes FIXED_REFRESH(4), always cleans up
// legacy Beta 1 FIXED_REFRESH(4) residue, enables isolated PREFER_MAX when appropriate,
// and cleanly removes Veyra's bare profile when inactive (e.g. G-SYNC + VRR off in Auto).
inline NvidiaPowerProfileResult ensureNvidiaPreferMaxPowerProfile(
    const std::wstring& executablePath,
    bool wantVrr = false,
    NvidiaPowerProfileMode mode = NvidiaPowerProfileMode::Auto,
    const std::atomic<uint64_t>* generation = nullptr,
    uint64_t expectedGeneration = 0,
    std::optional<bool> displayHasVrrOverride = std::nullopt) noexcept {
    NvidiaPowerProfileResult result;
    if (detail::nvidiaPowerProfileDisabledByEnv()) {
        result.status = NvidiaPowerProfileStatus::DisabledByEnv;
        return result;
    }
    if (generation && generation->load(std::memory_order_acquire) != expectedGeneration) {
        result.status = NvidiaPowerProfileStatus::AlreadyConfigured;
        return result;
    }
    const bool displayHasVrr = displayHasVrrOverride.has_value()
        ? *displayHasVrrOverride : anyMonitorHasNvidiaVrr();
    const std::lock_guard lock(nvidiaDrsMutex());
    if (generation && generation->load(std::memory_order_acquire) != expectedGeneration) {
        result.status = NvidiaPowerProfileStatus::AlreadyConfigured;
        return result;
    }
    try {
        NvidiaPowerProfilePlan plan;
        {
            detail::DrsSession session;
            result.state = session.readState(executablePath, wantVrr, mode, displayHasVrr);
            plan = planNvidiaPowerProfile(result.state);
            result.status = plan.status;
            if (!plan.changes()) return result;
            session.applyPlan(result.state, plan);
            result.createdProfile = plan.createProfile;
            result.removedProfile = plan.removeProfile;
            result.changed = true;
        }
        // Verify in a fresh DRS session that the driver persisted our changes.
        detail::DrsSession verify;
        result.state = verify.readState(executablePath, wantVrr, mode, displayHasVrr);
        const auto postPlan = planNvidiaPowerProfile(result.state);
        bool verified = !postPlan.changes();
        if (plan.removeProfile) {
            verified = verified && !result.state.exists;
        } else {
            if (plan.setPreferMax) {
                verified = verified && result.state.exists && result.state.appLocal
                    && result.state.appValue == kNvidiaPreferredPstatePreferMax;
            }
            if (plan.clearPreferMax) {
                verified = verified && !(result.state.appLocal
                    && result.state.appValue == kNvidiaPreferredPstatePreferMax);
            }
            if (plan.clearFixedRefresh) {
                const bool stillFixedApp = result.state.vrrAppOverrideLocal
                    && result.state.vrrAppOverrideValue == kNvidiaVrrAppOverrideFixedRefresh;
                const bool stillFixedReq = result.state.vrrAppOverrideRequestLocal
                    && result.state.vrrAppOverrideRequestValue == kNvidiaVrrAppOverrideFixedRefresh;
                verified = verified && !stillFixedApp && !stillFixedReq;
            }
        }
        if (!verified) {
            result.status = NvidiaPowerProfileStatus::VerificationFailed;
            return result;
        }
        result.status = NvidiaPowerProfileStatus::Applied;
        return result;
    } catch (const detail::DrsFailure& failure) {
        result.status = failure.status;
        result.driverStatus = failure.code;
        return result;
    } catch (...) {
        result.status = NvidiaPowerProfileStatus::DriverError;
        return result;
    }
}

} // namespace veyra::base
