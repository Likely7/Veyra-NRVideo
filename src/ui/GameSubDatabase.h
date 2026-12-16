// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace veyra::ui {

inline bool isValidGameSubLocale(std::string_view locale) {
    const auto letter = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    for (int subtag = 0; subtag != 4; ++subtag) {
        const auto end = locale.find('-');
        const auto token = locale.substr(0, end);
        if (token.size() < 2 || token.size() > (subtag == 0 ? 3u : 8u)) return false;
        for (const char c : token)
            if (!letter(c) && !(subtag != 0 && c >= '0' && c <= '9')) return false;
        if (end == std::string_view::npos) return true;
        locale.remove_prefix(end + 1);
    }
    return false;
}

struct GameSubLanguageInfo {
    std::string id;
    std::string label;
};

std::vector<GameSubLanguageInfo> scanGameSubLanguages(const std::filesystem::path& userRoot,
                                                     const std::filesystem::path& bundledRoot);

inline std::filesystem::path findGameSubResources(const std::filesystem::path& root) {
    const auto candidate = root / L"resources.json";
    std::error_code error;
    return std::filesystem::is_regular_file(candidate, error) ? candidate : std::filesystem::path{};
}

// Prefer the interface's Chinese script, preserve the legacy filename as a
// fallback, and accept the other script when it is the only installed library.
inline std::filesystem::path findGameSubDatabase(const std::filesystem::path& root,
                                                bool traditionalChinese) {
    constexpr std::wstring_view simplified = L"Radio_library_CHS.sqlite";
    constexpr std::wstring_view traditional = L"Radio_library_CHT.sqlite";
    const std::array<std::wstring_view, 3> names = {
        traditionalChinese ? traditional : simplified,
        L"library.sqlite",
        traditionalChinese ? simplified : traditional,
    };
    for (const auto name : names) {
        const auto candidate = root / name;
        std::error_code error;
        if (std::filesystem::is_regular_file(candidate, error)) return candidate;
    }
    return {};
}

struct GameSubPaths {
    std::filesystem::path runtimeRoot;
    std::filesystem::path database;
    std::filesystem::path userRoot;
    std::filesystem::path resources;
};

// Resolve GameSub runtime and database paths across both portable/installed
// layouts and flat builds. In portable/installed layouts, user-managed files in
// <portableRoot>\GameSub override the package-bundled <appDir>\GameSub copy so
// users can drop updated databases without losing them across version swaps,
// while fresh installs and in-app updates work out of the box from app\GameSub.
inline GameSubPaths resolveGameSubPaths(const std::filesystem::path& playerDir,
                                        const std::filesystem::path& portableRoot,
                                        bool traditionalChinese) {
    const auto bundled = playerDir / L"GameSub";
    const auto hasRuntime = [](const std::filesystem::path& dir) {
        std::error_code ec1, ec2;
        return std::filesystem::is_regular_file(dir / L"runtime" / L"python.exe", ec1) && !ec1 &&
               std::filesystem::is_regular_file(dir / L"engine.json", ec2) && !ec2;
    };
    if (portableRoot.empty()) {
        const auto db = findGameSubDatabase(bundled, traditionalChinese);
        return {bundled, db, bundled, findGameSubResources(bundled)};
    }
    const auto persistent = portableRoot / L"GameSub";
    const auto runtimeRoot = hasRuntime(persistent) ? persistent
                           : hasRuntime(bundled)    ? bundled
                                                    : persistent;
    auto db = findGameSubDatabase(persistent, traditionalChinese);
    if (db.empty()) db = findGameSubDatabase(bundled, traditionalChinese);
    auto resources = findGameSubResources(persistent);
    if (resources.empty()) resources = findGameSubResources(bundled);
    std::error_code ecP, ecB;
    const auto userRoot = !resources.empty() ? resources.parent_path()
                        : !db.empty()                                ? db.parent_path()
                        : std::filesystem::is_directory(persistent, ecP) && !ecP ? persistent
                        : std::filesystem::is_directory(bundled, ecB) && !ecB    ? bundled
                                                                                 : persistent;
    return {runtimeRoot, db, userRoot, resources};
}

} // namespace veyra::ui
