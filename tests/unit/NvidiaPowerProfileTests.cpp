// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/base/NvidiaPowerProfile.h"
#include "veyra/gfx/NvidiaVrrProfile.h"

#include <filesystem>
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

    // 2. Missing profile -> create isolated profile and set PREFER_MAX
    {
        const auto state = baseMissing();
        const auto plan = planNvidiaPowerProfile(state);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && plan.createProfile && plan.setPreferMax && plan.changes(),
                "missing executable association should create an isolated profile");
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
                && !plan.createProfile && plan.setPreferMax && plan.changes(),
                "existing isolated profile without local pstate should be updated in place");
    }
    {
        auto inheritedNormal = baseMissing();
        inheritedNormal.exists = true;
        inheritedNormal.appValue = 5u; // OPTIMAL_POWER inherited from global
        inheritedNormal.appLocal = false;
        const auto plan = planNvidiaPowerProfile(inheritedNormal);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.createProfile && plan.setPreferMax,
                "inherited global OPTIMAL_POWER should be overridden locally on isolated profile");
    }
    {
        auto inheritedMax = baseMissing();
        inheritedMax.exists = true;
        inheritedMax.appValue = kNvidiaPreferredPstatePreferMax;
        inheritedMax.appLocal = false;
        const auto plan = planNvidiaPowerProfile(inheritedMax);
        require(plan.status == NvidiaPowerProfileStatus::NeedsConfiguration
                && !plan.createProfile && plan.setPreferMax,
                "inherited global PREFER_MAX should still be pinned locally so later global resets do not regress Veyra");
    }

    // 4. Existing local PREFER_MAX -> AlreadyConfigured (zero writes)
    {
        auto configured = baseMissing();
        configured.exists = true;
        configured.appValue = kNvidiaPreferredPstatePreferMax;
        configured.appLocal = true;
        const auto plan = planNvidiaPowerProfile(configured);
        require(plan.status == NvidiaPowerProfileStatus::AlreadyConfigured && !plan.changes(),
                "existing local PREFER_MAX must be a no-op");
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
            && line.find("global=optimal-power(5)") != std::string::npos,
            "diagnostic formatting must include status, app, and global pstate");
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
