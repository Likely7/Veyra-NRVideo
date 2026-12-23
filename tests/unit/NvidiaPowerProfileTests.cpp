// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/base/NvidiaPowerProfile.h"
#include "veyra/gfx/NvidiaVrrProfile.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace veyra::base;
using namespace veyra::gfx;

namespace {
unsigned assertions = 0;

void require(bool condition, const char* message) {
    ++assertions;
    if (!condition) throw std::runtime_error(message);
}

NvidiaPowerProfileState baseMissing() {
    NvidiaPowerProfileState s;
    s.executable = L"e:\\veyra\\app\\veyra_qml_ui.exe";
    s.profileName = L"Veyra - e:\\veyra\\app\\veyra_qml_ui.exe";
    s.exists = false;
    s.isolated = true;
    return s;
}

void policyTests() {
    // 1. Invalid / empty / oversized paths
    {
        NvidiaPowerProfileState empty;
        const auto plan = planNvidiaPowerProfile(empty);
        require(plan.status == NvidiaPowerProfileStatus::InvalidPath && !plan.changes(),
                "empty path must be rejected");
    }
    {
        auto oversized = baseMissing();
        oversized.profileName = std::wstring(2048, L'a');
        const auto plan = planNvidiaPowerProfile(oversized);
        require(plan.status == NvidiaPowerProfileStatus::InvalidPath && !plan.changes(),
                "profile name >= 2048 wchar_t must be rejected");
    }

    // 2. Missing profile -> create isolated profile, set PREFER_MAX + Fixed Refresh when VRR is off (#707)
    {
        const auto state = baseMissing();
        const auto plan = planNvidiaPowerProfile(state);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && plan.createProfile && plan.setPreferMax && plan.setFixedRefresh
                && !plan.clearFixedRefresh && plan.changes(),
                "missing executable association with VRR off should create an isolated profile with PREFER_MAX and Fixed Refresh");
    }
    // 2b. Missing profile with VRR on -> create isolated profile, set PREFER_MAX ONLY (never Fixed Refresh)
    {
        auto state = baseMissing();
        state.wantVrr = true;
        const auto plan = planNvidiaPowerProfile(state);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && plan.createProfile && plan.setPreferMax && !plan.setFixedRefresh
                && !plan.clearFixedRefresh && plan.changes(),
                "missing executable association with VRR on must not set Fixed Refresh");
    }

    // 3. Existing isolated profile with unset or inherited PREFERRED_PSTATE -> update in place
    {
        auto existing = baseMissing();
        existing.exists = true;
        existing.profileName = L"Veyra VRR - e:\\veyra\\app\\veyra_qml_ui.exe";
        existing.appValue = std::nullopt;
        existing.appLocal = false;
        const auto plan = planNvidiaPowerProfile(existing);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.createProfile && plan.setPreferMax && plan.setFixedRefresh && plan.changes(),
                "existing isolated profile without local pstate should be updated in place");
    }
    // 3b. Existing isolated profile with NvidiaVrrProfile configured (VRR_MODE=2 local) -> never force Fixed Refresh
    {
        auto vrrConfigured = baseMissing();
        vrrConfigured.exists = true;
        vrrConfigured.profileName = L"Veyra VRR - e:\\veyra\\app\\veyra_qml_ui.exe";
        vrrConfigured.vrrModeValue = 2u;
        vrrConfigured.vrrModeLocal = true;
        vrrConfigured.vrrRequestValue = 2u;
        vrrConfigured.vrrRequestLocal = true;
        const auto plan = planNvidiaPowerProfile(vrrConfigured);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.createProfile && plan.setPreferMax && !plan.setFixedRefresh
                && !plan.clearFixedRefresh,
                "existing NvidiaVrrProfile with local windowed G-SYNC must never receive Fixed Refresh");
    }
    {
        auto inheritedNormal = baseMissing();
        inheritedNormal.exists = true;
        inheritedNormal.appValue = 5u; // OPTIMAL_POWER inherited from global
        inheritedNormal.appLocal = false;
        const auto plan = planNvidiaPowerProfile(inheritedNormal);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.createProfile && plan.setPreferMax && plan.setFixedRefresh,
                "inherited global OPTIMAL_POWER should be overridden locally on isolated profile");
    }
    {
        auto inheritedMax = baseMissing();
        inheritedMax.exists = true;
        inheritedMax.appValue = kNvidiaPreferredPstatePreferMax;
        inheritedMax.appLocal = false;
        const auto plan = planNvidiaPowerProfile(inheritedMax);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.createProfile && plan.setPreferMax && plan.setFixedRefresh,
                "inherited global PREFER_MAX should still be pinned locally so later global resets do not regress Veyra");
    }

    // 4. Half-baked 2.2.6 profile (PREFER_MAX only, no VRR override) with VRR off -> auto-repair Fixed Refresh (#707)
    {
        auto halfBaked226 = baseMissing();
        halfBaked226.exists = true;
        halfBaked226.appValue = kNvidiaPreferredPstatePreferMax;
        halfBaked226.appLocal = true;
        const auto plan = planNvidiaPowerProfile(halfBaked226);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.createProfile && !plan.setPreferMax && plan.setFixedRefresh
                && !plan.clearFixedRefresh && plan.changes(),
                "half-baked 2.2.6 profile without VRR override must be repaired to Fixed Refresh when VRR is off");
    }
    // 4b. Existing local PREFER_MAX + Fixed Refresh (VRR off) -> AlreadyConfigured (zero writes)
    {
        auto configured = baseMissing();
        configured.exists = true;
        configured.appValue = kNvidiaPreferredPstatePreferMax;
        configured.appLocal = true;
        configured.vrrAppOverrideValue = kNvidiaVrrAppOverrideFixedRefresh;
        configured.vrrAppOverrideLocal = true;
        configured.vrrAppOverrideRequestValue = kNvidiaVrrAppOverrideFixedRefresh;
        configured.vrrAppOverrideRequestLocal = true;
        const auto plan = planNvidiaPowerProfile(configured);
        require(plan.status == NvidiaPowerProfileStatus::AlreadyConfigured && !plan.changes(),
                "existing local PREFER_MAX + Fixed Refresh must be a no-op when VRR is off");

        // When user later enables VRR in Veyra -> clears Veyra's Fixed Refresh override.
        configured.wantVrr = true;
        const auto enableVrr = planNvidiaPowerProfile(configured);
        require(enableVrr.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !enableVrr.createProfile && !enableVrr.setPreferMax
                && !enableVrr.setFixedRefresh && enableVrr.clearFixedRefresh && enableVrr.changes(),
                "enabling VRR must clear Fixed Refresh previously written by Veyra");

        // And when NvidiaVrrProfile configures local windowed G-SYNC -> clears Fixed Refresh too.
        configured.wantVrr = false;
        configured.vrrModeValue = 2u;
        configured.vrrModeLocal = true;
        const auto gsyncProfile = planNvidiaPowerProfile(configured);
        require(gsyncProfile.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && gsyncProfile.clearFixedRefresh && !gsyncProfile.setFixedRefresh,
                "local windowed G-SYNC profile must clear Fixed Refresh");
    }
    // 4c. User's explicit local Monitor Technology override (e.g. ALLOW=0 or ULMB=3) must never be overwritten
    for (uint32_t userOverride : {0u, 1u, 2u, 3u}) {
        auto customVrr = baseMissing();
        customVrr.exists = true;
        customVrr.appValue = kNvidiaPreferredPstatePreferMax;
        customVrr.appLocal = true;
        customVrr.vrrAppOverrideValue = userOverride;
        customVrr.vrrAppOverrideLocal = true;
        const auto offPlan = planNvidiaPowerProfile(customVrr);
        require(offPlan.status == NvidiaPowerProfileStatus::AlreadyConfigured && !offPlan.changes(),
                "user explicit local Monitor Technology override must be preserved when VRR is off");
        customVrr.wantVrr = true;
        const auto onPlan = planNvidiaPowerProfile(customVrr);
        require(onPlan.status == NvidiaPowerProfileStatus::AlreadyConfigured && !onPlan.changes(),
                "user explicit non-Fixed-Refresh Monitor Technology override must be preserved when VRR is on");
    }

    // 5. Existing local user override -> UserOverridePreserved (zero writes)
    for (uint32_t userVal : {0u, 2u, 3u, 4u, 5u, 99u}) {
        auto overridden = baseMissing();
        overridden.exists = true;
        overridden.appValue = userVal;
        overridden.appLocal = true;
        const auto plan = planNvidiaPowerProfile(overridden);
        require(plan.status == NvidiaPowerProfileStatus::UserOverridePreserved && !plan.changes(),
                "explicit local user override must never be overwritten");
    }

    // 6. Shared / predefined / basename-only profile -> never mutate
    {
        auto shared = baseMissing();
        shared.exists = true;
        shared.isolated = false;
        shared.appValue = std::nullopt;
        shared.appLocal = false;
        const auto plan = planNvidiaPowerProfile(shared);
        require(plan.status == NvidiaPowerProfileStatus::SharedProfileSkipped && !plan.changes(),
                "shared/predefined/basename profile without local pstate must not be mutated");

        shared.appValue = kNvidiaPreferredPstatePreferMax;
        shared.appLocal = true;
        const auto already = planNvidiaPowerProfile(shared);
        require(already.status == NvidiaPowerProfileStatus::AlreadyConfigured && !already.changes(),
                "shared/basename profile already locally set to PREFER_MAX reports AlreadyConfigured");

        shared.appValue = 5u;
        shared.appLocal = true;
        const auto preserved = planNvidiaPowerProfile(shared);
        require(preserved.status == NvidiaPowerProfileStatus::UserOverridePreserved && !preserved.changes(),
                "shared/basename profile with explicit local non-max value reports UserOverridePreserved");
    }
}

void vrrCoexistenceTests() {
    // Order A: Power profile created first (settingCount=1), then VRR repair adds 2 settings,
    // then VRR restore removes ONLY the 2 VRR settings and leaves the profile intact.
    {
        VrrProfileSnapshot afterPower;
        afterPower.executable = L"e:\\veyra-2.2.5\\app\\veyra_qml_ui.exe";
        afterPower.profileName = L"Veyra - e:\\veyra-2.2.5\\app\\veyra_qml_ui.exe";
        afterPower.exists = true;
        afterPower.isolated = true;
        afterPower.settingCount = 1; // PREFERRED_PSTATE only
        afterPower.settings = {VrrProfileValue{1, false}, VrrProfileValue{1, false}};
        afterPower.global = {VrrProfileValue{1, true}, VrrProfileValue{1, true}};

        const auto repair = planVrrProfileRepair(afterPower);
        require(repair.allowed && !repair.createProfile && repair.changes()
                && repair.edits[0] == VrrProfileEdit::Set && repair.edits[1] == VrrProfileEdit::Set,
                "VRR repair must reuse isolated Veyra power profile without creating a duplicate");

        auto afterVrr = afterPower;
        afterVrr.settingCount = 3; // 1 power + 2 VRR
        afterVrr.settings = {VrrProfileValue{2, true}, VrrProfileValue{2, true}};
        require(afterVrr.configured(), "combined power + VRR profile must report VRR configured");

        const auto restore = planVrrProfileRestore(afterPower, afterVrr);
        require(restore.allowed && !restore.removeProfile
                && restore.edits[0] == VrrProfileEdit::Remove && restore.edits[1] == VrrProfileEdit::Remove,
                "VRR restore must remove only VRR settings and preserve the Veyra power profile");
    }

    // Order B: VRR created first from missing profile (original.exists=false), then
    // power profile adds PREFERRED_PSTATE (settingCount=3), then VRR restore keeps profile.
    {
        VrrProfileSnapshot originalMissing;
        originalMissing.executable = L"e:\\veyra-2.2.5\\app\\veyra_qml_ui.exe";
        originalMissing.profileName = L"Veyra VRR - e:\\veyra-2.2.5\\app\\veyra_qml_ui.exe";
        originalMissing.exists = false;
        originalMissing.isolated = true;
        originalMissing.settingCount = 0;

        auto withVrrAndPower = originalMissing;
        withVrrAndPower.exists = true;
        withVrrAndPower.settingCount = 3; // 2 VRR + 1 PREFERRED_PSTATE
        withVrrAndPower.settings = {VrrProfileValue{2, true}, VrrProfileValue{2, true}};

        const auto restore = planVrrProfileRestore(originalMissing, withVrrAndPower);
        require(restore.allowed && !restore.removeProfile
                && restore.edits[0] == VrrProfileEdit::Remove && restore.edits[1] == VrrProfileEdit::Remove,
                "VRR restore after power-profile addition must keep the profile and PREFERRED_PSTATE");
    }
}

void helperAndEnvTests() {
    // Path normalization (including Unicode Chinese paths and slash normalization)
    require(detail::normalizeDrsExecutablePath(L"relative\\veyra_qml_ui.exe").empty(),
            "relative paths must be rejected");
    require(detail::normalizeDrsExecutablePath(L"").empty(),
            "empty path must be rejected");
    const auto unicodePath = detail::normalizeDrsExecutablePath(L"E:/测试目录/Veyra-2.2.5/app/Veyra_QML_UI.exe");
    require(unicodePath == L"e:\\测试目录\\veyra-2.2.5\\app\\veyra_qml_ui.exe",
            "Unicode path normalization must preserve Chinese characters and lowercase ASCII");

    // Env opt-out test (zero NVAPI / DRS interaction)
    SetEnvironmentVariableW(L"VEYRA_NO_NVIDIA_POWER_PROFILE", L"1");
    const auto disabled = ensureNvidiaPreferMaxPowerProfile(L"E:\\veyra\\app\\veyra_qml_ui.exe");
    SetEnvironmentVariableW(L"VEYRA_NO_NVIDIA_POWER_PROFILE", nullptr);
    require(disabled.status == NvidiaPowerProfileStatus::DisabledByEnv && !disabled.changed,
            "VEYRA_NO_NVIDIA_POWER_PROFILE=1 must short-circuit with DisabledByEnv");

    // Stale generation skips NVAPI DRS session completely (latest-wins rapid VRR toggle, #707)
    {
        std::atomic<uint64_t> gen{5};
        const auto skipped = ensureNvidiaPreferMaxPowerProfile(
            L"E:\\veyra\\app\\veyra_qml_ui.exe", true, &gen, 4);
        require(skipped.status == NvidiaPowerProfileStatus::AlreadyConfigured && !skipped.changed,
                "stale generation must short-circuit without touching NVIDIA DRS");
        require(&nvidiaDrsMutex() == &detail::drsPowerProfileMutex(),
                "power profile and shared DRS helper must use the same mutex instance");
    }

    // Diagnostic formatting smoke test
    NvidiaPowerProfileResult sample;
    sample.status = NvidiaPowerProfileStatus::Applied;
    sample.createdProfile = true;
    sample.changed = true;
    sample.state.isolated = true;
    sample.state.appValue = kNvidiaPreferredPstatePreferMax;
    sample.state.appLocal = true;
    sample.state.globalValue = 5u;
    const auto line = formatNvidiaPowerProfileDiagnostic(sample);
    require(line.find("status=applied") != std::string::npos
            && line.find("app=prefer-max(1)") != std::string::npos
            && line.find("global=optimal-power(5)") != std::string::npos
            && line.find("wantVrr=0") != std::string::npos,
            "diagnostic formatting must include status, app, global pstate, and VRR state");

    // Saved VRR preference JSON reader (used by portable launcher)
    {
        const auto dir = std::filesystem::temp_directory_path() / L"veyra-vrr-pref-test";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        require(!readSavedVrrPreference(dir), "missing preferences file defaults to VRR off");
        {
            std::ofstream out(dir / L"qml-preferences.v1.json");
            out << R"({"vrr": true, "presentation": {"display": 0, "vrr": false}})";
        }
        require(!readSavedVrrPreference(dir), "presentation.vrr=false overrides unrelated outer vrr key");
        {
            std::ofstream out(dir / L"qml-preferences.v1.json");
            out << R"({"presentation": {"display": 0, "vrr": true}})";
        }
        require(readSavedVrrPreference(dir), "presentation.vrr=true is detected cleanly");
        std::filesystem::remove_all(dir, ec);
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string(argv[1]) == "--inspect") {
            // Strictly read-only diagnostic mode; never writes to NVIDIA DRS.
            const auto result = inspectNvidiaPowerProfile(std::filesystem::path(argv[2]).wstring());
            std::cout << formatNvidiaPowerProfileDiagnostic(result) << '\n';
            return 0;
        }
        if (argc != 1) return 2;
        policyTests();
        vrrCoexistenceTests();
        helperAndEnvTests();
        std::cout << assertions << " NVIDIA power-profile policy assertions passed (no driver writes)\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
