#include "veyra/base/PortableCleanup.h"
#include "veyra/ui/GameSubUpdaterMigration.h"
#include "veyra/ui/QmlDiskCache.h"
#include "veyra/ui/StartupCacheCleanup.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
int checks = 0;
int failures = 0;

void check(bool ok, const char* label) {
    ++checks;
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", label);
    }
}

void writeFile(const fs::path& path, const std::string& content) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}
} // namespace

int main() {
    const fs::path base = fs::temp_directory_path() / L"veyra-portable-cleanup-tests";
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::create_directories(base);

    // 1. Overwrite-residue cleanup using app/package-manifest.json allowlist
    {
        const fs::path root = base / L"overwrite";
        const fs::path app = root / L"app";
        writeFile(root / L"portable-package.txt", "VEYRA_PORTABLE_V1\nNVIDIA\n");
        writeFile(root / L"current-version.txt", "2.2.5\n\n");
        writeFile(root / L"d3dcompiler_47.dll", "stale-root-d3d");
        writeFile(root / L"versions" / L"2.2.3" / L"veyra_qml_ui.exe", "old-223");
        writeFile(root / L"versions" / L"2.2.5" / L"veyra_qml_ui.exe", "shadow-225");
        writeFile(app / L"veyra_qml_ui.exe", "new-225-player-binary");
        writeFile(app / L"veyra_update_worker.exe", "worker");
        writeFile(app / L"shaders" / L"Keep.dxil", "ok-dxil");
        writeFile(app / L"shaders" / L"StaleOld.dxil", "stale-dxil");
        writeFile(app / L"d3dcompiler_47.dll", "stale-app-d3d");
        writeFile(app / L"runtime" / L"amd-vfg" / L"DirectML.dll", "cross-vendor-stale");
        writeFile(app / L"runtime_local" / L"user-data-2.0.0" / L"prefs.json", "user-data");
        writeFile(app / L"logs" / L"keep.log", "keep-log");
        writeFile(app / L"GameSub" / L"keep.txt", "keep-bundled-gs");

        writeFile(app / L"my-preset.ini", "user-preset");
        writeFile(app / L"user-notes.txt", "notes");
        writeFile(app / L"reshade-shaders/Shaders/probe.fx", "shader");
        writeFile(app / L"dxgi.dll", "plugin");
        writeFile(app / L"media/startup-music.mp3", std::string(1847011, 'x'));
        writeFile(root / L"versions/2.2.3/profile.cfg", "user-owned");
        fs::create_directories(app / L"empty-user-dir");
        const std::string playerBytes = "new-225-player-binary";
        std::string manifest = "{\n"
                               "  \"schema\": 1,\n"
                               "  \"version\": \"2.2.5\",\n"
                               "  \"gpuPackage\": \"NVIDIA\",\n"
                               "  \"files\": [\n"
                               "    {\"path\": \"veyra_qml_ui.exe\", \"size\": " + std::to_string(playerBytes.size()) + "},\n"
                               "    {\"path\": \"shaders/Keep.dxil\", \"size\": 7}\n"
                               "  ]\n"
                               "}\n";
        writeFile(app / L"package-manifest.json", manifest);

        const auto state = veyra::portable::installedVersions(root);
        // Plain 2.2.5 with app/package-manifest.json must beat stale versions/2.2.5!
        const auto active = veyra::portable::activeVersionDirectory(root, state);
        check(active == app, "activeVersionDirectory prefers app/ over stale versions/2.2.5");

        const auto report = veyra::portable::cleanOverwriteResidue(root, active, state, /*minManifestFiles=*/2);
        check(report.ran, "cleanOverwriteResidue ran on valid manifest");
        check(report.removedAppFiles == 0 && report.removedAppDirs == 0, "unknown files and directories retained");
        check(!report.removedRootD3dCompiler, "a reserved name alone is not ownership");
        check(fs::exists(app / L"d3dcompiler_47.dll"), "unrecognized local compiler preserved");
        check(fs::exists(app / L"shaders/StaleOld.dxil"), "untracked shader preserved");
        check(fs::exists(app / L"runtime/amd-vfg/DirectML.dll"), "user runtime preserved");
        check(fs::exists(root / L"versions/2.2.3/profile.cfg"), "old version may contain user files");
        writeFile(root / L".veyra-update/stage-123456/part.bin", "incomplete");
        writeFile(root / L".veyra-update/probe-123456/test.log", "probe");
        veyra::portable::pruneStaleUpdateDirs(root);
        check(!fs::exists(root / L".veyra-update/stage-123456") &&
              !fs::exists(root / L".veyra-update/probe-123456"), "update scratch folders removed");
        check(veyra::portable::readSmallFile(root / L"versions/2.2.3/profile.cfg") == "user-owned",
              "preparing another update preserves user files in old installations");
        const auto again = veyra::portable::cleanOverwriteResidue(root, active, state, 2);
        check(again.ran && !again.removedAppFiles, "repeat launch preserves user files");
        check(fs::is_directory(app / L"empty-user-dir"), "empty user directory preserved");
        check(veyra::portable::readSmallFile(app / L"my-preset.ini") == "user-preset", "user preset preserved");
        check(veyra::portable::readSmallFile(app / L"user-notes.txt") == "notes", "user notes preserved");
        check(veyra::portable::readSmallFile(app / L"reshade-shaders/Shaders/probe.fx") == "shader", "ReShade assets preserved");
        check(veyra::portable::readSmallFile(app / L"dxgi.dll") == "plugin", "local plugin preserved");
        check(fs::exists(app / L"media/startup-music.mp3"), "replacement audio with identical size preserved");
        check(fs::exists(app / L"veyra_qml_ui.exe"), "player exe preserved");
        check(fs::exists(app / L"veyra_update_worker.exe"), "update worker preserved");
        check(fs::exists(app / L"shaders" / L"Keep.dxil"), "manifest shader preserved");
        check(fs::exists(app / L"runtime_local" / L"user-data-2.0.0" / L"prefs.json"), "app/runtime_local preserved");
        check(fs::exists(app / L"logs" / L"keep.log"), "app/logs preserved");
        check(fs::exists(app / L"GameSub" / L"keep.txt"), "app/GameSub preserved");
    }

    // 2. Safety guard: refuses to delete anything when player EXE size mismatches manifest
    {
        const fs::path root = base / L"mismatch";
        const fs::path app = root / L"app";
        writeFile(root / L"portable-package.txt", "VEYRA_PORTABLE_V1\nNVIDIA\n");
        writeFile(root / L"current-version.txt", "2.2.5\n\n");
        writeFile(app / L"veyra_qml_ui.exe", "different-size");
        writeFile(app / L"extra.dll", "do-not-delete");
        writeFile(app / L"package-manifest.json",
                  "{\"version\":\"2.2.5\",\"gpuPackage\":\"NVIDIA\",\"files\":[{\"path\":\"veyra_qml_ui.exe\",\"size\":999}]}");
        const auto state = veyra::portable::installedVersions(root);
        const auto report = veyra::portable::cleanOverwriteResidue(root, app, state, 1);
        check(!report.ran, "refuses cleanup on EXE size mismatch");
        check(fs::exists(app / L"extra.dll"), "untracked file kept when guard fails");
    }

    // 3. Rescue 2.2.4 rollback/GameSub -> <root>/GameSub on update to Standard
    {
        const fs::path root = base / L"rollback-gs";
        writeFile(root / L"rollback" / L"GameSub" / L"Radio_library_CHS.sqlite", "db");
        check(veyra::portable::migrateRollbackGameSub(root), "migrates rollback/GameSub to root/GameSub");
        check(fs::exists(root / L"GameSub" / L"Radio_library_CHS.sqlite"), "migrated DB exists at root/GameSub");
        check(!fs::exists(root / L"rollback" / L"GameSub"), "rollback/GameSub moved cleanly");
        check(!veyra::portable::migrateRollbackGameSub(root), "second migration call is a no-op");
    }

    // 4. First-launch private dirty cache cleanup on version-stamp change
    {
        const fs::path userData = base / L"userdata";
        const fs::path appDir = base / L"app_cache";
        const fs::path gsDir = base / L"gamesub_cache";
        writeFile(appDir / L"package-manifest.json", "{\"v\":\"2.2.5-a\"}");
        writeFile(userData / L"cache" / L"ngx" / L"stale_ngx.bin", "ngx");
        writeFile(userData / L"cache" / L"rdna3" / L"ComputeCache" / L"zluda2.db", "keep-zluda");
        writeFile(gsDir / L"app" / L"gamesub" / L"__pycache__" / L"foo.pyc", "pyc");
        writeFile(gsDir / L"app" / L"gamesub" / L"vendor" / L"__pycache__" / L"bar.nbc", "nbc");
        writeFile(gsDir / L"app" / L"gamesub" / L"veyra_worker.py", "keep-py");

        const auto r1 = veyra::ui::cleanPrivateCachesOnVersionChange(userData, appDir, gsDir, "2.2.5");
        check(r1.stampChanged, "first run detects stamp change");
        check(r1.clearedNgxCache, "clears private cache/ngx");
        check(r1.clearedPyCaches == 2, "clears nested GameSub __pycache__ dirs");
        check(!fs::exists(userData / L"cache" / L"ngx"), "cache/ngx removed");
        check(fs::exists(userData / L"cache" / L"rdna3" / L"ComputeCache" / L"zluda2.db"), "rdna3 zluda2.db preserved");
        check(fs::exists(gsDir / L"app" / L"gamesub" / L"veyra_worker.py"), "GameSub .py source preserved");

        // Re-create ngx file; second run with SAME stamp must NOT clear it!
        writeFile(userData / L"cache" / L"ngx" / L"fresh_ngx.bin", "fresh");
        const auto r2 = veyra::ui::cleanPrivateCachesOnVersionChange(userData, appDir, gsDir, "2.2.5");
        check(!r2.stampChanged, "second run with same stamp is a no-op");
        check(fs::exists(userData / L"cache" / L"ngx" / L"fresh_ngx.bin"), "fresh cache/ngx preserved on same version");

        // Update manifest (simulating overwrite install); stamp MUST change and purge again!
        writeFile(appDir / L"package-manifest.json", "{\"v\":\"2.2.5-b\"}");
        const auto r3 = veyra::ui::cleanPrivateCachesOnVersionChange(userData, appDir, gsDir, "2.2.5");
        check(r3.stampChanged && r3.clearedNgxCache, "manifest change triggers private cache cleanup");
        check(!fs::exists(userData / L"cache" / L"ngx"), "stale cache/ngx cleared after manifest change");
    }

    // 5. QmlDiskCache hashes extra GameSub/ui dir
    {
        const fs::path qmlDir = base / L"qml" / L"Veyra";
        const fs::path gsUi = base / L"GameSub" / L"ui";
        const fs::path cacheRoot = base / L"qcache";
        writeFile(qmlDir / L"Main.qml", "Item {}");
        writeFile(gsUi / L"Hud.qml", "Item { property int v: 1 }");
        const auto c1 = veyra::ui::chooseQmlDiskCache(
            QString::fromStdWString(qmlDir.wstring()),
            QString::fromStdWString(cacheRoot.wstring()), {}, {},
            {QString::fromStdWString(gsUi.wstring())});
        writeFile(gsUi / L"Hud.qml", "Item { property int v: 2 }");
        const auto c2 = veyra::ui::chooseQmlDiskCache(
            QString::fromStdWString(qmlDir.wstring()),
            QString::fromStdWString(cacheRoot.wstring()), {}, {},
            {QString::fromStdWString(gsUi.wstring())});
        check(!c1.digest.isEmpty() && !c2.digest.isEmpty() && c1.digest != c2.digest,
              "QmlDiskCache digest changes when GameSub/ui QML changes");
    }

    // 6. Exact shipped 2.2.5 / 2.2.6 updaters are the only writable migration targets.
    {
        using enum veyra::ui::GameSubMigration;
        const auto root = base / L"migrate" / L"GameSub";
        const auto script = root / L"app/gamesub/update_manager.py";
        const auto migrate227 = [&] { return veyra::ui::upgradeGameSubUpdater(root, "2.2.7"); };
        check(migrate227() == Skipped && !fs::exists(root), "standard launch creates no GameSub");
        const auto repo = fs::path(QString::fromUtf8(__FILE__).toStdWString()).parent_path().parent_path().parent_path();
        auto current = QByteArray::fromStdString(veyra::portable::readSmallFile(
            repo / L"scripts/gamesub/python/gamesub/update_manager.py", 32768));
        current.replace("\r\n", "\n");
        check(current.contains("'2.2.5', '2.2.6', '2.2.7'"), "2.2.7 release updater fixture available");
        for (const auto& eol : {"\n", "\r\n"}) {
            auto expected227 = current;
            expected227.replace("\n", eol);
            auto stock226 = expected227;
            stock226.replace("'2.2.5', '2.2.6', '2.2.7'", "'2.2.5', '2.2.6'");
            auto stock225 = expected227;
            stock225.replace("'2.2.5', '2.2.6', '2.2.7'", "'2.2.5'");

            // Stock 2.2.5 -> 2.2.7 migration
            writeFile(script, stock225.toStdString());
            writeFile(root / L"engine.json", "{}");
            writeFile(root / L"runtime/python.exe", "dummy");
            check(veyra::ui::upgradeGameSubUpdater(root, "2.2.5") == Skipped, "older host unchanged");
            check(migrate227() == Updated && veyra::portable::readSmallFile(script, 32768) == expected227.toStdString(),
                  "stock 2.2.5 script upgrades to 2.2.7 bytes with original line endings");
            check(migrate227() == Skipped, "second 2.2.7 launch does not apply the fix again");

            // Stock 2.2.6 -> 2.2.7 migration
            writeFile(script, stock226.toStdString());
            check(veyra::ui::upgradeGameSubUpdater(root, "2.2.6") == Skipped, "2.2.6 host skips stock 2.2.6");
            check(migrate227() == Updated && veyra::portable::readSmallFile(script, 32768) == expected227.toStdString(),
                  "stock 2.2.6 script upgrades to 2.2.7 bytes with original line endings");

            // Custom script & independent plugin metadata preserved
            auto edited = stock226;
            edited.replace("bootstrap", "Bootstrap");
            writeFile(script, edited.toStdString());
            check(migrate227() == Skipped && veyra::portable::readSmallFile(script, 32768) == edited.toStdString(),
                  "same-sized custom updater preserved");
            writeFile(script, stock226.toStdString());
            writeFile(root / L"update-version.json", R"({"plugin":2,"host":"2.2.6"})");
            check(migrate227() == Skipped && veyra::portable::readSmallFile(script, 32768) == stock226.toStdString(),
                  "updater with independent version record preserved");
            fs::remove(root / L"update-version.json");
            fs::remove(root / L"runtime/python.exe");
            check(migrate227() == Skipped, "incomplete installation left alone");
        }
    }

    // 7. Protected DACL self-heal (#595) + guard against non-inheriting parent folders.
    {
        auto currentUserSid = []() -> std::vector<BYTE> {
            HANDLE token = nullptr;
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
            DWORD needed = 0;
            GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
            std::vector<BYTE> buf(needed);
            if (!needed || !GetTokenInformation(token, TokenUser, buf.data(), needed, &needed)) {
                CloseHandle(token);
                return {};
            }
            CloseHandle(token);
            auto* user = reinterpret_cast<TOKEN_USER*>(buf.data());
            const DWORD len = GetLengthSid(user->User.Sid);
            std::vector<BYTE> sid(len);
            if (!CopySid(len, sid.data(), user->User.Sid)) return {};
            return sid;
        };
        auto setProtectedDacl = [](const fs::path& dir, PSID userSid, bool includeSystemNonInheritable) -> bool {
            EXPLICIT_ACCESS_W ea[2]{};
            DWORD count = 0;
            ea[count].grfAccessPermissions = GENERIC_ALL;
            ea[count].grfAccessMode = SET_ACCESS;
            ea[count].grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
            ea[count].Trustee.TrusteeForm = TRUSTEE_IS_SID;
            ea[count].Trustee.TrusteeType = TRUSTEE_IS_USER;
            ea[count].Trustee.ptstrName = reinterpret_cast<LPWSTR>(userSid);
            ++count;
            BYTE sysSid[SECURITY_MAX_SID_SIZE]{};
            DWORD sysLen = sizeof(sysSid);
            if (includeSystemNonInheritable && CreateWellKnownSid(WinLocalSystemSid, nullptr, sysSid, &sysLen)) {
                ea[count].grfAccessPermissions = GENERIC_READ;
                ea[count].grfAccessMode = SET_ACCESS;
                ea[count].grfInheritance = NO_INHERITANCE;
                ea[count].Trustee.TrusteeForm = TRUSTEE_IS_SID;
                ea[count].Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
                ea[count].Trustee.ptstrName = reinterpret_cast<LPWSTR>(sysSid);
                ++count;
            }
            PACL dacl = nullptr;
            if (SetEntriesInAclW(count, ea, nullptr, &dacl) != ERROR_SUCCESS || !dacl) return false;
            std::wstring target = dir.native();
            const DWORD rc = SetNamedSecurityInfoW(target.data(), SE_FILE_OBJECT,
                DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                nullptr, nullptr, dacl, nullptr);
            LocalFree(dacl);
            return rc == ERROR_SUCCESS;
        };
        auto inspectDacl = [](const fs::path& dir, bool& protectedFlag, bool& systemRead) -> bool {
            PACL dacl = nullptr;
            PSECURITY_DESCRIPTOR sd = nullptr;
            if (GetNamedSecurityInfoW(dir.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                    nullptr, nullptr, &dacl, nullptr, &sd) != ERROR_SUCCESS) return false;
            SECURITY_DESCRIPTOR_CONTROL control = 0;
            DWORD rev = 0;
            const bool ok = GetSecurityDescriptorControl(sd, &control, &rev) != 0;
            protectedFlag = (control & SE_DACL_PROTECTED) != 0;
            systemRead = veyra::portable::daclGrantsSystemRead(dacl);
            LocalFree(sd);
            return ok;
        };

        auto userSid = currentUserSid();
        check(!userSid.empty(), "queried current user SID for ACL test");
        if (!userSid.empty()) {
            // Case A: normal inheriting parent -> locked child self-heals cleanly.
            const fs::path inheritParent = base / L"acl-inherit";
            const fs::path lockedChild = inheritParent / L"app";
            fs::create_directories(lockedChild);
            writeFile(lockedChild / L"probe.txt", "ok");
            check(setProtectedDacl(lockedChild, userSid.data(), false), "applied owner-only protected DACL");
            bool prot = false, sysRead = true;
            check(inspectDacl(lockedChild, prot, sysRead) && prot && !sysRead,
                  "owner-only protected DACL hides SYSTEM read before repair");
            check(veyra::portable::repairProtectedDaclIfNeeded(lockedChild),
                  "repairProtectedDaclIfNeeded succeeds under inheriting parent");
            check(inspectDacl(lockedChild, prot, sysRead) && !prot && sysRead,
                  "repaired directory restores inheritance and SYSTEM read");

            // Case B: custom non-inheriting parent (grants SYSTEM read on parent only, NO_INHERITANCE)
            // -> MUST refuse to wipe child's DACL to empty!
            const fs::path customParent = base / L"acl-no-inherit";
            const fs::path customChild = customParent / L"app";
            fs::create_directories(customChild);
            writeFile(customChild / L"keep.txt", "still-readable");
            check(setProtectedDacl(customParent, userSid.data(), true),
                  "configured custom non-inheriting parent with non-inheritable SYSTEM read");
            check(setProtectedDacl(customChild, userSid.data(), false),
                  "configured protected child under non-inheriting parent");
            check(!veyra::portable::repairProtectedDaclIfNeeded(customChild),
                  "repairProtectedDaclIfNeeded refuses when parent has no inheritable SYSTEM read ACE");
            check(veyra::portable::readSmallFile(customChild / L"keep.txt") == "still-readable",
                  "child remains readable and its DACL was not wiped on custom non-inheriting parent");
            // Case C: actual v2.2.6 QTemporaryDir stage\app state: stage has
            // SE_DACL_PROTECTED with owner-only inheritable ACEs; tar creates stage\app
            // with SE_DACL_PROTECTED == 0 and inherited owner-only ACEs (no SYSTEM read),
            // and MoveFileExW moves app out preserving that DACL verbatim.
            const fs::path v226Stage = base / L"acl-v226-stage";
            const fs::path v226StageApp = v226Stage / L"app";
            const fs::path v226Installed = inheritParent / L"app-v226";
            fs::create_directories(v226Stage);
            check(setProtectedDacl(v226Stage, userSid.data(), false),
                  "configured owner-only protected v2.2.6 stage directory");
            fs::create_directories(v226StageApp);
            writeFile(v226StageApp / L"probe.txt", "v226");
            check(MoveFileExW(v226StageApp.c_str(), v226Installed.c_str(), 0) != 0,
                  "moved stage\\app into install root via MoveFileExW");
            check(inspectDacl(v226Installed, prot, sysRead) && !prot && !sysRead,
                  "moved v2.2.6 app has SE_DACL_PROTECTED == 0 and lacks SYSTEM read");
            check(veyra::portable::repairProtectedDaclIfNeeded(v226Installed),
                  "repairProtectedDaclIfNeeded heals moved v2.2.6 app without SE_DACL_PROTECTED");
            check(inspectDacl(v226Installed, prot, sysRead) && !prot && sysRead,
                  "healed v2.2.6 app restores SYSTEM read inheritance");
            check(veyra::portable::readSmallFile(v226Installed / L"probe.txt") == "v226",
                  "healed v2.2.6 app preserves payload readability");
            veyra::portable::restoreInheritedDacl(v226Stage);

            // Restore parent DACL so remove_all cleans up cleanly.
            veyra::portable::restoreInheritedDacl(customParent);
            veyra::portable::restoreInheritedDacl(customChild);
        }
    }
    fs::remove_all(base, ec);
    std::printf("PortableCleanupTests: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
