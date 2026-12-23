#pragma once

#include "veyra/base/PortableLayout.h"
#include <windows.h>
#include <aclapi.h>

namespace veyra::portable {

inline bool plainPath(const std::filesystem::path& path, bool directory) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT)
        && bool(attrs & FILE_ATTRIBUTE_DIRECTORY) == directory;
}

inline HANDLE openRunLock(const std::filesystem::path& root) {
    return CreateFileW((root / L".veyra-running.lock").c_str(), GENERIC_READ | GENERIC_WRITE,
                       0, nullptr, OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
}

inline constexpr auto preparedState = L"prepared-version.txt";
inline constexpr auto stagedLauncherName = L"Veyra.exe.staged";
inline constexpr auto oldLauncherName = L"Veyra.exe.old";

inline std::filesystem::path extendedPath(const std::filesystem::path& path) {
    auto name = path.lexically_normal().make_preferred().native();
    if (!name.starts_with(LR"(\\?\)")) {
        if (name.starts_with(LR"(\\)")) name = LR"(\\?\UNC\)" + name.substr(2);
        else name = LR"(\\?\)" + name;
    }
    return std::filesystem::path(name);
}

inline bool removeDirectoryTree(const std::filesystem::path& dir) {
    if (!plainPath(dir, true)) return !std::filesystem::exists(dir);
    std::error_code ec;
    std::filesystem::remove_all(extendedPath(dir), ec);
    return !ec;
}

// Only the two kinds of scratch directory in the private update area
// belong to the worker. Published versions may contain user-installed files.
inline void pruneStaleUpdateDirs(const std::filesystem::path& root) {
    std::error_code ec;
    const auto updates = root / updateFolder;
    if (plainPath(updates, true)) {
        for (const auto& entry : std::filesystem::directory_iterator(updates, ec)) {
            if (ec) break;
            if (!plainPath(entry.path(), true)) continue;
            const auto name = entry.path().filename().wstring();
            if (name.starts_with(L"stage-") || name.starts_with(L"probe-"))
                removeDirectoryTree(entry.path());
        }
    }

}

inline void replaceLauncherIfStaged(const std::filesystem::path& root) {
    const auto staged = root / updateFolder / stagedLauncherName;
    if (!plainPath(staged, false)) return;
    const auto current = root / launcherName;
    const auto backup = root / oldLauncherName;
    if (plainPath(backup, false)) DeleteFileW(backup.c_str());
    const bool hadCurrent = plainPath(current, false);
    if (hadCurrent && !MoveFileExW(current.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return;
    if (!MoveFileExW(staged.c_str(), current.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (hadCurrent) MoveFileExW(backup.c_str(), current.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
}

inline std::string preparedVersion(const std::filesystem::path& root, std::string_view version,
                                   std::string_view digest) {
    const auto receipt = root / updateFolder / preparedState;
    const auto versions = root / versionsFolder;
    if (!plainPath(receipt, false) || !plainPath(versions, true)) return {};
    const auto data = readSmallFile(receipt);
    const auto newline = data.find('\n');
    if (newline == std::string::npos || data.substr(newline + 1) != std::string(digest) + "\n") return {};
    const auto identifier = data.substr(0, newline);
    if (identifier == version || versionFromDirectory(identifier) != version) return {};
    const auto directory = versions / identifier;
    if (!plainPath(directory, true) || !plainPath(directory / playerName, false)
        || !plainPath(directory / workerName, false)) return {};
    return identifier;
}

// A writer owns the installation lock, directly or through the running launcher.
inline bool writeSmallFile(const std::filesystem::path& path, std::string_view data) {
    auto temporary = path;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".new";
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool saved = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr)
        && written == data.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (saved && MoveFileExW(temporary.c_str(), path.c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temporary.c_str());
    return false;
}

inline bool setInstalledVersions(const std::filesystem::path& root, const InstalledVersions& state) {
    return writeSmallFile(root / versionState, state.current + "\n" + state.previous + "\n");
}

inline bool daclGrantsSystemRead(PACL dacl) {
    if (!dacl) return true; // NULL DACL grants full access.
    BYTE systemSid[SECURITY_MAX_SID_SIZE]{};
    DWORD sidSize = sizeof(systemSid);
    if (!CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid, &sidSize)) return true;

    ACL_SIZE_INFORMATION info{};
    if (!GetAclInformation(dacl, &info, sizeof(info), AclSizeInformation)) return true;

    constexpr DWORD kReadBits = FILE_READ_DATA | GENERIC_READ | GENERIC_ALL;
    for (DWORD i = 0; i < info.AceCount; ++i) {
        LPVOID rawAce = nullptr;
        if (!GetAce(dacl, i, &rawAce) || !rawAce) continue;
        const auto* header = static_cast<const ACE_HEADER*>(rawAce);
        if (header->AceFlags & INHERIT_ONLY_ACE) continue;
        if (header->AceType == ACCESS_DENIED_ACE_TYPE) {
            const auto* denied = static_cast<const ACCESS_DENIED_ACE*>(rawAce);
            if (EqualSid(const_cast<DWORD*>(&denied->SidStart), systemSid) && (denied->Mask & kReadBits))
                return false;
        } else if (header->AceType == ACCESS_ALLOWED_ACE_TYPE) {
            const auto* allowed = static_cast<const ACCESS_ALLOWED_ACE*>(rawAce);
            if (EqualSid(const_cast<DWORD*>(&allowed->SidStart), systemSid) && (allowed->Mask & kReadBits))
                return true;
        }
    }
    return false;
}

// True only when a parent DACL contains inheritable ACEs that will actually
// propagate SYSTEM read access to child directories and files. Resetting a
// child DACL against a parent without inheritable ACEs would leave an empty
// DACL (denying all access on custom non-inheriting folders).
inline bool daclGrantsInheritableSystemRead(PACL dacl) {
    if (!dacl) return false;
    BYTE systemSid[SECURITY_MAX_SID_SIZE]{};
    DWORD sidSize = sizeof(systemSid);
    if (!CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid, &sidSize)) return false;

    ACL_SIZE_INFORMATION info{};
    if (!GetAclInformation(dacl, &info, sizeof(info), AclSizeInformation)) return false;

    constexpr DWORD kReadBits = FILE_READ_DATA | GENERIC_READ | GENERIC_ALL;
    constexpr BYTE kInheritAll = CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE;
    for (DWORD i = 0; i < info.AceCount; ++i) {
        LPVOID rawAce = nullptr;
        if (!GetAce(dacl, i, &rawAce) || !rawAce) continue;
        const auto* header = static_cast<const ACE_HEADER*>(rawAce);
        if ((header->AceFlags & kInheritAll) != kInheritAll) continue;
        if (header->AceType == ACCESS_DENIED_ACE_TYPE) {
            const auto* denied = static_cast<const ACCESS_DENIED_ACE*>(rawAce);
            if (EqualSid(const_cast<DWORD*>(&denied->SidStart), systemSid) && (denied->Mask & kReadBits))
                return false;
        } else if (header->AceType == ACCESS_ALLOWED_ACE_TYPE) {
            const auto* allowed = static_cast<const ACCESS_ALLOWED_ACE*>(rawAce);
            if (EqualSid(const_cast<DWORD*>(&allowed->SidStart), systemSid) && (allowed->Mask & kReadBits))
                return true;
        }
    }
    return false;
}

// Clear an explicit/protected DACL on a staged or installed directory tree so
// Windows re-propagates the installation root's inheritable ACEs (e.g. SYSTEM,
// Administrators, Users) to the directory and its children. Uses an initialized
// empty ACL (never a NULL DACL), and only proceeds when the parent folder
// actually has inheritable ACEs granting SYSTEM read.
inline bool restoreInheritedDacl(const std::filesystem::path& dir) {
    const auto parent = dir.parent_path();
    if (parent.empty() || !plainPath(dir, true) || !plainPath(parent, true)) return false;
    PACL parentDacl = nullptr;
    PSECURITY_DESCRIPTOR parentSd = nullptr;
    if (GetNamedSecurityInfoW(parent.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                              nullptr, nullptr, &parentDacl, nullptr, &parentSd) != ERROR_SUCCESS)
        return false;
    struct SdGuard { PSECURITY_DESCRIPTOR sd; ~SdGuard() { if (sd) LocalFree(sd); } } parentGuard{parentSd};
    if (!daclGrantsInheritableSystemRead(parentDacl)) return false;

    ACL emptyDacl{};
    if (!InitializeAcl(&emptyDacl, sizeof(emptyDacl), ACL_REVISION)) return false;
    std::wstring target = dir.native();
    return SetNamedSecurityInfoW(target.data(), SE_FILE_OBJECT,
                                 DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                                 nullptr, nullptr, &emptyDacl, nullptr) == ERROR_SUCCESS;
}

// Self-heal an active directory whose DACL was locked by an earlier QTemporaryDir
// portable update (SE_DACL_PROTECTED without SYSTEM read access) when its parent
// directory has inheritable ACEs granting SYSTEM read access.
inline bool repairProtectedDaclIfNeeded(const std::filesystem::path& dir) {
    const auto parent = dir.parent_path();
    if (parent.empty() || !plainPath(dir, true) || !plainPath(parent, true)) return false;
    PACL dirDacl = nullptr;
    PSECURITY_DESCRIPTOR dirSd = nullptr;
    if (GetNamedSecurityInfoW(dir.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                              nullptr, nullptr, &dirDacl, nullptr, &dirSd) != ERROR_SUCCESS)
        return false;
    struct SdGuard { PSECURITY_DESCRIPTOR sd; ~SdGuard() { if (sd) LocalFree(sd); } } dirGuard{dirSd};

    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    if (!GetSecurityDescriptorControl(dirSd, &control, &revision)) return false;
    if (!(control & SE_DACL_PROTECTED) || daclGrantsSystemRead(dirDacl)) return false;

    return restoreInheritedDacl(dir);
}

} // namespace veyra::portable
