// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Multi-platform online stream classification, security sanitization, yt-dlp/Streamlink
// format ladder parsing, DPAPI credential storage, lightweight RFC 6455 TLS WebSocket
// client, and read-only Twitch IRC live chat.

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cstdint>
#include <memory>

class QSslSocket;
class QTimer;

namespace veyra::media {

enum class OnlineStreamPlatform : uint8_t {
    None = 0,
    BilibiliVideo,
    BilibiliBangumi,
    BilibiliLive,
    YouTube,
    TwitchLive,
    TwitchVod,
};

struct ClassifiedOnlineUrl {
    OnlineStreamPlatform platform = OnlineStreamPlatform::None;
    QString canonicalUrl;
    QString platformId;     // "bilibili" | "youtube" | "twitch"
    QString platformLabel;  // Display label, e.g. "B站视频" / "YouTube" / "Twitch 直播"
    QString videoId;        // BV.../av.../ep.../ss.../roomId/ytId/channel/vodId
    int pageIndex = 1;      // Bilibili multi-part ?p=N
    bool isShortLink = false;
    bool isClip = false;
    bool isLive = false;

    bool supported() const noexcept { return platform != OnlineStreamPlatform::None; }
};

struct OnlineStreamVariant {
    QString formatId;
    QString videoCodec;
    QString videoUrl;
    QString audioUrl;
    QString requestHeaders;
    QString userAgent;
    bool isHls = false;
};

struct OnlineQualityOption {
    QString id;             // Stable identifier, e.g. "bili-120-hevc" / "yt-313+251" / "twitch-1080p60"
    QString label;          // User-facing label, e.g. "4K 超清 · HDR · HEVC"
    QString badge;          // Short pill badge, e.g. "4K HDR" / "1080P60" / "原画"
    int width = 0;
    int height = 0;
    double fps = 0.0;
    int64_t bandwidth = 0;
    QString videoCodec;
    QString audioCodec;
    bool hdr = false;
    bool dolbyVision = false;
    QString videoUrl;
    QString audioUrl;       // Non-empty for separate DASH audio tracks
    QStringList backupVideoUrls;
    QStringList backupAudioUrls;
    QList<OnlineStreamVariant> fallbacks; // Ordered same-tier fallback variants (alt codec / CDN / HLS)
    int qn = 0;             // Bilibili quality id
    QString formatId;       // yt-dlp format selector or Streamlink stream name
    QString requestHeaders; // Optional per-format CRLF headers overriding result.requestHeaders
    QString userAgent;      // Optional per-format User-Agent overriding result.userAgent
    bool requiresVip = false;
    bool requiresLogin = false;
};

struct OnlineSubtitleOption {
    QString language;       // e.g. "zh-CN", "en"
    QString label;          // e.g. "中文（简体）"
    QString url;
    QString format;         // "bcc" | "vtt" | "srt"
    QString localPath;      // Populated once downloaded/converted to <dataDir>/subs/
};

struct OnlineStreamResult {
    bool ok = false;
    OnlineStreamPlatform platform = OnlineStreamPlatform::None;
    QString sourcePageUrl;
    QString resolvedPageUrl;
    QString title;
    QString author;
    int64_t roomId = 0;
    int64_t aid = 0;
    int64_t cid = 0;
    int64_t epId = 0;
    bool isLive = false;
    double durationSeconds = 0.0;
    int selectedQualityIndex = 0;
    QList<OnlineQualityOption> qualities;
    QList<OnlineSubtitleOption> subtitles;
    QString requestHeaders; // Sanitized CRLF-separated "Name: value\r\n" (no User-Agent)
    QString userAgent;
    QString notice;         // Non-fatal user-facing note (e.g. Bilibili guest 480P cap)
    QString error;
    bool usesStreamlinkRelay = false;

    const OnlineQualityOption* activeQuality() const noexcept {
        if (qualities.isEmpty()) return nullptr;
        const int idx = (selectedQualityIndex >= 0 && selectedQualityIndex < qualities.size())
            ? selectedQualityIndex : 0;
        return &qualities[idx];
    }
};

struct OnlineAuthState {
    bool loggedIn = false;
    QString sessData;
    QString biliJct;
    QString dedeUserId;
    QString buvid3;
    QString username;
    bool isVip = false;
    QString vipLabel;
    QString wbiImgKey;
    QString wbiSubKey;
    int64_t wbiFetchedEpochSec = 0;

    QString cookieHeader() const;
    bool hasBilibiliSession() const noexcept { return loggedIn && !sessData.isEmpty(); }
};

struct DanmakuItem {
    int64_t progressMs = 0;   // Media timeline position in ms (VOD) or arrival ms (live)
    int mode = 1;             // 1..3 scroll, 4 bottom fixed, 5 top fixed
    int fontSize = 25;
    uint32_t colorRgb = 0xFFFFFFu;
    QString text;
    QString sender;           // Non-empty for live chat messages
    bool isLiveChat = false;
    int weight = 0;
};

// Classifies supported Bilibili / YouTube / Twitch URLs. Rejects non-http(s) schemes
// and URLs containing embedded userInfo (user:pass@host).
ClassifiedOnlineUrl classifyOnlineUrl(const QString& rawUrl);

// Strips CR, LF, NUL and control chars from HTTP header values/names.
QString sanitizeHeaderValue(const QString& value);
QString sanitizeHeaderName(const QString& name);

// Builds FFmpeg's CRLF-separated `headers` option while extracting `User-Agent` separately
// so CDNs never reject duplicate User-Agent headers.
QString formatFfmpegHeaders(const QMap<QString, QString>& headers, QString* outUserAgent = nullptr);

// Redacts query string, tokens, and userInfo before writing any URL to logs.
QString redactUrlForLog(const QString& url);

// Parses `yt-dlp --dump-single-json` output into a deduplicated selectable quality ladder
// (pairing DASH video-only with best audio-only or keeping muxed/HLS streams) + subtitles.
OnlineStreamResult parseYtDlpJson(const QByteArray& jsonBytes, const QString& sourcePageUrl,
                                  OnlineStreamPlatform platform = OnlineStreamPlatform::YouTube);

// Parses `streamlink --json` output into selectable stream quality options.
QList<OnlineQualityOption> parseStreamlinkJson(const QByteArray& jsonBytes,
                                               const QString& sourcePageUrl);

// Parses SHA-256 digest for `assetName` from standard sha256sum files, PowerShell
// Get-FileHash output (e.g. Deno `.sha256sum`), or bare single-hash checksum files.
QString parseSha256ForAsset(const QByteArray& sumsBytes, const QString& assetName);

// Extracts an asset's SHA-256 hex digest from a GitHub release markdown body (e.g.
// streamlink/windows-builds checksum tables) when asset.digest and checksum files are absent.
QString extractSha256FromReleaseBody(const QString& releaseBody, const QString& assetName);

// DPAPI-encrypted persistence for `<dataDir>/online-auth.v1.json`. Never stores plaintext cookies.
bool saveOnlineAuth(const QString& filePath, const OnlineAuthState& state);
bool loadOnlineAuth(const QString& filePath, OnlineAuthState& outState);
bool clearOnlineAuth(const QString& filePath);

// Lightweight RFC 6455 WebSocket client over QSslSocket (wss:// and ws://).
// Used by Bilibili Live Danmaku and Twitch read-only IRC chat because this Qt 6.8.3
// build ships Qt6::Network without Qt6::WebSockets.
class MiniWebSocket : public QObject {
    Q_OBJECT
public:
    explicit MiniWebSocket(QObject* parent = nullptr);
    ~MiniWebSocket() override;

    void connectToUrl(const QString& wsUrl, const QMap<QString, QString>& extraHeaders = {});
    void close();
    bool isConnected() const noexcept { return connected_; }

    bool sendText(const QString& message);
    bool sendBinary(const QByteArray& payload);

signals:
    void connected();
    void disconnected();
    void textMessageReceived(const QString& message);
    void binaryMessageReceived(const QByteArray& payload);
    void errorOccurred(const QString& message);

private:
    void onSocketConnected();
    void onReadyRead();
    void onSocketDisconnected();
    void processFrames();
    bool sendRawFrame(uint8_t opcode, const QByteArray& payload);

    QSslSocket* socket_ = nullptr;
    QString host_;
    quint16 port_ = 443;
    QString path_;
    bool useTls_ = true;
    QMap<QString, QString> extraHeaders_;
    QByteArray handshakeKey_;
    bool handshakeComplete_ = false;
    bool connected_ = false;
    QByteArray readBuffer_;
    uint8_t fragmentedOpcode_ = 0;
    QByteArray fragmentedPayload_;
};

// Parses a single Twitch IRCv3 PRIVMSG line into a DanmakuItem.
bool parseTwitchIrcLine(const QString& line, DanmakuItem& out);

// Read-only anonymous Twitch chat client (`justinfan`) over TLS WebSocket.
class TwitchChatClient : public QObject {
    Q_OBJECT
public:
    explicit TwitchChatClient(QObject* parent = nullptr);
    ~TwitchChatClient() override;

    void connectToChannel(const QString& channel);
    void disconnectFromChannel();
    bool active() const noexcept { return active_; }

signals:
    void chatReceived(const veyra::media::DanmakuItem& item);
    void statusChanged(const QString& status);

private:
    void onConnected();
    void onTextMessage(const QString& message);

    MiniWebSocket* ws_ = nullptr;
    QString channel_;
    bool active_ = false;
};

} // namespace veyra::media
