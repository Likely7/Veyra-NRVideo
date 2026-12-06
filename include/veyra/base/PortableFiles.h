#pragma once

#include "veyra/base/PortableLayout.h"
#include <windows.h>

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

inline void pruneStaleUpdateDirs(const std::filesystem::path& root,
                                 std::string_view keepCurrent,
                                 std::string_view keepPrevious) {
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
    const auto versions = root / versionsFolder;
    if (plainPath(versions, true)) {
        ec.clear();
        for (const auto& entry : std::filesystem::directory_iterator(versions, ec)) {
            if (ec) break;
            if (!plainPath(entry.path(), true)) continue;
            const auto name = entry.path().filename().string();
            if ((!keepCurrent.empty() && name == keepCurrent) || (!keepPrevious.empty() && name == keepPrevious))
                continue;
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

} // namespace veyra::portable
