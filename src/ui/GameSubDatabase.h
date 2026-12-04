// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>
#include <filesystem>
#include <string_view>

namespace veyra::ui {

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

} // namespace veyra::ui
