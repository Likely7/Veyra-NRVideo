// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "veyra/base/PortableLayout.h"

namespace veyra::ui {

// Add-ons belong to the portable root, outside the launcher's replaceable versions.
inline std::filesystem::path gameSubRoot(const std::filesystem::path& playerDirectory) {
    const auto portableRoot = portable::rootFromVersionDirectory(playerDirectory);
    return (portableRoot.empty() ? playerDirectory : portableRoot) / L"GameSub";
}

inline bool gameSubUpdatePathExists(const std::filesystem::path& path) {
    std::error_code error;
    const auto entry = std::filesystem::symlink_status(path, error);
    if (error == std::errc::no_such_file_or_directory) return false;
    return error || entry.type() != std::filesystem::file_type::not_found;
}

inline bool gameSubTransactionUnresolved(const std::filesystem::path& root) {
    return gameSubUpdatePathExists(root / L".updates" / L"transaction.json");
}

inline bool gameSubRecognitionUnresolved(const std::filesystem::path& root) {
    return gameSubUpdatePathExists(root / L".updates" / L"recognition-work");
}

inline std::filesystem::path findGameSubHud(const std::filesystem::path& root) {
    std::error_code error;
    if (gameSubTransactionUnresolved(root)) return {};
    const auto file = root / L"ui" / L"Hud.qml";
    return std::filesystem::is_regular_file(file, error) ? file : std::filesystem::path{};
}

} // namespace veyra::ui
