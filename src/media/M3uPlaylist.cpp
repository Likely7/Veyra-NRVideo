#include "veyra/media/M3uPlaylist.h"
#include "veyra/media/NetworkScheme.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <unordered_set>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace veyra::media {
namespace {

std::wstring trimWide(std::wstring_view s) {
    size_t b = 0;
    while (b < s.size() && std::iswspace(s[b])) ++b;
    size_t e = s.size();
    while (e > b && std::iswspace(s[e - 1])) --e;
    return std::wstring(s.substr(b, e - b));
}

std::wstring toLowerAscii(std::wstring_view s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t c : s) {
        out.push_back((c >= L'A' && c <= L'Z') ? wchar_t(c - L'A' + L'a') : c);
    }
    return out;
}

bool startsWithNoCase(std::wstring_view s, std::wstring_view prefix) {
    if (s.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        wchar_t a = s[i];
        wchar_t b = prefix[i];
        if (a >= L'A' && a <= L'Z') a = wchar_t(a - L'A' + L'a');
        if (b >= L'A' && b <= L'Z') b = wchar_t(b - L'A' + L'a');
        if (a != b) return false;
    }
    return true;
}

bool containsNoCase(std::wstring_view haystack, std::wstring_view needle) {
    if (needle.empty() || haystack.size() < needle.size()) return false;
    const auto lowH = toLowerAscii(haystack);
    const auto lowN = toLowerAscii(needle);
    return lowH.find(lowN) != std::wstring::npos;
}

// Decodes UTF-8 strictly first; if invalid UTF-8 (common in legacy Chinese IPTV lists saved as GBK/GB18030),
// falls back to GB18030 (CP 54936) and finally system ACP.
bool decodeBytesToWide(std::string_view rawBytes, std::wstring& out) {
    out.clear();
    if (rawBytes.empty()) return true;
    // Reject obvious binary payloads containing NUL bytes.
    if (rawBytes.find('\0') != std::string_view::npos) return false;

    // Strip UTF-8 BOM.
    if (rawBytes.size() >= 3 &&
        static_cast<unsigned char>(rawBytes[0]) == 0xEF &&
        static_cast<unsigned char>(rawBytes[1]) == 0xBB &&
        static_cast<unsigned char>(rawBytes[2]) == 0xBF) {
        rawBytes.remove_prefix(3);
    }
    if (rawBytes.empty()) return true;

#ifdef _WIN32
    auto tryCodePage = [&](UINT cp, DWORD flags) -> bool {
        const int needed = MultiByteToWideChar(cp, flags, rawBytes.data(), static_cast<int>(rawBytes.size()), nullptr, 0);
        if (needed <= 0) return false;
        out.resize(static_cast<size_t>(needed));
        return MultiByteToWideChar(cp, flags, rawBytes.data(), static_cast<int>(rawBytes.size()), out.data(), needed) == needed;
    };
    if (tryCodePage(CP_UTF8, MB_ERR_INVALID_CHARS)) return true;
    if (tryCodePage(54936, MB_ERR_INVALID_CHARS)) return true; // GB18030 (superset of GBK/CP936)
    if (tryCodePage(CP_ACP, 0)) return true;
    return false;
#else
    out.reserve(rawBytes.size());
    for (unsigned char c : rawBytes) out.push_back(static_cast<wchar_t>(c));
    return true;
#endif
}

bool looksLikeHtml(std::wstring_view text) {
    size_t i = 0;
    while (i < text.size() && std::iswspace(text[i])) ++i;
    const auto head = text.substr(i, std::min<size_t>(256, text.size() - i));
    return startsWithNoCase(head, L"<!doctype") ||
           startsWithNoCase(head, L"<html") ||
           startsWithNoCase(head, L"<head") ||
           startsWithNoCase(head, L"<?xml");
}

// Strips CR/LF/control chars so untrusted playlist headers cannot perform HTTP header injection.
std::wstring sanitizeHeaderValue(std::wstring_view v) {
    std::wstring out;
    out.reserve(v.size());
    for (wchar_t c : v) {
        if (c == L'\r' || c == L'\n' || c == L'\0') continue;
        out.push_back(c);
    }
    return trimWide(out);
}

bool validHeaderName(std::wstring_view name) {
    if (name.empty() || name.size() > 64) return false;
    for (wchar_t c : name) {
        const bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                        (c >= L'0' && c <= L'9') || c == L'-' || c == L'_';
        if (!ok) return false;
    }
    return true;
}

int hexVal(wchar_t c) {
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'a' && c <= L'f') return 10 + (c - L'a');
    if (c >= L'A' && c <= L'F') return 10 + (c - L'A');
    return -1;
}

std::wstring percentDecodeAsciiOrUtf8(std::wstring_view s) {
    std::string bytes;
    bytes.reserve(s.size());
    bool hasPercent = false;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'%' && i + 2 < s.size()) {
            const int hi = hexVal(s[i + 1]);
            const int lo = hexVal(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                bytes.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                hasPercent = true;
                continue;
            }
        }
        if (s[i] < 0x80) {
            bytes.push_back(static_cast<char>(s[i]));
        } else {
            // Non-ASCII literal wide char already decoded; keep original if no percent encoding needed.
            if (!hasPercent) return std::wstring(s);
            // Encode single BMP/UTF-16 char via UTF-8 fallback.
            wchar_t wc = s[i];
#ifdef _WIN32
            char utf8[8]{};
            const int n = WideCharToMultiByte(CP_UTF8, 0, &wc, 1, utf8, sizeof(utf8), nullptr, nullptr);
            if (n > 0) bytes.append(utf8, static_cast<size_t>(n));
#endif
        }
    }
    if (!hasPercent) return std::wstring(s);
    std::wstring decoded;
    if (decodeBytesToWide(bytes, decoded)) return decoded;
    return std::wstring(s);
}

void appendHeader(std::wstring& userAgent, std::wstring& headers,
                  std::wstring_view rawName, std::wstring_view rawValue) {
    const std::wstring name = trimWide(rawName);
    const std::wstring value = sanitizeHeaderValue(rawValue);
    if (!validHeaderName(name) || value.empty()) return;
    const std::wstring lower = toLowerAscii(name);
    if (lower == L"user-agent" || lower == L"http-user-agent") {
        userAgent = value;
        return;
    }
    std::wstring canonicalName = name;
    if (lower == L"referer" || lower == L"referrer" || lower == L"http-referrer" || lower == L"http-referer") {
        canonicalName = L"Referer";
    } else if (lower == L"origin" || lower == L"http-origin") {
        canonicalName = L"Origin";
    } else if (lower == L"cookie" || lower == L"http-cookie") {
        canonicalName = L"Cookie";
    } else if (lower == L"authorization") {
        canonicalName = L"Authorization";
    }
    // Avoid duplicating the same header key on the same entry.
    const std::wstring keyPrefix = toLowerAscii(canonicalName) + L":";
    const std::wstring lowHeaders = toLowerAscii(headers);
    if (lowHeaders.find(keyPrefix) != std::wstring::npos) return;
    headers += canonicalName;
    headers += L": ";
    headers += value;
    headers += L"\r\n";
}

// Parses Kodi/IPTV header query list: "User-Agent=Foo%20Bar&Referer=https://..."
void parseHeaderQueryList(std::wstring_view query, std::wstring& userAgent, std::wstring& headers) {
    size_t pos = 0;
    while (pos < query.size()) {
        size_t amp = query.find(L'&', pos);
        if (amp == std::wstring_view::npos) amp = query.size();
        const auto pair = query.substr(pos, amp - pos);
        const size_t eq = pair.find(L'=');
        if (eq != std::wstring_view::npos && eq > 0) {
            const auto k = trimWide(pair.substr(0, eq));
            const auto v = percentDecodeAsciiOrUtf8(trimWide(pair.substr(eq + 1)));
            appendHeader(userAgent, headers, k, v);
        }
        pos = amp + 1;
    }
}

struct ExtInfMeta {
    double duration = -1.0;
    bool hasDuration = false;
    bool hasIptvAttrs = false;
    std::wstring title;
    std::wstring tvgId;
    std::wstring tvgName;
    std::wstring tvgLogo;
    std::wstring group;
    std::wstring userAgent;
    std::wstring requestHeaders;
};

// Parses key="value" / key='value' / key=value attributes in an #EXTM3U or #EXTINF header.
void parseAttributes(std::wstring_view attrSpan, ExtInfMeta& meta, std::wstring* epgUrlOut = nullptr) {
    size_t i = 0;
    const size_t n = attrSpan.size();
    while (i < n) {
        while (i < n && (std::iswspace(attrSpan[i]) || attrSpan[i] == L',')) ++i;
        if (i >= n) break;
        const size_t keyStart = i;
        while (i < n && attrSpan[i] != L'=' && !std::iswspace(attrSpan[i])) ++i;
        const auto key = toLowerAscii(attrSpan.substr(keyStart, i - keyStart));
        while (i < n && std::iswspace(attrSpan[i])) ++i;
        if (i >= n || attrSpan[i] != L'=') continue;
        ++i; // skip '='
        while (i < n && std::iswspace(attrSpan[i])) ++i;
        if (i >= n) break;
        std::wstring value;
        if (attrSpan[i] == L'"' || attrSpan[i] == L'\'') {
            const wchar_t quote = attrSpan[i++];
            const size_t valStart = i;
            while (i < n && attrSpan[i] != quote) ++i;
            value = std::wstring(attrSpan.substr(valStart, i - valStart));
            if (i < n && attrSpan[i] == quote) ++i;
        } else {
            const size_t valStart = i;
            while (i < n && !std::iswspace(attrSpan[i]) && attrSpan[i] != L',') ++i;
            value = std::wstring(attrSpan.substr(valStart, i - valStart));
        }
        value = trimWide(value);
        if (key == L"tvg-id") {
            meta.tvgId = value;
            meta.hasIptvAttrs = true;
        } else if (key == L"tvg-name") {
            meta.tvgName = value;
            meta.hasIptvAttrs = true;
        } else if (key == L"tvg-logo") {
            meta.tvgLogo = value;
            meta.hasIptvAttrs = true;
        } else if (key == L"group-title") {
            meta.group = value;
            meta.hasIptvAttrs = true;
        } else if (key == L"tvg-chno" || key == L"chno" || key == L"channel-id" || key == L"catchup") {
            meta.hasIptvAttrs = true;
        } else if (key == L"http-user-agent" || key == L"user-agent") {
            appendHeader(meta.userAgent, meta.requestHeaders, L"User-Agent", value);
            meta.hasIptvAttrs = true;
        } else if (key == L"http-referrer" || key == L"http-referer" || key == L"referer") {
            appendHeader(meta.userAgent, meta.requestHeaders, L"Referer", value);
            meta.hasIptvAttrs = true;
        } else if (epgUrlOut && (key == L"url-tvg" || key == L"x-tvg-url") && epgUrlOut->empty()) {
            *epgUrlOut = value;
        }
    }
}

ExtInfMeta parseExtInfLine(std::wstring_view rest) {
    ExtInfMeta meta;
    // Find the first comma that is NOT inside single/double quotes.
    wchar_t quote = 0;
    size_t comma = std::wstring_view::npos;
    for (size_t i = 0; i < rest.size(); ++i) {
        const wchar_t c = rest[i];
        if (quote != 0) {
            if (c == quote) quote = 0;
        } else if (c == L'"' || c == L'\'') {
            quote = c;
        } else if (c == L',') {
            comma = i;
            break;
        }
    }
    const std::wstring_view head = (comma == std::wstring_view::npos) ? rest : rest.substr(0, comma);
    if (comma != std::wstring_view::npos) {
        meta.title = trimWide(rest.substr(comma + 1));
    }

    // Leading numeric duration before the first whitespace.
    size_t i = 0;
    while (i < head.size() && std::iswspace(head[i])) ++i;
    const size_t durStart = i;
    while (i < head.size() && !std::iswspace(head[i])) ++i;
    const auto durTok = head.substr(durStart, i - durStart);
    if (!durTok.empty()) {
        try {
            size_t parsed = 0;
            const double d = std::stod(std::wstring(durTok), &parsed);
            if (parsed > 0) {
                meta.duration = d;
                meta.hasDuration = true;
            }
        } catch (...) {
        }
    }
    if (i < head.size()) {
        parseAttributes(head.substr(i), meta);
    }
    return meta;
}

bool isHttpOrHttps(std::wstring_view url) {
    return startsWithNoCase(url, L"http://") || startsWithNoCase(url, L"https://");
}

bool hasAnyUriScheme(std::wstring_view s) {
    // RFC 3986 scheme: ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) ":"
    if (s.size() < 3) return false;
    // Exclude Windows drive letter like "C:\" or "C:/".
    if (((s[0] >= L'A' && s[0] <= L'Z') || (s[0] >= L'a' && s[0] <= L'z')) && s[1] == L':' &&
        (s[2] == L'\\' || s[2] == L'/')) {
        return false;
    }
    if (!((s[0] >= L'A' && s[0] <= L'Z') || (s[0] >= L'a' && s[0] <= L'z'))) return false;
    for (size_t i = 1; i < s.size(); ++i) {
        const wchar_t c = s[i];
        if (c == L':') return i >= 2;
        const bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                        (c >= L'0' && c <= L'9') || c == L'+' || c == L'-' || c == L'.';
        if (!ok) return false;
    }
    return false;
}

std::wstring resolveRelativeHttpUrl(std::wstring_view baseUrl, std::wstring_view relative) {
    if (!isHttpOrHttps(baseUrl) || relative.empty()) return {};
    const size_t schemeEnd = baseUrl.find(L"://");
    if (schemeEnd == std::wstring_view::npos) return {};
    const std::wstring_view scheme = baseUrl.substr(0, schemeEnd);
    const size_t authStart = schemeEnd + 3;
    const size_t pathStart = baseUrl.find_first_of(L"/?#", authStart);
    const std::wstring_view origin = (pathStart == std::wstring_view::npos)
        ? baseUrl
        : baseUrl.substr(0, pathStart);

    // Protocol-relative "//host/path"
    if (relative.size() >= 2 && relative[0] == L'/' && relative[1] == L'/') {
        return std::wstring(scheme) + L":" + std::wstring(relative);
    }
    // Origin-relative "/path"
    if (relative[0] == L'/') {
        return std::wstring(origin) + std::wstring(relative);
    }
    // Directory-relative "live/ch1.m3u8"
    std::wstring basePath;
    if (pathStart != std::wstring_view::npos && baseUrl[pathStart] == L'/') {
        const size_t qPos = baseUrl.find_first_of(L"?#", pathStart);
        const auto p = (qPos == std::wstring_view::npos)
            ? baseUrl.substr(pathStart)
            : baseUrl.substr(pathStart, qPos - pathStart);
        const size_t slash = p.rfind(L'/');
        basePath = (slash == std::wstring_view::npos) ? L"/" : std::wstring(p.substr(0, slash + 1));
    } else {
        basePath = L"/";
    }
    return std::wstring(origin) + basePath + std::wstring(relative);
}

std::wstring fallbackTitleForUrl(std::wstring_view url, bool isNetwork) {
    if (!isNetwork) {
        std::error_code ec;
        const auto fn = std::filesystem::path(url).filename().wstring();
        if (!fn.empty()) return fn;
        return std::wstring(url);
    }
    // Strip query/fragment and take last meaningful path segment, else host.
    const size_t qPos = url.find_first_of(L"?#");
    const auto clean = (qPos == std::wstring_view::npos) ? url : url.substr(0, qPos);
    const size_t schemeEnd = clean.find(L"://");
    if (schemeEnd == std::wstring_view::npos) return std::wstring(clean);
    const size_t authStart = schemeEnd + 3;
    const size_t pathStart = clean.find(L'/', authStart);
    if (pathStart != std::wstring_view::npos && pathStart + 1 < clean.size()) {
        const size_t lastSlash = clean.rfind(L'/');
        if (lastSlash != std::wstring_view::npos && lastSlash + 1 < clean.size()) {
            const auto seg = clean.substr(lastSlash + 1);
            if (!seg.empty() && seg != L"index.m3u8" && seg != L"playlist.m3u8" && seg != L"stream.m3u8") {
                return percentDecodeAsciiOrUtf8(seg);
            }
        }
    }
    // Strip userinfo from host fallback so credentials never show as channel name.
    auto authority = (pathStart == std::wstring_view::npos)
        ? clean.substr(authStart)
        : clean.substr(authStart, pathStart - authStart);
    const size_t at = authority.rfind(L'@');
    if (at != std::wstring_view::npos) authority = authority.substr(at + 1);
    return std::wstring(authority);
}

bool validDatagramAddress(std::wstring_view url) {
    // rtp://host:port or udp://@host:port require an explicit positive port.
    const size_t schemeEnd = url.find(L"://");
    if (schemeEnd == std::wstring_view::npos) return false;
    const size_t authStart = schemeEnd + 3;
    const size_t pathStart = url.find_first_of(L"/?#", authStart);
    const auto auth = (pathStart == std::wstring_view::npos)
        ? url.substr(authStart)
        : url.substr(authStart, pathStart - authStart);
    const size_t colon = auth.rfind(L':');
    if (colon == std::wstring_view::npos || colon + 1 >= auth.size()) return false;
    int port = 0;
    for (size_t i = colon + 1; i < auth.size(); ++i) {
        if (auth[i] < L'0' || auth[i] > L'9') return false;
        port = port * 10 + (auth[i] - L'0');
        if (port > 65535) return false;
    }
    return port > 0;
}

bool isHlsSegmentOrMasterTag(std::wstring_view line) {
    return startsWithNoCase(line, L"#EXT-X-TARGETDURATION:") ||
           startsWithNoCase(line, L"#EXT-X-MEDIA-SEQUENCE:") ||
           startsWithNoCase(line, L"#EXT-X-STREAM-INF:") ||
           startsWithNoCase(line, L"#EXT-X-I-FRAME-STREAM-INF:") ||
           startsWithNoCase(line, L"#EXT-X-MEDIA:") ||
           startsWithNoCase(line, L"#EXT-X-PLAYLIST-TYPE:") ||
           startsWithNoCase(line, L"#EXT-X-MAP:") ||
           startsWithNoCase(line, L"#EXT-X-PART:") ||
           startsWithNoCase(line, L"#EXT-X-PART-INF:") ||
           startsWithNoCase(line, L"#EXT-X-ENDLIST") ||
           startsWithNoCase(line, L"#EXT-X-DISCONTINUITY");
}

} // namespace

bool hasM3uExtension(std::wstring_view pathOrUrl) {
    const std::wstring trimmed = trimWide(pathOrUrl);
    if (trimmed.empty()) return false;
    const size_t qPos = trimmed.find_first_of(L"?#");
    const auto clean = std::wstring_view(trimmed).substr(0, qPos);
    const auto low = toLowerAscii(clean);
    return low.ends_with(L".m3u") || low.ends_with(L".m3u8");
}

bool looksLikeM3uUrl(std::wstring_view url) {
    const std::wstring trimmed = trimWide(url);
    if (!isHttpOrHttps(trimmed)) return false;
    if (hasM3uExtension(trimmed)) return true;
    const size_t qPos = trimmed.find(L'?');
    if (qPos == std::wstring::npos) return false;
    const auto query = std::wstring_view(trimmed).substr(qPos + 1);
    return containsNoCase(query, L"type=m3u") ||
           containsNoCase(query, L"output=m3u") ||
           containsNoCase(query, L"format=m3u");
}

M3uParseResult parseM3u(std::string_view rawBytes,
                        std::wstring_view baseLocation,
                        bool baseIsRemote) {
    M3uParseResult result;
    if (rawBytes.empty() || rawBytes.size() > kMaxM3uBytes) return result;

    std::wstring text;
    if (!decodeBytesToWide(rawBytes, text)) return result;
    if (looksLikeHtml(text)) return result;

    bool sawHlsTag = false;
    bool sawIptvAttr = false;
    bool sawExtM3u = false;
    int positiveDurationExtInf = 0;
    int nonPositiveOrNamedExtInf = 0;
    int totalExtInf = 0;

    ExtInfMeta pendingMeta;
    bool hasPendingMeta = false;
    std::wstring pendingGroup;
    std::wstring pendingUserAgent;
    std::wstring pendingHeaders;
    std::wstring globalUserAgent;
    std::wstring globalHeaders;

    std::unordered_set<std::wstring> seenKeys;
    const std::filesystem::path baseDir = (!baseIsRemote && !baseLocation.empty())
        ? std::filesystem::path(baseLocation).parent_path()
        : std::filesystem::path{};

    size_t pos = 0;
    const size_t len = text.size();
    while (pos < len) {
        size_t eol = text.find(L'\n', pos);
        if (eol == std::wstring::npos) eol = len;
        std::wstring_view rawLine(text.data() + pos, eol - pos);
        pos = (eol < len) ? eol + 1 : len;

        const std::wstring line = trimWide(rawLine);
        if (line.empty()) continue;

        if (line[0] == L'#') {
            if (startsWithNoCase(line, L"#EXTM3U")) {
                sawExtM3u = true;
                if (line.size() > 7) {
                    ExtInfMeta hdrMeta;
                    parseAttributes(std::wstring_view(line).substr(7), hdrMeta, &result.epgUrl);
                    if (!hdrMeta.userAgent.empty()) globalUserAgent = hdrMeta.userAgent;
                    if (!hdrMeta.requestHeaders.empty()) globalHeaders = hdrMeta.requestHeaders;
                    if (!result.epgUrl.empty() || hdrMeta.hasIptvAttrs) sawIptvAttr = true;
                }
            } else if (isHlsSegmentOrMasterTag(line)) {
                sawHlsTag = true;
            } else if (startsWithNoCase(line, L"#EXTINF:")) {
                pendingMeta = parseExtInfLine(std::wstring_view(line).substr(8));
                hasPendingMeta = true;
                ++totalExtInf;
                if (pendingMeta.hasIptvAttrs) sawIptvAttr = true;
                if (pendingMeta.hasDuration && pendingMeta.duration > 0.0 && pendingMeta.title.empty() && !pendingMeta.hasIptvAttrs) {
                    ++positiveDurationExtInf;
                } else {
                    ++nonPositiveOrNamedExtInf;
                }
                if (!pendingMeta.group.empty()) pendingGroup = pendingMeta.group;
                if (!pendingMeta.userAgent.empty()) pendingUserAgent = pendingMeta.userAgent;
                if (!pendingMeta.requestHeaders.empty()) pendingHeaders += pendingMeta.requestHeaders;
            } else if (startsWithNoCase(line, L"#EXTGRP:")) {
                const auto grp = trimWide(std::wstring_view(line).substr(8));
                if (!grp.empty()) {
                    pendingGroup = grp;
                    sawIptvAttr = true;
                }
            } else if (startsWithNoCase(line, L"#EXTVLCOPT:")) {
                const auto opt = trimWide(std::wstring_view(line).substr(11));
                const size_t eq = opt.find(L'=');
                if (eq != std::wstring::npos && eq > 0) {
                    appendHeader(pendingUserAgent, pendingHeaders,
                                 std::wstring_view(opt).substr(0, eq),
                                 std::wstring_view(opt).substr(eq + 1));
                }
            } else if (startsWithNoCase(line, L"#KODIPROP:")) {
                const auto prop = trimWide(std::wstring_view(line).substr(10));
                const size_t eq = prop.find(L'=');
                if (eq != std::wstring::npos) {
                    const auto k = toLowerAscii(trimWide(std::wstring_view(prop).substr(0, eq)));
                    const auto v = trimWide(std::wstring_view(prop).substr(eq + 1));
                    if (k == L"inputstream.adaptive.stream_headers" || k == L"inputstream.adaptive.manifest_headers") {
                        parseHeaderQueryList(v, pendingUserAgent, pendingHeaders);
                    }
                }
            }
            continue;
        }

        // Non-comment line: media URL or local file path (optionally with Kodi '|Header=Val&...' suffix).
        auto clearPending = [&]() {
            pendingMeta = {};
            hasPendingMeta = false;
            pendingGroup.clear();
            pendingUserAgent.clear();
            pendingHeaders.clear();
        };

        std::wstring rawTarget = line;
        std::wstring entryUa = !pendingUserAgent.empty() ? pendingUserAgent : globalUserAgent;
        std::wstring entryHeaders = pendingHeaders;
        if (!globalHeaders.empty() && entryHeaders.empty()) entryHeaders = globalHeaders;

        const size_t pipe = rawTarget.find(L'|');
        if (pipe != std::wstring::npos) {
            const auto headerPart = std::wstring_view(rawTarget).substr(pipe + 1);
            rawTarget = trimWide(std::wstring_view(rawTarget).substr(0, pipe));
            parseHeaderQueryList(headerPart, entryUa, entryHeaders);
        }

        if (rawTarget.empty()) {
            ++result.skippedEntries;
            clearPending();
            continue;
        }

        // Strip URL fragment (not sent to servers).
        if (networkMediaInput(rawTarget)) {
            const size_t hashPos = rawTarget.find(L'#');
            if (hashPos != std::wstring::npos) rawTarget.resize(hashPos);
        }

        std::wstring resolvedUrl;
        bool isNet = false;

        if (networkMediaInput(rawTarget)) {
            if (datagramMediaInput(rawTarget) && !validDatagramAddress(rawTarget)) {
                ++result.skippedEntries;
                clearPending();
                continue;
            }
            resolvedUrl = rawTarget;
            isNet = true;
        } else if (hasAnyUriScheme(rawTarget)) {
            // Unsupported scheme (e.g. file://, rtmp://, javascript:): reject safely.
            // Remote manifests must never reach file://; unsupported local schemes are skipped.
            ++result.skippedEntries;
            clearPending();
            continue;
        } else if (baseIsRemote) {
            // Relative URL inside an HTTP/HTTPS playlist: resolve against the playlist base URL.
            resolvedUrl = resolveRelativeHttpUrl(baseLocation, rawTarget);
            if (!networkMediaInput(resolvedUrl)) {
                ++result.skippedEntries;
                clearPending();
                continue;
            }
            isNet = true;
        } else {
            // Local M3U referencing a relative or absolute local file path.
            std::filesystem::path p(rawTarget);
            if (p.is_relative() && !baseDir.empty()) p = baseDir / p;
            std::error_code ec;
            p = std::filesystem::weakly_canonical(p, ec);
            if (ec) p = p.lexically_normal();
            // Avoid recursive playlist self-import.
            if (hasM3uExtension(p.wstring())) {
                ++result.skippedEntries;
                clearPending();
                continue;
            }
            resolvedUrl = p.wstring();
            isNet = false;
        }

        if (result.entries.size() >= kMaxM3uEntries) {
            result.truncated = true;
            ++result.skippedEntries;
            clearPending();
            continue;
        }

        // Dedup key: exact URL for network streams (case-sensitive signed tokens), case-folded path for local files.
        const std::wstring dedupKey = isNet ? resolvedUrl : toLowerAscii(resolvedUrl);
        if (!seenKeys.insert(dedupKey).second) {
            ++result.skippedEntries;
            clearPending();
            continue;
        }

        M3uEntry entry;
        entry.url = std::move(resolvedUrl);
        entry.isNetwork = isNet;
        entry.group = pendingGroup;
        entry.userAgent = std::move(entryUa);
        entry.requestHeaders = std::move(entryHeaders);
        if (hasPendingMeta) {
            entry.tvgId = pendingMeta.tvgId;
            entry.tvgLogo = pendingMeta.tvgLogo;
            if (!pendingMeta.title.empty()) entry.title = pendingMeta.title;
            else if (!pendingMeta.tvgName.empty()) entry.title = pendingMeta.tvgName;
        }
        if (entry.title.empty()) {
            entry.title = fallbackTitleForUrl(entry.url, isNet);
        }
        result.entries.push_back(std::move(entry));
        clearPending();
    }

    // Classification decision:
    // 1. Explicit HLS master/media tags without IPTV channel attributes -> direct HLS media stream.
    //    (Handles master #EXT-X-STREAM-INF and media #EXT-X-TARGETDURATION playlists, even when
    //     segment #EXTINF lines carry optional trailing comments.)
    if (sawHlsTag && !sawIptvAttr) {
        result.kind = M3uKind::HlsMediaStream;
        result.entries.clear();
        return result;
    }

    // 2. If there are playable entries, treat as a channel/media playlist.
    //    Guard against random plain text: headerless lists require either network URLs
    //    or local paths with an explicit file extension.
    if (!result.entries.empty()) {
        if (!sawExtM3u && totalExtInf == 0) {
            const bool looksPlayable = std::any_of(result.entries.begin(), result.entries.end(), [](const M3uEntry& e) {
                return e.isNetwork || !std::filesystem::path(e.url).extension().empty();
            });
            if (!looksPlayable) {
                result.kind = M3uKind::Invalid;
                result.entries.clear();
                return result;
            }
        }
        result.kind = M3uKind::ChannelPlaylist;
        return result;
    }

    result.kind = M3uKind::Invalid;
    return result;
}

M3uParseResult parseM3uFile(const std::filesystem::path& filePath) {
    M3uParseResult empty;
    std::error_code ec;
    const auto sz = std::filesystem::file_size(filePath, ec);
    if (ec || sz == 0 || sz > kMaxM3uBytes) return empty;
    std::ifstream in(filePath, std::ios::binary);
    if (!in) return empty;
    std::string bytes(static_cast<size_t>(sz), '\0');
    in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const auto got = static_cast<size_t>(in.gcount());
    bytes.resize(got);
    if (bytes.empty()) return empty;
    return parseM3u(bytes, filePath.wstring(), /*baseIsRemote=*/false);
}

} // namespace veyra::media
