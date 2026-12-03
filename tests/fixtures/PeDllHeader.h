// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <filesystem>
#include <fstream>
#include <windows.h>

namespace veyra::test {
// Only the DOS, signature and COFF fields consumed by the path selector.
inline void writePeHeader(const std::filesystem::path& path, WORD machine, WORD flags = IMAGE_FILE_DLL) {
    std::ofstream out(path, std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    dos.e_magic = IMAGE_DOS_SIGNATURE;
    dos.e_lfanew = sizeof(dos);
    const DWORD signature = IMAGE_NT_SIGNATURE;
    IMAGE_FILE_HEADER header{};
    header.Machine = machine;
    header.Characteristics = flags;
    out.write(reinterpret_cast<const char*>(&dos), sizeof(dos));
    out.write(reinterpret_cast<const char*>(&signature), sizeof(signature));
    out.write(reinterpret_cast<const char*>(&header), sizeof(header));
}
}
