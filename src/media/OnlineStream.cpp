// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/media/OnlineStream.h"
#include "veyra/Log.h"
#include "veyra/ui/NetworkHistory.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSslSocket>
#include <QUrl>
#include <QUrlQuery>
#include <QtEndian>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace veyra::media {
namespace {

bool isHttpScheme(const QString& scheme) {
    return scheme == QLatin1String("http") || scheme == QLatin1String("https");
}

bool hostMatches(const QString& host, QLatin1String domain) {
    return host == domain || host.endsWith(QLatin1String(".") + domain);
}

int codecScore(const QString& vcodec) {
    const QString c = vcodec.toLower();
    if (c.startsWith(QLatin1String("av01")) || c.contains(QLatin1String("av1"))) return 40;
    if (c.startsWith(QLatin1String("hev1")) || c.startsWith(QLatin1String("hvc1")) ||
        c.contains(QLatin1String("hevc")) || c.contains(QLatin1String("h265"))) return 35;
    if (c.startsWith(QLatin1String("vp09")) || c.startsWith(QLatin1String("vp9"))) return 30;
    if (c.startsWith(QLatin1String("avc1")) || c.contains(QLatin1String("h264"))) return 20;
    return 10;
}

QString shortCodecName(const QString& codec) {
    const QString c = codec.toLower();
    if (c.startsWith(QLatin1String("av01")) || c.contains(QLatin1String("av1"))) return QStringLiteral("AV1");
    if (c.startsWith(QLatin1String("hev1")) || c.startsWith(QLatin1String("hvc1")) ||
        c.contains(QLatin1String("hevc")) || c.contains(QLatin1String("h265"))) return QStringLiteral("HEVC");
    if (c.startsWith(QLatin1String("vp09")) || c.startsWith(QLatin1String("vp9"))) return QStringLiteral("VP9");
    if (c.startsWith(QLatin1String("avc1")) || c.contains(QLatin1String("h264"))) return QStringLiteral("H.264");
    if (c.startsWith(QLatin1String("opus"))) return QStringLiteral("Opus");
    if (c.startsWith(QLatin1String("mp4a")) || c.contains(QLatin1String("aac"))) return QStringLiteral("AAC");
    if (c.contains(QLatin1String("flac"))) return QStringLiteral("FLAC");
    if (c.contains(QLatin1String("ec-3")) || c.contains(QLatin1String("ac-3"))) return QStringLiteral("Dolby");
    return codec.section(u'.', 0, 0).toUpper();
}

int audioCodecScore(const QString& acodec, const QString& ext) {
    const QString c = acodec.toLower();
    if (c.contains(QLatin1String("flac"))) return 50;
    if (c.contains(QLatin1String("opus"))) return 40;
    if (c.startsWith(QLatin1String("mp4a")) || c.contains(QLatin1String("aac")) || ext == QLatin1String("m4a")) return 35;
    return 15;
}

bool isValidMediaHttpUrl(const QString& raw) {
    const QUrl u(raw.trimmed(), QUrl::StrictMode);
    return u.isValid() && isHttpScheme(u.scheme().toLower()) && !u.host().isEmpty() && u.userInfo().isEmpty();
}

QString qualityBadgeFromSpec(int height, double fps, bool hdr, bool dolbyVision) {
    QString base;
    if (height >= 4320) base = QStringLiteral("8K");
    else if (height >= 2160) base = QStringLiteral("4K");
    else if (height >= 1440) base = QStringLiteral("1440P");
    else if (height >= 1080) base = QStringLiteral("1080P");
    else if (height >= 720) base = QStringLiteral("720P");
    else if (height > 0) base = QStringLiteral("%1P").arg(height);
    else base = QStringLiteral("AUTO");
    if (fps >= 55.0) base += QStringLiteral("60");
    if (dolbyVision) base += QStringLiteral(" DoVi");
    else if (hdr) base += QStringLiteral(" HDR");
    return base;
}

QString unescapeTwitchTagValue(const QString& raw) {
    QString out;
    out.reserve(raw.size());
    for (qsizetype i = 0; i < raw.size(); ++i) {
        if (raw[i] == u'\\' && i + 1 < raw.size()) {
            const QChar next = raw[++i];
            if (next == u':') out.append(u';');
            else if (next == u's') out.append(u' ');
            else if (next == u'\\') out.append(u'\\');
            else if (next == u'r') out.append(u'\r');
            else if (next == u'n') out.append(u'\n');
            else out.append(next);
        } else {
            out.append(raw[i]);
        }
    }
    return out;
}

} // namespace

QString OnlineAuthState::cookieHeader() const {
    QStringList parts;
    if (!sessData.isEmpty()) parts << (QStringLiteral("SESSDATA=") + sanitizeHeaderValue(sessData));
    if (!biliJct.isEmpty()) parts << (QStringLiteral("bili_jct=") + sanitizeHeaderValue(biliJct));
    if (!dedeUserId.isEmpty()) parts << (QStringLiteral("DedeUserID=") + sanitizeHeaderValue(dedeUserId));
    if (!buvid3.isEmpty()) parts << (QStringLiteral("buvid3=") + sanitizeHeaderValue(buvid3));
    return parts.join(QStringLiteral("; "));
}

QString sanitizeHeaderName(const QString& name) {
    QString out;
    out.reserve(name.size());
    for (const QChar ch : name.trimmed()) {
        const ushort u = ch.unicode();
        if ((u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') ||
            u == '-' || u == '_' || u == '.' || u == '!' || u == '#' || u == '$' || u == '%' ||
            u == '&' || u == '\'' || u == '*' || u == '+' || u == '^' || u == '`' || u == '|' || u == '~') {
            out.append(ch);
        }
    }
    return out;
}

QString sanitizeHeaderValue(const QString& value) {
    QString out;
    out.reserve(value.size());
    for (const QChar ch : value) {
        const ushort u = ch.unicode();
        if (u == '\r' || u == '\n' || u == '\0') continue;
        if (u < 0x20 && u != '\t') continue;
        if (u == 0x7F) continue;
        out.append(ch);
    }
    return out.trimmed();
}

QString formatFfmpegHeaders(const QMap<QString, QString>& headers, QString* outUserAgent) {
    QString block;
    if (outUserAgent) outUserAgent->clear();
    for (auto it = headers.cbegin(); it != headers.cend(); ++it) {
        const QString name = sanitizeHeaderName(it.key());
        const QString val = sanitizeHeaderValue(it.value());
        if (name.isEmpty() || val.isEmpty()) continue;
        if (name.compare(QLatin1String("User-Agent"), Qt::CaseInsensitive) == 0) {
            if (outUserAgent) *outUserAgent = val;
            continue;
        }
        block += name + QStringLiteral(": ") + val + QStringLiteral("\r\n");
    }
    return block;
}

QString redactUrlForLog(const QString& url) {
    const QUrl parsed(url.trimmed(), QUrl::StrictMode);
    if (!parsed.isValid() || parsed.host().isEmpty()) return QStringLiteral("<invalid-url>");
    QUrl clean;
    clean.setScheme(parsed.scheme());
    clean.setHost(parsed.host());
    if (parsed.port() > 0) clean.setPort(parsed.port());
    clean.setPath(parsed.path());
    return clean.toString();
}

ClassifiedOnlineUrl classifyOnlineUrl(const QString& rawUrl) {
    ClassifiedOnlineUrl out;
    const QString trimmed = rawUrl.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 8192) return out;

    const QUrl url(trimmed, QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || !isHttpScheme(scheme) || url.host().isEmpty() || !url.userInfo().isEmpty()) {
        return out;
    }

    const QString host = url.host().toLower();
    const QString path = url.path();
    const QUrlQuery query(url);

    // --- Bilibili short link (b23.tv) ---
    if (host == QLatin1String("b23.tv") || host == QLatin1String("www.b23.tv")) {
        static const QRegularExpression kB23Re(QStringLiteral("^/([0-9A-Za-z_-]{4,64})/?$"));
        const auto m = kB23Re.match(path);
        if (m.hasMatch()) {
            out.platform = OnlineStreamPlatform::BilibiliVideo;
            out.platformId = QStringLiteral("bilibili");
            out.platformLabel = QStringLiteral("B站短链");
            out.videoId = m.captured(1);
            out.isShortLink = true;
            out.canonicalUrl = QStringLiteral("https://b23.tv/") + out.videoId;
        }
        return out;
    }

    // --- Bilibili Live ---
    if (host == QLatin1String("live.bilibili.com")) {
        static const QRegularExpression kLiveRe(QStringLiteral("^/(?:blanc/|h5/)?(\\d+)(?:/.*)?$"));
        const auto m = kLiveRe.match(path);
        if (m.hasMatch()) {
            out.platform = OnlineStreamPlatform::BilibiliLive;
            out.platformId = QStringLiteral("bilibili");
            out.platformLabel = QStringLiteral("B站直播");
            out.videoId = m.captured(1);
            out.isLive = true;
            out.canonicalUrl = QStringLiteral("https://live.bilibili.com/") + out.videoId;
        }
        return out;
    }

    // --- Bilibili VOD & Bangumi ---
    if (hostMatches(host, QLatin1String("bilibili.com"))) {
        static const QRegularExpression kVideoRe(QStringLiteral("^/video/(BV[0-9A-Za-z]{10}|av\\d+)(?:/.*)?$"),
                                                 QRegularExpression::CaseInsensitiveOption);
        if (const auto m = kVideoRe.match(path); m.hasMatch()) {
            QString vid = m.captured(1);
            if (vid.startsWith(QLatin1String("bv"), Qt::CaseInsensitive)) {
                vid = QStringLiteral("BV") + vid.mid(2);
            } else {
                vid = QStringLiteral("av") + vid.mid(2);
            }
            bool okP = false;
            const int p = query.queryItemValue(QStringLiteral("p")).toInt(&okP);
            out.platform = OnlineStreamPlatform::BilibiliVideo;
            out.platformId = QStringLiteral("bilibili");
            out.platformLabel = QStringLiteral("B站视频");
            out.videoId = vid;
            out.pageIndex = (okP && p >= 1 && p <= 9999) ? p : 1;
            out.canonicalUrl = QStringLiteral("https://www.bilibili.com/video/") + vid
                + (out.pageIndex > 1 ? QStringLiteral("?p=%1").arg(out.pageIndex) : QString());
            return out;
        }

        static const QRegularExpression kBangumiRe(QStringLiteral("^/bangumi/play/((?:ep|ss)\\d+)(?:/.*)?$"),
                                                   QRegularExpression::CaseInsensitiveOption);
        if (const auto m = kBangumiRe.match(path); m.hasMatch()) {
            const QString id = m.captured(1).toLower();
            out.platform = OnlineStreamPlatform::BilibiliBangumi;
            out.platformId = QStringLiteral("bilibili");
            out.platformLabel = QStringLiteral("B站番剧");
            out.videoId = id;
            out.canonicalUrl = QStringLiteral("https://www.bilibili.com/bangumi/play/") + id;
            return out;
        }
        return out;
    }

    // --- YouTube ---
    if (host == QLatin1String("youtu.be")) {
        static const QRegularExpression kShortYtRe(QStringLiteral("^/([0-9A-Za-z_-]{6,32})/?$"));
        if (const auto m = kShortYtRe.match(path); m.hasMatch()) {
            out.platform = OnlineStreamPlatform::YouTube;
            out.platformId = QStringLiteral("youtube");
            out.platformLabel = QStringLiteral("YouTube");
            out.videoId = m.captured(1);
            out.canonicalUrl = QStringLiteral("https://www.youtube.com/watch?v=") + out.videoId;
        }
        return out;
    }
    if (hostMatches(host, QLatin1String("youtube.com"))) {
        static const QRegularExpression kIdRe(QStringLiteral("^[0-9A-Za-z_-]{6,32}$"));
        if (path == QLatin1String("/watch")) {
            const QString v = query.queryItemValue(QStringLiteral("v"));
            if (kIdRe.match(v).hasMatch()) {
                out.platform = OnlineStreamPlatform::YouTube;
                out.platformId = QStringLiteral("youtube");
                out.platformLabel = QStringLiteral("YouTube");
                out.videoId = v;
                out.canonicalUrl = QStringLiteral("https://www.youtube.com/watch?v=") + v;
                return out;
            }
        }
        static const QRegularExpression kLiveShortRe(QStringLiteral("^/(live|shorts|embed)/([0-9A-Za-z_-]{6,32})(?:/.*)?$"));
        if (const auto m = kLiveShortRe.match(path); m.hasMatch()) {
            out.platform = OnlineStreamPlatform::YouTube;
            out.platformId = QStringLiteral("youtube");
            out.isLive = (m.captured(1) == QLatin1String("live"));
            out.platformLabel = out.isLive ? QStringLiteral("YouTube 直播") : QStringLiteral("YouTube");
            out.videoId = m.captured(2);
            out.canonicalUrl = out.isLive
                ? (QStringLiteral("https://www.youtube.com/live/") + out.videoId)
                : (QStringLiteral("https://www.youtube.com/watch?v=") + out.videoId);
            return out;
        }
        return out;
    }

    // --- Twitch ---
    if (host == QLatin1String("clips.twitch.tv")) {
        static const QRegularExpression kClipRe(QStringLiteral("^/([0-9A-Za-z_-]{4,128})/?$"));
        if (const auto m = kClipRe.match(path); m.hasMatch()) {
            out.platform = OnlineStreamPlatform::TwitchVod;
            out.platformId = QStringLiteral("twitch");
            out.platformLabel = QStringLiteral("Twitch 剪辑");
            out.videoId = m.captured(1);
            out.isClip = true;
            out.canonicalUrl = QStringLiteral("https://clips.twitch.tv/") + out.videoId;
        }
        return out;
    }
    if (hostMatches(host, QLatin1String("twitch.tv"))) {
        static const QRegularExpression kVodRe(QStringLiteral("^/videos/(\\d+)(?:/.*)?$"));
        if (const auto m = kVodRe.match(path); m.hasMatch()) {
            out.platform = OnlineStreamPlatform::TwitchVod;
            out.platformId = QStringLiteral("twitch");
            out.platformLabel = QStringLiteral("Twitch 回放");
            out.videoId = m.captured(1);
            out.canonicalUrl = QStringLiteral("https://www.twitch.tv/videos/") + out.videoId;
            return out;
        }
        static const QRegularExpression kChannelClipRe(QStringLiteral("^/([A-Za-z0-9_]{2,32})/clip/([0-9A-Za-z_-]{4,128})(?:/.*)?$"));
        if (const auto m = kChannelClipRe.match(path); m.hasMatch()) {
            out.platform = OnlineStreamPlatform::TwitchVod;
            out.platformId = QStringLiteral("twitch");
            out.platformLabel = QStringLiteral("Twitch 剪辑");
            out.videoId = m.captured(2);
            out.isClip = true;
            out.canonicalUrl = QStringLiteral("https://www.twitch.tv/%1/clip/%2").arg(m.captured(1).toLower(), out.videoId);
            return out;
        }
        static const QRegularExpression kChannelRe(QStringLiteral("^/([A-Za-z0-9_]{2,32})/?$"));
        if (const auto m = kChannelRe.match(path); m.hasMatch()) {
            const QString ch = m.captured(1).toLower();
            static const QSet<QString> kReserved{
                QStringLiteral("directory"), QStringLiteral("settings"), QStringLiteral("downloads"),
                QStringLiteral("jobs"), QStringLiteral("p"), QStringLiteral("login"), QStringLiteral("signup"),
                QStringLiteral("search"), QStringLiteral("following"), QStringLiteral("subscriptions"),
                QStringLiteral("inventory"), QStringLiteral("drops"), QStringLiteral("wallet"),
                QStringLiteral("turbo"), QStringLiteral("videos"), QStringLiteral("clips"),
                QStringLiteral("moderator"), QStringLiteral("popout"), QStringLiteral("prime"),
            };
            if (!kReserved.contains(ch)) {
                out.platform = OnlineStreamPlatform::TwitchLive;
                out.platformId = QStringLiteral("twitch");
                out.platformLabel = QStringLiteral("Twitch 直播");
                out.videoId = ch;
                out.isLive = true;
                out.canonicalUrl = QStringLiteral("https://www.twitch.tv/") + ch;
                return out;
            }
        }
    }
    return out;
}

OnlineStreamResult parseYtDlpJson(const QByteArray& jsonBytes, const QString& sourcePageUrl,
                                  OnlineStreamPlatform platform) {
    OnlineStreamResult res;
    res.platform = platform;
    res.sourcePageUrl = sourcePageUrl;

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        res.error = QStringLiteral("解析 yt-dlp 输出失败");
        return res;
    }
    const QJsonObject root = doc.object();
    res.title = root.value(QStringLiteral("title")).toString().trimmed();
    res.author = root.value(QStringLiteral("uploader")).toString().trimmed();
    if (res.author.isEmpty()) res.author = root.value(QStringLiteral("channel")).toString().trimmed();
    res.resolvedPageUrl = root.value(QStringLiteral("webpage_url")).toString().trimmed();
    if (res.resolvedPageUrl.isEmpty()) res.resolvedPageUrl = sourcePageUrl;
    res.isLive = root.value(QStringLiteral("is_live")).toBool(false);
    res.durationSeconds = std::max(0.0, root.value(QStringLiteral("duration")).toDouble(0.0));

    auto collectHeaders = [](const QJsonObject& obj) {
        QMap<QString, QString> out;
        const QJsonObject hdrs = obj.value(QStringLiteral("http_headers")).toObject();
        for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
            if (it.value().isString()) out.insert(it.key(), it.value().toString());
        }
        return out;
    };
    auto findHeaderCI = [](const QMap<QString, QString>& hdrs, const QString& key) -> QString {
        for (auto it = hdrs.cbegin(); it != hdrs.cend(); ++it) {
            if (it.key().compare(key, Qt::CaseInsensitive) == 0) return it.value();
        }
        return {};
    };
    auto isUnplayableFormat = [](const QJsonObject& f) -> bool {
        const QJsonValue drmVal = f.value(QStringLiteral("has_drm"));
        if ((drmVal.isBool() && drmVal.toBool()) ||
            (drmVal.isString() && drmVal.toString().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)) {
            return true;
        }
        const QString protocol = f.value(QStringLiteral("protocol")).toString().toLower();
        const QString vcodec = f.value(QStringLiteral("vcodec")).toString().toLower();
        const QString ext = f.value(QStringLiteral("ext")).toString().toLower();
        if (protocol == QLatin1String("http_dash_segments") || protocol == QLatin1String("sabr") ||
            protocol == QLatin1String("mhtml") || vcodec == QLatin1String("images") ||
            ext == QLatin1String("mhtml")) {
            return true;
        }
        return false;
    };

    QMap<QString, QString> rootHeaders = collectHeaders(root);
    const QString rootUa = findHeaderCI(rootHeaders, QStringLiteral("User-Agent"));

    // 1. Collect playable audio-only streams ranked by original/default language first,
    //    penalizing dubbed & audio-description tracks, then codec/bitrate.
    struct AudioCand {
        QString url;
        QString codec;
        QString formatId;
        QString userAgent;
        double abr = 0.0;
        int64_t score = INT64_MIN;
        bool isHls = false;
    };
    auto isHlsFormat = [](const QString& protocol, const QString& url) -> bool {
        return protocol == QLatin1String("m3u8_native") || protocol == QLatin1String("m3u8") ||
            url.contains(QLatin1String(".m3u8"), Qt::CaseInsensitive);
    };
    QList<AudioCand> audioCandidates;
    const QJsonArray formats = root.value(QStringLiteral("formats")).toArray();
    for (const QJsonValue& val : formats) {
        const QJsonObject f = val.toObject();
        if (isUnplayableFormat(f)) continue;
        const QString url = f.value(QStringLiteral("url")).toString().trimmed();
        if (!isValidMediaHttpUrl(url)) continue;
        const QString protocol = f.value(QStringLiteral("protocol")).toString().toLower();
        const QString vcodec = f.value(QStringLiteral("vcodec")).toString(QStringLiteral("none"));
        const QString rawAcodec = f.value(QStringLiteral("acodec")).toString();
        const QString audioExt = f.value(QStringLiteral("audio_ext")).toString().toLower();
        const QString resolution = f.value(QStringLiteral("resolution")).toString().toLower();
        const bool hlsAudioOnly = isHlsFormat(protocol, url) && vcodec == QLatin1String("none") &&
            ((!audioExt.isEmpty() && audioExt != QLatin1String("none")) || resolution == QLatin1String("audio only"));
        const QString acodec = (!rawAcodec.isEmpty() && rawAcodec != QLatin1String("none"))
            ? rawAcodec
            : (hlsAudioOnly ? QStringLiteral("mp4a") : QStringLiteral("none"));
        if (vcodec != QLatin1String("none") || acodec == QLatin1String("none") || acodec.isEmpty()) continue;
        const QString ext = f.value(QStringLiteral("ext")).toString().toLower();
        const QString note = f.value(QStringLiteral("format_note")).toString().toLower();
        const int langPref = f.value(QStringLiteral("language_preference")).toInt(0);
        const double abr = f.value(QStringLiteral("abr")).toDouble(f.value(QStringLiteral("tbr")).toDouble(0.0));

        int64_t langRank = int64_t(langPref) * 100000ll;
        const bool isDubbedOrDesc = note.contains(QLatin1String("dubbed")) ||
            note.contains(QLatin1String("descriptive")) ||
            note.contains(QLatin1String("audio description"));
        const bool isOriginal = note.contains(QLatin1String("original")) ||
            note.contains(QLatin1String("default"));
        if (isDubbedOrDesc) langRank -= 1000000ll;
        else if (isOriginal) langRank += 500000ll;

        int64_t tierBonus = 0;
        if (abr <= 0.0) {
            if (note.contains(QLatin1String("high"))) tierBonus = 200;
            else if (note.contains(QLatin1String("low"))) tierBonus = -200;
        }
        const int64_t score = langRank + int64_t(audioCodecScore(acodec, ext)) * 1000ll +
            int64_t(std::round(abr)) + tierBonus;
        const QMap<QString, QString> hdrs = collectHeaders(f);
        const QString ua = findHeaderCI(hdrs, QStringLiteral("User-Agent"));
        audioCandidates.push_back({url, shortCodecName(acodec), f.value(QStringLiteral("format_id")).toString(),
                                   ua.isEmpty() ? rootUa : ua, abr, score, isHlsFormat(protocol, url)});
    }
    std::sort(audioCandidates.begin(), audioCandidates.end(), [](const AudioCand& a, const AudioCand& b) {
        return a.score > b.score;
    });
    auto pickAudioForUa = [&](const QString& videoUa, bool preferHls) -> const AudioCand* {
        if (audioCandidates.isEmpty()) return nullptr;
        if (!videoUa.isEmpty()) {
            for (const auto& a : audioCandidates) {
                if (a.isHls == preferHls && a.userAgent == videoUa) return &a;
            }
        }
        for (const auto& a : audioCandidates) {
            if (a.isHls == preferHls) return &a;
        }
        if (!videoUa.isEmpty()) {
            for (const auto& a : audioCandidates) {
                if (a.userAgent == videoUa) return &a;
            }
        }
        return &audioCandidates.front();
    };

    // 2. Collect video candidates (both DASH video-only and muxed / HLS).
    struct VideoCand {
        OnlineQualityOption opt;
        int rankCodec = 0;
        bool isDash = false;
        bool isHls = false;
        QMap<QString, QString> headers;
    };
    QList<VideoCand> candidates;
    for (const QJsonValue& val : formats) {
        const QJsonObject f = val.toObject();
        if (isUnplayableFormat(f)) continue;
        const QString url = f.value(QStringLiteral("url")).toString().trimmed();
        if (!isValidMediaHttpUrl(url)) continue;
        const QString vcodec = f.value(QStringLiteral("vcodec")).toString(QStringLiteral("none"));
        const QString acodec = f.value(QStringLiteral("acodec")).toString(QStringLiteral("none"));
        if (vcodec == QLatin1String("none") || vcodec.isEmpty()) continue;

        const int width = f.value(QStringLiteral("width")).toInt(0);
        const int height = f.value(QStringLiteral("height")).toInt(0);
        if (height <= 0 && !res.isLive) continue;
        const double fps = f.value(QStringLiteral("fps")).toDouble(0.0);
        const double tbrKbps = f.value(QStringLiteral("tbr")).toDouble(f.value(QStringLiteral("vbr")).toDouble(0.0));
        const QString protocol = f.value(QStringLiteral("protocol")).toString().toLower();
        const bool isHls = isHlsFormat(protocol, url);
        const QString dyn = f.value(QStringLiteral("dynamic_range")).toString().toUpper();
        const bool dovi = dyn.contains(QLatin1String("DV")) || dyn.contains(QLatin1String("DOLBY")) ||
            vcodec.toLower().startsWith(QLatin1String("dvh1")) || vcodec.toLower().startsWith(QLatin1String("dvhe"));
        const bool hdr = dovi || dyn.contains(QLatin1String("HDR")) || dyn.contains(QLatin1String("HLG")) ||
            dyn.contains(QLatin1String("PQ"));

        const QMap<QString, QString> fmtHeaders = collectHeaders(f);
        QMap<QString, QString> mergedHeaders = rootHeaders;
        for (auto it = fmtHeaders.cbegin(); it != fmtHeaders.cend(); ++it) {
            mergedHeaders.insert(it.key(), it.value());
        }
        const QString videoUa = findHeaderCI(mergedHeaders, QStringLiteral("User-Agent"));

        const bool videoOnly = (acodec == QLatin1String("none") || acodec.isEmpty());
        const AudioCand* pairedAudio = videoOnly ? pickAudioForUa(videoUa, isHls) : nullptr;
        if (videoOnly && (!pairedAudio || pairedAudio->url.isEmpty()) && !res.isLive) continue;

        VideoCand c;
        c.opt.formatId = f.value(QStringLiteral("format_id")).toString();
        c.opt.id = QStringLiteral("yt-") + c.opt.formatId +
            (videoOnly && pairedAudio && !pairedAudio->formatId.isEmpty()
                ? (QStringLiteral("+") + pairedAudio->formatId) : QString());
        c.opt.width = width;
        c.opt.height = height;
        c.opt.fps = fps;
        c.opt.bandwidth = int64_t(std::round(tbrKbps * 1000.0));
        c.opt.videoCodec = shortCodecName(vcodec);
        c.opt.audioCodec = (videoOnly && pairedAudio) ? pairedAudio->codec : shortCodecName(acodec);
        c.opt.hdr = hdr;
        c.opt.dolbyVision = dovi;
        c.opt.videoUrl = url;
        if (videoOnly && pairedAudio && !pairedAudio->url.isEmpty()) c.opt.audioUrl = pairedAudio->url;
        c.opt.requestHeaders = formatFfmpegHeaders(mergedHeaders, &c.opt.userAgent);
        c.opt.badge = qualityBadgeFromSpec(height, fps, hdr, dovi);
        QStringList labelParts;
        labelParts << c.opt.badge;
        if (!c.opt.videoCodec.isEmpty()) labelParts << c.opt.videoCodec;
        if (tbrKbps >= 500.0) labelParts << QStringLiteral("%1 Mbps").arg(tbrKbps / 1000.0, 0, 'f', 1);
        c.opt.label = labelParts.join(QStringLiteral(" · "));
        c.rankCodec = codecScore(vcodec);
        c.isDash = videoOnly;
        c.isHls = isHls;
        c.headers = std::move(mergedHeaders);
        candidates.push_back(std::move(c));
    }

    // Fallback: single-URL / requested_formats response (e.g., live HLS manifest).
    if (candidates.isEmpty()) {
        const QString directUrl = root.value(QStringLiteral("url")).toString().trimmed();
        if (isValidMediaHttpUrl(directUrl)) {
            VideoCand c;
            c.opt.id = QStringLiteral("yt-direct");
            c.opt.width = root.value(QStringLiteral("width")).toInt(0);
            c.opt.height = root.value(QStringLiteral("height")).toInt(0);
            c.opt.fps = root.value(QStringLiteral("fps")).toDouble(0.0);
            c.opt.videoUrl = directUrl;
            c.opt.requestHeaders = formatFfmpegHeaders(rootHeaders, &c.opt.userAgent);
            c.opt.badge = res.isLive ? QStringLiteral("直播") : qualityBadgeFromSpec(c.opt.height, c.opt.fps, false, false);
            c.opt.label = c.opt.badge;
            c.isHls = directUrl.contains(QLatin1String(".m3u8"), Qt::CaseInsensitive);
            c.headers = rootHeaders;
            candidates.push_back(std::move(c));
        }
    }

    // Group by (height, fpsBucket, hdr, dovi), pick the primary stream per tier, and keep
    // ordered same-tier fallback variants (alternate direct codecs first, then m3u8_native HLS)
    // so HTTP 403/401/410 on the primary URL can switch immediately without re-running yt-dlp.
    QMap<QString, QList<VideoCand>> buckets;
    for (const auto& c : candidates) {
        const int fpsBucket = c.opt.fps >= 55.0 ? 60 : (c.opt.fps >= 45.0 ? 50 : 30);
        const QString key = QStringLiteral("%1_%2_%3_%4").arg(c.opt.height).arg(fpsBucket).arg(c.opt.hdr ? 1 : 0).arg(c.opt.dolbyVision ? 1 : 0);
        buckets[key].push_back(c);
    }

    QList<VideoCand> sorted;
    sorted.reserve(buckets.size());
    for (auto it = buckets.begin(); it != buckets.end(); ++it) {
        auto& group = it.value();
        std::sort(group.begin(), group.end(), [&](const VideoCand& a, const VideoCand& b) {
            if (res.isLive && a.isDash != b.isDash) return !a.isDash;
            if (!res.isLive && a.isHls != b.isHls) return !a.isHls;
            if (a.rankCodec != b.rankCodec) return a.rankCodec > b.rankCodec;
            return a.opt.bandwidth > b.opt.bandwidth;
        });

        VideoCand primary = group.front();
        QSet<QString> seenUrls{primary.opt.videoUrl};
        QSet<QString> seenFormatIds;
        if (!primary.opt.formatId.isEmpty()) seenFormatIds.insert(primary.opt.formatId);

        QList<OnlineStreamVariant> directFallbacks;
        QList<OnlineStreamVariant> hlsFallbacks;
        for (int k = 1; k < group.size(); ++k) {
            const auto& alt = group[k];
            if (alt.opt.videoUrl.isEmpty() || seenUrls.contains(alt.opt.videoUrl)) continue;
            if (!alt.opt.formatId.isEmpty() && seenFormatIds.contains(alt.opt.formatId)) continue;
            seenUrls.insert(alt.opt.videoUrl);
            if (!alt.opt.formatId.isEmpty()) seenFormatIds.insert(alt.opt.formatId);

            OnlineStreamVariant v;
            v.formatId = alt.opt.formatId;
            v.videoCodec = alt.opt.videoCodec;
            v.videoUrl = alt.opt.videoUrl;
            v.audioUrl = alt.opt.audioUrl;
            v.requestHeaders = alt.opt.requestHeaders;
            v.userAgent = alt.opt.userAgent;
            v.isHls = alt.isHls;
            if (v.isHls) hlsFallbacks.push_back(std::move(v));
            else directFallbacks.push_back(std::move(v));
        }

        constexpr int kMaxFallbacks = 4;
        const int directCap = hlsFallbacks.isEmpty() ? kMaxFallbacks : (kMaxFallbacks - 1);
        for (int k = 0; k < directFallbacks.size() && primary.opt.fallbacks.size() < directCap; ++k) {
            primary.opt.fallbacks.push_back(directFallbacks[k]);
        }
        for (int k = 0; k < hlsFallbacks.size() && primary.opt.fallbacks.size() < kMaxFallbacks; ++k) {
            primary.opt.fallbacks.push_back(hlsFallbacks[k]);
        }
        sorted.push_back(std::move(primary));
    }

    std::sort(sorted.begin(), sorted.end(), [&](const VideoCand& a, const VideoCand& b) {
        if (res.isLive && a.isDash != b.isDash) return !a.isDash;
        if (a.opt.height != b.opt.height) return a.opt.height > b.opt.height;
        if (a.opt.dolbyVision != b.opt.dolbyVision) return a.opt.dolbyVision;
        if (a.opt.hdr != b.opt.hdr) return a.opt.hdr;
        if (int(std::round(a.opt.fps)) != int(std::round(b.opt.fps))) return a.opt.fps > b.opt.fps;
        if (a.rankCodec != b.rankCodec) return a.rankCodec > b.rankCodec;
        return a.opt.bandwidth > b.opt.bandwidth;
    });

    if (sorted.isEmpty()) {
        res.error = QStringLiteral("未找到可播放的视频流格式");
        return res;
    }

    res.requestHeaders = sorted.front().opt.requestHeaders;
    res.userAgent = sorted.front().opt.userAgent;
    for (const auto& c : sorted) res.qualities.push_back(c.opt);
    res.selectedQualityIndex = 0;

    // 3. Extract available VTT/SRT subtitles (manual first, then auto-captions if none).
    auto extractSubs = [&](const QJsonObject& subObj, bool isAuto) {
        static const QStringList kPreferredLangs{
            QStringLiteral("zh-Hans"), QStringLiteral("zh-CN"), QStringLiteral("zh-TW"),
            QStringLiteral("zh-Hant"), QStringLiteral("zh"), QStringLiteral("en"),
            QStringLiteral("en-US"), QStringLiteral("ja"), QStringLiteral("ko"),
        };
        QStringList keys = subObj.keys();
        std::sort(keys.begin(), keys.end(), [&](const QString& a, const QString& b) {
            const qsizetype ia = kPreferredLangs.indexOf(a);
            const qsizetype ib = kPreferredLangs.indexOf(b);
            if (ia >= 0 && ib >= 0) return ia < ib;
            if (ia >= 0) return true;
            if (ib >= 0) return false;
            return a < b;
        });
        for (const QString& lang : keys) {
            if (res.subtitles.size() >= 6) break;
            if (isAuto && !kPreferredLangs.contains(lang)) continue;
            const QJsonArray tracks = subObj.value(lang).toArray();
            QString bestUrl, bestExt, bestName;
            for (const QJsonValue& tv : tracks) {
                const QJsonObject t = tv.toObject();
                const QString ext = t.value(QStringLiteral("ext")).toString().toLower();
                const QString u = t.value(QStringLiteral("url")).toString().trimmed();
                if (!isValidMediaHttpUrl(u)) continue;
                if (ext == QLatin1String("srt") || ext == QLatin1String("vtt")) {
                    bestUrl = u;
                    bestExt = ext;
                    bestName = t.value(QStringLiteral("name")).toString().trimmed();
                    if (ext == QLatin1String("vtt")) break;
                }
            }
            if (!bestUrl.isEmpty()) {
                OnlineSubtitleOption sub;
                sub.language = lang;
                sub.label = bestName.isEmpty() ? lang : bestName;
                if (isAuto) sub.label += QStringLiteral(" (Auto)");
                sub.url = bestUrl;
                sub.format = bestExt;
                res.subtitles.push_back(std::move(sub));
            }
        }
    };
    extractSubs(root.value(QStringLiteral("subtitles")).toObject(), false);
    if (res.subtitles.isEmpty()) {
        extractSubs(root.value(QStringLiteral("automatic_captions")).toObject(), true);
    }

    res.ok = true;
    return res;
}

QList<OnlineQualityOption> parseStreamlinkJson(const QByteArray& jsonBytes, const QString& sourcePageUrl) {
    QList<OnlineQualityOption> out;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return out;
    const QJsonObject streams = doc.object().value(QStringLiteral("streams")).toObject();
    if (streams.isEmpty()) return out;

    static const QRegularExpression kResRe(QStringLiteral("^(\\d{3,4})p(\\d{2,3})?"));
    for (auto it = streams.constBegin(); it != streams.constEnd(); ++it) {
        const QString name = it.key();
        if (name == QLatin1String("audio_only") || name == QLatin1String("worst") || name == QLatin1String("best")) {
            continue;
        }
        OnlineQualityOption opt;
        opt.id = QStringLiteral("twitch-") + name;
        opt.formatId = name;
        opt.badge = name.toUpper();
        opt.label = name;
        opt.videoUrl = sourcePageUrl;
        if (const auto m = kResRe.match(name); m.hasMatch()) {
            opt.height = m.captured(1).toInt();
            opt.width = (opt.height * 16) / 9;
            opt.fps = m.captured(2).isEmpty() ? 30.0 : m.captured(2).toDouble();
        }
        out.push_back(std::move(opt));
    }

    std::sort(out.begin(), out.end(), [](const OnlineQualityOption& a, const OnlineQualityOption& b) {
        if (a.height != b.height) return a.height > b.height;
        if (int(a.fps) != int(b.fps)) return a.fps > b.fps;
        return a.formatId < b.formatId;
    });

    if (out.isEmpty() && streams.contains(QStringLiteral("best"))) {
        OnlineQualityOption best;
        best.id = QStringLiteral("twitch-best");
        best.formatId = QStringLiteral("best");
        best.badge = QStringLiteral("BEST");
        best.label = QStringLiteral("最佳画质 (best)");
        best.videoUrl = sourcePageUrl;
        out.push_back(std::move(best));
    }
    return out;
}

QString parseSha256ForAsset(const QByteArray& sumsBytes, const QString& assetName) {
    const QString text = QString::fromUtf8(sumsBytes);
    const QStringList lines = text.split(QLatin1Char('\n'));

    // 1. Standard sha256sum format: `<64-hex>  [*]<filename>`
    const QRegularExpression stdRx(QStringLiteral("^\\s*([0-9a-fA-F]{64})\\s+\\*?(.+?)\\s*$"));
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        const auto m = stdRx.match(line);
        if (!m.hasMatch()) continue;
        const QString name = QFileInfo(m.captured(2).trimmed()).fileName();
        if (name.compare(assetName, Qt::CaseInsensitive) == 0) {
            return m.captured(1).toLower();
        }
    }

    // 2. PowerShell Get-FileHash list format (Deno `.sha256sum`):
    //    `Hash      : <64-hex>` (optionally accompanied by `Path : ...\<assetName>`)
    const QRegularExpression psHashRx(QStringLiteral("^\\s*Hash\\s*:\\s*([0-9a-fA-F]{64})\\s*$"),
                                      QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression psPathRx(QStringLiteral("^\\s*Path\\s*:\\s*(.+?)\\s*$"),
                                      QRegularExpression::CaseInsensitiveOption);
    QString pendingPsHash;
    QString fallbackPsHash;
    for (const QString& rawLine : lines) {
        const auto hm = psHashRx.match(rawLine);
        if (hm.hasMatch()) {
            pendingPsHash = hm.captured(1).toLower();
            if (fallbackPsHash.isEmpty()) fallbackPsHash = pendingPsHash;
            continue;
        }
        const auto pm = psPathRx.match(rawLine);
        if (pm.hasMatch() && !pendingPsHash.isEmpty()) {
            const QString pathStr = pm.captured(1).trimmed().replace(QLatin1Char('\\'), QLatin1Char('/'));
            const QString name = QFileInfo(pathStr).fileName();
            if (name.compare(assetName, Qt::CaseInsensitive) == 0) {
                return pendingPsHash;
            }
            pendingPsHash.clear();
        }
    }
    if (!fallbackPsHash.isEmpty()) return fallbackPsHash;

    // 3. PowerShell Get-FileHash table format: `SHA256  <64-hex>  <path>`
    const QRegularExpression psTableRx(QStringLiteral("\\bSHA256\\s+([0-9a-fA-F]{64})\\s+(.+?)\\s*$"),
                                       QRegularExpression::CaseInsensitiveOption);
    for (const QString& rawLine : lines) {
        const auto m = psTableRx.match(rawLine);
        if (!m.hasMatch()) continue;
        const QString pathStr = m.captured(2).trimmed().replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (QFileInfo(pathStr).fileName().compare(assetName, Qt::CaseInsensitive) == 0) {
            return m.captured(1).toLower();
        }
    }

    // 4. Bare single-hash file (one 64-hex token across the file)
    const QRegularExpression bareRx(QStringLiteral("\\b([0-9a-fA-F]{64})\\b"));
    QStringList allHex;
    auto it = bareRx.globalMatch(text);
    while (it.hasNext()) {
        allHex << it.next().captured(1).toLower();
        if (allHex.size() > 2) break;
    }
    if (allHex.size() == 1) return allHex.first();

    return {};
}

QString extractSha256FromReleaseBody(const QString& releaseBody, const QString& assetName) {
    if (releaseBody.isEmpty() || assetName.isEmpty()) return {};
    const QString escapedName = QRegularExpression::escape(assetName);
    const QRegularExpression hexRx(QStringLiteral("\\b([0-9a-fA-F]{64})\\b"));
    const QStringList lines = releaseBody.split(QLatin1Char('\n'));

    // First look for lines mentioning `assetName` directly alongside a 64-hex SHA-256 digest
    // (covers markdown tables `| file.zip | <sha256> |`, bullet lists, and `<sha256>  file.zip`).
    for (int idx = 0; idx < lines.size(); ++idx) {
        const QString& line = lines[idx];
        if (!line.contains(assetName, Qt::CaseInsensitive)) continue;
        const auto m = hexRx.match(line);
        if (m.hasMatch()) return m.captured(1).toLower();
        // Some release notes put the SHA-256 on the immediately following line.
        if (idx + 1 < lines.size()) {
            const auto nextM = hexRx.match(lines[idx + 1]);
            if (nextM.hasMatch()) return nextM.captured(1).toLower();
        }
    }
    // Fallback regex scanning a small window around the filename.
    const QRegularExpression nearRx(
        QStringLiteral("(?:%1[^0-9a-fA-F]{0,40}([0-9a-fA-F]{64})|([0-9a-fA-F]{64})[^0-9a-fA-F]{0,40}%1)").arg(escapedName),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = nearRx.match(releaseBody);
    if (m.hasMatch()) {
        const QString g1 = m.captured(1);
        return (!g1.isEmpty() ? g1 : m.captured(2)).toLower();
    }
    return {};
}

bool saveOnlineAuth(const QString& filePath, const OnlineAuthState& state) {
    if (filePath.isEmpty()) return false;
    QJsonObject payload{
        {QStringLiteral("loggedIn"), state.loggedIn},
        {QStringLiteral("sessData"), state.sessData},
        {QStringLiteral("biliJct"), state.biliJct},
        {QStringLiteral("dedeUserId"), state.dedeUserId},
        {QStringLiteral("buvid3"), state.buvid3},
        {QStringLiteral("username"), state.username},
        {QStringLiteral("isVip"), state.isVip},
        {QStringLiteral("vipLabel"), state.vipLabel},
        {QStringLiteral("wbiImgKey"), state.wbiImgKey},
        {QStringLiteral("wbiSubKey"), state.wbiSubKey},
        {QStringLiteral("wbiFetchedEpochSec"), qint64(state.wbiFetchedEpochSec)},
    };
    const QString compact = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
    const auto protectedBlob = veyra::ui::protectSecretText(compact.toStdWString());
    if (!protectedBlob) {
        log::error("online-auth", "DPAPI protection failed while saving online auth state");
        return false;
    }
    const QFileInfo fi(filePath);
    if (!fi.dir().exists() && !QDir().mkpath(fi.absolutePath())) return false;
    QJsonObject envelope{
        {QStringLiteral("version"), 1},
        {QStringLiteral("protected"), QString::fromStdString(*protectedBlob)},
    };
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    if (file.write(QJsonDocument(envelope).toJson(QJsonDocument::Indented)) < 0) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

bool loadOnlineAuth(const QString& filePath, OnlineAuthState& outState) {
    outState = {};
    QFile file(filePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) return false;
    QJsonParseError err;
    const QJsonDocument envDoc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !envDoc.isObject()) return false;
    const QString blob = envDoc.object().value(QStringLiteral("protected")).toString();
    if (blob.isEmpty()) return false;
    const auto restored = veyra::ui::restoreSecretText(blob.toStdString());
    if (!restored) return false;
    const QJsonDocument doc = QJsonDocument::fromJson(QString::fromStdWString(*restored).toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
    const QJsonObject obj = doc.object();
    outState.loggedIn = obj.value(QStringLiteral("loggedIn")).toBool(false);
    outState.sessData = obj.value(QStringLiteral("sessData")).toString();
    outState.biliJct = obj.value(QStringLiteral("biliJct")).toString();
    outState.dedeUserId = obj.value(QStringLiteral("dedeUserId")).toString();
    outState.buvid3 = obj.value(QStringLiteral("buvid3")).toString();
    outState.username = obj.value(QStringLiteral("username")).toString();
    outState.isVip = obj.value(QStringLiteral("isVip")).toBool(false);
    outState.vipLabel = obj.value(QStringLiteral("vipLabel")).toString();
    outState.wbiImgKey = obj.value(QStringLiteral("wbiImgKey")).toString();
    outState.wbiSubKey = obj.value(QStringLiteral("wbiSubKey")).toString();
    outState.wbiFetchedEpochSec = obj.value(QStringLiteral("wbiFetchedEpochSec")).toInteger(0);
    return true;
}

bool clearOnlineAuth(const QString& filePath) {
    if (filePath.isEmpty()) return true;
    QFile file(filePath);
    return !file.exists() || file.remove();
}

// ---------------------------------------------------------------------------
// MiniWebSocket: minimal RFC 6455 client over QSslSocket (wss:// and ws://)
// ---------------------------------------------------------------------------
MiniWebSocket::MiniWebSocket(QObject* parent) : QObject(parent) {
    socket_ = new QSslSocket(this);
    connect(socket_, &QSslSocket::encrypted, this, &MiniWebSocket::onSocketConnected);
    connect(socket_, &QTcpSocket::connected, this, [this] {
        if (!useTls_) onSocketConnected();
    });
    connect(socket_, &QIODevice::readyRead, this, &MiniWebSocket::onReadyRead);
    connect(socket_, &QAbstractSocket::disconnected, this, &MiniWebSocket::onSocketDisconnected);
    connect(socket_, &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (socket_) emit errorOccurred(socket_->errorString());
    });
}

MiniWebSocket::~MiniWebSocket() {
    close();
}

void MiniWebSocket::connectToUrl(const QString& wsUrl, const QMap<QString, QString>& extraHeaders) {
    close();
    const QUrl url(wsUrl.trimmed(), QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || url.host().isEmpty() || (scheme != QLatin1String("wss") && scheme != QLatin1String("ws"))) {
        emit errorOccurred(QStringLiteral("Invalid WebSocket URL"));
        return;
    }
    useTls_ = (scheme == QLatin1String("wss"));
    host_ = url.host();
    port_ = quint16(url.port(useTls_ ? 443 : 80));
    path_ = url.path(QUrl::FullyEncoded);
    if (path_.isEmpty()) path_ = QStringLiteral("/");
    if (url.hasQuery()) path_ += QStringLiteral("?") + url.query(QUrl::FullyEncoded);
    extraHeaders_ = extraHeaders;
    handshakeComplete_ = false;
    connected_ = false;
    readBuffer_.clear();
    fragmentedOpcode_ = 0;
    fragmentedPayload_.clear();

    if (useTls_) socket_->connectToHostEncrypted(host_, port_);
    else socket_->connectToHost(host_, port_);
}

void MiniWebSocket::close() {
    if (connected_ && socket_ && socket_->state() == QAbstractSocket::ConnectedState) {
        sendRawFrame(0x8, {});
    }
    connected_ = false;
    handshakeComplete_ = false;
    readBuffer_.clear();
    fragmentedOpcode_ = 0;
    fragmentedPayload_.clear();
    if (socket_ && socket_->state() != QAbstractSocket::UnconnectedState) {
        socket_->abort();
    }
}

void MiniWebSocket::onSocketConnected() {
    std::array<quint32, 4> rnd{};
    QRandomGenerator::system()->fillRange(rnd.data(), rnd.size());
    handshakeKey_ = QByteArray(reinterpret_cast<const char*>(rnd.data()), sizeof(rnd)).toBase64();

    QByteArray req;
    req += "GET " + path_.toUtf8() + " HTTP/1.1\r\n";
    const QString hostHeader = ((useTls_ && port_ == 443) || (!useTls_ && port_ == 80))
        ? host_ : QStringLiteral("%1:%2").arg(host_).arg(port_);
    req += "Host: " + hostHeader.toUtf8() + "\r\n";
    req += "Upgrade: websocket\r\n";
    req += "Connection: Upgrade\r\n";
    req += "Sec-WebSocket-Key: " + handshakeKey_ + "\r\n";
    req += "Sec-WebSocket-Version: 13\r\n";
    for (auto it = extraHeaders_.cbegin(); it != extraHeaders_.cend(); ++it) {
        const QString name = sanitizeHeaderName(it.key());
        const QString val = sanitizeHeaderValue(it.value());
        if (!name.isEmpty() && !val.isEmpty()) {
            req += name.toUtf8() + ": " + val.toUtf8() + "\r\n";
        }
    }
    req += "\r\n";
    socket_->write(req);
}

void MiniWebSocket::onReadyRead() {
    if (!socket_) return;
    readBuffer_.append(socket_->readAll());
    if (readBuffer_.size() > (8 << 20)) {
        emit errorOccurred(QStringLiteral("WebSocket receive buffer overflow"));
        close();
        return;
    }
    if (!handshakeComplete_) {
        const qsizetype hdrEnd = readBuffer_.indexOf("\r\n\r\n");
        if (hdrEnd < 0) return;
        const QByteArray headerBlock = readBuffer_.left(hdrEnd);
        readBuffer_.remove(0, hdrEnd + 4);
        if (!headerBlock.startsWith("HTTP/1.1 101")) {
            emit errorOccurred(QStringLiteral("WebSocket upgrade rejected"));
            close();
            return;
        }
        handshakeComplete_ = true;
        connected_ = true;
        emit connected();
    }
    processFrames();
}

void MiniWebSocket::processFrames() {
    while (readBuffer_.size() >= 2) {
        const uint8_t b0 = static_cast<uint8_t>(readBuffer_[0]);
        const uint8_t b1 = static_cast<uint8_t>(readBuffer_[1]);
        const bool fin = (b0 & 0x80u) != 0;
        const uint8_t opcode = b0 & 0x0Fu;
        const bool masked = (b1 & 0x80u) != 0;
        uint64_t payloadLen = b1 & 0x7Fu;
        qsizetype offset = 2;
        if (payloadLen == 126) {
            if (readBuffer_.size() < offset + 2) return;
            payloadLen = qFromBigEndian<quint16>(reinterpret_cast<const uchar*>(readBuffer_.constData() + offset));
            offset += 2;
        } else if (payloadLen == 127) {
            if (readBuffer_.size() < offset + 8) return;
            payloadLen = qFromBigEndian<quint64>(reinterpret_cast<const uchar*>(readBuffer_.constData() + offset));
            offset += 8;
        }
        if (payloadLen > (4u << 20)) {
            emit errorOccurred(QStringLiteral("WebSocket frame too large"));
            close();
            return;
        }
        uint8_t maskKey[4]{};
        if (masked) {
            if (readBuffer_.size() < offset + 4) return;
            for (int k = 0; k < 4; ++k) maskKey[k] = static_cast<uint8_t>(readBuffer_[offset + k]);
            offset += 4;
        }
        if (uint64_t(readBuffer_.size() - offset) < payloadLen) return;

        QByteArray payload = readBuffer_.mid(offset, qsizetype(payloadLen));
        readBuffer_.remove(0, offset + qsizetype(payloadLen));
        if (masked) {
            for (qsizetype i = 0; i < payload.size(); ++i) {
                payload[i] = char(static_cast<uint8_t>(payload[i]) ^ maskKey[i & 3]);
            }
        }

        if (opcode == 0x8) { // Close
            close();
            emit disconnected();
            return;
        }
        if (opcode == 0x9) { // Ping -> Pong
            sendRawFrame(0xA, payload);
            continue;
        }
        if (opcode == 0xA) { // Pong
            continue;
        }

        if (opcode == 0x1 || opcode == 0x2) {
            if (fin) {
                if (opcode == 0x1) emit textMessageReceived(QString::fromUtf8(payload));
                else emit binaryMessageReceived(payload);
            } else {
                fragmentedOpcode_ = opcode;
                fragmentedPayload_ = payload;
            }
        } else if (opcode == 0x0 && fragmentedOpcode_ != 0) {
            fragmentedPayload_.append(payload);
            if (fragmentedPayload_.size() > (4 << 20)) {
                fragmentedOpcode_ = 0;
                fragmentedPayload_.clear();
                continue;
            }
            if (fin) {
                const uint8_t doneOp = fragmentedOpcode_;
                QByteArray full = std::move(fragmentedPayload_);
                fragmentedOpcode_ = 0;
                fragmentedPayload_.clear();
                if (doneOp == 0x1) emit textMessageReceived(QString::fromUtf8(full));
                else emit binaryMessageReceived(full);
            }
        }
    }
}

bool MiniWebSocket::sendRawFrame(uint8_t opcode, const QByteArray& payload) {
    if (!socket_ || socket_->state() != QAbstractSocket::ConnectedState || !handshakeComplete_) return false;
    QByteArray frame;
    frame.reserve(payload.size() + 14);
    frame.append(char(0x80u | (opcode & 0x0Fu)));
    const uint64_t len = uint64_t(payload.size());
    if (len < 126) {
        frame.append(char(0x80u | uint8_t(len)));
    } else if (len <= 0xFFFFu) {
        frame.append(char(0x80u | 126u));
        quint16 be = qToBigEndian<quint16>(quint16(len));
        frame.append(reinterpret_cast<const char*>(&be), 2);
    } else {
        frame.append(char(0x80u | 127u));
        quint64 be = qToBigEndian<quint64>(len);
        frame.append(reinterpret_cast<const char*>(&be), 8);
    }
    const quint32 maskVal = QRandomGenerator::system()->generate();
    uint8_t mask[4]{
        uint8_t((maskVal >> 24) & 0xFFu),
        uint8_t((maskVal >> 16) & 0xFFu),
        uint8_t((maskVal >> 8) & 0xFFu),
        uint8_t(maskVal & 0xFFu),
    };
    frame.append(reinterpret_cast<const char*>(mask), 4);
    const qsizetype base = frame.size();
    frame.resize(base + payload.size());
    for (qsizetype i = 0; i < payload.size(); ++i) {
        frame[base + i] = char(static_cast<uint8_t>(payload[i]) ^ mask[i & 3]);
    }
    return socket_->write(frame) == frame.size();
}

bool MiniWebSocket::sendText(const QString& message) {
    return sendRawFrame(0x1, message.toUtf8());
}

bool MiniWebSocket::sendBinary(const QByteArray& payload) {
    return sendRawFrame(0x2, payload);
}

void MiniWebSocket::onSocketDisconnected() {
    const bool was = connected_;
    connected_ = false;
    handshakeComplete_ = false;
    if (was) emit disconnected();
}

// ---------------------------------------------------------------------------
// Twitch read-only IRC live chat
// ---------------------------------------------------------------------------
bool parseTwitchIrcLine(const QString& rawLine, DanmakuItem& out) {
    const QString line = rawLine.trimmed();
    if (line.isEmpty()) return false;
    qsizetype pos = 0;
    QString displayName;
    uint32_t colorRgb = 0xFFFFFFu;

    if (line.startsWith(u'@')) {
        const qsizetype sp = line.indexOf(u' ');
        if (sp < 0) return false;
        const QString tagBlock = line.mid(1, sp - 1);
        for (const QString& pair : tagBlock.split(u';', Qt::SkipEmptyParts)) {
            const qsizetype eq = pair.indexOf(u'=');
            if (eq <= 0) continue;
            const QString key = pair.left(eq);
            const QString val = pair.mid(eq + 1);
            if (key == QLatin1String("display-name") && !val.isEmpty()) {
                displayName = unescapeTwitchTagValue(val);
            } else if (key == QLatin1String("color") && val.size() == 7 && val.startsWith(u'#')) {
                bool ok = false;
                const uint32_t rgb = val.mid(1).toUInt(&ok, 16);
                if (ok) colorRgb = rgb & 0xFFFFFFu;
            }
        }
        pos = sp + 1;
    }

    QString prefixNick;
    if (pos < line.size() && line[pos] == u':') {
        const qsizetype sp = line.indexOf(u' ', pos);
        if (sp < 0) return false;
        const QString prefix = line.mid(pos + 1, sp - pos - 1);
        const qsizetype bang = prefix.indexOf(u'!');
        prefixNick = bang > 0 ? prefix.left(bang) : prefix;
        pos = sp + 1;
    }

    const qsizetype privIdx = line.indexOf(QLatin1String("PRIVMSG "), pos);
    if (privIdx != pos) return false;
    const qsizetype msgColon = line.indexOf(QLatin1String(" :"), privIdx + 8);
    if (msgColon < 0) return false;
    const QString text = line.mid(msgColon + 2).trimmed();
    if (text.isEmpty()) return false;

    out = {};
    out.mode = 1;
    out.fontSize = 24;
    out.colorRgb = colorRgb;
    out.sender = displayName.isEmpty() ? prefixNick : displayName;
    out.text = text;
    out.isLiveChat = true;
    return true;
}

TwitchChatClient::TwitchChatClient(QObject* parent) : QObject(parent) {
    ws_ = new MiniWebSocket(this);
    connect(ws_, &MiniWebSocket::connected, this, &TwitchChatClient::onConnected);
    connect(ws_, &MiniWebSocket::textMessageReceived, this, &TwitchChatClient::onTextMessage);
    connect(ws_, &MiniWebSocket::disconnected, this, [this] {
        active_ = false;
        emit statusChanged(QStringLiteral("disconnected"));
    });
    connect(ws_, &MiniWebSocket::errorOccurred, this, [this](const QString& err) {
        log::warn("twitch-chat", std::format("websocket error: {}", err.toStdString()));
        active_ = false;
        emit statusChanged(QStringLiteral("error"));
    });
}

TwitchChatClient::~TwitchChatClient() {
    disconnectFromChannel();
}

void TwitchChatClient::connectToChannel(const QString& channel) {
    disconnectFromChannel();
    const QString clean = channel.trimmed().toLower();
    if (clean.isEmpty()) return;
    channel_ = clean;
    active_ = true;
    ws_->connectToUrl(QStringLiteral("wss://irc-ws.chat.twitch.tv:443"));
}

void TwitchChatClient::disconnectFromChannel() {
    active_ = false;
    channel_.clear();
    if (ws_) ws_->close();
}

void TwitchChatClient::onConnected() {
    if (!active_ || channel_.isEmpty()) return;
    const int guestNum = 10000 + int(QRandomGenerator::global()->bounded(89999));
    ws_->sendText(QStringLiteral("CAP REQ :twitch.tv/tags\r\n"));
    ws_->sendText(QStringLiteral("PASS SCHMOOPIIE\r\n"));
    ws_->sendText(QStringLiteral("NICK justinfan%1\r\n").arg(guestNum));
    ws_->sendText(QStringLiteral("JOIN #%1\r\n").arg(channel_));
    emit statusChanged(QStringLiteral("connected"));
}

void TwitchChatClient::onTextMessage(const QString& message) {
    const QStringList lines = message.split(QStringLiteral("\r\n"), Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        if (line.startsWith(QLatin1String("PING "))) {
            ws_->sendText(QStringLiteral("PONG ") + line.mid(5) + QStringLiteral("\r\n"));
            continue;
        }
        DanmakuItem item;
        if (parseTwitchIrcLine(line, item)) {
            emit chatReceived(item);
        }
    }
}

} // namespace veyra::media
