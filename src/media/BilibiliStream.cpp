// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/media/BilibiliStream.h"
#include "veyra/Log.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QtEndian>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace veyra::media {
namespace {

constexpr std::array<uint8_t, 64> kWbiMixinTable = {
    46, 47, 18,  2, 53,  8, 23, 32, 15, 50, 10, 31, 58,  3, 45, 35,
    27, 43,  5, 49, 33,  9, 42, 19, 29, 28, 14, 39, 12, 38, 41, 13,
    37, 48,  7, 16, 24, 55, 40, 61, 26, 17,  0,  1, 60, 51, 30,  4,
    22, 25, 54, 21, 56, 59,  6, 63, 57, 62, 11, 36, 20, 34, 44, 52,
};

QString wbiFilterValue(const QString& raw) {
    QString out;
    out.reserve(raw.size());
    for (const QChar c : raw) {
        if (c == u'!' || c == u'\'' || c == u'(' || c == u')' || c == u'*') continue;
        out.append(c);
    }
    return out;
}

QByteArray rfc3986Encode(const QString& s) {
    return QUrl::toPercentEncoding(s).replace('+', "%20");
}

int scoreBiliCdnHost(const QString& urlStr) {
    const QUrl u(urlStr.trimmed(), QUrl::StrictMode);
    if (!u.isValid() || (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https")) ||
        u.host().isEmpty() || !u.userInfo().isEmpty()) {
        return -1;
    }
    const QString host = u.host().toLower();
    // Avoid PCDN nodes (`mcdn.bilivideo.cn`, `szbdyd.com`) that throttle or stall random reads.
    if (host.contains(QLatin1String("mcdn")) || host.contains(QLatin1String("szbdyd")) ||
        host.contains(QLatin1String("pcdn"))) {
        return 10;
    }
    // Strongly prefer official UPOS mirrors (`upos-sz-mirror*`, `upos-hz-mirror*`).
    if (host.startsWith(QLatin1String("upos-")) || host.contains(QLatin1String(".upos-"))) {
        if (host.contains(QLatin1String("mirrorali")) || host.contains(QLatin1String("mirrorcos")) ||
            host.contains(QLatin1String("mirrorhw")) || host.contains(QLatin1String("mirror"))) {
            return 100;
        }
        return 90;
    }
    if (host.endsWith(QLatin1String("bilivideo.com")) || host.endsWith(QLatin1String("bilivideo.cn")) ||
        host.endsWith(QLatin1String("akamaized.net"))) {
        return 70;
    }
    return 50;
}

QString biliQualityName(int qn) {
    switch (qn) {
    case 127: return QStringLiteral("8K 超高清");
    case 126: return QStringLiteral("杜比视界");
    case 125: return QStringLiteral("HDR 真彩");
    case 120: return QStringLiteral("4K 超清");
    case 116: return QStringLiteral("1080P60 高帧率");
    case 112: return QStringLiteral("1080P+ 高码率");
    case 80:  return QStringLiteral("1080P 高清");
    case 64:  return QStringLiteral("720P 高清");
    case 32:  return QStringLiteral("480P 清晰");
    case 16:  return QStringLiteral("360P 流畅");
    default:  return QStringLiteral("画质 %1").arg(qn);
    }
}

QString biliQualityBadge(int qn) {
    switch (qn) {
    case 127: return QStringLiteral("8K");
    case 126: return QStringLiteral("杜比视界");
    case 125: return QStringLiteral("HDR");
    case 120: return QStringLiteral("4K");
    case 116: return QStringLiteral("1080P60");
    case 112: return QStringLiteral("1080P+");
    case 80:  return QStringLiteral("1080P");
    case 64:  return QStringLiteral("720P");
    case 32:  return QStringLiteral("480P");
    case 16:  return QStringLiteral("360P");
    default:  return QStringLiteral("Q%1").arg(qn);
    }
}

int biliVideoCodecPriority(int codecid) {
    // 13 = AV1, 12 = HEVC, 7 = AVC (H.264). Prefer HEVC/AV1 for 4K/HDR hardware decode.
    if (codecid == 12) return 30;
    if (codecid == 13) return 28;
    if (codecid == 7) return 20;
    return 10;
}

QString biliVideoCodecName(int codecid, const QString& codecsField) {
    if (codecid == 13 || codecsField.startsWith(QLatin1String("av01"), Qt::CaseInsensitive)) return QStringLiteral("AV1");
    if (codecid == 12 || codecsField.startsWith(QLatin1String("hev1"), Qt::CaseInsensitive) ||
        codecsField.startsWith(QLatin1String("hvc1"), Qt::CaseInsensitive) ||
        codecsField.startsWith(QLatin1String("dvh1"), Qt::CaseInsensitive)) return QStringLiteral("HEVC");
    if (codecid == 7 || codecsField.startsWith(QLatin1String("avc1"), Qt::CaseInsensitive)) return QStringLiteral("H.264");
    return codecsField.section(u'.', 0, 0).toUpper();
}

int biliAudioIdPriority(int id) {
    switch (id) {
    case 30251: return 100; // Hi-Res FLAC
    case 30250: return 95;  // Dolby Atmos / E-AC-3
    case 30280: return 80;  // 192 kbps AAC
    case 30232: return 60;  // 132 kbps AAC
    case 30216: return 40;  // 64 kbps AAC
    default:    return id > 0 ? 50 : 0;
    }
}

QStringList readBackupUrls(const QJsonObject& obj) {
    QStringList out;
    auto take = [&](const QString& key) {
        const QJsonArray arr = obj.value(key).toArray();
        for (const QJsonValue& v : arr) {
            const QString s = v.toString().trimmed();
            if (!s.isEmpty()) out.push_back(s);
        }
    };
    take(QStringLiteral("backupUrl"));
    take(QStringLiteral("backup_url"));
    return out;
}

QString readBaseUrl(const QJsonObject& obj) {
    QString u = obj.value(QStringLiteral("baseUrl")).toString().trimmed();
    if (u.isEmpty()) u = obj.value(QStringLiteral("base_url")).toString().trimmed();
    return u;
}

double parseFpsField(const QString& s) {
    if (s.isEmpty()) return 0.0;
    const qsizetype slash = s.indexOf(u'/');
    if (slash > 0) {
        const double num = s.left(slash).toDouble();
        const double den = s.mid(slash + 1).toDouble();
        return (den > 0.0) ? (num / den) : 0.0;
    }
    return s.toDouble();
}

QString formatSrtTimestamp(double seconds) {
    const int64_t totalMs = std::max<int64_t>(0, int64_t(std::llround(seconds * 1000.0)));
    const int64_t ms = totalMs % 1000;
    const int64_t totalSec = totalMs / 1000;
    const int64_t sec = totalSec % 60;
    const int64_t min = (totalSec / 60) % 60;
    const int64_t hr = totalSec / 3600;
    return QStringLiteral("%1:%2:%3,%4")
        .arg(hr, 2, 10, QLatin1Char('0'))
        .arg(min, 2, 10, QLatin1Char('0'))
        .arg(sec, 2, 10, QLatin1Char('0'))
        .arg(ms, 3, 10, QLatin1Char('0'));
}

// --- Minimal Protobuf wire reader (bounds-checked) ---
bool readVarint(const uint8_t* data, size_t size, size_t& pos, uint64_t& value) {
    value = 0;
    unsigned shift = 0;
    while (pos < size && shift < 64) {
        const uint8_t b = data[pos++];
        value |= uint64_t(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0) return true;
        shift += 7;
    }
    return false;
}

bool skipProtoField(const uint8_t* data, size_t size, size_t& pos, uint32_t wireType) {
    uint64_t tmp = 0;
    switch (wireType) {
    case 0: return readVarint(data, size, pos, tmp);
    case 1: if (pos + 8 > size) return false; pos += 8; return true;
    case 2:
        if (!readVarint(data, size, pos, tmp) || tmp > size - pos) return false;
        pos += size_t(tmp);
        return true;
    case 5: if (pos + 4 > size) return false; pos += 4; return true;
    default: return false;
    }
}

bool parseDanmakuElem(const uint8_t* data, size_t size, DanmakuItem& item) {
    item = {};
    size_t pos = 0;
    while (pos < size) {
        uint64_t tag = 0;
        if (!readVarint(data, size, pos, tag)) return false;
        const uint32_t fieldNum = uint32_t(tag >> 3);
        const uint32_t wireType = uint32_t(tag & 0x7u);
        uint64_t v = 0;
        if (fieldNum == 2 && wireType == 0) {
            if (!readVarint(data, size, pos, v)) return false;
            item.progressMs = int64_t(v);
        } else if (fieldNum == 3 && wireType == 0) {
            if (!readVarint(data, size, pos, v)) return false;
            item.mode = int(v);
        } else if (fieldNum == 4 && wireType == 0) {
            if (!readVarint(data, size, pos, v)) return false;
            item.fontSize = int(v);
        } else if (fieldNum == 5 && wireType == 0) {
            if (!readVarint(data, size, pos, v)) return false;
            item.colorRgb = uint32_t(v & 0xFFFFFFu);
        } else if (fieldNum == 7 && wireType == 2) {
            if (!readVarint(data, size, pos, v) || v > size - pos) return false;
            item.text = QString::fromUtf8(reinterpret_cast<const char*>(data + pos), qsizetype(v)).trimmed();
            pos += size_t(v);
        } else if (fieldNum == 9 && wireType == 0) {
            if (!readVarint(data, size, pos, v)) return false;
            item.weight = int(v);
        } else {
            if (!skipProtoField(data, size, pos, wireType)) return false;
        }
    }
    return !item.text.isEmpty();
}

// --- Self-contained ISO/IEC 18004 Byte-mode QR Code encoder (V1..V10, ECC-L) ---
struct QrVersionSpec {
    int version;
    int size;
    int totalCodewords;
    int ecPerBlock;
    int g1Blocks;
    int g1Data;
    int g2Blocks;
    int g2Data;
};

constexpr std::array<QrVersionSpec, 10> kQrSpecs = {{
    { 1, 21,  26,  7, 1,  19, 0,  0},
    { 2, 25,  44, 10, 1,  34, 0,  0},
    { 3, 29,  70, 15, 1,  55, 0,  0},
    { 4, 33, 100, 20, 1,  80, 0,  0},
    { 5, 37, 134, 26, 1, 108, 0,  0},
    { 6, 41, 172, 18, 2,  68, 0,  0},
    { 7, 45, 196, 20, 2,  78, 0,  0},
    { 8, 49, 242, 24, 2,  97, 0,  0},
    { 9, 53, 292, 30, 2, 116, 0,  0},
    {10, 57, 346, 18, 2,  68, 2, 69},
}};

// 15-bit format strings for ECC-L (01) and masks 0..7 (ISO/IEC 18004 Table C.1).
constexpr std::array<uint16_t, 8> kQrFormatL = {
    0x77C4u, 0x72F3u, 0x7DAAu, 0x789Du, 0x662Fu, 0x6318u, 0x6C41u, 0x6976u
};

// 18-bit version info for V7..V10 (ISO/IEC 18004 Table D.1).
constexpr std::array<uint32_t, 4> kQrVersionBits = {
    0x07C94u, 0x085BCu, 0x09A99u, 0x0A4D3u
};

uint8_t gfMul(uint8_t x, uint8_t y) {
    uint8_t r = 0;
    for (int i = 7; i >= 0; --i) {
        r = uint8_t((r << 1) ^ ((r >> 7) * 0x1Du));
        r ^= uint8_t(((y >> i) & 1u) * x);
    }
    return r;
}

std::vector<uint8_t> rsGeneratorPoly(int degree) {
    std::vector<uint8_t> poly(size_t(degree), 0);
    poly.back() = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (size_t j = 0; j < poly.size(); ++j) {
            poly[j] = gfMul(poly[j], root);
            if (j + 1 < poly.size()) poly[j] ^= poly[j + 1];
        }
        root = gfMul(root, 0x02u);
    }
    return poly;
}

std::vector<uint8_t> rsRemainder(const std::vector<uint8_t>& data, const std::vector<uint8_t>& gen) {
    std::vector<uint8_t> rem(gen.size(), 0);
    for (uint8_t b : data) {
        const uint8_t factor = b ^ rem[0];
        rem.erase(rem.begin());
        rem.push_back(0);
        for (size_t i = 0; i < gen.size(); ++i) {
            rem[i] ^= gfMul(gen[i], factor);
        }
    }
    return rem;
}

std::vector<int> qrAlignmentCenters(int version) {
    switch (version) {
    case 2: return {6, 18};
    case 3: return {6, 22};
    case 4: return {6, 26};
    case 5: return {6, 30};
    case 6: return {6, 34};
    case 7: return {6, 22, 38};
    case 8: return {6, 24, 42};
    case 9: return {6, 26, 46};
    case 10: return {6, 28, 50};
    default: return {};
    }
}

bool qrMaskBit(int mask, int x, int y) {
    switch (mask) {
    case 0: return ((x + y) % 2) == 0;
    case 1: return (y % 2) == 0;
    case 2: return (x % 3) == 0;
    case 3: return ((x + y) % 3) == 0;
    case 4: return (((y / 2) + (x / 3)) % 2) == 0;
    case 5: return (((x * y) % 2) + ((x * y) % 3)) == 0;
    case 6: return ((((x * y) % 2) + ((x * y) % 3)) % 2) == 0;
    case 7: return ((((x + y) % 2) + ((x * y) % 3)) % 2) == 0;
    default: return false;
    }
}

int qrPenaltyScore(const QVector<uint8_t>& m, int size) {
    int score = 0;
    // Rule 1: runs of 5+ same-colored modules in rows & cols.
    for (int y = 0; y < size; ++y) {
        int run = 1;
        for (int x = 1; x < size; ++x) {
            if (m[y * size + x] == m[y * size + x - 1]) {
                ++run;
                if (run == 5) score += 3;
                else if (run > 5) score += 1;
            } else run = 1;
        }
    }
    for (int x = 0; x < size; ++x) {
        int run = 1;
        for (int y = 1; y < size; ++y) {
            if (m[y * size + x] == m[(y - 1) * size + x]) {
                ++run;
                if (run == 5) score += 3;
                else if (run > 5) score += 1;
            } else run = 1;
        }
    }
    // Rule 2: 2x2 blocks of same color.
    for (int y = 0; y + 1 < size; ++y) {
        for (int x = 0; x + 1 < size; ++x) {
            const uint8_t c = m[y * size + x];
            if (c == m[y * size + x + 1] && c == m[(y + 1) * size + x] && c == m[(y + 1) * size + x + 1]) {
                score += 3;
            }
        }
    }
    return score;
}

} // namespace

QString bilibiliDefaultUserAgent() {
    return QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
}

QString extractWbiKeyFromUrl(const QString& url) {
    const qsizetype slash = url.lastIndexOf(u'/');
    QString base = slash >= 0 ? url.mid(slash + 1) : url;
    const qsizetype dot = base.indexOf(u'.');
    if (dot > 0) base = base.left(dot);
    return base.trimmed();
}

QString computeWbiMixinKey(const QString& imgKey, const QString& subKey) {
    const QString raw = imgKey + subKey;
    if (raw.size() < 64) return {};
    QString mixed;
    mixed.reserve(32);
    for (int i = 0; i < 32; ++i) {
        mixed.append(raw[kWbiMixinTable[size_t(i)]]);
    }
    return mixed;
}

QString signWbiQuery(const QMap<QString, QString>& params,
                     const QString& imgKey, const QString& subKey,
                     int64_t unixSeconds) {
    QMap<QString, QString> sorted = params;
    const int64_t wts = unixSeconds > 0 ? unixSeconds : QDateTime::currentSecsSinceEpoch();
    sorted.insert(QStringLiteral("wts"), QString::number(wts));

    QByteArray query;
    for (auto it = sorted.cbegin(); it != sorted.cend(); ++it) {
        if (!query.isEmpty()) query.append('&');
        query.append(rfc3986Encode(it.key()));
        query.append('=');
        query.append(rfc3986Encode(wbiFilterValue(it.value())));
    }
    const QString mixin = computeWbiMixinKey(imgKey, subKey);
    if (mixin.isEmpty()) return QString::fromUtf8(query);

    const QByteArray toHash = query + mixin.toUtf8();
    const QByteArray wRid = QCryptographicHash::hash(toHash, QCryptographicHash::Md5).toHex();
    query.append("&w_rid=");
    query.append(wRid);
    return QString::fromUtf8(query);
}

QString selectBestBiliCdnUrl(const QString& baseUrl, const QStringList& backupUrls) {
    QStringList all;
    if (!baseUrl.trimmed().isEmpty()) all.push_back(baseUrl.trimmed());
    for (const QString& b : backupUrls) {
        if (!b.trimmed().isEmpty()) all.push_back(b.trimmed());
    }
    QString best;
    int bestScore = -1;
    for (const QString& u : all) {
        const int s = scoreBiliCdnHost(u);
        if (s > bestScore) {
            bestScore = s;
            best = u;
        }
    }
    return best;
}

OnlineStreamResult parseBilibiliDashPlayurl(const QByteArray& jsonBytes,
                                            const QString& sourcePageUrl,
                                            const QString& title,
                                            const QString& author,
                                            int64_t aid, int64_t cid,
                                            double durationSeconds,
                                            bool loggedIn) {
    OnlineStreamResult res;
    res.platform = OnlineStreamPlatform::BilibiliVideo;
    res.sourcePageUrl = sourcePageUrl;
    res.resolvedPageUrl = sourcePageUrl;
    res.title = title;
    res.author = author;
    res.aid = aid;
    res.cid = cid;
    res.durationSeconds = durationSeconds;
    res.userAgent = bilibiliDefaultUserAgent();
    res.requestHeaders = QStringLiteral("Referer: https://www.bilibili.com/\r\nOrigin: https://www.bilibili.com\r\n");

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        res.error = QStringLiteral("解析 B 站播放地址失败");
        return res;
    }
    const QJsonObject root = doc.object();
    const int code = root.value(QStringLiteral("code")).toInt(-1);
    if (code != 0) {
        const QString msg = root.value(QStringLiteral("message")).toString();
        res.error = msg.isEmpty() ? QStringLiteral("B 站接口返回错误 (%1)").arg(code) : msg;
        return res;
    }

    // VOD uses `data`, Bangumi v2 uses `result.video_info` or `result`.
    QJsonObject data = root.value(QStringLiteral("data")).toObject();
    if (data.isEmpty()) {
        const QJsonObject result = root.value(QStringLiteral("result")).toObject();
        data = result.contains(QStringLiteral("video_info"))
            ? result.value(QStringLiteral("video_info")).toObject()
            : result;
    }
    if (res.durationSeconds <= 0.0) {
        const double timelengthMs = data.value(QStringLiteral("timelength")).toDouble(0.0);
        if (timelengthMs > 0.0) res.durationSeconds = timelengthMs / 1000.0;
    }

    const QJsonObject dash = data.value(QStringLiteral("dash")).toObject();
    if (!dash.isEmpty()) {
        // Select best audio track (FLAC > Dolby > Hi-Res AAC > standard AAC).
        struct AudioPick {
            QString url;
            QStringList backups;
            QString codec;
            int priority = -1;
            int64_t bandwidth = 0;
        };
        AudioPick bestAudio;
        auto considerAudio = [&](const QJsonObject& a, int forcedId = 0) {
            const QStringList backups = readBackupUrls(a);
            const QString chosen = selectBestBiliCdnUrl(readBaseUrl(a), backups);
            if (chosen.isEmpty()) return;
            const int id = forcedId > 0 ? forcedId : a.value(QStringLiteral("id")).toInt(0);
            const int prio = biliAudioIdPriority(id);
            const int64_t bw = a.value(QStringLiteral("bandwidth")).toInteger(0);
            if (prio > bestAudio.priority || (prio == bestAudio.priority && bw > bestAudio.bandwidth)) {
                bestAudio.url = chosen;
                bestAudio.backups = backups;
                bestAudio.priority = prio;
                bestAudio.bandwidth = bw;
                const QString codecs = a.value(QStringLiteral("codecs")).toString();
                bestAudio.codec = (id == 30251) ? QStringLiteral("FLAC")
                    : (id == 30250) ? QStringLiteral("Dolby")
                    : (codecs.isEmpty() ? QStringLiteral("AAC") : codecs.section(u'.', 0, 0).toUpper());
            }
        };
        if (const QJsonObject flac = dash.value(QStringLiteral("flac")).toObject(); flac.value(QStringLiteral("audio")).isObject()) {
            considerAudio(flac.value(QStringLiteral("audio")).toObject(), 30251);
        }
        if (const QJsonObject dolby = dash.value(QStringLiteral("dolby")).toObject(); dolby.value(QStringLiteral("audio")).isArray()) {
            for (const QJsonValue& av : dolby.value(QStringLiteral("audio")).toArray()) {
                if (av.isObject()) considerAudio(av.toObject(), 30250);
            }
        }
        for (const QJsonValue& av : dash.value(QStringLiteral("audio")).toArray()) {
            if (av.isObject()) considerAudio(av.toObject());
        }

        // Build deduplicated quality ladder by qn (choosing best codec & upos URL),
        // while keeping alternate CDN URLs and alternate codecs in `fallbacks`.
        struct VideoPick {
            OnlineQualityOption opt;
            QStringList rankedUrls;
            int codecPrio = 0;
        };
        auto rankBiliUrls = [](const QString& baseUrl, const QStringList& backups) {
            QStringList all;
            if (!baseUrl.trimmed().isEmpty()) all.push_back(baseUrl.trimmed());
            for (const QString& b : backups) {
                const QString t = b.trimmed();
                if (!t.isEmpty() && !all.contains(t)) all.push_back(t);
            }
            std::stable_sort(all.begin(), all.end(), [](const QString& a, const QString& b) {
                return scoreBiliCdnHost(a) > scoreBiliCdnHost(b);
            });
            QStringList valid;
            for (const QString& u : all) {
                if (scoreBiliCdnHost(u) >= 0) valid.push_back(u);
            }
            return valid;
        };
        QMap<int, QList<VideoPick>> byQn;
        for (const QJsonValue& vv : dash.value(QStringLiteral("video")).toArray()) {
            const QJsonObject v = vv.toObject();
            const QStringList backups = readBackupUrls(v);
            const QStringList ranked = rankBiliUrls(readBaseUrl(v), backups);
            if (ranked.isEmpty()) continue;
            const QString chosen = ranked.front();

            const int qn = v.value(QStringLiteral("id")).toInt(0);
            const int codecid = v.value(QStringLiteral("codecid")).toInt(0);
            const QString codecs = v.value(QStringLiteral("codecs")).toString();
            const int cPrio = biliVideoCodecPriority(codecid);
            const int64_t bw = v.value(QStringLiteral("bandwidth")).toInteger(0);

            VideoPick pick;
            pick.codecPrio = cPrio;
            pick.rankedUrls = ranked;
            pick.opt.qn = qn;
            pick.opt.width = v.value(QStringLiteral("width")).toInt(0);
            pick.opt.height = v.value(QStringLiteral("height")).toInt(0);
            pick.opt.fps = parseFpsField(v.value(QStringLiteral("frameRate")).toString(
                v.value(QStringLiteral("frame_rate")).toString()));
            pick.opt.bandwidth = bw;
            pick.opt.videoCodec = biliVideoCodecName(codecid, codecs);
            pick.opt.audioCodec = bestAudio.codec;
            pick.opt.dolbyVision = (qn == 126) || codecs.startsWith(QLatin1String("dvh1"), Qt::CaseInsensitive) ||
                codecs.startsWith(QLatin1String("dvhe"), Qt::CaseInsensitive);
            pick.opt.hdr = pick.opt.dolbyVision || (qn == 125);
            pick.opt.videoUrl = chosen;
            pick.opt.backupVideoUrls = backups;
            pick.opt.audioUrl = bestAudio.url;
            pick.opt.backupAudioUrls = bestAudio.backups;
            pick.opt.id = QStringLiteral("bili-%1-%2").arg(qn).arg(pick.opt.videoCodec.toLower());
            pick.opt.badge = biliQualityBadge(qn);
            pick.opt.label = biliQualityName(qn) + QStringLiteral(" · ") + pick.opt.videoCodec;
            if (!bestAudio.codec.isEmpty()) pick.opt.label += QStringLiteral(" / ") + bestAudio.codec;
            pick.opt.requiresVip = (qn >= 112);
            pick.opt.requiresLogin = (qn >= 64);

            byQn[qn].push_back(std::move(pick));
        }

        QList<VideoPick> sorted;
        sorted.reserve(byQn.size());
        for (auto it = byQn.begin(); it != byQn.end(); ++it) {
            auto& group = it.value();
            std::sort(group.begin(), group.end(), [](const VideoPick& a, const VideoPick& b) {
                if (a.codecPrio != b.codecPrio) return a.codecPrio > b.codecPrio;
                return a.opt.bandwidth > b.opt.bandwidth;
            });
            VideoPick primary = std::move(group.front());
            QStringList seenUrls{primary.opt.videoUrl};
            auto addFallback = [&](const QString& url, const QString& codec, const QString& formatId) {
                if (url.isEmpty() || seenUrls.contains(url) || primary.opt.fallbacks.size() >= 4) return;
                seenUrls.push_back(url);
                OnlineStreamVariant v;
                v.formatId = formatId;
                v.videoCodec = codec;
                v.videoUrl = url;
                v.audioUrl = bestAudio.url;
                v.requestHeaders = res.requestHeaders;
                v.userAgent = res.userAgent;
                primary.opt.fallbacks.push_back(std::move(v));
            };
            // Alternate CDN mirrors for the primary codec first.
            for (int u = 1; u < primary.rankedUrls.size(); ++u) {
                addFallback(primary.rankedUrls[u], primary.opt.videoCodec,
                            primary.opt.id + QStringLiteral("-cdn%1").arg(u));
            }
            // Alternate codecs in the same quality tier next.
            for (int k = 1; k < group.size(); ++k) {
                addFallback(group[k].opt.videoUrl, group[k].opt.videoCodec, group[k].opt.id);
            }
            sorted.push_back(std::move(primary));
        }
        std::sort(sorted.begin(), sorted.end(), [](const VideoPick& a, const VideoPick& b) {
            if (a.opt.qn != b.opt.qn) return a.opt.qn > b.opt.qn;
            return a.opt.bandwidth > b.opt.bandwidth;
        });
        for (auto& p : sorted) res.qualities.push_back(std::move(p.opt));
    }

    // Legacy durl fallback (e.g. older FLV/MP4 episodes without DASH).
    if (res.qualities.isEmpty()) {
        const QJsonArray durl = data.value(QStringLiteral("durl")).toArray();
        if (!durl.isEmpty() && durl.first().isObject()) {
            const QJsonObject first = durl.first().toObject();
            const QStringList backups = readBackupUrls(first);
            const QString chosen = selectBestBiliCdnUrl(first.value(QStringLiteral("url")).toString(), backups);
            if (!chosen.isEmpty()) {
                const int qn = data.value(QStringLiteral("quality")).toInt(32);
                OnlineQualityOption opt;
                opt.qn = qn;
                opt.id = QStringLiteral("bili-durl-%1").arg(qn);
                opt.badge = biliQualityBadge(qn);
                opt.label = biliQualityName(qn);
                opt.videoUrl = chosen;
                opt.backupVideoUrls = backups;
                res.qualities.push_back(std::move(opt));
            }
        }
    }

    if (res.qualities.isEmpty()) {
        res.error = QStringLiteral("未获取到可用的 B 站视频流（可能需要大会员或受地区限制）");
        return res;
    }

    if (!loggedIn && res.qualities.front().qn <= 64) {
        res.notice = QStringLiteral("未登录 B 站账号，当前最高仅提供 %1；在「设置 → 在线视频平台」扫码登录可解锁 1080P/4K/HDR")
            .arg(res.qualities.front().badge);
    }
    res.selectedQualityIndex = 0;
    res.ok = true;
    return res;
}

OnlineStreamResult parseBilibiliLivePlayInfo(const QByteArray& jsonBytes,
                                             const QString& sourcePageUrl,
                                             int64_t roomId,
                                             const QString& title,
                                             const QString& author) {
    OnlineStreamResult res;
    res.platform = OnlineStreamPlatform::BilibiliLive;
    res.sourcePageUrl = sourcePageUrl;
    res.resolvedPageUrl = sourcePageUrl;
    res.roomId = roomId;
    res.title = title;
    res.author = author;
    res.isLive = true;
    res.userAgent = bilibiliDefaultUserAgent();
    res.requestHeaders = QStringLiteral("Referer: https://live.bilibili.com/\r\nOrigin: https://live.bilibili.com\r\n");

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        res.error = QStringLiteral("解析 B 站直播流失败");
        return res;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("code")).toInt(-1) != 0) {
        res.error = root.value(QStringLiteral("message")).toString(QStringLiteral("获取直播流失败"));
        return res;
    }
    const QJsonObject data = root.value(QStringLiteral("data")).toObject();
    if (data.value(QStringLiteral("live_status")).toInt(1) != 1) {
        res.error = QStringLiteral("当前直播间未开播");
        return res;
    }
    const QJsonObject playurl = data.value(QStringLiteral("playurl_info")).toObject().value(QStringLiteral("playurl")).toObject();
    QMap<int, QString> qnDesc;
    for (const QJsonValue& qv : playurl.value(QStringLiteral("g_qn_desc")).toArray()) {
        const QJsonObject qo = qv.toObject();
        qnDesc.insert(qo.value(QStringLiteral("qn")).toInt(), qo.value(QStringLiteral("desc")).toString());
    }

    struct LiveCand {
        OnlineQualityOption opt;
        int score = 0;
    };
    QList<LiveCand> cands;
    for (const QJsonValue& sv : playurl.value(QStringLiteral("stream")).toArray()) {
        const QJsonObject st = sv.toObject();
        const QString proto = st.value(QStringLiteral("protocol_name")).toString();
        for (const QJsonValue& fv : st.value(QStringLiteral("format")).toArray()) {
            const QJsonObject fmt = fv.toObject();
            const QString fmtName = fmt.value(QStringLiteral("format_name")).toString();
            for (const QJsonValue& cv : fmt.value(QStringLiteral("codec")).toArray()) {
                const QJsonObject cod = cv.toObject();
                const QString codecName = cod.value(QStringLiteral("codec_name")).toString();
                const int curQn = cod.value(QStringLiteral("current_qn")).toInt(10000);
                const QString basePath = cod.value(QStringLiteral("base_url")).toString();
                const QJsonArray urlInfos = cod.value(QStringLiteral("url_info")).toArray();
                if (basePath.isEmpty() || urlInfos.isEmpty()) continue;

                QStringList fullUrls;
                for (const QJsonValue& uv : urlInfos) {
                    const QJsonObject uo = uv.toObject();
                    const QString host = uo.value(QStringLiteral("host")).toString();
                    const QString extra = uo.value(QStringLiteral("extra")).toString();
                    if (!host.isEmpty()) fullUrls.push_back(host + basePath + extra);
                }
                const QString chosen = selectBestBiliCdnUrl(fullUrls.value(0), fullUrls.mid(1));
                if (chosen.isEmpty()) continue;

                LiveCand c;
                c.opt.qn = curQn;
                c.opt.id = QStringLiteral("bililive-%1-%2-%3").arg(curQn).arg(fmtName, codecName);
                c.opt.badge = qnDesc.value(curQn, curQn == 10000 ? QStringLiteral("原画") : QStringLiteral("Q%1").arg(curQn));
                c.opt.videoCodec = codecName.toUpper();
                c.opt.label = QStringLiteral("%1 · %2 · %3").arg(c.opt.badge, fmtName.toUpper(), c.opt.videoCodec);
                c.opt.videoUrl = chosen;
                c.opt.backupVideoUrls = fullUrls.mid(1);
                for (int u = 0; u < fullUrls.size() && c.opt.fallbacks.size() < 4; ++u) {
                    if (fullUrls[u] == chosen || scoreBiliCdnHost(fullUrls[u]) < 0) continue;
                    OnlineStreamVariant v;
                    v.formatId = c.opt.id + QStringLiteral("-cdn%1").arg(u);
                    v.videoCodec = c.opt.videoCodec;
                    v.videoUrl = fullUrls[u];
                    v.requestHeaders = res.requestHeaders;
                    v.userAgent = res.userAgent;
                    v.isHls = (proto == QLatin1String("http_hls") || fullUrls[u].contains(QLatin1String(".m3u8"), Qt::CaseInsensitive));
                    c.opt.fallbacks.push_back(std::move(v));
                }
                // Prefer HLS fMP4 / HTTP-FLV and HEVC/AVC.
                int score = curQn;
                if (fmtName == QLatin1String("fmp4")) score += 500;
                else if (fmtName == QLatin1String("flv")) score += 400;
                else if (fmtName == QLatin1String("ts")) score += 300;
                if (proto == QLatin1String("http_hls")) score += 100;
                if (codecName == QLatin1String("hevc")) score += 40;
                else if (codecName == QLatin1String("avc")) score += 30;
                c.score = score;
                cands.push_back(std::move(c));
            }
        }
    }

    std::sort(cands.begin(), cands.end(), [](const LiveCand& a, const LiveCand& b) {
        return a.score > b.score;
    });
    for (auto& c : cands) res.qualities.push_back(std::move(c.opt));
    if (res.qualities.isEmpty()) {
        res.error = QStringLiteral("未获取到可用的直播流地址");
        return res;
    }
    res.selectedQualityIndex = 0;
    res.ok = true;
    return res;
}

QString convertBilibiliBccToSrt(const QByteArray& bccJsonBytes) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bccJsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return {};
    const QJsonObject root = doc.object();
    // Accept both "Stroke" and "stroke" metadata variants transparently while parsing `body`.
    const QJsonArray body = root.value(QStringLiteral("body")).toArray();
    if (body.isEmpty()) return {};

    QString srt;
    int cueIndex = 1;
    for (const QJsonValue& val : body) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        const double from = obj.value(QStringLiteral("from")).toDouble(-1.0);
        const double to = obj.value(QStringLiteral("to")).toDouble(-1.0);
        QString content = obj.value(QStringLiteral("content")).toString();
        content.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        content.replace(u'\r', u'\n');
        content = content.trimmed();
        if (from < 0.0 || to <= from || content.isEmpty()) continue;

        srt += QString::number(cueIndex++) + QStringLiteral("\n");
        srt += formatSrtTimestamp(from) + QStringLiteral(" --> ") + formatSrtTimestamp(to) + QStringLiteral("\n");
        srt += content + QStringLiteral("\n\n");
    }
    return srt;
}

QVector<DanmakuItem> parseBilibiliDanmakuSeg(const QByteArray& protobufBytes) {
    QVector<DanmakuItem> out;
    const auto* data = reinterpret_cast<const uint8_t*>(protobufBytes.constData());
    const size_t size = size_t(protobufBytes.size());
    size_t pos = 0;
    while (pos < size) {
        uint64_t tag = 0;
        if (!readVarint(data, size, pos, tag)) break;
        const uint32_t fieldNum = uint32_t(tag >> 3);
        const uint32_t wireType = uint32_t(tag & 0x7u);
        if (fieldNum == 1 && wireType == 2) {
            uint64_t len = 0;
            if (!readVarint(data, size, pos, len) || len > size - pos) break;
            DanmakuItem item;
            if (parseDanmakuElem(data + pos, size_t(len), item)) {
                out.push_back(std::move(item));
            }
            pos += size_t(len);
        } else {
            if (!skipProtoField(data, size, pos, wireType)) break;
        }
    }
    std::sort(out.begin(), out.end(), [](const DanmakuItem& a, const DanmakuItem& b) {
        return a.progressMs < b.progressMs;
    });
    return out;
}

QByteArray inflateZlibPayload(const QByteArray& compressed) {
    if (compressed.isEmpty()) return {};
    constexpr size_t kMaxOutput = 4u << 20;
    z_stream zs{};
    if (inflateInit(&zs) != Z_OK) return {};
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(compressed.constData()));
    zs.avail_in = uInt(compressed.size());

    QByteArray out;
    std::array<char, 16384> chunk{};
    int ret = Z_OK;
    while (ret == Z_OK) {
        zs.next_out = reinterpret_cast<Bytef*>(chunk.data());
        zs.avail_out = uInt(chunk.size());
        ret = inflate(&zs, Z_NO_FLUSH);
        const size_t produced = chunk.size() - zs.avail_out;
        if (produced > 0) {
            if (size_t(out.size()) + produced > kMaxOutput) {
                inflateEnd(&zs);
                return {};
            }
            out.append(chunk.data(), qsizetype(produced));
        }
    }
    inflateEnd(&zs);
    return (ret == Z_STREAM_END || ret == Z_OK) ? out : QByteArray{};
}

QByteArray buildBilibiliLivePacket(uint32_t operation, const QByteArray& body, uint16_t protover) {
    const uint32_t totalLen = 16u + uint32_t(body.size());
    QByteArray pkt(16, Qt::Uninitialized);
    qToBigEndian<quint32>(totalLen, reinterpret_cast<uchar*>(pkt.data() + 0));
    qToBigEndian<quint16>(16u, reinterpret_cast<uchar*>(pkt.data() + 4));
    qToBigEndian<quint16>(protover, reinterpret_cast<uchar*>(pkt.data() + 6));
    qToBigEndian<quint32>(operation, reinterpret_cast<uchar*>(pkt.data() + 8));
    qToBigEndian<quint32>(1u, reinterpret_cast<uchar*>(pkt.data() + 12));
    pkt.append(body);
    return pkt;
}

QVector<DanmakuItem> parseBilibiliLivePacket(const QByteArray& frameBytes) {
    QVector<DanmakuItem> out;
    qsizetype offset = 0;
    while (offset + 16 <= frameBytes.size()) {
        const auto* hdr = reinterpret_cast<const uchar*>(frameBytes.constData() + offset);
        const uint32_t pktLen = qFromBigEndian<quint32>(hdr + 0);
        const uint16_t hdrLen = qFromBigEndian<quint16>(hdr + 4);
        const uint16_t protover = qFromBigEndian<quint16>(hdr + 6);
        const uint32_t op = qFromBigEndian<quint32>(hdr + 8);
        if (pktLen < hdrLen || hdrLen < 16 || offset + qsizetype(pktLen) > frameBytes.size()) break;

        const QByteArray body = frameBytes.mid(offset + hdrLen, qsizetype(pktLen - hdrLen));
        offset += qsizetype(pktLen);

        if (protover == 2) {
            const QByteArray inflated = inflateZlibPayload(body);
            if (!inflated.isEmpty()) out.append(parseBilibiliLivePacket(inflated));
            continue;
        }
        if (op == 5 && (protover == 0 || protover == 1)) {
            QJsonParseError err;
            const QJsonDocument doc = QJsonDocument::fromJson(body, &err);
            if (err.error != QJsonParseError::NoError || !doc.isObject()) continue;
            const QJsonObject obj = doc.object();
            const QString cmd = obj.value(QStringLiteral("cmd")).toString();
            if (!cmd.startsWith(QLatin1String("DANMU_MSG"))) continue;
            const QJsonArray info = obj.value(QStringLiteral("info")).toArray();
            if (info.size() < 3) continue;
            const QString text = info.at(1).toString().trimmed();
            if (text.isEmpty()) continue;
            DanmakuItem item;
            item.text = text;
            item.mode = 1;
            item.fontSize = 25;
            item.colorRgb = 0xFFFFFFu;
            item.isLiveChat = true;
            if (info.at(0).isArray()) {
                const QJsonArray meta = info.at(0).toArray();
                if (meta.size() > 3) {
                    const uint32_t c = uint32_t(meta.at(3).toInteger(0xFFFFFF));
                    if (c != 0) item.colorRgb = c & 0xFFFFFFu;
                }
            }
            if (info.at(2).isArray()) {
                const QJsonArray user = info.at(2).toArray();
                if (user.size() > 1) item.sender = user.at(1).toString();
            }
            out.push_back(std::move(item));
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// ISO/IEC 18004 Byte-mode QR code encoder (V1..V10, ECC-L)
// ---------------------------------------------------------------------------
QrMatrix encodeQrCode(const QByteArray& payload) {
    QrMatrix result;
    if (payload.isEmpty()) return result;

    const QrVersionSpec* spec = nullptr;
    for (const auto& candidate : kQrSpecs) {
        const int totalDataBytes = candidate.g1Blocks * candidate.g1Data + candidate.g2Blocks * candidate.g2Data;
        const int headerBits = 4 + (candidate.version <= 9 ? 8 : 16);
        if (headerBits + payload.size() * 8 <= totalDataBytes * 8) {
            spec = &candidate;
            break;
        }
    }
    if (!spec) return result;

    // 1. Encode bit stream: Byte mode (0100), character count, data bytes, terminator, pad bytes.
    const int totalDataBytes = spec->g1Blocks * spec->g1Data + spec->g2Blocks * spec->g2Data;
    std::vector<uint8_t> bits;
    bits.reserve(size_t(totalDataBytes) * 8);
    auto appendBits = [&](uint32_t value, int count) {
        for (int i = count - 1; i >= 0; --i) bits.push_back(uint8_t((value >> i) & 1u));
    };
    appendBits(0x4u, 4); // Byte mode
    appendBits(uint32_t(payload.size()), spec->version <= 9 ? 8 : 16);
    for (char c : payload) appendBits(uint8_t(c), 8);
    const size_t capacityBits = size_t(totalDataBytes) * 8;
    const size_t terminator = std::min<size_t>(4, capacityBits - bits.size());
    appendBits(0, int(terminator));
    while (bits.size() % 8 != 0) bits.push_back(0);

    std::vector<uint8_t> dataCw;
    dataCw.reserve(size_t(totalDataBytes));
    for (size_t i = 0; i < bits.size(); i += 8) {
        uint8_t b = 0;
        for (size_t k = 0; k < 8; ++k) b = uint8_t((b << 1) | bits[i + k]);
        dataCw.push_back(b);
    }
    static constexpr uint8_t kPad[2] = {0xECu, 0x11u};
    for (size_t p = 0; dataCw.size() < size_t(totalDataBytes); ++p) {
        dataCw.push_back(kPad[p & 1u]);
    }

    // 2. Split into RS blocks & interleave data + EC codewords.
    const std::vector<uint8_t> gen = rsGeneratorPoly(spec->ecPerBlock);
    std::vector<std::vector<uint8_t>> dataBlocks;
    std::vector<std::vector<uint8_t>> ecBlocks;
    size_t cursor = 0;
    const int totalBlocks = spec->g1Blocks + spec->g2Blocks;
    for (int b = 0; b < totalBlocks; ++b) {
        const int len = b < spec->g1Blocks ? spec->g1Data : spec->g2Data;
        std::vector<uint8_t> blk(dataCw.begin() + std::ptrdiff_t(cursor),
                                 dataCw.begin() + std::ptrdiff_t(cursor + size_t(len)));
        cursor += size_t(len);
        ecBlocks.push_back(rsRemainder(blk, gen));
        dataBlocks.push_back(std::move(blk));
    }

    std::vector<uint8_t> finalCw;
    finalCw.reserve(size_t(spec->totalCodewords));
    const int maxDataLen = std::max(spec->g1Data, spec->g2Data);
    for (int i = 0; i < maxDataLen; ++i) {
        for (const auto& blk : dataBlocks) {
            if (size_t(i) < blk.size()) finalCw.push_back(blk[size_t(i)]);
        }
    }
    for (int i = 0; i < spec->ecPerBlock; ++i) {
        for (const auto& ec : ecBlocks) finalCw.push_back(ec[size_t(i)]);
    }

    // 3. Place function patterns on the matrix.
    const int sz = spec->size;
    QVector<uint8_t> base(sz * sz, 0);
    QVector<uint8_t> isFunc(sz * sz, 0);
    auto setFunc = [&](int x, int y, bool dark) {
        if (x < 0 || y < 0 || x >= sz || y >= sz) return;
        base[y * sz + x] = dark ? 1u : 0u;
        isFunc[y * sz + x] = 1u;
    };
    auto drawFinder = [&](int ox, int oy) {
        for (int dy = -1; dy <= 7; ++dy) {
            for (int dx = -1; dx <= 7; ++dx) {
                const int x = ox + dx, y = oy + dy;
                if (x < 0 || y < 0 || x >= sz || y >= sz) continue;
                const int d = std::max(std::abs(dx - 3), std::abs(dy - 3));
                const bool dark = (d != 2 && d != 4);
                setFunc(x, y, dark);
            }
        }
    };
    drawFinder(0, 0);
    drawFinder(sz - 7, 0);
    drawFinder(0, sz - 7);

    // Timing patterns.
    for (int i = 8; i < sz - 8; ++i) {
        setFunc(i, 6, (i % 2) == 0);
        setFunc(6, i, (i % 2) == 0);
    }

    // Alignment patterns.
    const std::vector<int> centers = qrAlignmentCenters(spec->version);
    for (int cy : centers) {
        for (int cx : centers) {
            if ((cx == 6 && cy == 6) || (cx == 6 && cy == sz - 7) || (cx == sz - 7 && cy == 6)) continue;
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    const int d = std::max(std::abs(dx), std::abs(dy));
                    setFunc(cx + dx, cy + dy, d != 1);
                }
            }
        }
    }

    // Reserve format info + dark module.
    for (int i = 0; i <= 8; ++i) {
        if (i != 6) {
            setFunc(8, i, false);
            setFunc(i, 8, false);
        }
    }
    for (int i = 0; i < 8; ++i) {
        setFunc(sz - 1 - i, 8, false);
        setFunc(8, sz - 1 - i, false);
    }
    setFunc(8, sz - 8, true); // Dark module

    // Version info for V7..V10.
    if (spec->version >= 7) {
        const uint32_t vbits = kQrVersionBits[size_t(spec->version - 7)];
        for (int i = 0; i < 18; ++i) {
            const bool bit = ((vbits >> i) & 1u) != 0;
            const int a = sz - 11 + (i % 3);
            const int b = i / 3;
            setFunc(a, b, bit);
            setFunc(b, a, bit);
        }
    }

    // 4. Zigzag data placement (skipping vertical timing column 6).
    size_t bitIdx = 0;
    const size_t totalBits = finalCw.size() * 8;
    for (int right = sz - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        const bool upward = (((right + 1) & 2) == 0);
        for (int vert = 0; vert < sz; ++vert) {
            const int y = upward ? (sz - 1 - vert) : vert;
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                if (isFunc[y * sz + x]) continue;
                bool dark = false;
                if (bitIdx < totalBits) {
                    dark = ((finalCw[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1u) != 0;
                    ++bitIdx;
                }
                base[y * sz + x] = dark ? 1u : 0u;
            }
        }
    }

    // 5. Evaluate all 8 masks and pick the lowest-penalty pattern.
    int bestPenalty = INT_MAX;
    QVector<uint8_t> bestModules;
    for (int mask = 0; mask < 8; ++mask) {
        QVector<uint8_t> cand = base;
        for (int y = 0; y < sz; ++y) {
            for (int x = 0; x < sz; ++x) {
                if (!isFunc[y * sz + x] && qrMaskBit(mask, x, y)) {
                    cand[y * sz + x] ^= 1u;
                }
            }
        }
        // Write 15-bit format info for ECC-L + mask.
        const uint16_t fmt = kQrFormatL[size_t(mask)];
        auto putFmt = [&](int x, int y, int bit) {
            cand[y * sz + x] = uint8_t((fmt >> bit) & 1u);
        };
        for (int i = 0; i <= 5; ++i) putFmt(8, i, i);
        putFmt(8, 7, 6);
        putFmt(8, 8, 7);
        putFmt(7, 8, 8);
        for (int i = 9; i < 15; ++i) putFmt(14 - i, 8, i);
        for (int i = 0; i < 8; ++i) putFmt(sz - 1 - i, 8, i);
        for (int i = 8; i < 15; ++i) putFmt(8, sz - 15 + i, i);

        const int penalty = qrPenaltyScore(cand, sz);
        if (penalty < bestPenalty) {
            bestPenalty = penalty;
            bestModules = std::move(cand);
        }
    }

    result.size = sz;
    result.modules = std::move(bestModules);
    return result;
}

QString renderQrDataUri(const QString& text, int modulePixels, int quietZone) {
    const QrMatrix qr = encodeQrCode(text.toUtf8());
    if (!qr.valid()) return {};
    const int scale = std::clamp(modulePixels, 2, 16);
    const int quiet = std::clamp(quietZone, 2, 8);
    const int imgSize = (qr.size + quiet * 2) * scale;
    QImage img(imgSize, imgSize, QImage::Format_RGB32);
    img.fill(Qt::white);
    for (int y = 0; y < qr.size; ++y) {
        for (int x = 0; x < qr.size; ++x) {
            if (!qr.at(x, y)) continue;
            const int px0 = (x + quiet) * scale;
            const int py0 = (y + quiet) * scale;
            for (int dy = 0; dy < scale; ++dy) {
                auto* scan = reinterpret_cast<QRgb*>(img.scanLine(py0 + dy));
                for (int dx = 0; dx < scale; ++dx) scan[px0 + dx] = qRgb(16, 16, 20);
            }
        }
    }
    QByteArray pngBytes;
    QBuffer buffer(&pngBytes);
    buffer.open(QIODevice::WriteOnly);
    if (!img.save(&buffer, "PNG")) return {};
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(pngBytes.toBase64());
}

// ---------------------------------------------------------------------------
// BilibiliClient: async QR login, WBI signing, VOD/Bangumi/Live resolver & Danmaku
// ---------------------------------------------------------------------------
BilibiliClient::BilibiliClient(QObject* parent) : QObject(parent) {
    nam_ = new QNetworkAccessManager(this);
    qrPollTimer_ = new QTimer(this);
    qrPollTimer_->setInterval(2000);
    connect(qrPollTimer_, &QTimer::timeout, this, &BilibiliClient::pollQrCode);

    liveWs_ = new MiniWebSocket(this);
    liveHeartbeatTimer_ = new QTimer(this);
    liveHeartbeatTimer_->setInterval(30000);
    connect(liveHeartbeatTimer_, &QTimer::timeout, this, [this] {
        if (liveWs_ && liveWs_->isConnected()) {
            liveWs_->sendBinary(buildBilibiliLivePacket(2, QByteArrayLiteral("[object Object]"), 1));
        }
    });
    connect(liveWs_, &MiniWebSocket::connected, this, [this] {
        QJsonObject authBody{
            {QStringLiteral("uid"), qint64(liveUid_)},
            {QStringLiteral("roomid"), qint64(liveRoomId_)},
            {QStringLiteral("protover"), 2},
            {QStringLiteral("buvid"), liveBuvid_},
            {QStringLiteral("platform"), QStringLiteral("web")},
            {QStringLiteral("type"), 2},
            {QStringLiteral("key"), liveToken_},
        };
        liveWs_->sendBinary(buildBilibiliLivePacket(7, QJsonDocument(authBody).toJson(QJsonDocument::Compact), 1));
        liveHeartbeatTimer_->start();
    });
    connect(liveWs_, &MiniWebSocket::binaryMessageReceived, this, [this](const QByteArray& frame) {
        const auto items = parseBilibiliLivePacket(frame);
        for (const auto& item : items) emit liveDanmakuReceived(item);
    });
    connect(liveWs_, &MiniWebSocket::disconnected, this, [this] { liveHeartbeatTimer_->stop(); });
}

BilibiliClient::~BilibiliClient() {
    cancelQrLogin();
    cancelResolve();
    disconnectLiveDanmaku();
}

QNetworkReply* BilibiliClient::getJson(const QString& url, const OnlineAuthState& auth, const QString& referer) {
    QNetworkRequest req(QUrl(url, QUrl::StrictMode));
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, bilibiliDefaultUserAgent());
    req.setRawHeader("Referer", sanitizeHeaderValue(referer).toUtf8());
    const QString cookie = auth.cookieHeader();
    if (!cookie.isEmpty()) req.setRawHeader("Cookie", cookie.toUtf8());
    return nam_->get(req);
}

void BilibiliClient::startQrLogin() {
    cancelQrLogin();
    qrActive_ = true;
    const uint64_t gen = ++qrGen_;
    emit qrLoginStateChanged(QStringLiteral("loading"), {}, QStringLiteral("正在生成 B 站登录二维码…"));

    OnlineAuthState empty;
    QNetworkReply* reply = getJson(QStringLiteral("https://passport.bilibili.com/x/passport-login/web/qrcode/generate"), empty);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != qrGen_ || !qrActive_) return;
        if (reply->error() != QNetworkReply::NoError) {
            qrActive_ = false;
            emit qrLoginStateChanged(QStringLiteral("error"), {}, QStringLiteral("生成二维码失败，请检查网络连接"));
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const QString qrUrl = data.value(QStringLiteral("url")).toString();
        const QString qrKey = data.value(QStringLiteral("qrcode_key")).toString();
        if (root.value(QStringLiteral("code")).toInt(-1) != 0 || qrUrl.isEmpty() || qrKey.isEmpty()) {
            qrActive_ = false;
            emit qrLoginStateChanged(QStringLiteral("error"), {}, QStringLiteral("B 站二维码接口返回异常"));
            return;
        }
        qrKey_ = qrKey;
        const QString dataUri = renderQrDataUri(qrUrl, 6, 4);
        emit qrLoginStateChanged(QStringLiteral("waiting"), dataUri, QStringLiteral("请使用哔哩哔哩 App 扫码登录"));
        qrPollTimer_->start();
    });
}

void BilibiliClient::cancelQrLogin() {
    qrActive_ = false;
    ++qrGen_;
    qrKey_.clear();
    if (qrPollTimer_) qrPollTimer_->stop();
}

void BilibiliClient::pollQrCode() {
    if (!qrActive_ || qrKey_.isEmpty()) return;
    const uint64_t gen = qrGen_;
    OnlineAuthState empty;
    const QString url = QStringLiteral("https://passport.bilibili.com/x/passport-login/web/qrcode/poll?qrcode_key=")
        + QString::fromUtf8(QUrl::toPercentEncoding(qrKey_));
    QNetworkReply* reply = getJson(url, empty);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != qrGen_ || !qrActive_) return;
        if (reply->error() != QNetworkReply::NoError) return;

        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const int code = data.value(QStringLiteral("code")).toInt(-1);
        if (code == 86101) {
            return; // Waiting for scan
        }
        if (code == 86090) {
            emit qrLoginStateChanged(QStringLiteral("scanned"), {}, QStringLiteral("已扫码，请在手机端确认登录"));
            return;
        }
        if (code == 86038) {
            cancelQrLogin();
            emit qrLoginStateChanged(QStringLiteral("expired"), {}, QStringLiteral("二维码已过期，请重新生成"));
            return;
        }
        if (code == 0) {
            qrPollTimer_->stop();
            QString sessData, biliJct, dedeUserId;
            // Extract cookies from Set-Cookie headers.
            const QVariant cookieVar = reply->header(QNetworkRequest::SetCookieHeader);
            for (const QNetworkCookie& c : qvariant_cast<QList<QNetworkCookie>>(cookieVar)) {
                const QString name = QString::fromUtf8(c.name());
                const QString val = QString::fromUtf8(c.value());
                if (name == QLatin1String("SESSDATA")) sessData = val;
                else if (name == QLatin1String("bili_jct")) biliJct = val;
                else if (name == QLatin1String("DedeUserID")) dedeUserId = val;
            }
            // Fallback: Bilibili also embeds tokens in `data.url` query parameters.
            const QUrl cbUrl(data.value(QStringLiteral("url")).toString());
            const QUrlQuery cbQuery(cbUrl);
            if (sessData.isEmpty()) sessData = cbQuery.queryItemValue(QStringLiteral("SESSDATA"));
            if (biliJct.isEmpty()) biliJct = cbQuery.queryItemValue(QStringLiteral("bili_jct"));
            if (dedeUserId.isEmpty()) dedeUserId = cbQuery.queryItemValue(QStringLiteral("DedeUserID"));

            if (sessData.isEmpty()) {
                cancelQrLogin();
                emit qrLoginStateChanged(QStringLiteral("error"), {}, QStringLiteral("登录完成但未获取到会话凭证"));
                return;
            }
            finalizeQrLogin(sessData, biliJct, dedeUserId);
        }
    });
}

void BilibiliClient::finalizeQrLogin(const QString& sessData, const QString& biliJct, const QString& dedeUserId) {
    const uint64_t gen = qrGen_;
    OnlineAuthState state;
    state.loggedIn = true;
    state.sessData = sessData;
    state.biliJct = biliJct;
    state.dedeUserId = dedeUserId;

    // Fetch buvid3 via SPI endpoint, then query /x/web-interface/nav for username, VIP, and WBI keys.
    QNetworkReply* spiReply = getJson(QStringLiteral("https://api.bilibili.com/x/frontend/finger/spi"), state);
    connect(spiReply, &QNetworkReply::finished, this, [this, spiReply, state, gen]() mutable {
        spiReply->deleteLater();
        if (gen != qrGen_ || !qrActive_) return;
        if (spiReply->error() == QNetworkReply::NoError) {
            const QJsonObject data = QJsonDocument::fromJson(spiReply->readAll()).object().value(QStringLiteral("data")).toObject();
            state.buvid3 = data.value(QStringLiteral("b_3")).toString();
        }
        QNetworkReply* navReply = getJson(QStringLiteral("https://api.bilibili.com/x/web-interface/nav"), state);
        connect(navReply, &QNetworkReply::finished, this, [this, navReply, state, gen]() mutable {
            navReply->deleteLater();
            if (gen != qrGen_ || !qrActive_) return;
            if (navReply->error() == QNetworkReply::NoError) {
                const QJsonObject data = QJsonDocument::fromJson(navReply->readAll()).object().value(QStringLiteral("data")).toObject();
                state.username = data.value(QStringLiteral("uname")).toString();
                state.isVip = data.value(QStringLiteral("vipStatus")).toInt(0) == 1;
                state.vipLabel = data.value(QStringLiteral("vip")).toObject().value(QStringLiteral("label")).toObject()
                    .value(QStringLiteral("text")).toString();
                const QJsonObject wbi = data.value(QStringLiteral("wbi_img")).toObject();
                state.wbiImgKey = extractWbiKeyFromUrl(wbi.value(QStringLiteral("img_url")).toString());
                state.wbiSubKey = extractWbiKeyFromUrl(wbi.value(QStringLiteral("sub_url")).toString());
                state.wbiFetchedEpochSec = QDateTime::currentSecsSinceEpoch();
            }
            qrActive_ = false;
            qrKey_.clear();
            emit qrLoginSucceeded(state);
            emit qrLoginStateChanged(QStringLiteral("success"), {}, QStringLiteral("B 站扫码登录成功"));
        });
    });
}

bool isBilibiliWbiKeyFresh(const OnlineAuthState& auth, int64_t nowEpochSec) {
    if (auth.wbiImgKey.isEmpty() || auth.wbiSubKey.isEmpty() || auth.wbiFetchedEpochSec <= 0) return false;
    const int64_t now = nowEpochSec > 0 ? nowEpochSec : QDateTime::currentSecsSinceEpoch();
    if (now < auth.wbiFetchedEpochSec || (now - auth.wbiFetchedEpochSec) >= 43200) return false;
    // Bilibili rotates WBI keys at midnight UTC+8 (Asia/Shanghai).
    constexpr int64_t kUtcPlus8Sec = 8 * 3600;
    const int64_t fetchedDay = (auth.wbiFetchedEpochSec + kUtcPlus8Sec) / 86400;
    const int64_t currentDay = (now + kUtcPlus8Sec) / 86400;
    return fetchedDay == currentDay;
}

void BilibiliClient::ensureGuestBuvid3(const OnlineAuthState& auth, AuthUpdatedCallback callback) {
    if (!auth.buvid3.isEmpty()) {
        cachedGuestBuvid3_ = auth.buvid3;
        if (callback) callback(auth);
        return;
    }
    if (!cachedGuestBuvid3_.isEmpty()) {
        OnlineAuthState updated = auth;
        updated.buvid3 = cachedGuestBuvid3_;
        if (callback) callback(std::move(updated));
        return;
    }
    QNetworkReply* reply = getJson(QStringLiteral("https://api.bilibili.com/x/frontend/finger/spi"), auth);
    connect(reply, &QNetworkReply::finished, this, [this, reply, updated = auth, callback = std::move(callback)]() mutable {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonObject data = QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("data")).toObject();
            const QString b3 = data.value(QStringLiteral("b_3")).toString().trimmed();
            if (!b3.isEmpty()) {
                cachedGuestBuvid3_ = b3;
                updated.buvid3 = b3;
                emit buvid3Updated(b3);
            }
        }
        if (callback) callback(std::move(updated));
    });
}

void BilibiliClient::ensureWbiKeys(const OnlineAuthState& auth, AuthUpdatedCallback callback, bool forceRefresh) {
    OnlineAuthState startAuth = auth;
    if (startAuth.buvid3.isEmpty() && !cachedGuestBuvid3_.isEmpty()) {
        startAuth.buvid3 = cachedGuestBuvid3_;
    }
    const bool needBuvid = startAuth.buvid3.isEmpty();
    const bool needWbi = forceRefresh || !isBilibiliWbiKeyFresh(startAuth);
    if (!needBuvid && !needWbi) {
        if (callback) callback(std::move(startAuth));
        return;
    }
    struct WbiJoin {
        OnlineAuthState auth;
        bool buvidDone = false;
        bool wbiDone = false;
        AuthUpdatedCallback cb;
    };
    auto st = std::make_shared<WbiJoin>();
    st->auth = std::move(startAuth);
    st->buvidDone = !needBuvid;
    st->wbiDone = !needWbi;
    st->cb = std::move(callback);
    auto finishIfReady = [st]() {
        if (st->buvidDone && st->wbiDone && st->cb) {
            auto cb = std::move(st->cb);
            cb(std::move(st->auth));
        }
    };
    if (needBuvid) {
        QNetworkReply* spiReply = getJson(QStringLiteral("https://api.bilibili.com/x/frontend/finger/spi"), st->auth);
        connect(spiReply, &QNetworkReply::finished, this, [this, spiReply, st, finishIfReady]() {
            spiReply->deleteLater();
            if (spiReply->error() == QNetworkReply::NoError) {
                const QJsonObject data = QJsonDocument::fromJson(spiReply->readAll()).object().value(QStringLiteral("data")).toObject();
                const QString b3 = data.value(QStringLiteral("b_3")).toString().trimmed();
                if (!b3.isEmpty()) {
                    cachedGuestBuvid3_ = b3;
                    st->auth.buvid3 = b3;
                    emit buvid3Updated(b3);
                }
            }
            st->buvidDone = true;
            finishIfReady();
        });
    }
    if (needWbi) {
        QNetworkReply* navReply = getJson(QStringLiteral("https://api.bilibili.com/x/web-interface/nav"), st->auth);
        connect(navReply, &QNetworkReply::finished, this, [this, navReply, st, finishIfReady]() {
            navReply->deleteLater();
            if (navReply->error() == QNetworkReply::NoError) {
                const QJsonObject data = QJsonDocument::fromJson(navReply->readAll()).object().value(QStringLiteral("data")).toObject();
                const QJsonObject wbi = data.value(QStringLiteral("wbi_img")).toObject();
                const QString img = extractWbiKeyFromUrl(wbi.value(QStringLiteral("img_url")).toString());
                const QString sub = extractWbiKeyFromUrl(wbi.value(QStringLiteral("sub_url")).toString());
                if (!img.isEmpty() && !sub.isEmpty()) {
                    st->auth.wbiImgKey = img;
                    st->auth.wbiSubKey = sub;
                    st->auth.wbiFetchedEpochSec = QDateTime::currentSecsSinceEpoch();
                    emit wbiKeysUpdated(img, sub, st->auth.wbiFetchedEpochSec);
                }
            }
            st->wbiDone = true;
            finishIfReady();
        });
    }
}

void BilibiliClient::cancelResolve() {
    ++resolveGen_;
}

void BilibiliClient::expandShortLink(const QUrl& url, const ClassifiedOnlineUrl& original,
                                     const OnlineAuthState& auth, uint64_t gen,
                                     int hopsLeft, bool useGet, ResolveCallback callback) {
    if (hopsLeft <= 0) {
        OnlineStreamResult fail;
        fail.sourcePageUrl = original.canonicalUrl;
        fail.error = QStringLiteral("无法展开 b23.tv 短链，请直接粘贴完整 B 站链接");
        if (callback) callback(std::move(fail));
        return;
    }
    QNetworkRequest req(url);
    req.setTransferTimeout(10000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, bilibiliDefaultUserAgent());
    QNetworkReply* reply = useGet ? nam_->get(req) : nam_->head(req);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, url, original, auth, gen, hopsLeft, useGet, cb = std::move(callback)]() mutable {
        reply->deleteLater();
        if (gen != resolveGen_) return;
        const QUrl redir = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        const bool failedOrNoRedir = (reply->error() != QNetworkReply::NoError) || !redir.isValid();
        if (failedOrNoRedir && !useGet) {
            expandShortLink(url, original, auth, gen, hopsLeft, true, std::move(cb));
            return;
        }
        if (!redir.isValid()) {
            OnlineStreamResult fail;
            fail.sourcePageUrl = original.canonicalUrl;
            fail.error = QStringLiteral("无法展开 b23.tv 短链，请直接粘贴完整 B 站链接");
            if (cb) cb(std::move(fail));
            return;
        }
        QUrl resolvedUrl = reply->url().resolved(redir);
        if (original.pageIndex > 1) {
            QUrlQuery q(resolvedUrl);
            if (!q.hasQueryItem(QStringLiteral("p"))) {
                q.addQueryItem(QStringLiteral("p"), QString::number(original.pageIndex));
                resolvedUrl.setQuery(q);
            }
        }
        const ClassifiedOnlineUrl next = classifyOnlineUrl(resolvedUrl.toString(QUrl::FullyEncoded));
        if (next.supported() && !next.isShortLink) {
            resolveAfterRedirect(next, auth, gen, std::move(cb));
            return;
        }
        if (resolvedUrl.scheme() == QLatin1String("http") || resolvedUrl.scheme() == QLatin1String("https")) {
            expandShortLink(resolvedUrl, original, auth, gen, hopsLeft - 1, false, std::move(cb));
            return;
        }
        OnlineStreamResult fail;
        fail.sourcePageUrl = original.canonicalUrl;
        fail.error = QStringLiteral("无法展开 b23.tv 短链，请直接粘贴完整 B 站链接");
        if (cb) cb(std::move(fail));
    });
}

void BilibiliClient::resolve(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                             ResolveCallback callback) {
    const uint64_t gen = ++resolveGen_;
    if (classified.isShortLink) {
        expandShortLink(QUrl(classified.canonicalUrl, QUrl::StrictMode), classified, auth, gen, 3, false, std::move(callback));
        return;
    }
    resolveAfterRedirect(classified, auth, gen, std::move(callback));
}

void BilibiliClient::resolveAfterRedirect(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                                          uint64_t gen, ResolveCallback callback) {
    if (classified.platform == OnlineStreamPlatform::BilibiliLive) {
        ensureGuestBuvid3(auth, [this, classified, gen, cb = std::move(callback)](OnlineAuthState freshAuth) mutable {
            if (gen != resolveGen_) return;
            resolveLive(classified, freshAuth, gen, std::move(cb));
        });
        return;
    }
    if (classified.platform == OnlineStreamPlatform::BilibiliBangumi) {
        ensureGuestBuvid3(auth, [this, classified, gen, cb = std::move(callback)](OnlineAuthState freshAuth) mutable {
            if (gen != resolveGen_) return;
            resolveBangumi(classified, freshAuth, gen, std::move(cb));
        });
        return;
    }
    resolveVod(classified, auth, gen, std::move(callback));
}

void BilibiliClient::requestVodPlayUrl(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                                       const QString& bvid, const QString& title, const QString& author,
                                       int64_t aid, int64_t cid, double duration,
                                       uint64_t gen, bool retriedWbi, ResolveCallback callback) {
    QMap<QString, QString> params{
        {QStringLiteral("bvid"), bvid},
        {QStringLiteral("cid"), QString::number(cid)},
        {QStringLiteral("qn"), QStringLiteral("127")},
        {QStringLiteral("fnval"), QStringLiteral("4048")},
        {QStringLiteral("fnver"), QStringLiteral("0")},
        {QStringLiteral("fourk"), QStringLiteral("1")},
    };
    const QString signedQuery = signWbiQuery(params, auth.wbiImgKey, auth.wbiSubKey);
    const QString playUrl = QStringLiteral("https://api.bilibili.com/x/player/wbi/playurl?") + signedQuery;
    QNetworkReply* playReply = getJson(playUrl, auth);
    connect(playReply, &QNetworkReply::finished, this,
            [this, playReply, classified, auth, bvid, title, author, aid, cid, duration, gen, retriedWbi,
             cb = std::move(callback)]() mutable {
        playReply->deleteLater();
        if (gen != resolveGen_) return;
        if (playReply->error() != QNetworkReply::NoError) {
            OnlineStreamResult fail;
            fail.platform = OnlineStreamPlatform::BilibiliVideo;
            fail.sourcePageUrl = classified.canonicalUrl;
            fail.error = QStringLiteral("获取 B 站播放流失败");
            if (cb) cb(std::move(fail));
            return;
        }
        const QByteArray payload = playReply->readAll();
        const int apiCode = QJsonDocument::fromJson(payload).object().value(QStringLiteral("code")).toInt(0);
        if ((apiCode == -352 || apiCode == -403) && !retriedWbi) {
            ensureWbiKeys(auth, [this, classified, bvid, title, author, aid, cid, duration, gen,
                                 cb = std::move(cb)](OnlineAuthState refreshedAuth) mutable {
                if (gen != resolveGen_) return;
                requestVodPlayUrl(classified, refreshedAuth, bvid, title, author, aid, cid, duration,
                                  gen, true, std::move(cb));
            }, true);
            return;
        }
        auto res = parseBilibiliDashPlayurl(payload, classified.canonicalUrl,
                                            title, author, aid, cid, duration, auth.hasBilibiliSession());
        if (cb) cb(std::move(res));
    });
}

void BilibiliClient::resolveVod(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                                uint64_t gen, ResolveCallback callback) {
    const bool isBv = classified.videoId.startsWith(QLatin1String("BV"));
    const QString viewUrl = isBv
        ? QStringLiteral("https://api.bilibili.com/x/web-interface/view?bvid=") + classified.videoId
        : QStringLiteral("https://api.bilibili.com/x/web-interface/view?aid=") + classified.videoId.mid(2);

    struct VodJoin {
        bool viewDone = false;
        bool viewOk = false;
        bool wbiDone = false;
        QString error;
        int64_t aid = 0;
        int64_t cid = 0;
        QString bvid;
        QString title;
        QString author;
        double duration = 0.0;
        OnlineAuthState wbiAuth;
        ResolveCallback cb;
    };
    auto st = std::make_shared<VodJoin>();
    st->wbiAuth = auth;
    st->cb = std::move(callback);

    auto dispatch = [this, classified, gen, st]() {
        if (gen != resolveGen_ || !st->cb) return;
        if (st->viewDone && !st->viewOk) {
            OnlineStreamResult fail;
            fail.platform = OnlineStreamPlatform::BilibiliVideo;
            fail.sourcePageUrl = classified.canonicalUrl;
            fail.error = st->error;
            auto cb = std::move(st->cb);
            cb(std::move(fail));
            return;
        }
        if (st->viewDone && st->wbiDone && st->viewOk) {
            auto cb = std::move(st->cb);
            requestVodPlayUrl(classified, st->wbiAuth, st->bvid, st->title, st->author,
                              st->aid, st->cid, st->duration, gen, false, std::move(cb));
        }
    };

    // Launch `view` and `ensureWbiKeys` (spi + nav) in parallel to eliminate 1-2 serial RTTs.
    QNetworkReply* viewReply = getJson(viewUrl, auth);
    connect(viewReply, &QNetworkReply::finished, this, [this, viewReply, classified, gen, st, dispatch]() {
        viewReply->deleteLater();
        if (gen != resolveGen_) return;
        if (viewReply->error() != QNetworkReply::NoError) {
            st->error = QStringLiteral("获取 B 站视频信息失败，请检查网络连接");
            st->viewOk = false;
            st->viewDone = true;
            dispatch();
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(viewReply->readAll()).object();
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        if (root.value(QStringLiteral("code")).toInt(-1) != 0 || data.isEmpty()) {
            st->error = root.value(QStringLiteral("message")).toString(QStringLiteral("视频不存在或不可访问"));
            st->viewOk = false;
            st->viewDone = true;
            dispatch();
            return;
        }

        st->aid = data.value(QStringLiteral("aid")).toInteger(0);
        st->bvid = data.value(QStringLiteral("bvid")).toString(classified.videoId);
        st->title = data.value(QStringLiteral("title")).toString().trimmed();
        st->author = data.value(QStringLiteral("owner")).toObject().value(QStringLiteral("name")).toString().trimmed();
        st->cid = data.value(QStringLiteral("cid")).toInteger(0);
        st->duration = data.value(QStringLiteral("duration")).toDouble(0.0);

        const QJsonArray pages = data.value(QStringLiteral("pages")).toArray();
        if (classified.pageIndex > 1 && classified.pageIndex <= pages.size()) {
            const QJsonObject pg = pages.at(classified.pageIndex - 1).toObject();
            const int64_t pgCid = pg.value(QStringLiteral("cid")).toInteger(0);
            if (pgCid > 0) st->cid = pgCid;
            const double pgDur = pg.value(QStringLiteral("duration")).toDouble(0.0);
            if (pgDur > 0.0) st->duration = pgDur;
            const QString part = pg.value(QStringLiteral("part")).toString().trimmed();
            if (!part.isEmpty()) st->title += QStringLiteral(" · P%1 %2").arg(classified.pageIndex).arg(part);
        }
        st->viewOk = true;
        st->viewDone = true;
        dispatch();
    });

    ensureWbiKeys(auth, [this, gen, st, dispatch](OnlineAuthState freshAuth) mutable {
        if (gen != resolveGen_) return;
        st->wbiAuth = std::move(freshAuth);
        st->wbiDone = true;
        dispatch();
    });
}

void BilibiliClient::resolveBangumi(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                                    uint64_t gen, ResolveCallback callback) {
    const bool isEp = classified.videoId.startsWith(QLatin1String("ep"));
    const QString idNum = classified.videoId.mid(2);
    const QString seasonUrl = isEp
        ? QStringLiteral("https://api.bilibili.com/pgc/view/web/season?ep_id=") + idNum
        : QStringLiteral("https://api.bilibili.com/pgc/view/web/season?season_id=") + idNum;

    QNetworkReply* reply = getJson(seasonUrl, auth);
    connect(reply, &QNetworkReply::finished, this, [this, reply, classified, isEp, idNum, auth, gen, cb = std::move(callback)]() mutable {
        reply->deleteLater();
        if (gen != resolveGen_) return;
        if (reply->error() != QNetworkReply::NoError) {
            OnlineStreamResult fail;
            fail.platform = OnlineStreamPlatform::BilibiliBangumi;
            fail.sourcePageUrl = classified.canonicalUrl;
            fail.error = QStringLiteral("获取 B 站番剧信息失败");
            if (cb) cb(std::move(fail));
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonObject result = root.value(QStringLiteral("result")).toObject();
        const QJsonArray episodes = result.value(QStringLiteral("episodes")).toArray();
        QJsonObject chosenEp;
        bool matchedExact = false;
        const int64_t wantedEp = isEp ? idNum.toLongLong() : 0;
        auto scanEpisodes = [&](const QJsonArray& arr) {
            for (const QJsonValue& ev : arr) {
                const QJsonObject ep = ev.toObject();
                if (chosenEp.isEmpty()) chosenEp = ep;
                if (wantedEp > 0 && ep.value(QStringLiteral("id")).toInteger(0) == wantedEp) {
                    chosenEp = ep;
                    matchedExact = true;
                    return;
                }
            }
        };
        scanEpisodes(episodes);
        if (!matchedExact) {
            const QJsonArray sections = result.value(QStringLiteral("section")).toArray();
            for (const QJsonValue& sv : sections) {
                scanEpisodes(sv.toObject().value(QStringLiteral("episodes")).toArray());
                if (matchedExact) break;
            }
        }
        if (chosenEp.isEmpty()) {
            OnlineStreamResult fail;
            fail.platform = OnlineStreamPlatform::BilibiliBangumi;
            fail.sourcePageUrl = classified.canonicalUrl;
            fail.error = QStringLiteral("未找到可播放的番剧剧集");
            if (cb) cb(std::move(fail));
            return;
        }
        const int64_t epId = chosenEp.value(QStringLiteral("id")).toInteger(wantedEp);
        const int64_t aid = chosenEp.value(QStringLiteral("aid")).toInteger(0);
        const int64_t cid = chosenEp.value(QStringLiteral("cid")).toInteger(0);
        const QString seasonTitle = result.value(QStringLiteral("season_title")).toString();
        const QString epTitle = chosenEp.value(QStringLiteral("share_copy")).toString(
            chosenEp.value(QStringLiteral("long_title")).toString());
        const QString title = epTitle.isEmpty() ? seasonTitle : epTitle;
        const double duration = chosenEp.value(QStringLiteral("duration")).toDouble(0.0) / 1000.0;

        const QString playUrl = QStringLiteral("https://api.bilibili.com/pgc/player/web/v2/playurl?ep_id=%1&cid=%2&qn=127&fnval=4048&fnver=0&fourk=1")
            .arg(epId).arg(cid);
        QNetworkReply* playReply = getJson(playUrl, auth);
        connect(playReply, &QNetworkReply::finished, this,
                [this, playReply, classified, title, aid, cid, epId, duration, loggedIn = auth.hasBilibiliSession(), gen, cb = std::move(cb)]() mutable {
            playReply->deleteLater();
            if (gen != resolveGen_) return;
            if (playReply->error() != QNetworkReply::NoError) {
                OnlineStreamResult fail;
                fail.platform = OnlineStreamPlatform::BilibiliBangumi;
                fail.sourcePageUrl = classified.canonicalUrl;
                fail.error = QStringLiteral("获取 B 站番剧播放流失败");
                if (cb) cb(std::move(fail));
                return;
            }
            auto res = parseBilibiliDashPlayurl(playReply->readAll(), classified.canonicalUrl,
                                                title, QStringLiteral("B站番剧"), aid, cid, duration, loggedIn);
            res.platform = OnlineStreamPlatform::BilibiliBangumi;
            res.epId = epId;
            if (cb) cb(std::move(res));
        });
    });
}

void BilibiliClient::resolveLive(const ClassifiedOnlineUrl& classified, const OnlineAuthState& auth,
                                 uint64_t gen, ResolveCallback callback) {
    const QString initUrl = QStringLiteral("https://api.live.bilibili.com/room/v1/Room/room_init?id=") + classified.videoId;
    QNetworkReply* initReply = getJson(initUrl, auth, QStringLiteral("https://live.bilibili.com/"));
    connect(initReply, &QNetworkReply::finished, this, [this, initReply, classified, auth, gen, cb = std::move(callback)]() mutable {
        initReply->deleteLater();
        if (gen != resolveGen_) return;
        if (initReply->error() != QNetworkReply::NoError) {
            OnlineStreamResult fail;
            fail.platform = OnlineStreamPlatform::BilibiliLive;
            fail.sourcePageUrl = classified.canonicalUrl;
            fail.error = QStringLiteral("获取 B 站直播间信息失败");
            if (cb) cb(std::move(fail));
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(initReply->readAll()).object();
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const int64_t roomId = data.value(QStringLiteral("room_id")).toInteger(classified.videoId.toLongLong());
        const int liveStatus = data.value(QStringLiteral("live_status")).toInt(0);
        if (root.value(QStringLiteral("code")).toInt(-1) != 0 || roomId <= 0) {
            OnlineStreamResult fail;
            fail.platform = OnlineStreamPlatform::BilibiliLive;
            fail.sourcePageUrl = classified.canonicalUrl;
            fail.error = QStringLiteral("直播间不存在");
            if (cb) cb(std::move(fail));
            return;
        }
        if (liveStatus != 1) {
            OnlineStreamResult fail;
            fail.platform = OnlineStreamPlatform::BilibiliLive;
            fail.sourcePageUrl = classified.canonicalUrl;
            fail.roomId = roomId;
            fail.error = QStringLiteral("该直播间当前未开播");
            if (cb) cb(std::move(fail));
            return;
        }

        const QString playInfoUrl = QStringLiteral(
            "https://api.live.bilibili.com/xlive/web-room/v2/index/getRoomPlayInfo?"
            "room_id=%1&protocol=0,1&format=0,1,2&codec=0,1&qn=10000&ptype=8&platform=web").arg(roomId);
        QNetworkReply* playReply = getJson(playInfoUrl, auth, QStringLiteral("https://live.bilibili.com/"));
        connect(playReply, &QNetworkReply::finished, this, [this, playReply, classified, roomId, gen, cb = std::move(cb)]() mutable {
            playReply->deleteLater();
            if (gen != resolveGen_) return;
            if (playReply->error() != QNetworkReply::NoError) {
                OnlineStreamResult fail;
                fail.platform = OnlineStreamPlatform::BilibiliLive;
                fail.sourcePageUrl = classified.canonicalUrl;
                fail.error = QStringLiteral("获取直播流地址失败");
                if (cb) cb(std::move(fail));
                return;
            }
            const QString title = QStringLiteral("B站直播 #%1").arg(roomId);
            auto res = parseBilibiliLivePlayInfo(playReply->readAll(), classified.canonicalUrl, roomId, title, {});
            if (cb) cb(std::move(res));
        });
    });
}

void BilibiliClient::fetchSubtitles(int64_t aid, int64_t cid, const OnlineAuthState& auth,
                                    const QString& subsDir, SubtitlesCallback callback) {
    if (aid <= 0 || cid <= 0 || !callback) {
        if (callback) callback({});
        return;
    }
    ensureWbiKeys(auth, [this, aid, cid, subsDir, cb = std::move(callback)](OnlineAuthState freshAuth) mutable {
        QMap<QString, QString> params{
            {QStringLiteral("aid"), QString::number(aid)},
            {QStringLiteral("cid"), QString::number(cid)},
        };
        const QString url = QStringLiteral("https://api.bilibili.com/x/player/wbi/v2?") +
            signWbiQuery(params, freshAuth.wbiImgKey, freshAuth.wbiSubKey);
        QNetworkReply* reply = getJson(url, freshAuth);
        connect(reply, &QNetworkReply::finished, this, [this, reply, cid, subsDir, freshAuth, cb = std::move(cb)]() mutable {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError) { cb({}); return; }
            const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
            const QJsonArray arr = root.value(QStringLiteral("data")).toObject()
                .value(QStringLiteral("subtitle")).toObject()
                .value(QStringLiteral("subtitles")).toArray();
            QList<OnlineSubtitleOption> list;
            for (const QJsonValue& sv : arr) {
                const QJsonObject so = sv.toObject();
                QString subUrl = so.value(QStringLiteral("subtitle_url")).toString().trimmed();
                if (subUrl.startsWith(QLatin1String("//"))) subUrl = QStringLiteral("https:") + subUrl;
                if (subUrl.isEmpty()) continue;
                OnlineSubtitleOption opt;
                opt.language = so.value(QStringLiteral("lan")).toString();
                opt.label = so.value(QStringLiteral("lan_doc")).toString(opt.language);
                opt.url = subUrl;
                opt.format = QStringLiteral("bcc");
                list.push_back(std::move(opt));
                if (list.size() >= 4) break;
            }
            if (list.isEmpty()) { cb({}); return; }

            QDir().mkpath(subsDir);
            auto shared = std::make_shared<QList<OnlineSubtitleOption>>(std::move(list));
            auto remaining = std::make_shared<int>(shared->size());
            auto sharedCb = std::make_shared<SubtitlesCallback>(std::move(cb));
            for (int idx = 0; idx < shared->size(); ++idx) {
                QNetworkReply* dl = getJson((*shared)[idx].url, freshAuth);
                connect(dl, &QNetworkReply::finished, this, [dl, shared, idx, cid, subsDir, remaining, sharedCb] {
                    dl->deleteLater();
                    if (dl->error() == QNetworkReply::NoError) {
                        const QString srt = convertBilibiliBccToSrt(dl->readAll());
                        if (!srt.isEmpty()) {
                            QString safeLang = (*shared)[idx].language;
                            safeLang.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")), QStringLiteral("_"));
                            const QString outPath = QDir(subsDir).filePath(
                                QStringLiteral("bili-%1-%2.srt").arg(cid).arg(safeLang.isEmpty() ? QString::number(idx) : safeLang));
                            QSaveFile out(outPath);
                            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                                out.write(srt.toUtf8());
                                if (out.commit()) (*shared)[idx].localPath = outPath;
                            }
                        }
                    }
                    if (--(*remaining) == 0) {
                        QList<OnlineSubtitleOption> ready;
                        for (const auto& s : *shared) if (!s.localPath.isEmpty()) ready.push_back(s);
                        (*sharedCb)(std::move(ready));
                    }
                });
            }
        });
    });
}

void BilibiliClient::fetchVodDanmaku(int64_t cid, double durationSeconds, const OnlineAuthState& auth,
                                     DanmakuCallback callback) {
    if (cid <= 0 || !callback) return;
    const uint64_t gen = ++danmakuGen_;
    const int segments = std::clamp(int(std::ceil(std::max(durationSeconds, 60.0) / 360.0)), 1, 12);
    ensureWbiKeys(auth, [this, cid, segments, gen, cb = std::move(callback)](OnlineAuthState freshAuth) mutable {
        if (gen != danmakuGen_) return;
        auto combined = std::make_shared<QVector<DanmakuItem>>();
        auto remaining = std::make_shared<int>(segments);
        auto sharedCb = std::make_shared<DanmakuCallback>(std::move(cb));
        for (int seg = 1; seg <= segments; ++seg) {
            QMap<QString, QString> params{
                {QStringLiteral("type"), QStringLiteral("1")},
                {QStringLiteral("oid"), QString::number(cid)},
                {QStringLiteral("segment_index"), QString::number(seg)},
            };
            const QString url = QStringLiteral("https://api.bilibili.com/x/v2/dm/wbi/web/seg.so?") +
                signWbiQuery(params, freshAuth.wbiImgKey, freshAuth.wbiSubKey);
            QNetworkReply* reply = getJson(url, freshAuth);
            connect(reply, &QNetworkReply::finished, this, [this, reply, gen, combined, remaining, sharedCb] {
                reply->deleteLater();
                if (gen != danmakuGen_) return;
                if (reply->error() == QNetworkReply::NoError) {
                    combined->append(parseBilibiliDanmakuSeg(reply->readAll()));
                }
                if (--(*remaining) == 0) {
                    std::sort(combined->begin(), combined->end(), [](const DanmakuItem& a, const DanmakuItem& b) {
                        return a.progressMs < b.progressMs;
                    });
                    (*sharedCb)(std::move(*combined));
                }
            });
        }
    });
}

void BilibiliClient::connectLiveDanmaku(int64_t roomId, const OnlineAuthState& auth) {
    disconnectLiveDanmaku();
    if (roomId <= 0) return;
    liveRoomId_ = roomId;
    liveUid_ = auth.dedeUserId.toLongLong();
    ensureWbiKeys(auth, [this, roomId](OnlineAuthState freshAuth) {
        if (liveRoomId_ != roomId) return;
        liveBuvid_ = freshAuth.buvid3;
        QMap<QString, QString> params{
            {QStringLiteral("id"), QString::number(roomId)},
            {QStringLiteral("type"), QStringLiteral("0")},
        };
        const QString url = QStringLiteral("https://api.live.bilibili.com/xlive/web-room/v1/index/getDanmuInfo?") +
            signWbiQuery(params, freshAuth.wbiImgKey, freshAuth.wbiSubKey);
        QNetworkReply* reply = getJson(url, freshAuth, QStringLiteral("https://live.bilibili.com/"));
        connect(reply, &QNetworkReply::finished, this, [this, reply, roomId] {
            reply->deleteLater();
            if (liveRoomId_ != roomId) return;
            QString wsHost = QStringLiteral("broadcastlv.chat.bilibili.com");
            int wsPort = 443;
            liveToken_.clear();
            if (reply->error() == QNetworkReply::NoError) {
                const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
                if (root.value(QStringLiteral("code")).toInt(-1) == 0) {
                    const QJsonObject data = root.value(QStringLiteral("data")).toObject();
                    liveToken_ = data.value(QStringLiteral("token")).toString();
                    const QJsonArray hosts = data.value(QStringLiteral("host_list")).toArray();
                    if (!hosts.isEmpty() && hosts.first().isObject()) {
                        const QJsonObject h = hosts.first().toObject();
                        const QString candHost = h.value(QStringLiteral("host")).toString();
                        const int candPort = h.value(QStringLiteral("wss_port")).toInt(443);
                        if (!candHost.isEmpty()) {
                            wsHost = candHost;
                            wsPort = candPort > 0 ? candPort : 443;
                        }
                    }
                }
            }
            const QString wsUrl = QStringLiteral("wss://%1:%2/sub").arg(wsHost).arg(wsPort);
            liveWs_->connectToUrl(wsUrl, {
                {QStringLiteral("Origin"), QStringLiteral("https://live.bilibili.com")},
                {QStringLiteral("User-Agent"), bilibiliDefaultUserAgent()},
            });
        });
    });
}

void BilibiliClient::disconnectLiveDanmaku() {
    liveRoomId_ = 0;
    liveUid_ = 0;
    liveToken_.clear();
    liveBuvid_.clear();
    if (liveHeartbeatTimer_) liveHeartbeatTimer_->stop();
    if (liveWs_) liveWs_->close();
}

} // namespace veyra::media
