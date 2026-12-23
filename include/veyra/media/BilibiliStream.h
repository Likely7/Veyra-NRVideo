// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Native C++/Qt Bilibili resolver: official web QR-code login, WBI query signing,
// VOD/Bangumi DASH & Live playurl parsing with `upos`-over-`mcdn` CDN selection,
// BCC->SRT subtitle conversion, Protobuf `seg.so` VOD danmaku decoder, live zlib
// WebSocket danmaku client, and self-contained ISO/IEC 18004 QR code generator.

#include "veyra/media/OnlineStream.h"

#include <QByteArray>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cstdint>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace veyra::media {

// Standard desktop browser UA sent alongside Referer for Bilibili API & CDN requests.
QString bilibiliDefaultUserAgent();

// --- WBI signing ------------------------------------------------------------
QString computeWbiMixinKey(const QString& imgKey, const QString& subKey);
QString extractWbiKeyFromUrl(const QString& url);
// Returns true iff cached WBI keys are non-empty, <12h old, and from the same UTC+8 calendar day.
bool isBilibiliWbiKeyFresh(const OnlineAuthState& auth, int64_t nowEpochSec = 0);
// Returns URL-encoded query string including `wts` and MD5 `w_rid`.
QString signWbiQuery(const QMap<QString, QString>& params,
                     const QString& imgKey, const QString& subKey,
                     int64_t unixSeconds = 0);

// --- CDN & media parsers ----------------------------------------------------
// Picks the highest-priority CDN URL, strongly preferring `upos` mirrors over `mcdn` PCDN.
QString selectBestBiliCdnUrl(const QString& baseUrl, const QStringList& backupUrls);

OnlineStreamResult parseBilibiliDashPlayurl(const QByteArray& jsonBytes,
                                            const QString& sourcePageUrl,
                                            const QString& title,
                                            const QString& author,
                                            int64_t aid, int64_t cid,
                                            double durationSeconds,
                                            bool loggedIn);

OnlineStreamResult parseBilibiliLivePlayInfo(const QByteArray& jsonBytes,
                                             const QString& sourcePageUrl,
                                             int64_t roomId,
                                             const QString& title,
                                             const QString& author);

// Converts Bilibili BCC subtitle JSON (handling both "Stroke"/"stroke" and bilingual
// newline cues) into UTF-8 SRT text.
QString convertBilibiliBccToSrt(const QByteArray& bccJsonBytes);

// Decodes Bilibili `DmSegMobileReply` Protobuf wire payload (`seg.so`) into DanmakuItems.
QVector<DanmakuItem> parseBilibiliDanmakuSeg(const QByteArray& protobufBytes);

// Inflates a zlib-compressed Bilibili live danmaku packet payload (bounded to 4 MiB).
QByteArray inflateZlibPayload(const QByteArray& compressed);

// Parses a binary Bilibili live WebSocket frame (16-byte big-endian header, protover 0 or 2).
QVector<DanmakuItem> parseBilibiliLivePacket(const QByteArray& frameBytes);

// Builds a Bilibili live WebSocket packet with the 16-byte big-endian binary header.
QByteArray buildBilibiliLivePacket(uint32_t operation, const QByteArray& body, uint16_t protover = 1);

// --- Lightweight self-contained ISO/IEC 18004 QR code encoder (Byte mode, V1-V10, ECC-L) ---
struct QrMatrix {
    int size = 0;
    QVector<uint8_t> modules; // 1 = dark, 0 = light

    bool valid() const noexcept { return size > 0 && modules.size() == size * size; }
    bool at(int x, int y) const noexcept {
        if (x < 0 || y < 0 || x >= size || y >= size) return false;
        return modules[y * size + x] != 0;
    }
};

QrMatrix encodeQrCode(const QByteArray& payload);
// Encodes `text` into a crisp monochrome PNG `data:image/png;base64,...` URI for QML Image.
QString renderQrDataUri(const QString& text, int modulePixels = 6, int quietZone = 4);

// --- Async Bilibili client (QR login, WBI key refresh, VOD/Bangumi/Live resolve, Danmaku) ---
class BilibiliClient : public QObject {
    Q_OBJECT
public:
    explicit BilibiliClient(QObject* parent = nullptr);
    ~BilibiliClient() override;

    // QR-code login lifecycle
    void startQrLogin();
    void cancelQrLogin();
    bool qrLoginActive() const noexcept { return qrActive_; }

    // Resolves Bilibili VOD, Bangumi, b23.tv short link, or Live URL.
    using ResolveCallback = std::function<void(OnlineStreamResult)>;
    void resolve(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                 ResolveCallback callback);
    void cancelResolve();

    // Downloads WBI-signed BCC subtitle JSONs and writes SRT files into `subsDir`.
    using SubtitlesCallback = std::function<void(QList<OnlineSubtitleOption>)>;
    void fetchSubtitles(int64_t aid, int64_t cid, const OnlineAuthState& auth,
                        const QString& subsDir, SubtitlesCallback callback);

    // Fetches VOD danmaku segments (`seg.so`) for a video.
    using DanmakuCallback = std::function<void(QVector<DanmakuItem>)>;
    void fetchVodDanmaku(int64_t cid, double durationSeconds, const OnlineAuthState& auth,
                         DanmakuCallback callback);

    // Live room danmaku WebSocket.
    void connectLiveDanmaku(int64_t roomId, const OnlineAuthState& auth);
    void disconnectLiveDanmaku();

    // Refreshes guest buvid3 (via /x/frontend/finger/spi) and WBI keys if missing or stale.
    using AuthUpdatedCallback = std::function<void(OnlineAuthState)>;
    void ensureGuestBuvid3(const OnlineAuthState& auth, AuthUpdatedCallback callback);
    void ensureWbiKeys(const OnlineAuthState& auth, AuthUpdatedCallback callback, bool forceRefresh = false);

signals:
    void qrLoginStateChanged(const QString& state, const QString& qrDataUri, const QString& message);
    void qrLoginSucceeded(const veyra::media::OnlineAuthState& auth);
    void wbiKeysUpdated(const QString& imgKey, const QString& subKey, int64_t fetchedAt);
    void buvid3Updated(const QString& buvid3);
    void liveDanmakuReceived(const veyra::media::DanmakuItem& item);

private:
    QNetworkReply* getJson(const QString& url, const OnlineAuthState& auth,
                           const QString& referer = QStringLiteral("https://www.bilibili.com/"));
    void pollQrCode();
    void finalizeQrLogin(const QString& sessData, const QString& biliJct, const QString& dedeUserId);
    void expandShortLink(const QUrl& url, const ClassifiedOnlineUrl& original,
                         const OnlineAuthState& auth, uint64_t gen,
                         int hopsLeft, bool useGet, ResolveCallback callback);
    void resolveAfterRedirect(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                              uint64_t gen, ResolveCallback callback);
    void resolveVod(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                    uint64_t gen, ResolveCallback callback);
    void requestVodPlayUrl(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                           const QString& bvid, const QString& title, const QString& author,
                           int64_t aid, int64_t cid, double duration,
                           uint64_t gen, bool retriedWbi, ResolveCallback callback);
    void resolveBangumi(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                        uint64_t gen, ResolveCallback callback);
    void resolveLive(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                     uint64_t gen, ResolveCallback callback);

    QNetworkAccessManager* nam_ = nullptr;
    QTimer* qrPollTimer_ = nullptr;
    QString qrKey_;
    bool qrActive_ = false;
    uint64_t qrGen_ = 0;
    uint64_t resolveGen_ = 0;
    uint64_t danmakuGen_ = 0;
    QString cachedGuestBuvid3_;

    MiniWebSocket* liveWs_ = nullptr;
    QTimer* liveHeartbeatTimer_ = nullptr;
    int64_t liveRoomId_ = 0;
    int64_t liveUid_ = 0;
    QString liveToken_;
    QString liveBuvid_;
};

} // namespace veyra::media
