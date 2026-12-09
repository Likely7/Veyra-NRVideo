#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace veyra::media {

// Classification result for an M3U / M3U8 text payload.
// Callers use this to route HLS media/master playlists directly to FFmpeg
// while importing IPTV/media channel lists into the playlist model.
enum class M3uKind {
    Invalid = 0,
    HlsMediaStream,
    ChannelPlaylist,
};

struct M3uEntry {
    std::wstring url;             // Playable URL (pipe suffix stripped) or resolved local absolute path
    std::wstring title;           // Display title from #EXTINF / tvg-name / fallback
    std::wstring group;           // group-title or #EXTGRP (empty when ungrouped)
    std::wstring tvgId;           // tvg-id attribute (optional)
    std::wstring tvgLogo;         // tvg-logo attribute (optional)
    std::wstring userAgent;       // Dedicated User-Agent (from #EXTVLCOPT / #EXTINF / #KODIPROP / |User-Agent=...)
    std::wstring requestHeaders;  // Extra CRLF-terminated HTTP headers (Referer, Origin, Cookie, etc.)
    bool isNetwork = false;       // True for http/https/rtsp/rtp/udp; false for local media paths
};

struct M3uParseResult {
    M3uKind kind = M3uKind::Invalid;
    std::wstring epgUrl;          // Optional url-tvg / x-tvg-url header from #EXTM3U
    std::vector<M3uEntry> entries;
    int skippedEntries = 0;       // Entries dropped due to unsupported scheme, remote file:, or dedup/limit
    bool truncated = false;       // True when entry count hit the safety limit
};

inline constexpr size_t kMaxM3uBytes = 16u * 1024u * 1024u;
inline constexpr size_t kMaxM3uEntries = 10000u;

// Returns true if a local path or URL looks like an M3U/M3U8 playlist file (path ends in .m3u / .m3u8).
bool hasM3uExtension(std::wstring_view pathOrUrl);

// Returns true if an HTTP/HTTPS URL looks like an M3U/M3U8 playlist or IPTV subscription endpoint
// (extension .m3u/.m3u8, or common IPTV query parameters such as type=m3u / type=m3u_plus / output=m3u).
bool looksLikeM3uUrl(std::wstring_view url);

// Parses raw M3U / M3U8 bytes (UTF-8 with/without BOM, or Windows GB18030/ACP fallback for legacy CJK files).
// - baseLocation: for remote playlists, the final http(s) URL (used to resolve relative channel URLs);
//                 for local files, the local .m3u/.m3u8 file path (used to resolve relative local paths).
// - baseIsRemote: when true, strictly blocks file:// and local filesystem paths in entries.
M3uParseResult parseM3u(std::string_view rawBytes,
                        std::wstring_view baseLocation,
                        bool baseIsRemote);

// Reads and parses a local M3U / M3U8 file up to kMaxM3uBytes.
M3uParseResult parseM3uFile(const std::filesystem::path& filePath);

} // namespace veyra::media
