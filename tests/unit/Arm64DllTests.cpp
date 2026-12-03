// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/base/WindowsArchitecture.h"
#include "veyra/base/Arm64Dll.h"
#include "veyra/gfx/RifeRuntimeFiles.h"
#include "veyra/ngx/Arm64NrRuntime.h"
#include "../fixtures/PeDllHeader.h"

#include <iostream>

namespace fs = std::filesystem;

int wmain() {
    using veyra::test::writePeHeader;
    const auto root = fs::temp_directory_path() /
                      (L"veyra-runtime-test-" + std::to_wstring(GetCurrentProcessId()));
    if (!fs::create_directory(root)) return 2;
    const auto arm = root / L"arm64";
    fs::create_directory(arm);
    const auto ort = root / L"onnxruntime.dll";
    const auto dml = root / L"DirectML.dll";
    const auto armOrt = arm / ort.filename();
    const auto armDml = arm / dml.filename();
    int failures = 0;
    auto check = [&](bool passed, const char* message) {
        std::cout << (passed ? "PASS " : "FAIL ") << message << '\n';
        if (!passed) ++failures;
    };
    check(!veyra::isNativeArm64Dll(ort), "missing DLL");
    const auto nr = root / L"nr-arm64";
    fs::create_directory(nr);
    check(veyra::runtime::arm64NrRuntimeDirectory(root).empty(), "missing NR provider");
    writePeHeader(nr / L"nvngx_dlssnr.dll", IMAGE_FILE_MACHINE_AMD64);
    check(veyra::runtime::arm64NrRuntimeDirectory(root).empty(), "x64 NR provider in ARM64 directory");
    writePeHeader(nr / L"nvngx_dlssnr.dll", IMAGE_FILE_MACHINE_ARM64);
    check(veyra::runtime::arm64NrRuntimeDirectory(root) == nr, "native NR provider");
    check(veyra::runtime::arm64NrRuntimeDirectory(L".").empty(), "relative NR search root");
    writePeHeader(ort, IMAGE_FILE_MACHINE_AMD64);
    writePeHeader(dml, IMAGE_FILE_MACHINE_AMD64);
    check(!veyra::isNativeArm64Dll(ort), "x64 DLL");
    writePeHeader(armOrt, IMAGE_FILE_MACHINE_ARM64, IMAGE_FILE_EXECUTABLE_IMAGE);
    check(!veyra::isNativeArm64Dll(armOrt), "ARM64 executable without DLL flag");
    constexpr WORD arm64EcMachine = 0xa641; // Older Windows SDKs do not name ARM64EC.
    writePeHeader(armOrt, arm64EcMachine);
    check(!veyra::isNativeArm64Dll(armOrt), "ARM64EC DLL");
    std::ofstream(armOrt, std::ios::binary | std::ios::trunc).put('M');
    check(!veyra::isNativeArm64Dll(armOrt), "truncated header");
    writePeHeader(armOrt, IMAGE_FILE_MACHINE_ARM64);
    check(veyra::isNativeArm64Dll(armOrt), "native ARM64 DLL");
#if VEYRA_NATIVE_WINDOWS_ARM64
    check(veyra::rife::libraryDirectory(root).empty(), "does not combine an ARM64 ORT with x64 DirectML");
    writePeHeader(ort, IMAGE_FILE_MACHINE_ARM64);
    writePeHeader(dml, IMAGE_FILE_MACHINE_ARM64);
    check(veyra::rife::libraryDirectory(root) == root, "flat native RIFE directory");
    writePeHeader(armDml, IMAGE_FILE_MACHINE_ARM64);
    check(veyra::rife::libraryDirectory(root) == arm, "complete ARM64 subdirectory takes precedence");
#else
    writePeHeader(armDml, IMAGE_FILE_MACHINE_ARM64);
    check(veyra::rife::libraryDirectory(root) == root, "x64 keeps the original RIFE directory");
#endif
    for (const auto& file : {ort, dml, armOrt, armDml, nr / L"nvngx_dlssnr.dll"}) fs::remove(file);
    fs::remove(nr);
    fs::remove(arm);
    fs::remove(root);
    return failures ? 1 : 0;
}
