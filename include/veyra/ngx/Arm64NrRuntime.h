// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "veyra/base/Arm64Dll.h"

namespace veyra::runtime {

// NGX verifies the selected feature when the graph opens the provider.
inline std::filesystem::path arm64NrRuntimeDirectory(const std::filesystem::path& root) {
    if (!root.is_absolute()) return {};
    const auto directory = root / L"nr-arm64";
    return isNativeArm64Dll(directory / L"nvngx_dlssnr.dll") ? directory : std::filesystem::path{};
}

} // namespace veyra::runtime
