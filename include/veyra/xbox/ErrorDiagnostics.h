// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Actionable Chinese diagnostics for common Xbox Remote Play provisioning and
// WebRTC/ICE connection failures, shared by V1 (XboxSessionSource), V2
// (XboxWebSource), and XboxModel.
#include <cctype>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace veyra::xbox {
namespace detail {

inline std::wstring utf8ToWide(std::string_view text) {
    std::wstring out;
    out.reserve(text.size());
    size_t i = 0;
    while (i < text.size()) {
        const uint8_t c = static_cast<uint8_t>(text[i]);
        uint32_t cp = 0xFFFDu;
        size_t len = 1;
        if (c < 0x80u) {
            cp = c;
        } else if ((c & 0xE0u) == 0xC0u && i + 1 < text.size()) {
            cp = ((c & 0x1Fu) << 6) | (static_cast<uint8_t>(text[i + 1]) & 0x3Fu);
            len = 2;
        } else if ((c & 0xF0u) == 0xE0u && i + 2 < text.size()) {
            cp = ((c & 0x0Fu) << 12) |
                 ((static_cast<uint8_t>(text[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<uint8_t>(text[i + 2]) & 0x3Fu);
            len = 3;
        } else if ((c & 0xF8u) == 0xF0u && i + 3 < text.size()) {
            cp = ((c & 0x07u) << 18) |
                 ((static_cast<uint8_t>(text[i + 1]) & 0x3Fu) << 12) |
                 ((static_cast<uint8_t>(text[i + 2]) & 0x3Fu) << 6) |
                 (static_cast<uint8_t>(text[i + 3]) & 0x3Fu);
            len = 4;
        }
        i += len;
        if (cp <= 0xFFFFu) {
            out.push_back(static_cast<wchar_t>(cp));
        } else {
            cp -= 0x10000u;
            out.push_back(static_cast<wchar_t>(0xD800u | (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00u | (cp & 0x3FFu)));
        }
    }
    return out;
}

inline bool containsCaseInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty() || haystack.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (std::tolower(static_cast<unsigned char>(haystack[i + j])) !=
                std::tolower(static_cast<unsigned char>(needle[j]))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

} // namespace detail

inline std::wstring describeSessionFailure(std::string_view code, std::string_view message) {
    if (detail::containsCaseInsensitive(message, "WaitingForServerToRegister") ||
        detail::containsCaseInsensitive(code, "WaitingForServerToRegister") ||
        detail::containsCaseInsensitive(message, "NotRegistered") ||
        detail::containsCaseInsensitive(message, "not registered") ||
        code == "WNSError") {
        return L"Console is not registered with Xbox services. On your Xbox, open Settings → Devices & connections → Remote features, enable Remote features, set Power mode to Sleep, and retry.";
    }
    if (code == "ConsoleNotFound" || detail::containsCaseInsensitive(message, "not found")) {
        return L"This console cannot be found; it may have been removed from the account. Refresh the console list.";
    }
    if (code == "InUse" ||
        detail::containsCaseInsensitive(message, "InUse") ||
        detail::containsCaseInsensitive(message, "AlreadyInUse") ||
        detail::containsCaseInsensitive(message, "busy")) {
        return L"This Xbox console is in use by another device or session. Close any other active Xbox Remote Play connection and retry.";
    }
    return std::format(L"The host refused the stream ({} {}).", detail::utf8ToWide(code), detail::utf8ToWide(message));
}

inline std::wstring describeServiceBodyFailure(std::string_view responseBody) {
    if (detail::containsCaseInsensitive(responseBody, "WaitingForServerToRegister") ||
        detail::containsCaseInsensitive(responseBody, "NotRegistered")) {
        return describeSessionFailure("WNSError", "WaitingForServerToRegister");
    }
    if (detail::containsCaseInsensitive(responseBody, "InUse") ||
        detail::containsCaseInsensitive(responseBody, "AlreadyInUse")) {
        return describeSessionFailure("InUse", "InUse");
    }
    if (detail::containsCaseInsensitive(responseBody, "ConsoleNotFound")) {
        return describeSessionFailure("ConsoleNotFound", "ConsoleNotFound");
    }
    return {};
}

inline bool isIceOrTimeoutError(std::string_view detail) {
    return detail::containsCaseInsensitive(detail, "timed out") ||
           detail::containsCaseInsensitive(detail, "timeout") ||
           detail::containsCaseInsensitive(detail, "ICE") ||
           detail::containsCaseInsensitive(detail, "network or firewall") ||
           detail::containsCaseInsensitive(detail, "no usable network candidates") ||
           detail::containsCaseInsensitive(detail, "did not answer") ||
           detail::containsCaseInsensitive(detail, "connection lost");
}

inline std::wstring describeIceOrConnectionFailure(std::string_view detail, int transportEngine) {
    const std::wstring reason = detail.empty() ? std::wstring() : L" (" + detail::utf8ToWide(detail) + L")";
    if (transportEngine == 1) {
        return L"Xbox WebRTC / ICE connection timed out or failed" + reason +
               L". Check Windows proxy, Clash TUN mode, or game booster routing (temporarily disable the TUN virtual adapter, or switch to the V2 Enhanced transport engine in Xbox settings).";
    }
    return L"Xbox WebRTC / ICE connection timed out or failed" + reason +
           L". Check Windows proxy, Clash TUN mode, or game booster routing (temporarily disable the TUN virtual adapter or allow direct connections for Xbox/LAN).";
}

inline std::wstring describeHandshakeTimeout(int transportEngine) {
    if (transportEngine == 1) {
        return L"Connected to console, but the data channel handshake timed out. Check Windows proxy, Clash TUN mode, or booster routing (disable TUN or switch to V2 Enhanced transport) and retry.";
    }
    return L"Connected to console, but the data channel handshake timed out. Check Windows proxy, Clash TUN mode, or booster routing (disable the TUN virtual adapter) and retry.";
}

} // namespace veyra::xbox
