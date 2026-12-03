// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "veyra/base/WindowsArchitecture.h"

#include <filesystem>
#if VEYRA_NATIVE_WINDOWS_ARM64
#include "veyra/base/Arm64Dll.h"
#endif

namespace veyra::rife {

// Keep ONNX Runtime and DirectML together. Both runtimes use the same fp16 models in root.
inline std::filesystem::path libraryDirectory(const std::filesystem::path& root) {
#if VEYRA_NATIVE_WINDOWS_ARM64
    for (const auto& dir : {root / L"arm64", root}) {
        if (isNativeArm64Dll(dir / L"onnxruntime.dll") && isNativeArm64Dll(dir / L"DirectML.dll"))
            return dir;
    }
#else
    std::error_code ec;
    if (std::filesystem::is_regular_file(root / L"onnxruntime.dll", ec) &&
        std::filesystem::is_regular_file(root / L"DirectML.dll", ec)) return root;
#endif
    return {};
}

} // namespace veyra::rife
