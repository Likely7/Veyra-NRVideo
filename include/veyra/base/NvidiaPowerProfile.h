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
#include <cstdint>
#include <cwctype>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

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
inline constexpr uint32_t kNvidiaPreferredPstateId = 0x1057EB71u; // PREFERRED_PSTATE_ID
inline constexpr uint32_t kNvidiaPreferredPstatePreferMax = 0x00000001u; // PREFERRED_PSTATE_PREFER_MAX
inline constexpr int kNvidiaDrsAccessDenied = -175;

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
    std::optional<uint32_t> appValue;
    bool appLocal = false;
    std::optional<uint32_t> globalValue;
    bool globalLocal = false;
};

struct NvidiaPowerProfilePlan {
    NvidiaPowerProfileStatus status = NvidiaPowerProfileStatus::InvalidPath;
    bool createProfile = false;
    bool setPreferMax = false;
    bool changes() const noexcept { return createProfile || setPreferMax; }
};

struct NvidiaPowerProfileResult {
    NvidiaPowerProfileStatus status = NvidiaPowerProfileStatus::Unavailable;
    NvidiaPowerProfileState state;
    bool createdProfile = false;
    bool changed = false;
    int driverStatus = 0;

    bool effectivePreferMax() const noexcept {
        return status == NvidiaPowerProfileStatus::Applied
            || status == NvidiaPowerProfileStatus::AlreadyConfigured;
    }
};

// Pure policy decision (no I/O, exhaustively unit-tested).
// Never mutates global/base/predefined/shared/basename profiles and never
// overwrites an explicit local PREFERRED_PSTATE override set by the user.
inline NvidiaPowerProfilePlan planNvidiaPowerProfile(const NvidiaPowerProfileState& state) noexcept {
    NvidiaPowerProfilePlan plan;
    if (state.executable.empty() || state.profileName.empty() || state.profileName.size() >= 2048) {
        plan.status = NvidiaPowerProfileStatus::InvalidPath;
        return plan;
    }
    if (state.exists && state.appLocal && state.appValue.has_value()) {
        plan.status = (*state.appValue == kNvidiaPreferredPstatePreferMax)
            ? NvidiaPowerProfileStatus::AlreadyConfigured
            : NvidiaPowerProfileStatus::UserOverridePreserved;
        return plan;
    }
    if (!state.isolated) {
        plan.status = NvidiaPowerProfileStatus::SharedProfileSkipped;
        return plan;
    }
    plan.status = NvidiaPowerProfileStatus::NeedsConfiguration;
    plan.createProfile = !state.exists;
    plan.setPreferMax = true;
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

inline std::string formatNvidiaPowerProfileDiagnostic(const NvidiaPowerProfileResult& result) {
    return std::format(
        "status={} created={} changed={} isolated={} app={} appLocal={} global={} driverStatus={}",
        nvidiaPowerProfileStatusName(result.status),
        result.createdProfile ? 1 : 0,
        result.changed ? 1 : 0,
        result.state.isolated ? 1 : 0,
        nvidiaPreferredPstateDescription(result.state.appValue),
        result.state.appLocal ? 1 : 0,
        nvidiaPreferredPstateDescription(result.state.globalValue),
        result.driverStatus);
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

inline std::mutex& drsPowerProfileMutex() {
    static auto* const mutex = new std::mutex;
    return *mutex;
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

    NvidiaPowerProfileState readState(const std::wstring& executablePath) {
        NvidiaPowerProfileState state;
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
        return state;
    }

    void applyPlan(const NvidiaPowerProfileState& state, const NvidiaPowerProfilePlan& plan) {
        if (!plan.changes()) return;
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
            auto setting = makeVersionedDrs<DrsSetting>();
            setting->id = kNvidiaPreferredPstateId;
            setting->type = 0u; // NVDRS_DWORD_TYPE
            setting->current.dword = kNvidiaPreferredPstatePreferMax;
            checkDrs(call<DrsHandle, DrsHandle, DrsSetting*>(0x577DD202u, session, profile, setting.get()));
        }
        checkDrs(call<DrsHandle>(0xFCBC7E14u, session));
    }
};

} // namespace detail

// Read-only DRS inspection (never mutates NVIDIA driver profiles).
inline NvidiaPowerProfileResult inspectNvidiaPowerProfile(const std::wstring& executablePath) noexcept {
    NvidiaPowerProfileResult result;
    const std::lock_guard lock(detail::drsPowerProfileMutex());
    try {
        detail::DrsSession session;
        result.state = session.readState(executablePath);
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

// Ensures Veyra's exact executable path has an isolated NVIDIA DRS profile with
// PREFERRED_PSTATE = PREFER_MAX. Safe to call on non-NVIDIA systems (no-op) and
// before launching or initializing D3D12 (immediate Launch #1 effect).
inline NvidiaPowerProfileResult ensureNvidiaPreferMaxPowerProfile(const std::wstring& executablePath) noexcept {
    NvidiaPowerProfileResult result;
    if (detail::nvidiaPowerProfileDisabledByEnv()) {
        result.status = NvidiaPowerProfileStatus::DisabledByEnv;
        return result;
    }
    const std::lock_guard lock(detail::drsPowerProfileMutex());
    try {
        NvidiaPowerProfilePlan plan;
        {
            detail::DrsSession session;
            result.state = session.readState(executablePath);
            plan = planNvidiaPowerProfile(result.state);
            result.status = plan.status;
            if (!plan.changes()) return result;
            session.applyPlan(result.state, plan);
            result.createdProfile = plan.createProfile;
            result.changed = true;
        }
        // Verify in a fresh DRS session that the driver persisted our setting.
        detail::DrsSession verify;
        result.state = verify.readState(executablePath);
        if (!result.state.exists || !result.state.appLocal
            || result.state.appValue != kNvidiaPreferredPstatePreferMax) {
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
