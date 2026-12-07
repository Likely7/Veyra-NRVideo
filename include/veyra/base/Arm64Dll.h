// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <filesystem>
#include <fstream>
#include <windows.h>

namespace veyra {

// Inspect the PE file header without loading any code or dependencies.
inline bool isNativeArm64Dll(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return false;
    std::ifstream input(path, std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    if (!input.read(reinterpret_cast<char*>(&dos), sizeof(dos)) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < static_cast<LONG>(sizeof(dos)))
        return false;

    input.seekg(dos.e_lfanew);
    DWORD signature{};
    IMAGE_FILE_HEADER header{};
    return input.read(reinterpret_cast<char*>(&signature), sizeof(signature)) &&
           signature == IMAGE_NT_SIGNATURE &&
           input.read(reinterpret_cast<char*>(&header), sizeof(header)) &&
           header.Machine == IMAGE_FILE_MACHINE_ARM64 &&
           (header.Characteristics & IMAGE_FILE_DLL) != 0;
}

} // namespace veyra
