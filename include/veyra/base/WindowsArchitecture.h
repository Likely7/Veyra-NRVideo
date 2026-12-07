// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// ARM64EC uses x64-compatible DLLs. Select native DLLs from the target ABI,
// independently of the architecture of the build host or of the installed OS.
#if defined(_WIN32) && (defined(_M_ARM64) || defined(__aarch64__)) && !defined(_M_ARM64EC) && !defined(__arm64ec__)
#define VEYRA_NATIVE_WINDOWS_ARM64 1
#else
#define VEYRA_NATIVE_WINDOWS_ARM64 0
#endif
