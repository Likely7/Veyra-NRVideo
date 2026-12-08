// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "veyra/base/PortableLayout.h"

namespace veyra::ui {

// Add-ons belong to the portable root, outside the launcher's replaceable versions.
inline std::filesystem::path gameSubRoot(const std::filesystem::path& playerDirectory) {
    const auto portableRoot = portable::rootFromVersionDirectory(playerDirectory);
    return (portableRoot.empty() ? playerDirectory : portableRoot) / L"GameSub";
}

inline std::filesystem::path findGameSubHud(const std::filesystem::path& root) {
    std::error_code error;
    if (std::filesystem::exists(root / L".updates" / L"transaction.json", error)) return {};
    const auto file = root / L"ui" / L"Hud.qml";
    return std::filesystem::is_regular_file(file, error) ? file : std::filesystem::path{};
}

} // namespace veyra::ui
