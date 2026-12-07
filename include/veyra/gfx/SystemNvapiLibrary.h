#pragma once
#include "veyra/base/WindowsArchitecture.h"

namespace veyra::gfx {
// The native ARM64 NVIDIA display driver and the x64/ARM64EC driver expose
// the same NVAPI interface through different System32 DLLs.
#if VEYRA_NATIVE_WINDOWS_ARM64
inline constexpr wchar_t systemNvapiLibrarySuffix[] = L"\\nvapia64.dll";
#else
inline constexpr wchar_t systemNvapiLibrarySuffix[] = L"\\nvapi64.dll";
#endif
}
