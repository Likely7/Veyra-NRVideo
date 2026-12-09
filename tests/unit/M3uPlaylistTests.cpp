#include "veyra/media/M3uPlaylist.h"
#include "veyra/ui/NetworkHistory.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

int assertions = 0;
int failures = 0;

void check(bool condition, const char* message) {
    ++assertions;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL %s\n", message);
    }
}

} // namespace

int main() {
    using namespace veyra::media;

    // 1. Extension and URL heuristics
    check(hasM3uExtension(L"C:\\IPTV\\china.m3u"), "hasM3uExtension .m3u");
    check(hasM3uExtension(L"https://iptv.example.com/list.M3U8?token=abc"), "hasM3uExtension .m3u8 with query");
    check(!hasM3uExtension(L"https://iptv.example.com/live/stream.ts"), "hasM3uExtension rejects .ts");
    check(looksLikeM3uUrl(L"https://iptv.example.com/get.php?username=a&type=m3u_plus"), "looksLikeM3uUrl type=m3u_plus");
    check(looksLikeM3uUrl(L"http://192.168.1.1:8080/live.m3u"), "looksLikeM3uUrl http .m3u");
    check(!looksLikeM3uUrl(L"rtp://239.0.0.1:5000"), "looksLikeM3uUrl rejects rtp");

    // 2. Full IPTV M3U8 with UTF-8 BOM, Chinese titles, quoted commas, groups, #EXTGRP,
    //    #EXTVLCOPT, #KODIPROP, pipe headers, multicast RTP/UDP, relative URL, dedup, CRLF sanitization
    const std::string iptv =
        "\xEF\xBB\xBF#EXTM3U url-tvg=\"https://epg.example/e.xml\" user-agent=\"GlobalAgent/1.0\"\r\n"
        "#EXTINF:-1 tvg-id=\"CCTV4K\" tvg-name=\"CCTV-4K\" tvg-logo=\"https://img.example/4k.png\" group-title=\"4K, 超高清\",CCTV-4K 超高清\r\n"
        "#EXTVLCOPT:http-user-agent=VeyraIPTV/2.0\r\n"
        "#EXTVLCOPT:http-referrer=https://ref.example/tv\r\n"
        "http://192.168.1.1:4022/rtp/239.3.1.249:8001#ignored-frag\r\n"
        "#EXTINF:-1 group-title=\"卫视\",湖南卫视 4K\r\n"
        "https://cdn.example/hunan/live.m3u8|User-Agent=Kodi%20Player&Referer=https://hunan.example/&Origin=https://hunan.example\r\n"
        "#EXTINF:0,广东珠江 (组播)\r\n"
        "#EXTGRP:广东组播\r\n"
        "rtp://239.77.0.1:5146\r\n"
        "#EXTINF:-1 group-title=\"相对路径\",相对频道\r\n"
        "#KODIPROP:inputstream.adaptive.stream_headers=Cookie=sid%3D123\r\n"
        "streams/ch4.m3u8\r\n"
        "#EXTINF:-1,重复频道\r\n"
        "rtp://239.77.0.1:5146\r\n"
        "#EXTINF:-1,缺少端口的组播\r\n"
        "udp://239.77.0.2\r\n"
        "#EXTINF:-1,禁止远程本地文件\r\n"
        "file:///C:/Windows/win.ini\r\n";

    const auto parsed = parseM3u(iptv, L"https://provider.example/iptv/channels.m3u8", /*baseIsRemote=*/true);
    check(parsed.kind == M3uKind::ChannelPlaylist, "IPTV payload classified as ChannelPlaylist");
    check(parsed.epgUrl == L"https://epg.example/e.xml", "url-tvg extracted");
    check(parsed.entries.size() == 4, "4 valid deduplicated channels kept (file://, portless udp, duplicate skipped)");
    check(parsed.skippedEntries == 3, "3 invalid/duplicate entries counted");
    if (parsed.entries.size() == 4) {
        const auto& c0 = parsed.entries[0];
        check(c0.title == L"CCTV-4K 超高清", "quoted comma in group-title does not break title");
        check(c0.group == L"4K, 超高清", "group-title with comma preserved");
        check(c0.tvgId == L"CCTV4K" && c0.tvgLogo == L"https://img.example/4k.png", "tvg-id and tvg-logo parsed");
        check(c0.url == L"http://192.168.1.1:4022/rtp/239.3.1.249:8001", "URL fragment stripped");
        check(c0.userAgent == L"VeyraIPTV/2.0", "#EXTVLCOPT User-Agent overrides global");
        check(c0.requestHeaders == L"Referer: https://ref.example/tv\r\n", "#EXTVLCOPT Referer formatted with CRLF");

        const auto& c1 = parsed.entries[1];
        check(c1.url == L"https://cdn.example/hunan/live.m3u8", "pipe header suffix stripped from playable URL");
        check(c1.userAgent == L"Kodi Player", "pipe User-Agent percent-decoded");
        check(c1.requestHeaders.find(L"Referer: https://hunan.example/\r\n") != std::wstring::npos &&
              c1.requestHeaders.find(L"Origin: https://hunan.example\r\n") != std::wstring::npos,
              "pipe Referer and Origin parsed");

        const auto& c2 = parsed.entries[2];
        check(c2.url == L"rtp://239.77.0.1:5146" && c2.group == L"广东组播", "#EXTGRP and rtp://:port supported");
        check(c2.userAgent == L"GlobalAgent/1.0" && c2.requestHeaders.empty(), "global UA fallback without bleeding previous entry headers");

        const auto& c3 = parsed.entries[3];
        check(c3.url == L"https://provider.example/iptv/streams/ch4.m3u8", "relative remote channel URL resolved");
        check(c3.requestHeaders == L"Cookie: sid=123\r\n", "#KODIPROP stream_headers parsed");
    }

    // 3. HLS Master Playlist -> must classify as HlsMediaStream (NOT IPTV channel list!)
    const std::string hlsMaster =
        "#EXTM3U\n"
        "#EXT-X-VERSION:6\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=12000000,RESOLUTION=3840x2160\n"
        "uhd.m3u8\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=4000000,RESOLUTION=1920x1080\n"
        "fhd.m3u8\n";
    const auto masterRes = parseM3u(hlsMaster, L"https://live.example/master.m3u8", true);
    check(masterRes.kind == M3uKind::HlsMediaStream && masterRes.entries.empty(), "HLS master classified as HlsMediaStream");

    // 4. HLS Media Segment Playlist -> must classify as HlsMediaStream (even with trailing comment after comma)
    const std::string hlsMedia =
        "#EXTM3U\n"
        "#EXT-X-VERSION:3\n"
        "#EXT-X-TARGETDURATION:6\n"
        "#EXT-X-MEDIA-SEQUENCE:42\n"
        "#EXTINF:6.000,segment\n"
        "seg42.ts\n"
        "#EXTINF:6.000,\n"
        "seg43.ts\n";
    const auto mediaRes = parseM3u(hlsMedia, L"https://live.example/live/index.m3u8", true);
    check(mediaRes.kind == M3uKind::HlsMediaStream, "HLS media segment playlist classified as HlsMediaStream");

    // 5. HTML error page and binary payload -> Invalid
    check(parseM3u("<!DOCTYPE html><html><body>404</body></html>", L"https://x/a.m3u", true).kind == M3uKind::Invalid,
          "HTML rejected as Invalid");
    const std::string bin("ABC\0DEF", 7);
    check(parseM3u(bin, L"https://x/a.m3u", true).kind == M3uKind::Invalid, "binary NUL rejected as Invalid");

    // 6. Plain headerless M3U with raw URLs -> ChannelPlaylist
    const std::string plainUrls =
        "http://10.0.0.1:8080/ch1.ts\n"
        "rtsp://10.0.0.1:554/ch2\n";
    const auto plainRes = parseM3u(plainUrls, L"C:\\lists\\raw.m3u", false);
    check(plainRes.kind == M3uKind::ChannelPlaylist && plainRes.entries.size() == 2 && plainRes.entries[0].isNetwork,
          "headerless plain URL list parsed");

    // 7. Local M3U referencing relative local media files + remote URLs (and rejecting nested .m3u loop)
    const std::string localM3u =
        "#EXTM3U\n"
        "#EXTINF:120,本地片源 1\n"
        "clips/demo.mp4\n"
        "#EXTINF:-1,直播频道\n"
        "http://192.168.1.2:8000/live.ts\n"
        "#EXTINF:-1,自引用\n"
        "nested.m3u8\n";
    const auto localRes = parseM3u(localM3u, L"C:\\Media\\my.m3u8", false);
    check(localRes.kind == M3uKind::ChannelPlaylist && localRes.entries.size() == 2, "local M3U parses mixed local + network and skips nested .m3u8");
    if (localRes.entries.size() == 2) {
        check(!localRes.entries[0].isNetwork && localRes.entries[0].title == L"本地片源 1", "local entry resolved with title");
        check(localRes.entries[1].isNetwork && localRes.entries[1].url == L"http://192.168.1.2:8000/live.ts", "network entry in local M3U");
    }

    // 8. GB18030 / GBK encoded Chinese IPTV M3U fallback (Windows)
#ifdef _WIN32
    {
        const std::wstring wideGbk =
            L"#EXTM3U\r\n"
            L"#EXTINF:-1 group-title=\"央视高清\",中央一台\r\n"
            L"http://192.168.1.9:8080/cctv1.ts\r\n";
        const int len = WideCharToMultiByte(54936, 0, wideGbk.data(), int(wideGbk.size()), nullptr, 0, nullptr, nullptr);
        std::string gbkBytes(size_t(len), '\0');
        WideCharToMultiByte(54936, 0, wideGbk.data(), int(wideGbk.size()), gbkBytes.data(), len, nullptr, nullptr);
        const auto gbkRes = parseM3u(gbkBytes, L"C:\\iptv\\gbk.m3u", false);
        check(gbkRes.kind == M3uKind::ChannelPlaylist && gbkRes.entries.size() == 1 &&
              gbkRes.entries[0].title == L"中央一台" && gbkRes.entries[0].group == L"央视高清",
              "GBK/GB18030 legacy Chinese M3U decoded cleanly");
    }
#endif

    // 9. DPAPI secret text helper round-trip
    {
        const std::wstring secret = L"Referer: https://secret.example/\r\nCookie: tok=AbC123\r\n";
        const auto enc = veyra::ui::protectSecretText(secret);
        check(enc.has_value() && enc->find("secret.example") == std::string::npos, "protectSecretText hides plaintext");
        const auto dec = enc ? veyra::ui::restoreSecretText(*enc) : std::nullopt;
        check(dec.has_value() && *dec == secret, "restoreSecretText round-trips exact headers");
        check(!veyra::ui::protectSecretText(L"").has_value(), "protectSecretText rejects empty");
    }

    std::printf("%s m3u_playlist assertions=%d failures=%d\n", failures ? "FAIL" : "PASS", assertions, failures);
    return failures ? 1 : 0;
}
