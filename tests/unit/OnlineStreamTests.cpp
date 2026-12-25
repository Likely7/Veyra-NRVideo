// SPDX-License-Identifier: GPL-3.0-only
// Unit tests for multi-platform OnlineStream classification, security sanitization,
// Bilibili native WBI/DASH/Live/BCC/Protobuf/Zlib/QR-code engine, yt-dlp/Streamlink
// format parsers, DPAPI credential storage, and post-VFG Danmaku scheduler/renderer.
#include "veyra/media/BilibiliStream.h"
#include "veyra/media/NetworkSettings.h"
#include "veyra/media/OnlineStream.h"
#include "veyra/ui/DanmakuOverlay.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <zlib.h>

using namespace veyra::media;
using namespace veyra::ui;

namespace {

void appendVarint(QByteArray& out, uint64_t v) {
    while (v >= 0x80u) {
        out.append(char((v & 0x7Fu) | 0x80u));
        v >>= 7;
    }
    out.append(char(v));
}

void appendTag(QByteArray& out, uint32_t field, uint32_t wire) {
    appendVarint(out, (uint64_t(field) << 3) | (wire & 7u));
}

QByteArray encodeDanmakuElem(int64_t progressMs, int mode, int fontSize, uint32_t colorRgb,
                             const QString& content, int weight) {
    QByteArray elem;
    appendTag(elem, 2, 0); appendVarint(elem, uint64_t(progressMs));
    appendTag(elem, 3, 0); appendVarint(elem, uint64_t(mode));
    appendTag(elem, 4, 0); appendVarint(elem, uint64_t(fontSize));
    appendTag(elem, 5, 0); appendVarint(elem, uint64_t(colorRgb));
    const QByteArray utf8 = content.toUtf8();
    appendTag(elem, 7, 2); appendVarint(elem, uint64_t(utf8.size())); elem.append(utf8);
    appendTag(elem, 9, 0); appendVarint(elem, uint64_t(weight));
    return elem;
}

QByteArray compressZlib(const QByteArray& input) {
    uLongf destLen = compressBound(uLong(input.size()));
    QByteArray out(int(destLen), Qt::Uninitialized);
    const int rc = compress2(reinterpret_cast<Bytef*>(out.data()), &destLen,
                             reinterpret_cast<const Bytef*>(input.constData()),
                             uLong(input.size()), Z_BEST_COMPRESSION);
    if (rc != Z_OK) return {};
    out.resize(int(destLen));
    return out;
}

} // namespace

class OnlineStreamTests : public QObject {
    Q_OBJECT

private slots:
    void urlClassification();
    void headerSanitizationAndRedaction();
    void wbiSigning();
    void bilibiliDashParsingAndUposPreference();
    void bilibiliLiveParsing();
    void bilibiliBccToSrt();
    void bilibiliProtobufDanmakuSeg();
    void bilibiliLivePacketAndZlib();
    void qrCodeEncoder();
    void ytDlpJsonParsing();
    void ytDlpFilteringAudioRankingAndLiveMuxed();
    void ytDlpSameTierFallbacksAndHlsAudio();
    void bilibiliSameTierFallbackVariants();
    void onlineDirectStreamBufferPlan();
    void streamlinkAndTwitchIrc();
    void checksumAndReleaseBodyParsing();
    void wbiKeyUtc8Freshness();
    void dpapiAuthPersistence();
    void guestBuvidAndWbiPersistence();
    void danmakuSchedulerAndRenderer();
    void danmakuRendererCacheEvictionNoUaf();
};

void OnlineStreamTests::urlClassification() {
        // Bilibili VOD (BV + ?p=2)
        auto c = classifyOnlineUrl(QStringLiteral("https://www.bilibili.com/video/BV1xx411c7mD/?p=2#reply"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::BilibiliVideo);
        QCOMPARE(c.videoId, QStringLiteral("BV1xx411c7mD"));
        QCOMPARE(c.pageIndex, 2);
        QVERIFY(!c.isLive);

        // Bilibili VOD (av)
        c = classifyOnlineUrl(QStringLiteral("https://bilibili.com/video/av170001"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::BilibiliVideo);
        QCOMPARE(c.videoId, QStringLiteral("av170001"));

        // Bilibili short link
        c = classifyOnlineUrl(QStringLiteral("https://b23.tv/abc123XYZ"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::BilibiliVideo);
        QVERIFY(c.isShortLink);

        // Bilibili Bangumi (ep & ss)
        c = classifyOnlineUrl(QStringLiteral("https://www.bilibili.com/bangumi/play/ep123456"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::BilibiliBangumi);
        QCOMPARE(c.videoId, QStringLiteral("ep123456"));

        c = classifyOnlineUrl(QStringLiteral("https://www.bilibili.com/bangumi/play/ss7890"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::BilibiliBangumi);
        QCOMPARE(c.videoId, QStringLiteral("ss7890"));

        // Bilibili Live
        c = classifyOnlineUrl(QStringLiteral("https://live.bilibili.com/blanc/21452505?liteVersion=true"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::BilibiliLive);
        QCOMPARE(c.videoId, QStringLiteral("21452505"));
        QVERIFY(c.isLive);

        // YouTube watch / youtu.be / shorts / live
        c = classifyOnlineUrl(QStringLiteral("https://www.youtube.com/watch?v=dQw4w9WgXcQ&t=42s"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::YouTube);
        QCOMPARE(c.videoId, QStringLiteral("dQw4w9WgXcQ"));

        c = classifyOnlineUrl(QStringLiteral("https://youtu.be/dQw4w9WgXcQ"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::YouTube);
        QCOMPARE(c.videoId, QStringLiteral("dQw4w9WgXcQ"));

        c = classifyOnlineUrl(QStringLiteral("https://m.youtube.com/shorts/abcDEF12345"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::YouTube);
        QCOMPARE(c.videoId, QStringLiteral("abcDEF12345"));

        c = classifyOnlineUrl(QStringLiteral("https://www.youtube.com/live/LiveId98765"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::YouTube);
        QVERIFY(c.isLive);

        // Twitch Live / VOD / Clip
        c = classifyOnlineUrl(QStringLiteral("https://www.twitch.tv/shroud"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::TwitchLive);
        QCOMPARE(c.videoId, QStringLiteral("shroud"));
        QVERIFY(c.isLive);

        c = classifyOnlineUrl(QStringLiteral("https://www.twitch.tv/videos/2199988877"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::TwitchVod);
        QCOMPARE(c.videoId, QStringLiteral("2199988877"));
        QVERIFY(!c.isLive);

        c = classifyOnlineUrl(QStringLiteral("https://clips.twitch.tv/FunnyClipSlug"));
        QVERIFY(c.supported());
        QCOMPARE(c.platform, OnlineStreamPlatform::TwitchVod);
        QVERIFY(c.isClip);

        // Rejections: reserved Twitch path, non-http(s), embedded userInfo, plain stream
        QVERIFY(!classifyOnlineUrl(QStringLiteral("https://www.twitch.tv/directory")).supported());
        QVERIFY(!classifyOnlineUrl(QStringLiteral("file:///C:/video.mp4")).supported());
        QVERIFY(!classifyOnlineUrl(QStringLiteral("javascript:alert(1)")).supported());
        QVERIFY(!classifyOnlineUrl(QStringLiteral("https://user:pass@www.youtube.com/watch?v=dQw4w9WgXcQ")).supported());
        QVERIFY(!classifyOnlineUrl(QStringLiteral("https://example.com/movie.mkv")).supported());
    }

void OnlineStreamTests::headerSanitizationAndRedaction() {
        QCOMPARE(sanitizeHeaderName(QStringLiteral("Re\r\nferer:")), QStringLiteral("Referer"));
        QCOMPARE(sanitizeHeaderValue(QStringLiteral("https://www.bilibili.com/\r\nX-Injected: evil")),
                 QStringLiteral("https://www.bilibili.com/X-Injected: evil"));

        QMap<QString, QString> hdrs;
        hdrs.insert(QStringLiteral("User-Agent"), QStringLiteral("TestUA/1.0\r\nBad"));
        hdrs.insert(QStringLiteral("Referer"), QStringLiteral("https://www.bilibili.com/"));
        hdrs.insert(QStringLiteral("Origin"), QStringLiteral("https://www.bilibili.com"));
        QString ua;
        const QString formatted = formatFfmpegHeaders(hdrs, &ua);
        QCOMPARE(ua, QStringLiteral("TestUA/1.0Bad"));
        QVERIFY(formatted.contains(QStringLiteral("Referer: https://www.bilibili.com/\r\n")));
        QVERIFY(!formatted.contains(QStringLiteral("User-Agent")));

        const QString redacted = redactUrlForLog(
            QStringLiteral("https://user:secret@upos-sz.bilivideo.com/v1/stream.m4s?sign=TOPSECRET&deadline=123"));
        QVERIFY(!redacted.contains(QStringLiteral("secret")));
        QVERIFY(!redacted.contains(QStringLiteral("TOPSECRET")));
        QCOMPARE(redacted, QStringLiteral("https://upos-sz.bilivideo.com/v1/stream.m4s"));
    }

void OnlineStreamTests::wbiSigning() {
        const QString imgKey = extractWbiKeyFromUrl(
            QStringLiteral("https://i0.hdslb.com/bfs/wbi/7cd084941338484aae1ad9425b84077c.png"));
        const QString subKey = extractWbiKeyFromUrl(
            QStringLiteral("https://i0.hdslb.com/bfs/wbi/4932caff0ff746eab6f01bf08b70ac45.png"));
        QCOMPARE(imgKey, QStringLiteral("7cd084941338484aae1ad9425b84077c"));
        QCOMPARE(subKey, QStringLiteral("4932caff0ff746eab6f01bf08b70ac45"));

        const QString mixin = computeWbiMixinKey(imgKey, subKey);
        QCOMPARE(mixin.size(), 32);
        QCOMPARE(mixin, QStringLiteral("ea1db124af3c7062474693fa704f4ff8"));

        QMap<QString, QString> params;
        params.insert(QStringLiteral("bvid"), QStringLiteral("BV1xx411c7mD"));
        params.insert(QStringLiteral("cid"), QStringLiteral("123456"));
        params.insert(QStringLiteral("fnval"), QStringLiteral("4048"));
        const QString signedQuery = signWbiQuery(params, imgKey, subKey, 1700000000);
        const QString expectedBase = QStringLiteral("bvid=BV1xx411c7mD&cid=123456&fnval=4048&wts=1700000000");
        const QString expectedRid = QString::fromLatin1(
            QCryptographicHash::hash((expectedBase + mixin).toUtf8(), QCryptographicHash::Md5).toHex());
        QCOMPARE(signedQuery, expectedBase + QStringLiteral("&w_rid=") + expectedRid);
    }

void OnlineStreamTests::bilibiliDashParsingAndUposPreference() {
        // Verify upos-over-mcdn ranking directly
        const QString chosen = selectBestBiliCdnUrl(
            QStringLiteral("https://xy123x45x67x89xy.mcdn.bilivideo.cn:4483/v1/resource/test.m4s"),
            {
                QStringLiteral("https://cn-sh-ct-01.bilivideo.com/upgcxcode/test.m4s"),
                QStringLiteral("https://upos-sz-mirrorcos.bilivideo.com/upgcxcode/test.m4s"),
            });
        QVERIFY(chosen.contains(QStringLiteral("upos-sz-mirrorcos.bilivideo.com")));

        // Full DASH payload with DoVi, HDR, 4K, 1080P60 + FLAC audio
        const QByteArray dashJson = R"json({
          "code": 0,
          "data": {
            "dash": {
              "video": [
                {
                  "id": 32, "width": 852, "height": 480, "frameRate": "30", "bandwidth": 600000,
                  "codecs": "avc1.64001f",
                  "baseUrl": "https://upos-sz-mirrorhw.bilivideo.com/480.m4s"
                },
                {
                  "id": 120, "width": 3840, "height": 2160, "frameRate": "60", "bandwidth": 12000000,
                  "codecs": "hev1.1.6.L153.90",
                  "baseUrl": "https://123.mcdn.bilivideo.cn/4k.m4s",
                  "backupUrl": ["https://upos-sz-mirrorcos.bilivideo.com/4k-upos.m4s"]
                },
                {
                  "id": 125, "width": 3840, "height": 2160, "frameRate": "60", "bandwidth": 15000000,
                  "codecs": "hev1.2.4.L153.90",
                  "baseUrl": "https://upos-sz-mirrorcos.bilivideo.com/hdr.m4s"
                },
                {
                  "id": 126, "width": 3840, "height": 2160, "frameRate": "60", "bandwidth": 18000000,
                  "codecs": "dvh1.05.06",
                  "baseUrl": "https://upos-sz-mirrorcos.bilivideo.com/dovi.m4s"
                }
              ],
              "audio": [
                {"id": 30216, "bandwidth": 64000, "codecs": "mp4a.40.2", "baseUrl": "https://upos-sz.bilivideo.com/a64.m4s"},
                {"id": 30280, "bandwidth": 192000, "codecs": "mp4a.40.2", "baseUrl": "https://upos-sz.bilivideo.com/a192.m4s"}
              ],
              "flac": {
                "display": true,
                "audio": {
                  "id": 30251, "bandwidth": 960000, "codecs": "fLaC",
                  "baseUrl": "https://upos-sz-mirrorcos.bilivideo.com/hi-res.flac"
                }
              }
            }
          }
        })json";

        const auto res = parseBilibiliDashPlayurl(
            dashJson, QStringLiteral("https://www.bilibili.com/video/BV1test"),
            QStringLiteral("4K Demo"), QStringLiteral("Creator"), 100, 200, 120.0, true);
        QVERIFY(res.ok);
        QCOMPARE(res.qualities.size(), 4);
        // Ordered highest quality first: DoVi (126) -> HDR (125) -> 4K (120) -> 480P (32)
        QCOMPARE(res.qualities[0].qn, 126);
        QVERIFY(res.qualities[0].dolbyVision);
        QCOMPARE(res.qualities[1].qn, 125);
        QVERIFY(res.qualities[1].hdr);
        QCOMPARE(res.qualities[2].qn, 120);
        // 4K picked upos backup over mcdn baseUrl!
        QCOMPARE(res.qualities[2].videoUrl, QStringLiteral("https://upos-sz-mirrorcos.bilivideo.com/4k-upos.m4s"));
        // Paired FLAC audio!
        QCOMPARE(res.qualities[0].audioUrl, QStringLiteral("https://upos-sz-mirrorcos.bilivideo.com/hi-res.flac"));
        QVERIFY(res.requestHeaders.contains(QStringLiteral("Referer: https://www.bilibili.com/\r\n")));
        QVERIFY(res.notice.isEmpty());

        // Guest capped at 480P triggers helpful notice
        const QByteArray guestJson = R"json({
          "code": 0,
          "data": {
            "dash": {
              "video": [{"id": 32, "width": 852, "height": 480, "frameRate": "30", "bandwidth": 600000, "codecs": "avc1", "baseUrl": "https://upos-sz.bilivideo.com/480.m4s"}],
              "audio": [{"id": 30216, "bandwidth": 64000, "codecs": "mp4a.40.2", "baseUrl": "https://upos-sz.bilivideo.com/a.m4s"}]
            }
          }
        })json";
        const auto guestRes = parseBilibiliDashPlayurl(
            guestJson, QStringLiteral("https://www.bilibili.com/video/BV1guest"),
            QStringLiteral("Guest Demo"), QStringLiteral("Author"), 1, 2, 60.0, false);
        QVERIFY(guestRes.ok);
        QVERIFY(!guestRes.notice.isEmpty());
    }

void OnlineStreamTests::bilibiliLiveParsing() {
        const QByteArray liveJson = R"json({
          "code": 0,
          "data": {
            "live_status": 1,
            "playurl_info": {
              "playurl": {
                "g_qn_desc": [
                  {"qn": 10000, "desc": "原画"},
                  {"qn": 400, "desc": "蓝光"}
                ],
                "stream": [
                  {
                    "protocol_name": "http_hls",
                    "format": [
                      {
                        "format_name": "fmp4",
                        "codec": [
                          {
                            "codec_name": "hevc",
                            "current_qn": 10000,
                            "base_url": "/live-bvc/123/live.m3u8",
                            "url_info": [{"host": "https://d1--cn-gotcha01.bilivideo.com", "extra": "?expires=999"}]
                          }
                        ]
                      }
                    ]
                  }
                ]
              }
            }
          }
        })json";

        const auto res = parseBilibiliLivePlayInfo(
            liveJson, QStringLiteral("https://live.bilibili.com/21452505"), 21452505,
            QStringLiteral("Test Stream"), QStringLiteral("Streamer"));
        QVERIFY(res.ok);
        QVERIFY(res.isLive);
        QCOMPARE(res.qualities.size(), 1);
        QCOMPARE(res.qualities[0].qn, 10000);
        QCOMPARE(res.qualities[0].videoUrl,
                 QStringLiteral("https://d1--cn-gotcha01.bilivideo.com/live-bvc/123/live.m3u8?expires=999"));
    }

void OnlineStreamTests::bilibiliBccToSrt() {
        const QByteArray bcc = R"json({
          "Stroke": "none",
          "body": [
            {"from": 1.25, "to": 3.5, "content": "Hello\n你好世界"},
            {"from": 65.005, "to": 68.999, "content": "Second line"}
          ]
        })json";
        const QString srt = convertBilibiliBccToSrt(bcc);
        QVERIFY(srt.contains(QStringLiteral("1\n00:00:01,250 --> 00:00:03,500\nHello\n你好世界")));
        QVERIFY(srt.contains(QStringLiteral("2\n00:01:05,005 --> 00:01:08,999\nSecond line")));

        // Lowercase "stroke" variant
        const QByteArray bccLower = R"json({"stroke":"none","body":[{"from":0.0,"to":1.0,"content":"Line 1"}]})json";
        QVERIFY(convertBilibiliBccToSrt(bccLower).contains(QStringLiteral("00:00:00,000 --> 00:00:01,000\nLine 1")));
    }

void OnlineStreamTests::bilibiliProtobufDanmakuSeg() {
        QByteArray reply;
        const QByteArray e1 = encodeDanmakuElem(12500, 1, 25, 0xFF6600u, QStringLiteral("前方高能！"), 8);
        const QByteArray e2 = encodeDanmakuElem(3200, 5, 28, 0x00FF88u, QStringLiteral("顶部弹幕"), 5);
        appendTag(reply, 1, 2); appendVarint(reply, uint64_t(e1.size())); reply.append(e1);
        appendTag(reply, 1, 2); appendVarint(reply, uint64_t(e2.size())); reply.append(e2);

        const auto items = parseBilibiliDanmakuSeg(reply);
        QCOMPARE(items.size(), 2);
        // Sorted chronologically by progressMs
        QCOMPARE(items[0].progressMs, 3200);
        QCOMPARE(items[0].mode, 5);
        QCOMPARE(items[0].colorRgb, 0x00FF88u);
        QCOMPARE(items[0].text, QStringLiteral("顶部弹幕"));
        QCOMPARE(items[0].weight, 5);
        QCOMPARE(items[1].progressMs, 12500);
        QCOMPARE(items[1].mode, 1);
        QCOMPARE(items[1].colorRgb, 0xFF6600u);
        QCOMPARE(items[1].text, QStringLiteral("前方高能！"));
        QCOMPARE(items[1].weight, 8);

        // Truncated/corrupt payload must never crash
        const auto bad = parseBilibiliDanmakuSeg(QByteArray("\x0A\x7F\x01\x02", 4));
        QVERIFY(bad.isEmpty());
    }

void OnlineStreamTests::bilibiliLivePacketAndZlib() {
        const QByteArray danmuJson = R"json({
          "cmd": "DANMU_MSG",
          "info": [
            [0, 1, 25, 16776960, 1700000000],
            "直播画面太清晰了！",
            [12345, "ViewerA"]
          ]
        })json";
        const QByteArray innerPkt = buildBilibiliLivePacket(5u, danmuJson, 0u);
        const QByteArray compressed = compressZlib(innerPkt);
        QVERIFY(!compressed.isEmpty());
        const QByteArray outerFrame = buildBilibiliLivePacket(5u, compressed, 2u);

        const auto items = parseBilibiliLivePacket(outerFrame);
        QCOMPARE(items.size(), 1);
        QCOMPARE(items[0].text, QStringLiteral("直播画面太清晰了！"));
        QCOMPARE(items[0].sender, QStringLiteral("ViewerA"));
        QCOMPARE(items[0].colorRgb, 16776960u);
        QVERIFY(items[0].isLiveChat);
    }

void OnlineStreamTests::qrCodeEncoder() {
        const QString url = QStringLiteral(
            "https://passport.bilibili.com/h5-app/passport/login/scan?navhide=1&qrcode_key=1234567890abcdef1234567890abcdef");
        const auto matrix = encodeQrCode(url.toUtf8());
        QVERIFY(matrix.valid());
        QVERIFY(matrix.size >= 29);
        // Verify 7x7 finder pattern outer rings at top-left, top-right, bottom-left
        QVERIFY(matrix.at(0, 0) && matrix.at(6, 0) && matrix.at(0, 6) && matrix.at(3, 3) && !matrix.at(1, 1));
        QVERIFY(matrix.at(matrix.size - 1, 0) && matrix.at(matrix.size - 4, 3));
        QVERIFY(matrix.at(0, matrix.size - 1) && matrix.at(3, matrix.size - 4));

        const QString dataUri = renderQrDataUri(url, 4, 4);
        QVERIFY(dataUri.startsWith(QStringLiteral("data:image/png;base64,")));
        const QByteArray pngBytes = QByteArray::fromBase64(dataUri.mid(22).toLatin1());
        QImage decoded;
        QVERIFY(decoded.loadFromData(pngBytes, "PNG"));
        QCOMPARE(decoded.width(), (matrix.size + 8) * 4);
        QCOMPARE(decoded.height(), (matrix.size + 8) * 4);
    }

void OnlineStreamTests::ytDlpJsonParsing() {
        const QByteArray ytJson = R"json({
          "title": "4K HDR Nature Demo",
          "uploader": "DemoChannel",
          "duration": 245.5,
          "is_live": false,
          "http_headers": {
            "User-Agent": "Mozilla/5.0\r\nInjected",
            "Accept-Language": "en-US"
          },
          "formats": [
            {
              "format_id": "251", "url": "https://rr1.googlevideo.com/audio-opus",
              "vcodec": "none", "acodec": "opus", "abr": 160
            },
            {
              "format_id": "140", "url": "https://rr1.googlevideo.com/audio-aac",
              "vcodec": "none", "acodec": "mp4a.40.2", "abr": 128
            },
            {
              "format_id": "137", "url": "https://rr1.googlevideo.com/1080p",
              "width": 1920, "height": 1080, "fps": 60, "vcodec": "avc1.64002a", "acodec": "none", "tbr": 4500
            },
            {
              "format_id": "313", "url": "https://rr1.googlevideo.com/4k-vp9",
              "width": 3840, "height": 2160, "fps": 60, "vcodec": "vp9", "acodec": "none", "tbr": 18000
            },
            {
              "format_id": "701", "url": "https://rr1.googlevideo.com/4k-av1-hdr",
              "width": 3840, "height": 2160, "fps": 60, "vcodec": "av01.0.13M.10", "acodec": "none",
              "dynamic_range": "HDR10", "tbr": 22000
            }
          ],
          "subtitles": {
            "zh-CN": [{"ext": "vtt", "url": "https://www.youtube.com/api/timedtext?lang=zh-CN", "name": "中文（简体）"}],
            "en": [{"ext": "vtt", "url": "https://www.youtube.com/api/timedtext?lang=en", "name": "English"}]
          }
        })json";

        const auto res = parseYtDlpJson(ytJson, QStringLiteral("https://www.youtube.com/watch?v=demo123"));
        QVERIFY(res.ok);
        QCOMPARE(res.title, QStringLiteral("4K HDR Nature Demo"));
        QVERIFY(res.qualities.size() >= 2);
        // Top quality is 2160p HDR AV1 paired with best Opus audio!
        QCOMPARE(res.qualities[0].height, 2160);
        QVERIFY(res.qualities[0].hdr);
        QCOMPARE(res.qualities[0].videoCodec, QStringLiteral("AV1"));
        QCOMPARE(res.qualities[0].audioUrl, QStringLiteral("https://rr1.googlevideo.com/audio-opus"));
        QCOMPARE(res.userAgent, QStringLiteral("Mozilla/5.0Injected"));
        QVERIFY(!res.requestHeaders.contains(QStringLiteral("User-Agent")));
        QCOMPARE(res.subtitles.size(), 2);
    }

void OnlineStreamTests::streamlinkAndTwitchIrc() {
        const QByteArray slJson = R"json({
          "streams": {
            "audio_only": {"type": "hls"},
            "720p60": {"type": "hls"},
            "1080p60": {"type": "hls"},
            "1440p60": {"type": "hls"},
            "best": {"type": "hls"},
            "worst": {"type": "hls"}
          }
        })json";
        const auto quals = parseStreamlinkJson(slJson, QStringLiteral("https://www.twitch.tv/shroud"));
        QCOMPARE(quals.size(), 3);
        QCOMPARE(quals[0].formatId, QStringLiteral("1440p60"));
        QCOMPARE(quals[1].formatId, QStringLiteral("1080p60"));
        QCOMPARE(quals[2].formatId, QStringLiteral("720p60"));

        DanmakuItem chat;
        const QString irc = QStringLiteral(
            "@badge-info=;color=#FF4500;display-name=Alice :alice!alice@alice.tmi.twitch.tv PRIVMSG #shroud :Insane shot!");
        QVERIFY(parseTwitchIrcLine(irc, chat));
        QVERIFY(chat.isLiveChat);
        QCOMPARE(chat.sender, QStringLiteral("Alice"));
        QCOMPARE(chat.text, QStringLiteral("Insane shot!"));
        QCOMPARE(chat.colorRgb, 0xFF4500u);
    }

void OnlineStreamTests::dpapiAuthPersistence() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("online-auth.v1.json"));

        OnlineAuthState saved;
        saved.loggedIn = true;
        saved.sessData = QStringLiteral("SUPER_SECRET_SESSDATA_VALUE");
        saved.biliJct = QStringLiteral("SECRET_CSRF_TOKEN");
        saved.dedeUserId = QStringLiteral("987654321");
        saved.buvid3 = QStringLiteral("BUVID-TEST-001");
        saved.username = QStringLiteral("TestUser");
        saved.isVip = true;
        saved.vipLabel = QStringLiteral("年度大会员");
        saved.wbiImgKey = QStringLiteral("img123");
        saved.wbiSubKey = QStringLiteral("sub456");
        saved.wbiFetchedEpochSec = 1700001234;

        QVERIFY(saveOnlineAuth(path, saved));

        // Verify zero plaintext cookies on disk!
        {
            QFile rawFile(path);
            QVERIFY(rawFile.open(QIODevice::ReadOnly));
            const QByteArray raw = rawFile.readAll();
            QVERIFY(!raw.contains("SUPER_SECRET_SESSDATA_VALUE"));
            QVERIFY(!raw.contains("SECRET_CSRF_TOKEN"));
            QVERIFY(!raw.contains("TestUser"));
            QVERIFY(raw.contains("\"protected\""));
        }

        OnlineAuthState loaded;
        QVERIFY(loadOnlineAuth(path, loaded));
        QVERIFY(loaded.loggedIn);
        QCOMPARE(loaded.sessData, saved.sessData);
        QCOMPARE(loaded.biliJct, saved.biliJct);
        QCOMPARE(loaded.dedeUserId, saved.dedeUserId);
        QCOMPARE(loaded.username, saved.username);
        QCOMPARE(loaded.isVip, true);
        QCOMPARE(loaded.wbiImgKey, saved.wbiImgKey);

        QVERIFY(clearOnlineAuth(path));
        QVERIFY(!QFile::exists(path));
    }

void OnlineStreamTests::danmakuSchedulerAndRenderer() {
        DanmakuScheduler sched;
        DanmakuConfig cfg;
        cfg.enabled = true;
        cfg.opacity = 0.85;
        cfg.areaFraction = 0.50;
        cfg.speedMultiplier = 1.0;
        sched.setConfig(cfg);

        QVector<DanmakuItem> vod;
        for (int k = 0; k < 5; ++k) {
            DanmakuItem it;
            it.progressMs = 1000 + k * 20;
            it.mode = 1;
            it.colorRgb = 0xFFFFFFu;
            it.text = QStringLiteral("滚动弹幕测试 #%1").arg(k);
            vod.push_back(it);
        }
        DanmakuItem topIt;
        topIt.progressMs = 1050;
        topIt.mode = 5;
        topIt.colorRgb = 0xFFE000u;
        topIt.text = QStringLiteral("顶部固定字幕");
        vod.push_back(topIt);

        sched.setVodItems(vod);
        sched.step(1200, 1280, 720);
        QCOMPARE(int(sched.scrollItems().size()), 5);
        QCOMPARE(int(sched.topItems().size()), 1);

        // Simultaneous scroll items must be placed on distinct lanes (non-overlapping)!
        QSet<int> lanes;
        for (const auto& active : sched.scrollItems()) lanes.insert(active.lane);
        QCOMPARE(lanes.size(), 5);

        // Live chat push
        DanmakuItem chat;
        chat.isLiveChat = true;
        chat.sender = QStringLiteral("Alice");
        chat.text = QStringLiteral("GG!");
        chat.colorRgb = 0x66CCFFu;
        sched.pushLiveItem(chat, 1200);
        sched.step(1300, 1280, 720);
        QCOMPARE(int(sched.liveChatItems().size()), 1);

        // Render compact premultiplied RGBA8 GpuOverlayImage
        DanmakuOverlayRenderer renderer;
        auto img = renderer.render(3840, 2160, sched, 0.85);
        QVERIFY(img != nullptr);
        QVERIFY(img->valid());
        QCOMPARE(img->format, veyra::engine::OverlayPixelFormat::Rgba8Premultiplied);
        QVERIFY(img->canvasWidth > 0 && img->canvasWidth <= 1280);
        QVERIFY(img->canvasHeight > 0 && img->canvasHeight <= 720);
        QVERIFY(img->rectW > 0 && img->rectW <= img->canvasWidth);
        QVERIFY(img->rectH > 0 && img->rectH <= img->canvasHeight);
        QVERIFY(!img->pixels.empty());

        bool hasVisiblePixel = false;
        for (size_t idx = 3; idx < img->pixels.size(); idx += 4) {
            if (img->pixels[idx] > 0) {
                hasVisiblePixel = true;
                break;
            }
        }
        QVERIFY(hasVisiblePixel);
    }

void OnlineStreamTests::ytDlpFilteringAudioRankingAndLiveMuxed() {
        // 1. Reject DRM / SABR / http_dash_segments / mhtml / images; prefer original audio over higher-bitrate dubbed;
        //    preserve per-format User-Agent & headers and pair matching-UA audio.
        const QByteArray ytVod = R"json({
          "title": "Multi-Audio HDR Test",
          "is_live": false,
          "http_headers": { "User-Agent": "RootUA/1.0" },
          "formats": [
            {
              "format_id": "sb0", "url": "https://i.ytimg.com/sb.mhtml",
              "protocol": "mhtml", "vcodec": "images", "acodec": "none", "ext": "mhtml", "height": 180
            },
            {
              "format_id": "drm4k", "url": "https://rr1.googlevideo.com/drm",
              "width": 3840, "height": 2160, "fps": 60, "vcodec": "av01", "acodec": "none",
              "has_drm": true, "tbr": 25000
            },
            {
              "format_id": "sabr4k", "url": "https://rr1.googlevideo.com/sabr",
              "width": 3840, "height": 2160, "fps": 60, "vcodec": "av01", "acodec": "none",
              "protocol": "sabr", "tbr": 24000
            },
            {
              "format_id": "dashseg4k", "url": "https://rr1.googlevideo.com/dashseg",
              "width": 3840, "height": 2160, "fps": 60, "vcodec": "vp9", "acodec": "none",
              "protocol": "http_dash_segments", "tbr": 20000
            },
            {
              "format_id": "251-dub", "url": "https://rr1.googlevideo.com/audio-dubbed-hi",
              "vcodec": "none", "acodec": "opus", "abr": 256,
              "format_note": "Spanish (auto-dubbed)", "language_preference": -10,
              "http_headers": { "User-Agent": "AndroidUA/2.0" }
            },
            {
              "format_id": "251-desc", "url": "https://rr1.googlevideo.com/audio-desc",
              "vcodec": "none", "acodec": "opus", "abr": 256,
              "format_note": "English (descriptive)", "language_preference": 0,
              "http_headers": { "User-Agent": "AndroidUA/2.0" }
            },
            {
              "format_id": "140-orig", "url": "https://rr1.googlevideo.com/audio-original",
              "vcodec": "none", "acodec": "mp4a.40.2", "abr": 128,
              "format_note": "English (original)", "language_preference": 10,
              "http_headers": { "User-Agent": "AndroidUA/2.0" }
            },
            {
              "format_id": "137-ok", "url": "https://rr1.googlevideo.com/1080p",
              "width": 1920, "height": 1080, "fps": 60, "vcodec": "avc1.64002a", "acodec": "none",
              "tbr": 5000, "http_headers": { "User-Agent": "AndroidUA/2.0", "X-Client": "android" }
            }
          ]
        })json";

        const auto vodRes = parseYtDlpJson(ytVod, QStringLiteral("https://www.youtube.com/watch?v=test123"));
        QVERIFY(vodRes.ok);
        QCOMPARE(vodRes.qualities.size(), 1);
        QCOMPARE(vodRes.qualities[0].formatId, QStringLiteral("137-ok"));
        // Original audio selected despite lower abr than dubbed/descriptive!
        QCOMPARE(vodRes.qualities[0].audioUrl, QStringLiteral("https://rr1.googlevideo.com/audio-original"));
        QCOMPARE(vodRes.qualities[0].userAgent, QStringLiteral("AndroidUA/2.0"));
        QVERIFY(vodRes.qualities[0].requestHeaders.contains(QStringLiteral("X-Client: android")));

        // 2. YouTube Live prefers muxed HLS over split video-only HLS at same or lower resolution.
        const QByteArray ytLive = R"json({
          "title": "Live Stream",
          "is_live": true,
          "formats": [
            {
              "format_id": "234", "url": "https://manifest.googlevideo.com/audio.m3u8",
              "vcodec": "none", "acodec": "mp4a.40.2", "abr": 128, "protocol": "m3u8_native"
            },
            {
              "format_id": "301-split", "url": "https://manifest.googlevideo.com/1080p-video-only.m3u8",
              "width": 1920, "height": 1080, "fps": 60, "vcodec": "avc1.64002a", "acodec": "none",
              "protocol": "m3u8_native", "tbr": 6000
            },
            {
              "format_id": "96-muxed", "url": "https://manifest.googlevideo.com/1080p-muxed.m3u8",
              "width": 1920, "height": 1080, "fps": 60, "vcodec": "avc1.64002a", "acodec": "mp4a.40.2",
              "protocol": "m3u8_native", "tbr": 5500
            }
          ]
        })json";
        const auto liveRes = parseYtDlpJson(ytLive, QStringLiteral("https://www.youtube.com/live/live123"));
        QVERIFY(liveRes.ok);
        QVERIFY(liveRes.isLive);
        QCOMPARE(liveRes.qualities.size(), 1);
        QCOMPARE(liveRes.qualities[0].formatId, QStringLiteral("96-muxed"));
        QVERIFY(liveRes.qualities[0].audioUrl.isEmpty());
    }

void OnlineStreamTests::ytDlpSameTierFallbacksAndHlsAudio() {
        // Real-world YouTube 4K60 HDR shape (tO01J-M3g0U): direct AV1 (701), direct VP9.2 (337),
        // and visionos m3u8_native HLS VP9.2 HDR10 (642), plus direct Opus (251) and HLS audio (234)
        // whose `acodec` is null and `audio_ext` is "mp4".
        const QByteArray ytHdr = R"json({
          "title": "4K60 HDR Multi-Variant Demo",
          "is_live": false,
          "http_headers": { "User-Agent": "Mozilla/5.0" },
          "formats": [
            {
              "format_id": "233", "url": "https://manifest.googlevideo.com/audio-low.m3u8",
              "protocol": "m3u8_native", "vcodec": "none", "acodec": null, "audio_ext": "mp4",
              "resolution": "audio only", "format_note": "Default, low"
            },
            {
              "format_id": "234", "url": "https://manifest.googlevideo.com/audio-high.m3u8",
              "protocol": "m3u8_native", "vcodec": "none", "acodec": null, "audio_ext": "mp4",
              "resolution": "audio only", "format_note": "Default, high"
            },
            {
              "format_id": "251", "url": "https://rr1.googlevideo.com/audio-opus",
              "protocol": "https", "vcodec": "none", "acodec": "opus", "abr": 128
            },
            {
              "format_id": "642", "url": "https://manifest.googlevideo.com/4k60-hdr.m3u8",
              "protocol": "m3u8_native", "width": 3840, "height": 2160, "fps": 60,
              "vcodec": "vp09.02.51.10", "acodec": "none", "dynamic_range": "HDR10", "tbr": 31764
            },
            {
              "format_id": "337", "url": "https://rr1.googlevideo.com/4k60-vp9-hdr",
              "protocol": "https", "width": 3840, "height": 2160, "fps": 60,
              "vcodec": "vp9.2", "acodec": "none", "dynamic_range": "HDR10", "tbr": 28880
            },
            {
              "format_id": "701", "url": "https://rr1.googlevideo.com/4k60-av1-hdr",
              "protocol": "https", "width": 3840, "height": 2160, "fps": 60,
              "vcodec": "av01.0.13M.10", "acodec": "none", "dynamic_range": "HDR10", "tbr": 24828
            }
          ]
        })json";

        const auto res = parseYtDlpJson(ytHdr, QStringLiteral("https://www.youtube.com/watch?v=tO01J-M3g0U"));
        QVERIFY(res.ok);
        QCOMPARE(res.qualities.size(), 1);
        const auto& top = res.qualities[0];
        // Primary: direct AV1 701 paired with direct Opus 251.
        QCOMPARE(top.formatId, QStringLiteral("701"));
        QCOMPARE(top.videoCodec, QStringLiteral("AV1"));
        QCOMPARE(top.audioUrl, QStringLiteral("https://rr1.googlevideo.com/audio-opus"));
        // Same-tier fallbacks ordered: direct VP9.2 (337) first, then m3u8_native HLS (642) paired with HLS audio (234).
        QCOMPARE(top.fallbacks.size(), 2);
        QCOMPARE(top.fallbacks[0].formatId, QStringLiteral("337"));
        QCOMPARE(top.fallbacks[0].isHls, false);
        QCOMPARE(top.fallbacks[0].audioUrl, QStringLiteral("https://rr1.googlevideo.com/audio-opus"));
        QCOMPARE(top.fallbacks[1].formatId, QStringLiteral("642"));
        QCOMPARE(top.fallbacks[1].isHls, true);
        QCOMPARE(top.fallbacks[1].videoUrl, QStringLiteral("https://manifest.googlevideo.com/4k60-hdr.m3u8"));
        QCOMPARE(top.fallbacks[1].audioUrl, QStringLiteral("https://manifest.googlevideo.com/audio-high.m3u8"));
    }

void OnlineStreamTests::bilibiliSameTierFallbackVariants() {
        const QByteArray json = R"json({
          "code": 0,
          "data": {
            "dash": {
              "video": [
                {
                  "id": 120, "codecid": 12, "width": 3840, "height": 2160, "frameRate": "60", "bandwidth": 12000000,
                  "codecs": "hev1.1.6.L153.90",
                  "baseUrl": "https://upos-sz-mirrorcos.bilivideo.com/4k-hevc-1.m4s",
                  "backupUrl": ["https://upos-sz-mirrorhw.bilivideo.com/4k-hevc-2.m4s"]
                },
                {
                  "id": 120, "codecid": 7, "width": 3840, "height": 2160, "frameRate": "60", "bandwidth": 14000000,
                  "codecs": "avc1.640033",
                  "baseUrl": "https://upos-sz-mirrorcos.bilivideo.com/4k-avc.m4s"
                }
              ],
              "audio": [
                {"id": 30280, "bandwidth": 192000, "codecs": "mp4a.40.2", "baseUrl": "https://upos-sz.bilivideo.com/a192.m4s"}
              ]
            }
          }
        })json";
        const auto res = parseBilibiliDashPlayurl(
            json, QStringLiteral("https://www.bilibili.com/video/BV1fbtest"),
            QStringLiteral("Bili Fallback"), QStringLiteral("UP"), 1, 2, 60.0, true);
        QVERIFY(res.ok);
        QCOMPARE(res.qualities.size(), 1);
        const auto& q = res.qualities[0];
        QCOMPARE(q.videoUrl, QStringLiteral("https://upos-sz-mirrorcos.bilivideo.com/4k-hevc-1.m4s"));
        QCOMPARE(q.fallbacks.size(), 2);
        QCOMPARE(q.fallbacks[0].videoUrl, QStringLiteral("https://upos-sz-mirrorhw.bilivideo.com/4k-hevc-2.m4s"));
        QCOMPARE(q.fallbacks[1].videoUrl, QStringLiteral("https://upos-sz-mirrorcos.bilivideo.com/4k-avc.m4s"));
        QCOMPARE(q.fallbacks[1].videoCodec, QStringLiteral("H.264"));
    }

void OnlineStreamTests::onlineDirectStreamBufferPlan() {
        NetworkSettings plainVod;
        plainVod.level = NetworkBufferLevel::Auto;
        plainVod.startupPrebufferSeconds = -1;
        plainVod.onlineDirectStream = false;
        const auto plainPlan = networkBufferPlan(plainVod, false);
        QCOMPARE(plainPlan.startSeconds, 3.0);
        QCOMPARE(plainPlan.aheadSeconds, 30.0);

        NetworkSettings onlineVod = plainVod;
        onlineVod.onlineDirectStream = true;
        onlineVod.fallbackEndpoints.push_back({L"https://example.invalid/fb.m3u8", {}, {}, {}, "642-hls"});
        // Per-open online fields must stay excluded from operator==.
        QVERIFY(onlineVod == plainVod);

        const auto onlinePlan = networkBufferPlan(onlineVod, false);
        QCOMPARE(onlinePlan.startSeconds, 1.0);
        QCOMPARE(onlinePlan.aheadSeconds, 30.0);
        QCOMPARE(onlinePlan.growSeconds, 120.0);
        QVERIFY(onlinePlan.holds);

        // Explicit user startup prebuffer override still wins.
        onlineVod.startupPrebufferSeconds = 4;
        QCOMPARE(networkBufferPlan(onlineVod, false).startSeconds, 4.0);
        // Non-Auto buffer level keeps its level's startSeconds.
        onlineVod.startupPrebufferSeconds = -1;
        onlineVod.level = NetworkBufferLevel::Medium;
        QCOMPARE(networkBufferPlan(onlineVod, false).startSeconds, 5.0);
    }

void OnlineStreamTests::guestBuvidAndWbiPersistence() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("online-auth-guest.v1.json"));

        OnlineAuthState guest;
        guest.loggedIn = false;
        guest.buvid3 = QStringLiteral("GUEST-BUVID3-XYZ");
        guest.wbiImgKey = QStringLiteral("7cd084941338484aae1ad9425b84077c");
        guest.wbiSubKey = QStringLiteral("4932caff0ff746eab6f01bf08b70ac45");
        guest.wbiFetchedEpochSec = 1798041000ll;
        QVERIFY(saveOnlineAuth(path, guest));

        OnlineAuthState loaded;
        QVERIFY(loadOnlineAuth(path, loaded));
        QVERIFY(!loaded.loggedIn);
        QVERIFY(!loaded.hasBilibiliSession());
        QCOMPARE(loaded.buvid3, guest.buvid3);
        QCOMPARE(loaded.wbiImgKey, guest.wbiImgKey);
        QCOMPARE(loaded.wbiSubKey, guest.wbiSubKey);
        QVERIFY(isBilibiliWbiKeyFresh(loaded, 1798041000ll + 60));
    }

void OnlineStreamTests::checksumAndReleaseBodyParsing() {
        const QString h1 = QStringLiteral("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
        const QString h2 = QStringLiteral("fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210");

        // 1. Standard sha256sum
        const QByteArray stdSums = (h1 + QStringLiteral("  yt-dlp_win.zip\n") +
                                    h2 + QStringLiteral(" *other.zip\n")).toUtf8();
        QCOMPARE(parseSha256ForAsset(stdSums, QStringLiteral("yt-dlp_win.zip")), h1);

        // 2. PowerShell Get-FileHash list format (Deno `.sha256sum`)
        const QByteArray psList = QStringLiteral(
            "Algorithm : SHA256\r\n"
            "Hash      : %1\r\n"
            "Path      : D:\\a\\deno\\deno-x86_64-pc-windows-msvc.zip\r\n").arg(h2.toUpper()).toUtf8();
        QCOMPARE(parseSha256ForAsset(psList, QStringLiteral("deno-x86_64-pc-windows-msvc.zip")), h2);

        // 3. Bare single-hash checksum file
        QCOMPARE(parseSha256ForAsset((h1 + QStringLiteral("\n")).toUtf8(), QStringLiteral("anything.zip")), h1);

        // 4. GitHub release markdown body table (streamlink/windows-builds)
        const QString body = QStringLiteral(
            "### Checksums\n"
            "| File | SHA256 |\n"
            "|---|---|\n"
            "| `streamlink-7.1.0-1-py312-x86_64.zip` | `%1` |\n").arg(h2.toUpper());
        QCOMPARE(extractSha256FromReleaseBody(body, QStringLiteral("streamlink-7.1.0-1-py312-x86_64.zip")), h2);
    }

void OnlineStreamTests::wbiKeyUtc8Freshness() {
        OnlineAuthState auth;
        auth.wbiImgKey = QStringLiteral("img");
        auth.wbiSubKey = QStringLiteral("sub");
        // 2026-12-23 23:50:00 UTC+8 == 2026-12-23 15:50:00 UTC
        const int64_t beforeMidnightUtc8 = 1798041000ll;
        auth.wbiFetchedEpochSec = beforeMidnightUtc8;
        // Same UTC+8 day (+5 min) -> fresh
        QVERIFY(isBilibiliWbiKeyFresh(auth, beforeMidnightUtc8 + 300));
        // Crossed UTC+8 midnight (+20 min = 00:10 UTC+8 next day) -> stale despite <12h!
        QVERIFY(!isBilibiliWbiKeyFresh(auth, beforeMidnightUtc8 + 1200));
    }

void OnlineStreamTests::danmakuRendererCacheEvictionNoUaf() {
        // Stress > kMaxCacheEntries (256) distinct danmaku items in a single render() call
        // to prove value-stored QImage DrawOps never dangle across QHash rehash/eviction.
        DanmakuScheduler sched;
        DanmakuConfig cfg;
        cfg.enabled = true;
        cfg.areaFraction = 1.0;
        sched.setConfig(cfg);
        QVector<DanmakuItem> many;
        many.reserve(300);
        for (int k = 0; k < 300; ++k) {
            DanmakuItem it;
            it.progressMs = 1000;
            it.mode = (k % 3 == 0) ? 5 : 1;
            it.colorRgb = uint32_t(0x102030u + k * 7);
            it.text = QStringLiteral("弹幕压力测试 #%1").arg(k);
            many.push_back(it);
        }
        sched.setVodItems(many);
        sched.step(1100, 1280, 720);

        DanmakuOverlayRenderer renderer;
        auto img = renderer.render(1920, 1080, sched, 0.9);
        QVERIFY(img != nullptr);
        QVERIFY(img->valid());
        QVERIFY(!img->pixels.empty());
    }

QTEST_MAIN(OnlineStreamTests)
#include "OnlineStreamTests.moc"
