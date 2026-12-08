#pragma once

#include "veyra/base/PortableFiles.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace veyra::ui {

struct StartupCacheCleanupReport {
    bool stampChanged = false;
    bool clearedNgxCache = false;
    size_t clearedPyCaches = 0;
    std::string stamp;
};

inline std::string computeAppVersionStamp(const std::filesystem::path& appDir,
                                          std::string_view displayVersion) {
    std::string base(displayVersion.empty() ? "unknown" : displayVersion);
    const auto manifest = appDir / L"package-manifest.json";
    if (portable::plainPath(manifest, false)) {
        QFile f(QString::fromStdWString(manifest.wstring()));
        if (f.open(QIODevice::ReadOnly)) {
            QCryptographicHash hash(QCryptographicHash::Sha256);
            if (hash.addData(&f)) {
                return base + "|manifest:" + hash.result().toHex().left(16).toStdString();
            }
        }
    }
    const auto exe = appDir / portable::playerName;
    if (portable::plainPath(exe, false)) {
        const QFileInfo fi(QString::fromStdWString(exe.wstring()));
        return base + "|exe:" + std::to_string(fi.size()) + ":"
            + std::to_string(fi.lastModified().toMSecsSinceEpoch());
    }
    return base + "|unknown";
}

// On the first launch of a new Veyra version/build (or after an overwrite install),
// clears Veyra's own private caches that can go stale across DLL/script upgrades:
//   1) <userDataDir>\cache\ngx\       (NGX applicationDataPath; recreated on demand)
//   2) GameSub\app\gamesub\**\__pycache__\  (Python .pyc and Numba .nbc/.nbi JIT caches)
// Never touches system/driver global DXCache or NVIDIA ComputeCache, nor RDNA3 zluda2.db.
inline StartupCacheCleanupReport cleanPrivateCachesOnVersionChange(const std::filesystem::path& userDataDir,
                                                                   const std::filesystem::path& appDir,
                                                                   const std::filesystem::path& gameSubDir,
                                                                   std::string_view displayVersion) {
    StartupCacheCleanupReport report;
    report.stamp = computeAppVersionStamp(appDir, displayVersion);
    if (userDataDir.empty()) return report;

    const auto cacheRoot = userDataDir / L"cache";
    const auto stampFile = cacheRoot / L"last-app-stamp.txt";
    const std::string previous = portable::readSmallFile(stampFile, 256);
    if (previous == report.stamp + "\n") return report;

    report.stampChanged = true;

    // 1. Clear private NGX cache directory (safe; recreated automatically by NgxCoreHost).
    const auto ngxCache = cacheRoot / L"ngx";
    if (portable::plainPath(ngxCache, true)) {
        report.clearedNgxCache = portable::removeDirectoryTree(ngxCache);
    }

    // 2. Clear GameSub Python & Numba __pycache__ directories (both root GameSub and legacy app/GameSub).
    auto cleanPyTree = [&](const std::filesystem::path& gsRoot) {
        if (gsRoot.empty() || !portable::plainPath(gsRoot, true)) return;
        const auto gsApp = gsRoot / L"app" / L"gamesub";
        if (!portable::plainPath(gsApp, true)) return;
        std::vector<std::filesystem::path> pycaches;
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(
                 gsApp, std::filesystem::directory_options::skip_permission_denied, ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            const auto p = it->path();
            if (!portable::plainPath(p, true)) {
                if (it->is_symlink(ec)) it.disable_recursion_pending();
                continue;
            }
            std::wstring name = p.filename().wstring();
            if (!name.empty()) CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
            if (name == L"__pycache__") {
                pycaches.push_back(p);
                it.disable_recursion_pending();
            }
        }
        for (const auto& dir : pycaches) {
            if (portable::removeDirectoryTree(dir)) ++report.clearedPyCaches;
        }
    };

    cleanPyTree(gameSubDir);
    const auto bundledGs = appDir / L"GameSub";
    std::error_code eqEc;
    if (portable::plainPath(bundledGs, true)
        && (gameSubDir.empty() || !std::filesystem::equivalent(bundledGs, gameSubDir, eqEc))) {
        cleanPyTree(bundledGs);
    }

    std::error_code mkEc;
    std::filesystem::create_directories(cacheRoot, mkEc);
    if (!mkEc) portable::writeSmallFile(stampFile, report.stamp + "\n");
    return report;
}

} // namespace veyra::ui
