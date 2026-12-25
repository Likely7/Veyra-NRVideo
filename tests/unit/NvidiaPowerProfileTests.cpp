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
    s.mode = NvidiaPowerProfileMode::Auto;
    s.displayHasVrr = false;
    s.wantVrr = false;
    s.settingCount = 0;
    return s;
}

NvidiaPowerProfileState beta1Residue(uint32_t settingCount = 3u) {
    auto s = baseMissing();
    s.exists = true;
    s.settingCount = settingCount;
    s.appValue = kNvidiaPreferredPstatePreferMax;
    s.appLocal = true;
    s.vrrAppOverrideValue = kNvidiaVrrAppOverrideFixedRefresh;
    s.vrrAppOverrideLocal = true;
    s.vrrAppOverrideRequestValue = kNvidiaVrrAppOverrideFixedRefresh;
    s.vrrAppOverrideRequestLocal = true;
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

    // 2. Auto + non-G-SYNC display (displayHasVrr=false): create/keep PREFER_MAX, never write FIXED_REFRESH
    {
        const auto state = baseMissing();
        const auto plan = planNvidiaPowerProfile(state);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && plan.createProfile && plan.setPreferMax
                && !plan.removeProfile && !plan.clearPreferMax && !plan.clearFixedRefresh
                && plan.changes(),
                "Auto + non-G-SYNC with missing profile must create isolated PREFER_MAX profile");
    }
    {
        auto existing = baseMissing();
        existing.exists = true;
        existing.settingCount = 0;
        existing.appValue = 5u; // inherited OPTIMAL_POWER
        existing.appLocal = false;
        const auto plan = planNvidiaPowerProfile(existing);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.createProfile && plan.setPreferMax && !plan.clearFixedRefresh,
                "Auto + non-G-SYNC with inherited pstate must pin PREFER_MAX locally");
    }
    {
        auto configured = baseMissing();
        configured.exists = true;
        configured.settingCount = 1;
        configured.appValue = kNvidiaPreferredPstatePreferMax;
        configured.appLocal = true;
        const auto plan = planNvidiaPowerProfile(configured);
        require(plan.status == NvidiaPowerProfileStatus::AlreadyConfigured && !plan.changes(),
                "Auto + non-G-SYNC with local PREFER_MAX only must be a no-op");
    }
    {
        // Beta 1 FIXED_REFRESH(4) residue on non-G-SYNC display must still be cleared.
        auto residue = beta1Residue(3u);
        residue.displayHasVrr = false;
        const auto plan = planNvidiaPowerProfile(residue);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.createProfile && !plan.removeProfile
                && !plan.setPreferMax && !plan.clearPreferMax && plan.clearFixedRefresh,
                "Auto + non-G-SYNC must clear legacy Beta 1 FIXED_REFRESH(4) while keeping PREFER_MAX");
    }

    // 3. Auto + G-SYNC display (displayHasVrr=true) + Veyra VRR off
    {
        auto cleanGsync = baseMissing();
        cleanGsync.displayHasVrr = true;
        const auto plan = planNvidiaPowerProfile(cleanGsync);
        require(plan.status == NvidiaPowerProfileStatus::AlreadyConfigured && !plan.changes(),
                "Auto + G-SYNC + VRR off with no profile must keep appProfile=false cleanly");
    }
    {
        // Beta 1 isolated profile (PREFER_MAX + 2x FIXED_REFRESH, settingCount=3) -> delete whole profile!
        auto residue = beta1Residue(3u);
        residue.displayHasVrr = true;
        const auto plan = planNvidiaPowerProfile(residue);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && plan.removeProfile && !plan.createProfile
                && !plan.setPreferMax && !plan.clearPreferMax && !plan.clearFixedRefresh,
                "Auto + G-SYNC + VRR off must delete isolated Beta 1 profile when settingCount == ownCount");
    }
    {
        // 2.2.6 bare PREFER_MAX profile (settingCount=1) -> delete whole profile!
        auto bare226 = baseMissing();
        bare226.exists = true;
        bare226.displayHasVrr = true;
        bare226.settingCount = 1u;
        bare226.appValue = kNvidiaPreferredPstatePreferMax;
        bare226.appLocal = true;
        const auto plan = planNvidiaPowerProfile(bare226);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && plan.removeProfile && !plan.clearPreferMax && !plan.clearFixedRefresh,
                "Auto + G-SYNC + VRR off must delete isolated 2.2.6 bare PREFER_MAX profile");
    }
    {
        // Beta 1 profile + user added extra 3D setting (settingCount=4 > ownCount=3) -> remove only Veyra settings!
        auto withUserSetting = beta1Residue(4u);
        withUserSetting.displayHasVrr = true;
        const auto plan = planNvidiaPowerProfile(withUserSetting);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.removeProfile && plan.clearPreferMax && plan.clearFixedRefresh
                && !plan.setPreferMax && !plan.createProfile,
                "Auto + G-SYNC + VRR off must keep profile when user added other 3D settings and clear only Veyra settings");
    }
    {
        // Profile with user's custom Monitor Technology override (e.g. ALLOW=0 / ULMB=3) + PREFER_MAX
        for (uint32_t userOverride : {0u, 1u, 2u, 3u}) {
            auto customVrr = baseMissing();
            customVrr.exists = true;
            customVrr.displayHasVrr = true;
            customVrr.settingCount = 2u;
            customVrr.appValue = kNvidiaPreferredPstatePreferMax;
            customVrr.appLocal = true;
            customVrr.vrrAppOverrideValue = userOverride;
            customVrr.vrrAppOverrideLocal = true;
            const auto plan = planNvidiaPowerProfile(customVrr);
            require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                    && !plan.removeProfile && plan.clearPreferMax && !plan.clearFixedRefresh,
                    "user custom Monitor Technology override must be preserved and profile kept when clearing PREFER_MAX");
        }
    }
    {
        // Profile with only user's own unrelated settings (no PREFER_MAX, no FIXED_REFRESH) -> never remove!
        auto userOnly = baseMissing();
        userOnly.exists = true;
        userOnly.displayHasVrr = true;
        userOnly.settingCount = 2u;
        const auto plan = planNvidiaPowerProfile(userOnly);
        require(plan.status == NvidiaPowerProfileStatus::AlreadyConfigured && !plan.changes(),
                "profile containing only user settings must never be deleted");
    }

    // 4. Auto + G-SYNC display + wantVrr=true (or local NvidiaVrrProfile) -> keep/create PREFER_MAX and clear FIXED_REFRESH
    {
        auto gsyncVrrOn = baseMissing();
        gsyncVrrOn.displayHasVrr = true;
        gsyncVrrOn.wantVrr = true;
        const auto plan = planNvidiaPowerProfile(gsyncVrrOn);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && plan.createProfile && plan.setPreferMax && !plan.removeProfile && !plan.clearFixedRefresh,
                "Auto + G-SYNC + wantVrr=true must create isolated PREFER_MAX profile");
    }
    {
        auto residueVrrOn = beta1Residue(3u);
        residueVrrOn.displayHasVrr = true;
        residueVrrOn.wantVrr = true;
        const auto plan = planNvidiaPowerProfile(residueVrrOn);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.removeProfile && !plan.setPreferMax && !plan.clearPreferMax && plan.clearFixedRefresh,
                "Auto + G-SYNC + wantVrr=true must keep PREFER_MAX and clear Beta 1 FIXED_REFRESH(4)");
    }
    {
        auto vrrProfile = beta1Residue(5u);
        vrrProfile.displayHasVrr = true;
        vrrProfile.wantVrr = false;
        vrrProfile.vrrModeValue = 2u;
        vrrProfile.vrrModeLocal = true;
        vrrProfile.vrrRequestValue = 2u;
        vrrProfile.vrrRequestLocal = true;
        const auto plan = planNvidiaPowerProfile(vrrProfile);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.removeProfile && !plan.clearPreferMax && plan.clearFixedRefresh,
                "Auto + G-SYNC with local NvidiaVrrProfile must keep PREFER_MAX and clear FIXED_REFRESH(4)");

        vrrProfile.vrrAppOverrideLocal = false;
        vrrProfile.vrrAppOverrideValue = std::nullopt;
        vrrProfile.vrrAppOverrideRequestLocal = false;
        vrrProfile.vrrAppOverrideRequestValue = std::nullopt;
        vrrProfile.settingCount = 3u;
        const auto clean = planNvidiaPowerProfile(vrrProfile);
        require(clean.status == NvidiaPowerProfileStatus::AlreadyConfigured && !clean.changes(),
                "Auto + G-SYNC with local NvidiaVrrProfile + PREFER_MAX must be AlreadyConfigured");
    }

    // 5. Mode::Always -> always enable PREFER_MAX even on G-SYNC + VRR off, and still clean FIXED_REFRESH(4)
    {
        auto alwaysMissing = baseMissing();
        alwaysMissing.mode = NvidiaPowerProfileMode::Always;
        alwaysMissing.displayHasVrr = true;
        alwaysMissing.wantVrr = false;
        const auto plan = planNvidiaPowerProfile(alwaysMissing);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && plan.createProfile && plan.setPreferMax && !plan.removeProfile,
                "Mode::Always must create PREFER_MAX even on G-SYNC display with VRR off");

        auto alwaysResidue = beta1Residue(3u);
        alwaysResidue.mode = NvidiaPowerProfileMode::Always;
        alwaysResidue.displayHasVrr = true;
        const auto cleanResidue = planNvidiaPowerProfile(alwaysResidue);
        require(cleanResidue.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !cleanResidue.removeProfile && !cleanResidue.setPreferMax && cleanResidue.clearFixedRefresh,
                "Mode::Always must still clear legacy Beta 1 FIXED_REFRESH(4)");

        alwaysResidue.vrrAppOverrideLocal = false;
        alwaysResidue.vrrAppOverrideRequestLocal = false;
        alwaysResidue.settingCount = 1u;
        const auto done = planNvidiaPowerProfile(alwaysResidue);
        require(done.status == NvidiaPowerProfileStatus::AlreadyConfigured && !done.changes(),
                "Mode::Always with local PREFER_MAX only must be AlreadyConfigured");
    }

    // 6. Mode::Off -> never create profile; delete bare Veyra profile; keep profile if user/VRR settings exist
    {
        auto offMissing = baseMissing();
        offMissing.mode = NvidiaPowerProfileMode::Off;
        offMissing.displayHasVrr = false;
        offMissing.wantVrr = true;
        const auto plan = planNvidiaPowerProfile(offMissing);
        require(plan.status == NvidiaPowerProfileStatus::AlreadyConfigured && !plan.changes(),
                "Mode::Off with no profile must be a no-op even on non-G-SYNC with VRR on");

        auto offBare = beta1Residue(3u);
        offBare.mode = NvidiaPowerProfileMode::Off;
        offBare.displayHasVrr = false;
        offBare.wantVrr = true;
        const auto delPlan = planNvidiaPowerProfile(offBare);
        require(delPlan.status == NvidiaPowerProfileStatus::NeedsConfiguration && delPlan.removeProfile,
                "Mode::Off must remove bare isolated Veyra/Beta 1 profile");

        auto offWithVrrProfile = baseMissing();
        offWithVrrProfile.mode = NvidiaPowerProfileMode::Off;
        offWithVrrProfile.exists = true;
        offWithVrrProfile.settingCount = 3u;
        offWithVrrProfile.appValue = kNvidiaPreferredPstatePreferMax;
        offWithVrrProfile.appLocal = true;
        offWithVrrProfile.vrrModeValue = 2u;
        offWithVrrProfile.vrrModeLocal = true;
        offWithVrrProfile.vrrRequestValue = 2u;
        offWithVrrProfile.vrrRequestLocal = true;
        const auto keepVrr = planNvidiaPowerProfile(offWithVrrProfile);
        require(keepVrr.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !keepVrr.removeProfile && keepVrr.clearPreferMax && !keepVrr.clearFixedRefresh,
                "Mode::Off must preserve profile when local NvidiaVrrProfile is configured and only clear PREFER_MAX");
    }

    // 7. Existing local user PREFERRED_PSTATE override -> preserved across all modes
    for (uint32_t userVal : {0u, 2u, 3u, 4u, 5u, 99u}) {
        for (auto mode : {NvidiaPowerProfileMode::Auto, NvidiaPowerProfileMode::Always, NvidiaPowerProfileMode::Off}) {
            auto overridden = baseMissing();
            overridden.mode = mode;
            overridden.exists = true;
            overridden.settingCount = 1u;
            overridden.appValue = userVal;
            overridden.appLocal = true;
            const auto plan = planNvidiaPowerProfile(overridden);
            require(plan.status == NvidiaPowerProfileStatus::UserOverridePreserved && !plan.changes(),
                    "explicit local user PREFERRED_PSTATE override must never be overwritten or removed");
        }
        // User pstate override + Beta 1 FIXED_REFRESH(4) -> clear ONLY FIXED_REFRESH(4), preserve user pstate!
        auto mixed = baseMissing();
        mixed.exists = true;
        mixed.displayHasVrr = true;
        mixed.settingCount = 3u;
        mixed.appValue = userVal;
        mixed.appLocal = true;
        mixed.vrrAppOverrideValue = kNvidiaVrrAppOverrideFixedRefresh;
        mixed.vrrAppOverrideLocal = true;
        mixed.vrrAppOverrideRequestValue = kNvidiaVrrAppOverrideFixedRefresh;
        mixed.vrrAppOverrideRequestLocal = true;
        const auto plan = planNvidiaPowerProfile(mixed);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.removeProfile && !plan.setPreferMax && !plan.clearPreferMax && plan.clearFixedRefresh,
                "Beta 1 FIXED_REFRESH(4) must be cleared without overwriting or removing user PREFERRED_PSTATE override");
    }

    // 8. Shared / predefined / basename-only profile -> never mutate in any mode
    for (auto mode : {NvidiaPowerProfileMode::Auto, NvidiaPowerProfileMode::Always, NvidiaPowerProfileMode::Off}) {
        auto shared = baseMissing();
        shared.mode = mode;
        shared.exists = true;
        shared.isolated = false;
        shared.settingCount = 3u;
        shared.vrrAppOverrideValue = kNvidiaVrrAppOverrideFixedRefresh;
        shared.vrrAppOverrideLocal = true;
        const auto plan = planNvidiaPowerProfile(shared);
        require(plan.status == NvidiaPowerProfileStatus::SharedProfileSkipped && !plan.changes(),
                "shared/predefined/basename profile must never be mutated");

        shared.appValue = kNvidiaPreferredPstatePreferMax;
        shared.appLocal = true;
        const auto withMax = planNvidiaPowerProfile(shared);
        require(!withMax.changes()
                && ((mode == NvidiaPowerProfileMode::Off && withMax.status == NvidiaPowerProfileStatus::SharedProfileSkipped)
                    || (mode != NvidiaPowerProfileMode::Off && withMax.status == NvidiaPowerProfileStatus::AlreadyConfigured)),
                "shared/basename profile with local PREFER_MAX must never be mutated");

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
    // Mode parsing and formatting
    require(parseNvidiaPowerProfileMode("auto") == NvidiaPowerProfileMode::Auto, "parse auto");
    require(parseNvidiaPowerProfileMode("always") == NvidiaPowerProfileMode::Always, "parse always");
    require(parseNvidiaPowerProfileMode("off") == NvidiaPowerProfileMode::Off, "parse off");
    require(parseNvidiaPowerProfileMode("") == NvidiaPowerProfileMode::Auto, "empty defaults to auto");
    require(parseNvidiaPowerProfileMode("invalid") == NvidiaPowerProfileMode::Auto, "invalid defaults to auto");
    require(std::string_view(nvidiaPowerProfileModeName(NvidiaPowerProfileMode::Auto)) == "auto", "format auto");
    require(std::string_view(nvidiaPowerProfileModeName(NvidiaPowerProfileMode::Always)) == "always", "format always");
    require(std::string_view(nvidiaPowerProfileModeName(NvidiaPowerProfileMode::Off)) == "off", "format off");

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

    // VEYRA_TEST_VRR_LEVEL override test for anyMonitorHasNvidiaVrr()
    {
        SetEnvironmentVariableW(L"VEYRA_TEST_VRR_LEVEL", L"2");
        require(!anyMonitorHasNvidiaVrr(), "VEYRA_TEST_VRR_LEVEL=2 must report no VRR");
        SetEnvironmentVariableW(L"VEYRA_TEST_VRR_LEVEL", L"3");
        require(anyMonitorHasNvidiaVrr(), "VEYRA_TEST_VRR_LEVEL=3 must report VRR");
        SetEnvironmentVariableW(L"VEYRA_TEST_VRR_LEVEL", L"4");
        require(anyMonitorHasNvidiaVrr(), "VEYRA_TEST_VRR_LEVEL=4 must report VRR");
        SetEnvironmentVariableW(L"VEYRA_TEST_VRR_LEVEL", L"0");
        require(!anyMonitorHasNvidiaVrr(), "VEYRA_TEST_VRR_LEVEL=0 must report no VRR");
        SetEnvironmentVariableW(L"VEYRA_TEST_VRR_LEVEL", nullptr);
    }

    // Stale generation skips NVAPI DRS session completely (latest-wins rapid VRR toggle, #707)
    {
        std::atomic<uint64_t> gen{5};
        const auto skipped = ensureNvidiaPreferMaxPowerProfile(
            L"E:\\veyra\\app\\veyra_qml_ui.exe", true, NvidiaPowerProfileMode::Auto, &gen, 4);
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
    sample.state.exists = true;
    sample.state.isolated = true;
    sample.state.mode = NvidiaPowerProfileMode::Auto;
    sample.state.displayHasVrr = false;
    sample.state.settingCount = 1u;
    sample.state.appValue = kNvidiaPreferredPstatePreferMax;
    sample.state.appLocal = true;
    sample.state.globalValue = 5u;
    require(sample.effectivePreferMax(), "effectivePreferMax must be true when PREFER_MAX is applied locally");
    const auto line = formatNvidiaPowerProfileDiagnostic(sample);
    require(line.find("status=applied") != std::string::npos
            && line.find("mode=auto") != std::string::npos
            && line.find("displayVrr=0") != std::string::npos
            && line.find("app=prefer-max(1)") != std::string::npos
            && line.find("global=optimal-power(5)") != std::string::npos
            && line.find("wantVrr=0") != std::string::npos,
            "diagnostic formatting must include status, mode, displayVrr, app, global pstate, and VRR state");

    // Saved VRR + nvidiaPowerProfileMode JSON readers (used by portable launcher)
    {
        const auto dir = std::filesystem::temp_directory_path() / L"veyra-vrr-pref-test";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        require(!readSavedVrrPreference(dir), "missing preferences file defaults to VRR off");
        require(readSavedNvidiaPowerProfileMode(dir) == NvidiaPowerProfileMode::Auto,
                "missing preferences file defaults power profile mode to Auto");
        {
            std::ofstream out(dir / L"qml-preferences.v1.json");
            out << R"({"vrr": true, "presentation": {"display": 0, "vrr": false, "nvidiaPowerProfileMode": "off"}})";
        }
        require(!readSavedVrrPreference(dir), "presentation.vrr=false overrides unrelated outer vrr key");
        require(readSavedNvidiaPowerProfileMode(dir) == NvidiaPowerProfileMode::Auto,
                "nested nvidiaPowerProfileMode inside presentation must be ignored");
        {
            std::ofstream out(dir / L"qml-preferences.v1.json");
            out << R"({"decoy": "nvidiaPowerProfileMode", "presentation": {"display": 0, "vrr": true}, "nvidiaPowerProfileMode": "always"})";
        }
        require(readSavedVrrPreference(dir), "presentation.vrr=true is detected cleanly");
        require(readSavedNvidiaPowerProfileMode(dir) == NvidiaPowerProfileMode::Always,
                "top-level nvidiaPowerProfileMode=always must be parsed cleanly");
        {
            std::ofstream out(dir / L"qml-preferences.v1.json");
            out << R"({"nvidiaPowerProfileMode": "off", "arr": ["nvidiaPowerProfileMode", "always"]})";
        }
        require(readSavedNvidiaPowerProfileMode(dir) == NvidiaPowerProfileMode::Off,
                "top-level nvidiaPowerProfileMode=off must be parsed cleanly");
        {
            std::ofstream out(dir / L"qml-preferences.v1.json");
            out << R"({"nvidiaPowerProfileMode": "unknown-value"})";
        }
        require(readSavedNvidiaPowerProfileMode(dir) == NvidiaPowerProfileMode::Auto,
                "invalid nvidiaPowerProfileMode value must fall back to Auto");
        {
            std::ofstream out(dir / L"qml-preferences.v1.json");
            out << R"({"nvidiaPowerProfileMode": 123})";
        }
        require(readSavedNvidiaPowerProfileMode(dir) == NvidiaPowerProfileMode::Auto,
                "non-string nvidiaPowerProfileMode value must fall back to Auto");
        std::filesystem::remove_all(dir, ec);
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--check-vrr") {
            // Strictly read-only diagnostic mode; never writes to NVIDIA DRS.
            std::cout << "anyMonitorHasNvidiaVrr=" << (anyMonitorHasNvidiaVrr() ? 1 : 0) << '\n';
            return 0;
        }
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
