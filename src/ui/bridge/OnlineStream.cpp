// SPDX-License-Identifier: GPL-3.0-only
// QML bridge: Online streaming (Bilibili / YouTube / Twitch) direct-URL playback,
// managed resolver component installer (yt-dlp --onedir + Deno + Streamlink),
// signed CDN 403 auto-refresh, and post-VFG Layer-2 danmaku/chat publishing.
#include "../QmlPlayerBridge_p.h"
#include "../LocalWorkerJob.h"

#include <QCryptographicHash>
#include <QDirIterator>
#include <QEventLoop>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <memory>

namespace veyra::ui {
namespace {

constexpr qint64 kYtDlpMaxStdoutBytes = 8 * 1024 * 1024;
constexpr qint64 kStreamlinkProbeMaxBytes = 2 * 1024 * 1024;
constexpr qint64 kMaxToolArchiveBytes = 200 * 1024 * 1024;
constexpr int kYtDlpTimeoutMs = 30000;
constexpr int kStreamlinkProbeTimeoutMs = 20000;
constexpr int kStreamlinkReadyTimeoutMs = 15000;

QString onlineAuthFilePath(const std::filesystem::path& dataDir) {
    return QString::fromStdWString((dataDir / L"online-auth.v1.json").wstring());
}

QString resolverRootPath(const std::filesystem::path& dataDir) {
    return QString::fromStdWString((dataDir / L"components" / L"resolver").wstring());
}

QString onlineSubsDirectory(const std::filesystem::path& dataDir) {
    return QString::fromStdWString((dataDir / L"subs").wstring());
}

void closeJobHandle(HANDLE& job) {
    if (job) {
        CloseHandle(job);
        job = nullptr;
    }
}

void terminateChildProcess(QProcess*& proc, HANDLE& job, bool synchronous = false) {
    // Close the job handle first so JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE immediately
    // terminates the entire child process tree (e.g. Streamlink + Python/FFmpeg helpers).
    closeJobHandle(job);
    if (proc) {
        QProcess* p = proc;
        proc = nullptr;
        p->disconnect();
        if (p->state() != QProcess::NotRunning) {
            p->kill();
            p->waitForFinished(synchronous ? 1500 : 300);
        }
        if (synchronous) {
            delete p;
        } else if (p->state() == QProcess::NotRunning) {
            p->deleteLater();
        } else {
            // Still exiting asynchronously: detach from parent and defer deletion until
            // finished (with a 3 s failsafe) so Qt never logs "QProcess: Destroyed while
            // process is still running".
            p->setParent(nullptr);
            QPointer<QProcess> guard(p);
            QObject::connect(p, &QProcess::finished, p, [p](int, QProcess::ExitStatus) {
                p->deleteLater();
            });
            QTimer::singleShot(3000, p, [guard]() {
                if (!guard) return;
                if (guard->state() != QProcess::NotRunning) {
                    guard->kill();
                    guard->waitForFinished(500);
                }
                guard->deleteLater();
            });
        }
    }
}

bool startWindowlessProcess(QProcess* proc, HANDLE& job, const QString& program,
                            const QStringList& args, const QString& workingDir = QString()) {
    closeJobHandle(job);
    proc->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) {
        a->flags |= CREATE_NO_WINDOW;
    });
    if (!workingDir.isEmpty()) proc->setWorkingDirectory(workingDir);
    proc->start(program, args, QIODevice::ReadOnly);
    if (!proc->waitForStarted(4000)) return false;
    const qint64 pid = proc->processId();
    if (pid > 0) job = attachLocalWorkerJob(DWORD(pid));
    return true;
}

QString findFileRecursive(const QString& rootDir, const QString& fileName, int maxDepth = 3) {
    const QDir root(rootDir);
    if (!root.exists()) return {};
    const QString direct = root.filePath(fileName);
    if (QFileInfo::exists(direct)) return QDir::toNativeSeparators(direct);
    if (maxDepth <= 0) return {};
    const QFileInfoList subdirs = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& sub : subdirs) {
        const QString found = findFileRecursive(sub.absoluteFilePath(), fileName, maxDepth - 1);
        if (!found.isEmpty()) return found;
    }
    return {};
}

QString locateResolverExecutable(const QString& customPref, const QString& managedSubDir,
                                 const QString& exeName, bool* outManaged = nullptr) {
    if (outManaged) *outManaged = false;
    const QString custom = customPref.trimmed();
    if (!custom.isEmpty() && QFileInfo::exists(custom) && QFileInfo(custom).isFile()) {
        return QDir::toNativeSeparators(custom);
    }
    const QString managed = findFileRecursive(managedSubDir, exeName, 3);
    if (!managed.isEmpty()) {
        if (outManaged) *outManaged = true;
        return managed;
    }
    const QString onPath = QStandardPaths::findExecutable(exeName);
    if (!onPath.isEmpty()) return QDir::toNativeSeparators(onPath);
    return {};
}

bool ytDlpNeedsRemoteEjsRetry(const QString& stderrText) {
    if (stderrText.isEmpty()) return false;
    return stderrText.contains(QLatin1String("ejs"), Qt::CaseInsensitive) ||
        stderrText.contains(QLatin1String("challenge"), Qt::CaseInsensitive) ||
        stderrText.contains(QLatin1String("remote-components"), Qt::CaseInsensitive) ||
        stderrText.contains(QLatin1String("nsig"), Qt::CaseInsensitive) ||
        stderrText.contains(QLatin1String("signature solving"), Qt::CaseInsensitive);
}

QStringList buildYtDlpArgs(const QString& targetUrl, const QString& denoPath,
                           const QString& authMode, const QString& cookiesPath,
                           const QString& extractorArgs, bool allowRemoteEjs = false) {
    QStringList args;
    args << QStringLiteral("--no-playlist")
         << QStringLiteral("--dump-single-json")
         << QStringLiteral("--no-warnings")
         << QStringLiteral("--no-progress");
    if (!denoPath.isEmpty() && QFileInfo::exists(denoPath)) {
        args << QStringLiteral("--js-runtimes")
             << QStringLiteral("deno:%1").arg(denoPath);
        if (allowRemoteEjs) {
            args << QStringLiteral("--remote-components")
                 << QStringLiteral("ejs:github");
        }
    }
    if (authMode == QLatin1String("firefox")) {
        args << QStringLiteral("--cookies-from-browser") << QStringLiteral("firefox");
    } else if (authMode == QLatin1String("cookies_file") && !cookiesPath.trimmed().isEmpty() &&
               QFileInfo::exists(cookiesPath.trimmed())) {
        args << QStringLiteral("--cookies") << cookiesPath.trimmed();
    }
    const QString extra = extractorArgs.trimmed();
    if (extra.isEmpty()) {
        args << QStringLiteral("--extractor-args") << QStringLiteral("youtube:skip=translated_subs");
    } else if (extra.size() <= 512 && !extra.contains(QLatin1Char('\n')) &&
               !extra.contains(QLatin1Char('\r'))) {
        if (extra.startsWith(QLatin1String("youtube:"), Qt::CaseInsensitive) &&
            !extra.contains(QLatin1String("skip="), Qt::CaseInsensitive)) {
            args << QStringLiteral("--extractor-args")
                 << (QStringLiteral("youtube:skip=translated_subs;") + extra.mid(8));
        } else {
            if (!extra.contains(QLatin1String("youtube:"), Qt::CaseInsensitive)) {
                args << QStringLiteral("--extractor-args") << QStringLiteral("youtube:skip=translated_subs");
            }
            args << QStringLiteral("--extractor-args") << extra;
        }
    }
    args << QStringLiteral("--") << targetUrl;
    return args;
}

quint16 allocateEphemeralLoopbackPort() {
    QTcpServer probe;
    if (!probe.listen(QHostAddress::LocalHost, 0)) return 0;
    const quint16 port = probe.serverPort();
    probe.close();
    return port;
}

QString computeFileSha256Hex(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(65536);
        if (chunk.isEmpty()) break;
        hash.addData(chunk);
    }
    return QString::fromLatin1(hash.result().toHex()).toLower();
}

QStringList candidateDownloadUrls(const QString& githubUrl, const QString& routePref) {
    QStringList urls;
    const QString mirror1 = QStringLiteral("https://gh-proxy.com/") + githubUrl;
    const QString mirror2 = QStringLiteral("https://ghfast.top/") + githubUrl;
    if (routePref == QLatin1String("mirror") || routePref == QLatin1String("cn")) {
        urls << mirror1 << mirror2 << githubUrl;
    } else {
        urls << githubUrl << mirror1 << mirror2;
    }
    return urls;
}

QByteArray syncHttpGet(const QString& url, const QMap<QString, QString>& headers, int timeoutMs = 12000) {
    QNetworkAccessManager nam;
    QNetworkRequest req{QUrl(url)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    for (auto it = headers.cbegin(); it != headers.cend(); ++it) {
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    }
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QNetworkReply* reply = nam.get(req);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
        reply->abort();
        loop.quit();
    });
    timer.start(timeoutMs);
    loop.exec();
    QByteArray out;
    if (reply->error() == QNetworkReply::NoError) {
        out = reply->readAll();
    }
    reply->deleteLater();
    return out;
}

// Thread-safe synchronous 403/401/410 CDN URL refresh callback for Bilibili VOD/Bangumi/Live.
// Captures everything by value so DemuxSession/EngineController worker threads never touch UI state.
std::shared_ptr<media::StreamRefreshCallback> makeBilibiliRefreshCallback(
    const media::OnlineStreamResult& seed,
    const media::OnlineAuthState& auth,
    int selectedQn,
    const QString& selectedCodec) {
    const auto platform = seed.platform;
    const QString sourcePageUrl = seed.sourcePageUrl;
    const QString title = seed.title;
    const QString author = seed.author;
    const int64_t aid = seed.aid;
    const int64_t cid = seed.cid;
    const int64_t epId = seed.epId;
    const int64_t roomId = seed.roomId;
    const double durationSec = seed.durationSeconds;

    return std::make_shared<media::StreamRefreshCallback>(
        [platform, sourcePageUrl, title, author, aid, cid, epId, roomId, durationSec,
         auth, selectedQn, selectedCodec](int /*httpStatus*/, int64_t /*posUs*/) -> std::optional<media::RefreshedStreamUrls> {
            QMap<QString, QString> hdrs;
            hdrs.insert(QStringLiteral("User-Agent"), media::bilibiliDefaultUserAgent());
            hdrs.insert(QStringLiteral("Referer"), platform == media::OnlineStreamPlatform::BilibiliLive
                ? QStringLiteral("https://live.bilibili.com/")
                : QStringLiteral("https://www.bilibili.com/"));
            media::OnlineAuthState effAuth = auth;
            if (effAuth.buvid3.isEmpty()) {
                const QByteArray spiBytes = syncHttpGet(
                    QStringLiteral("https://api.bilibili.com/x/frontend/finger/spi"), hdrs, 6000);
                const QString b3 = QJsonDocument::fromJson(spiBytes).object()
                    .value(QStringLiteral("data")).toObject()
                    .value(QStringLiteral("b_3")).toString().trimmed();
                if (!b3.isEmpty()) effAuth.buvid3 = b3;
            }
            const QString cookie = effAuth.cookieHeader();
            if (!cookie.isEmpty()) hdrs.insert(QStringLiteral("Cookie"), cookie);

            QString imgKey = effAuth.wbiImgKey;
            QString subKey = effAuth.wbiSubKey;
            if (platform == media::OnlineStreamPlatform::BilibiliVideo && !media::isBilibiliWbiKeyFresh(effAuth)) {
                const QByteArray navBytes = syncHttpGet(
                    QStringLiteral("https://api.bilibili.com/x/web-interface/nav"), hdrs, 8000);
                const QJsonObject wbi = QJsonDocument::fromJson(navBytes).object()
                    .value(QStringLiteral("data")).toObject()
                    .value(QStringLiteral("wbi_img")).toObject();
                const QString freshImg = media::extractWbiKeyFromUrl(wbi.value(QStringLiteral("img_url")).toString());
                const QString freshSub = media::extractWbiKeyFromUrl(wbi.value(QStringLiteral("sub_url")).toString());
                if (!freshImg.isEmpty() && !freshSub.isEmpty()) {
                    imgKey = freshImg;
                    subKey = freshSub;
                }
            }

            media::OnlineStreamResult res;
            if (platform == media::OnlineStreamPlatform::BilibiliLive && roomId > 0) {
                const QString playUrl = QStringLiteral(
                    "https://api.live.bilibili.com/xlive/web-room/v2/index/getRoomPlayInfo"
                    "?room_id=%1&protocol=0,1&format=0,1,2&codec=0,1&qn=%2&platform=web&ptype=8&dolby=5")
                    .arg(roomId).arg(selectedQn > 0 ? selectedQn : 10000);
                const QByteArray body = syncHttpGet(playUrl, hdrs, 10000);
                res = media::parseBilibiliLivePlayInfo(body, sourcePageUrl, roomId, title, author);
            } else if (platform == media::OnlineStreamPlatform::BilibiliBangumi && (epId > 0 || cid > 0)) {
                const QString playUrl = epId > 0
                    ? QStringLiteral(
                          "https://api.bilibili.com/pgc/player/web/v2/playurl"
                          "?ep_id=%1&cid=%2&fnval=4048&fourk=1&qn=%3&support_multi_audio=true")
                          .arg(epId).arg(cid).arg(selectedQn > 0 ? selectedQn : 127)
                    : QStringLiteral(
                          "https://api.bilibili.com/pgc/player/web/v2/playurl"
                          "?cid=%1&fnval=4048&fourk=1&qn=%2&support_multi_audio=true")
                          .arg(cid).arg(selectedQn > 0 ? selectedQn : 127);
                const QByteArray body = syncHttpGet(playUrl, hdrs, 10000);
                res = media::parseBilibiliDashPlayurl(body, sourcePageUrl, title, author, aid, cid,
                                                      durationSec, effAuth.hasBilibiliSession());
                res.epId = epId;
            } else if (aid > 0 && cid > 0) {
                QMap<QString, QString> params;
                params.insert(QStringLiteral("avid"), QString::number(aid));
                params.insert(QStringLiteral("cid"), QString::number(cid));
                params.insert(QStringLiteral("qn"), QString::number(selectedQn > 0 ? selectedQn : 127));
                params.insert(QStringLiteral("fnval"), QStringLiteral("4048"));
                params.insert(QStringLiteral("fnver"), QStringLiteral("0"));
                params.insert(QStringLiteral("fourk"), QStringLiteral("1"));
                QString playUrl;
                if (!imgKey.isEmpty() && !subKey.isEmpty()) {
                    playUrl = QStringLiteral("https://api.bilibili.com/x/player/wbi/playurl?") +
                        media::signWbiQuery(params, imgKey, subKey);
                } else {
                    QUrlQuery q;
                    for (auto it = params.cbegin(); it != params.cend(); ++it) q.addQueryItem(it.key(), it.value());
                    playUrl = QStringLiteral("https://api.bilibili.com/x/player/playurl?") + q.toString(QUrl::FullyEncoded);
                }
                const QByteArray body = syncHttpGet(playUrl, hdrs, 10000);
                res = media::parseBilibiliDashPlayurl(body, sourcePageUrl, title, author, aid, cid,
                                                      durationSec, auth.hasBilibiliSession());
            }
            if (!res.ok || res.qualities.isEmpty()) return std::nullopt;

            int pick = 0;
            for (int k = 0; k < res.qualities.size(); ++k) {
                if (selectedQn > 0 && res.qualities[k].qn == selectedQn) {
                    pick = k;
                    if (selectedCodec.isEmpty() || res.qualities[k].videoCodec == selectedCodec) break;
                }
            }
            const auto& q = res.qualities[pick];
            if (q.videoUrl.isEmpty()) return std::nullopt;
            media::RefreshedStreamUrls refreshed;
            refreshed.videoUrl = wideOf(q.videoUrl);
            refreshed.audioUrl = wideOf(q.audioUrl);
            refreshed.requestHeaders = wideOf(res.requestHeaders);
            refreshed.userAgent = wideOf(res.userAgent);
            veyra::log::info("online-refresh", std::format("bili refreshed ok=1 hasAudio={}",
                                                           !q.audioUrl.isEmpty() ? 1 : 0));
            return refreshed;
        });
}

// Thread-safe synchronous 403/401/410 CDN URL refresh callback for yt-dlp streams.
// Remembers format IDs that already failed with initial 403 so refresh prefers an
// alternate same-tier variant (e.g. VP9.2 direct or m3u8_native HLS) instead of looping.
std::shared_ptr<media::StreamRefreshCallback> makeYtDlpRefreshCallback(
    const QString& sourcePageUrl,
    media::OnlineStreamPlatform platform,
    const QString& ytDlpPath,
    const QString& denoPath,
    const QString& authMode,
    const QString& cookiesPath,
    const QString& extractorArgs,
    const QString& preferredId,
    const QString& preferredFormatId,
    int preferredHeight) {
    struct RefreshMemory {
        std::mutex mutex;
        QSet<QString> failedFormats;
        QString activeFormatId;
    };
    auto mem = std::make_shared<RefreshMemory>();
    mem->activeFormatId = preferredFormatId;

    return std::make_shared<media::StreamRefreshCallback>(
        [sourcePageUrl, platform, ytDlpPath, denoPath, authMode, cookiesPath,
         extractorArgs, preferredId, preferredFormatId, preferredHeight, mem](
            int /*httpStatus*/, int64_t posUs) -> std::optional<media::RefreshedStreamUrls> {
            if (ytDlpPath.isEmpty() || !QFileInfo::exists(ytDlpPath)) return std::nullopt;

            auto runYtDlp = [&](bool allowRemoteEjs, QByteArray& outStdout, QByteArray& outStderr) -> bool {
                outStdout.clear();
                outStderr.clear();
                QProcess proc;
                HANDLE job = nullptr;
                const QStringList args = buildYtDlpArgs(
                    sourcePageUrl, denoPath, authMode, cookiesPath, extractorArgs, allowRemoteEjs);
                if (!startWindowlessProcess(&proc, job, ytDlpPath, args)) {
                    closeJobHandle(job);
                    return false;
                }
                QElapsedTimer elapsed;
                elapsed.start();
                while (proc.state() != QProcess::NotRunning && elapsed.elapsed() < 20000) {
                    proc.waitForReadyRead(150);
                    // Always drain both pipes so a verbose yt-dlp stderr never blocks the child process.
                    const QByteArray errChunk = proc.readAllStandardError();
                    if (outStderr.size() < 65536) outStderr.append(errChunk);
                    outStdout.append(proc.readAllStandardOutput());
                    if (outStdout.size() > kYtDlpMaxStdoutBytes) {
                        proc.kill();
                        break;
                    }
                }
                const QByteArray tailErr = proc.readAllStandardError();
                if (outStderr.size() < 65536) outStderr.append(tailErr);
                outStdout.append(proc.readAllStandardOutput());
                if (proc.state() != QProcess::NotRunning) {
                    proc.kill();
                    proc.waitForFinished(1000);
                }
                closeJobHandle(job);
                return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
            };

            QByteArray stdoutData;
            QByteArray stderrData;
            bool ok = runYtDlp(false, stdoutData, stderrData);
            if (!ok && !denoPath.isEmpty() && ytDlpNeedsRemoteEjsRetry(QString::fromUtf8(stderrData))) {
                ok = runYtDlp(true, stdoutData, stderrData);
            }
            if (!ok) return std::nullopt;

            const auto parsed = media::parseYtDlpJson(stdoutData, sourcePageUrl, platform);
            if (!parsed.ok || parsed.qualities.isEmpty()) return std::nullopt;
            int pick = 0;
            for (int k = 0; k < parsed.qualities.size(); ++k) {
                if (!preferredId.isEmpty() && parsed.qualities[k].id == preferredId) {
                    pick = k;
                    break;
                }
                if (preferredHeight > 0 && parsed.qualities[k].height == preferredHeight) {
                    pick = k;
                }
            }
            const auto& q = parsed.qualities[pick];

            struct CandEndpoint {
                QString formatId;
                QString videoUrl;
                QString audioUrl;
                QString requestHeaders;
                QString userAgent;
                bool isHls = false;
            };
            QList<CandEndpoint> cands;
            cands.push_back({
                q.formatId, q.videoUrl, q.audioUrl,
                !q.requestHeaders.isEmpty() ? q.requestHeaders : parsed.requestHeaders,
                !q.userAgent.isEmpty() ? q.userAgent : parsed.userAgent,
                q.videoUrl.contains(QLatin1String(".m3u8"), Qt::CaseInsensitive),
            });
            for (const auto& fb : q.fallbacks) {
                if (fb.videoUrl.isEmpty()) continue;
                cands.push_back({
                    fb.formatId, fb.videoUrl, fb.audioUrl,
                    !fb.requestHeaders.isEmpty() ? fb.requestHeaders : (!q.requestHeaders.isEmpty() ? q.requestHeaders : parsed.requestHeaders),
                    !fb.userAgent.isEmpty() ? fb.userAgent : (!q.userAgent.isEmpty() ? q.userAgent : parsed.userAgent),
                    fb.isHls,
                });
            }

            CandEndpoint chosen = cands.front();
            {
                std::lock_guard lock(mem->mutex);
                if (posUs <= 0) {
                    // Initial 403: remember the previous format as failed and switch to a different one.
                    if (!mem->activeFormatId.isEmpty()) mem->failedFormats.insert(mem->activeFormatId);
                    if (!preferredFormatId.isEmpty()) mem->failedFormats.insert(preferredFormatId);
                    bool foundAlternate = false;
                    // Prefer an unfailed HLS fallback when direct failed, or any distinct unfailed format.
                    for (const auto& c : cands) {
                        if (!c.formatId.isEmpty() && !mem->failedFormats.contains(c.formatId)) {
                            chosen = c;
                            foundAlternate = true;
                            if (c.isHls) break;
                        }
                    }
                    if (!foundAlternate && cands.size() > 1) {
                        chosen = cands.back();
                    }
                } else {
                    // Mid-playback refresh: match activeFormatId to preserve decoder codec compatibility.
                    for (const auto& c : cands) {
                        if (!mem->activeFormatId.isEmpty() && c.formatId == mem->activeFormatId) {
                            chosen = c;
                            break;
                        }
                    }
                }
                mem->activeFormatId = chosen.formatId;
            }
            if (chosen.videoUrl.isEmpty()) return std::nullopt;
            media::RefreshedStreamUrls refreshed;
            refreshed.videoUrl = wideOf(chosen.videoUrl);
            refreshed.audioUrl = wideOf(chosen.audioUrl);
            refreshed.requestHeaders = wideOf(chosen.requestHeaders);
            refreshed.userAgent = wideOf(chosen.userAgent);
            veyra::log::info("online-refresh", std::format(
                "yt-dlp refreshed ok=1 format={} isHls={} hasAudio={}",
                chosen.formatId.toStdString(), chosen.isHls ? 1 : 0, !chosen.audioUrl.isEmpty() ? 1 : 0));
            return refreshed;
        });
}

QString sanitizeSubtitleFileStem(const QString& s) {
    QString out;
    out.reserve(s.size());
    for (const QChar c : s) {
        if (c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-')) out += c;
        else out += QLatin1Char('_');
    }
    return out.isEmpty() ? QStringLiteral("sub") : out.left(40);
}

struct ManagedToolDownloadSpec {
    QString id;
    QString displayName;
    QString apiUrl;
    QString assetPattern; // exact or substring match for .zip
    QString checksumAssetName;
    QString targetSubDir;
    QString expectedExe;
};

QList<ManagedToolDownloadSpec> managedToolSpecs() {
    return {
        {
            QStringLiteral("ytdlp"),
            QStringLiteral("yt-dlp"),
            QStringLiteral("https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest"),
            QStringLiteral("yt-dlp_win.zip"),
            QStringLiteral("SHA2-256SUMS"),
            QStringLiteral("yt-dlp"),
            QStringLiteral("yt-dlp.exe"),
        },
        {
            QStringLiteral("deno"),
            QStringLiteral("Deno"),
            QStringLiteral("https://api.github.com/repos/denoland/deno/releases/latest"),
            QStringLiteral("deno-x86_64-pc-windows-msvc.zip"),
            QStringLiteral("deno-x86_64-pc-windows-msvc.zip.sha256sum"),
            QStringLiteral("deno"),
            QStringLiteral("deno.exe"),
        },
        {
            QStringLiteral("streamlink"),
            QStringLiteral("Streamlink"),
            QStringLiteral("https://api.github.com/repos/streamlink/windows-builds/releases/latest"),
            QStringLiteral("x86_64.zip"),
            QStringLiteral("checksums.sha256"),
            QStringLiteral("streamlink"),
            QStringLiteral("streamlink.exe"),
        },
    };
}

} // namespace

// --- lifecycle --------------------------------------------------------------
void QmlPlayerBridge::setupOnlineStream() {
    auto& i = *impl_;
    media::loadOnlineAuth(onlineAuthFilePath(i.dataDir), i.onlineAuth);
    i.danmakuClock.start();
    syncDanmakuConfig();

    i.biliClient = std::make_unique<media::BilibiliClient>(this);
    connect(i.biliClient.get(), &media::BilibiliClient::qrLoginStateChanged, this,
            [this](const QString& state, const QString& qrDataUri, const QString& message) {
                impl_->biliQrState = state;
                if (!qrDataUri.isEmpty() || state == QLatin1String("idle") || state == QLatin1String("success"))
                    impl_->biliQrImage = qrDataUri;
                impl_->biliQrMessage = message;
                emit onlineAuthChanged();
            });
    connect(i.biliClient.get(), &media::BilibiliClient::qrLoginSucceeded, this,
            [this](const media::OnlineAuthState& auth) {
                impl_->onlineAuth = auth;
                impl_->biliQrState = QStringLiteral("success");
                impl_->biliQrImage.clear();
                impl_->biliQrMessage = tr("已登录 B站账号：%1").arg(auth.username);
                if (!media::saveOnlineAuth(onlineAuthFilePath(impl_->dataDir), impl_->onlineAuth)) {
                    veyra::log::warn("online-auth", "failed to persist encrypted bilibili credentials");
                }
                emit onlineAuthChanged();
                emit notice(tr("B站扫码登录成功：%1").arg(auth.username.isEmpty() ? auth.dedeUserId : auth.username), false);
            });
    connect(i.biliClient.get(), &media::BilibiliClient::wbiKeysUpdated, this,
            [this](const QString& imgKey, const QString& subKey, int64_t fetchedAt) {
                impl_->onlineAuth.wbiImgKey = imgKey;
                impl_->onlineAuth.wbiSubKey = subKey;
                impl_->onlineAuth.wbiFetchedEpochSec = fetchedAt;
                // Persist both logged-in and guest daily WBI keys so cold restarts skip /nav.
                media::saveOnlineAuth(onlineAuthFilePath(impl_->dataDir), impl_->onlineAuth);
            });
    connect(i.biliClient.get(), &media::BilibiliClient::buvid3Updated, this,
            [this](const QString& buvid3) {
                if (buvid3.isEmpty()) return;
                impl_->onlineAuth.buvid3 = buvid3;
                // Persist guest buvid3 as well so cold restarts skip /finger/spi.
                media::saveOnlineAuth(onlineAuthFilePath(impl_->dataDir), impl_->onlineAuth);
            });
    connect(i.biliClient.get(), &media::BilibiliClient::liveDanmakuReceived, this,
            [this](const media::DanmakuItem& item) {
                pushDanmakuItem(item);
            });

    i.twitchChat = std::make_unique<media::TwitchChatClient>(this);
    connect(i.twitchChat.get(), &media::TwitchChatClient::chatReceived, this,
            [this](const media::DanmakuItem& item) {
                pushDanmakuItem(item);
            });

    refreshOnlineResolverTools();
}

void QmlPlayerBridge::teardownOnlineStream() {
    auto& i = *impl_;
    cancelOnlineResolverInstall();
    stopOnlineStreamSession(false, true);
    if (i.biliClient) {
        i.biliClient->cancelQrLogin();
        i.biliClient->cancelResolve();
        i.biliClient->disconnectLiveDanmaku();
        i.biliClient.reset();
    }
    if (i.twitchChat) {
        i.twitchChat->disconnectFromChannel();
        i.twitchChat.reset();
    }
    terminateChildProcess(i.ytDlpProcess, i.ytDlpJob, true);
    terminateChildProcess(i.streamlinkProbeProcess, i.streamlinkProbeJob, true);
    terminateChildProcess(i.streamlinkRelayProcess, i.streamlinkRelayJob, true);
    terminateChildProcess(i.onlineToolExtract, i.onlineToolExtractJob, true);
    if (i.streamlinkReadyTimer) {
        i.streamlinkReadyTimer->stop();
        delete i.streamlinkReadyTimer;
        i.streamlinkReadyTimer = nullptr;
    }
}

void QmlPlayerBridge::stopOnlineStreamSession(bool keepStreamState, bool synchronous) {
    auto& i = *impl_;
    ++i.onlineResolveGen;
    const bool wasResolving = i.onlineResolving;
    const bool wasActive = i.onlineActiveStream.ok || !i.onlineSourcePageUrl.isEmpty();
    const bool wasFailed = i.onlineFailed;
    i.onlineResolving = false;
    i.onlineResolveStatus.clear();

    if (i.biliClient) {
        i.biliClient->cancelResolve();
        i.biliClient->disconnectLiveDanmaku();
    }
    if (i.twitchChat) i.twitchChat->disconnectFromChannel();

    terminateChildProcess(i.ytDlpProcess, i.ytDlpJob, synchronous);
    terminateChildProcess(i.streamlinkProbeProcess, i.streamlinkProbeJob, synchronous);
    terminateChildProcess(i.streamlinkRelayProcess, i.streamlinkRelayJob, synchronous);
    if (i.streamlinkReadyTimer) {
        i.streamlinkReadyTimer->stop();
    }
    i.streamlinkRelayPort = 0;

    i.onlinePendingSubFiles.clear();
    i.danmakuScheduler.clear();
    i.danmakuLastPublishMs = -1;
    if (i.danmakuPublished) {
        i.engine.displayOverlays().danmakuChat.publish({});
        i.danmakuPublished = false;
    }

    if (!keepStreamState) {
        i.onlineActiveStream = {};
        i.onlineSourcePageUrl.clear();
        i.onlineFailed = false;
        i.lastOnlineError.clear();
        i.onlinePlaybackSession = 0;
    }
    if (wasResolving || wasActive || wasFailed) emit onlineStreamChanged();
}

void QmlPlayerBridge::setOnlineFailure(const QString& message) {
    auto& i = *impl_;
    i.onlineResolving = false;
    i.onlineResolveStatus.clear();
    i.onlineFailed = true;
    i.lastOnlineError = message;
    emit onlineStreamChanged();
    if (!message.isEmpty()) emit notice(message, true);
}

void QmlPlayerBridge::clearOnlineFailure() {
    auto& i = *impl_;
    if (!i.onlineFailed && i.lastOnlineError.isEmpty()) return;
    i.onlineFailed = false;
    i.lastOnlineError.clear();
    emit onlineStreamChanged();
}

bool QmlPlayerBridge::retryLastOnlineStream() {
    const auto& i = *impl_;
    const QString url = !i.lastOnlineAttemptUrl.isEmpty()
        ? i.lastOnlineAttemptUrl
        : (!i.onlineSourcePageUrl.isEmpty() ? i.onlineSourcePageUrl : QString::fromStdWString(i.sourceLabel));
    if (url.trimmed().isEmpty()) return false;
    clearOnlineFailure();
    return openNetworkAddress(url);
}

void QmlPlayerBridge::dismissOnlineError() {
    clearOnlineFailure();
}

// --- properties -------------------------------------------------------------
QVariantMap QmlPlayerBridge::onlineStreamState() const {
    const auto& i = *impl_;
    const auto& s = i.onlineActiveStream;
    QVariantList qualities;
    for (int k = 0; k < s.qualities.size(); ++k) {
        const auto& q = s.qualities[k];
        qualities << QVariantMap{
            {QStringLiteral("index"), k},
            {QStringLiteral("id"), q.id},
            {QStringLiteral("label"), q.label},
            {QStringLiteral("badge"), q.badge},
            {QStringLiteral("width"), q.width},
            {QStringLiteral("height"), q.height},
            {QStringLiteral("fps"), q.fps},
            {QStringLiteral("hdr"), q.hdr},
            {QStringLiteral("dolbyVision"), q.dolbyVision},
            {QStringLiteral("videoCodec"), q.videoCodec},
            {QStringLiteral("audioCodec"), q.audioCodec},
            {QStringLiteral("selected"), k == s.selectedQualityIndex},
        };
    }
    const auto* activeQ = s.activeQuality();
    const auto classified = i.onlineSourcePageUrl.isEmpty()
        ? media::ClassifiedOnlineUrl{}
        : media::classifyOnlineUrl(i.onlineSourcePageUrl);
    return QVariantMap{
        {QStringLiteral("active"), s.ok && !s.qualities.isEmpty()},
        {QStringLiteral("resolving"), i.onlineResolving},
        {QStringLiteral("resolveStatus"), i.onlineResolveStatus},
        {QStringLiteral("platform"), classified.platformId},
        {QStringLiteral("platformLabel"), classified.platformLabel},
        {QStringLiteral("sourceUrl"), i.onlineSourcePageUrl},
        {QStringLiteral("title"), s.title},
        {QStringLiteral("author"), s.author},
        {QStringLiteral("isLive"), s.isLive},
        {QStringLiteral("qualityIndex"), s.selectedQualityIndex},
        {QStringLiteral("qualityLabel"), activeQ ? activeQ->label : QString()},
        {QStringLiteral("qualityBadge"), activeQ ? activeQ->badge : QString()},
        {QStringLiteral("qualities"), qualities},
        {QStringLiteral("notice"), s.notice},
        {QStringLiteral("lastUrl"), i.lastOnlineAttemptUrl},
        {QStringLiteral("lastPlatformLabel"), !i.lastOnlinePlatformLabel.isEmpty() ? i.lastOnlinePlatformLabel : classified.platformLabel},
        {QStringLiteral("lastError"), i.lastOnlineError},
        {QStringLiteral("failed"), i.onlineFailed},
        {QStringLiteral("canRetry"), !i.lastOnlineAttemptUrl.isEmpty() && !i.onlineResolving},
        {QStringLiteral("hasDanmaku"), i.danmakuScheduler.hasContent() || s.isLive ||
            s.platform == media::OnlineStreamPlatform::BilibiliVideo ||
            s.platform == media::OnlineStreamPlatform::BilibiliBangumi ||
            s.platform == media::OnlineStreamPlatform::BilibiliLive ||
            s.platform == media::OnlineStreamPlatform::TwitchLive},
    };
}

QVariantMap QmlPlayerBridge::bilibiliAuth() const {
    const auto& i = *impl_;
    return QVariantMap{
        {QStringLiteral("loggedIn"), i.onlineAuth.hasBilibiliSession()},
        {QStringLiteral("username"), i.onlineAuth.username},
        {QStringLiteral("uid"), i.onlineAuth.dedeUserId},
        {QStringLiteral("isVip"), i.onlineAuth.isVip},
        {QStringLiteral("vipLabel"), i.onlineAuth.vipLabel},
        {QStringLiteral("qrActive"), i.biliClient ? i.biliClient->qrLoginActive() : false},
        {QStringLiteral("qrState"), i.biliQrState},
        {QStringLiteral("qrImage"), i.biliQrImage},
        {QStringLiteral("qrMessage"), i.biliQrMessage},
    };
}

QVariantMap QmlPlayerBridge::onlineResolverTools() const {
    auto out = impl_->onlineToolsCache;
    out[QStringLiteral("busy")] = impl_->onlineToolsBusy;
    out[QStringLiteral("percent")] = impl_->onlineToolsPercent;
    out[QStringLiteral("status")] = impl_->onlineToolsStatus;
    return out;
}

bool QmlPlayerBridge::danmakuEnabled() const {
    return impl_->prefBool("danmakuEnabled", true);
}

void QmlPlayerBridge::setDanmakuEnabled(bool enabled) {
    setPreference(QStringLiteral("danmakuEnabled"), enabled);
}

void QmlPlayerBridge::syncDanmakuConfig() {
    auto& i = *impl_;
    DanmakuConfig cfg;
    cfg.enabled = i.prefBool("danmakuEnabled", true);
    cfg.opacity = std::clamp(i.prefInt("danmakuOpacity", 85), 20, 100) / 100.0;
    cfg.areaFraction = std::clamp(i.prefInt("danmakuArea", 50), 25, 100) / 100.0;
    cfg.speedMultiplier = std::clamp(i.prefInt("danmakuSpeed", 100), 70, 150) / 100.0;
    i.danmakuScheduler.setConfig(cfg);
    if (!cfg.enabled && i.danmakuPublished) {
        i.engine.displayOverlays().danmakuChat.publish({});
        i.danmakuPublished = false;
    }
}

QVariantMap QmlPlayerBridge::classifyOnlineUrl(const QString& url) const {
    const auto c = media::classifyOnlineUrl(url);
    if (!c.supported()) {
        return QVariantMap{{QStringLiteral("supported"), false}};
    }
    const auto tools = impl_->onlineToolsCache;
    const bool hasYtDlp = !tools.value(QStringLiteral("ytdlpPath")).toString().isEmpty();
    const bool hasStreamlink = !tools.value(QStringLiteral("streamlinkPath")).toString().isEmpty();

    bool needsResolver = false;
    bool needsBiliLogin = false;
    QString hint;
    switch (c.platform) {
    case media::OnlineStreamPlatform::BilibiliVideo:
    case media::OnlineStreamPlatform::BilibiliBangumi:
        needsBiliLogin = !impl_->onlineAuth.hasBilibiliSession();
        hint = needsBiliLogin
            ? tr("支持原生直连增强播放 · 未登录仅提供 480P，扫码登录可解锁 1080P/4K/HDR")
            : tr("支持原生直连增强播放 · 已登录 B站，自动选择高画质与弹幕/字幕");
        break;
    case media::OnlineStreamPlatform::BilibiliLive:
        hint = tr("支持原生直连增强播放 · 自动获取原画直播流与实时弹幕");
        break;
    case media::OnlineStreamPlatform::YouTube:
        needsResolver = !hasYtDlp;
        hint = hasYtDlp
            ? tr("支持直连增强播放 · 将通过 yt-dlp + Deno 解析 4K/HDR 与字幕")
            : tr("检测到 YouTube 链接 · 需先在设置中一键安装在线解析组件（yt-dlp + Deno）");
        break;
    case media::OnlineStreamPlatform::TwitchLive:
        needsResolver = !hasStreamlink;
        hint = hasStreamlink
            ? tr("支持低延迟直连增强播放 · 将通过 Streamlink 接入并显示实时聊天")
            : tr("检测到 Twitch 直播 · 需先在设置中一键安装在线解析组件（Streamlink）");
        break;
    case media::OnlineStreamPlatform::TwitchVod:
        needsResolver = !hasYtDlp;
        hint = hasYtDlp
            ? tr("支持直连增强播放 · 将通过 yt-dlp 解析高画质点播流")
            : tr("检测到 Twitch 视频 · 需先在设置中一键安装在线解析组件（yt-dlp）");
        break;
    default:
        break;
    }
    return QVariantMap{
        {QStringLiteral("supported"), true},
        {QStringLiteral("platform"), c.platformId},
        {QStringLiteral("platformLabel"), c.platformLabel},
        {QStringLiteral("canonicalUrl"), c.canonicalUrl},
        {QStringLiteral("videoId"), c.videoId},
        {QStringLiteral("isLive"), c.isLive},
        {QStringLiteral("needsResolver"), needsResolver},
        {QStringLiteral("needsBiliLogin"), needsBiliLogin},
        {QStringLiteral("hint"), hint},
    };
}

void QmlPlayerBridge::cancelOnlineResolve() {
    if (!impl_->onlineResolving) return;
    stopOnlineStreamSession(false);
    emit notice(tr("已取消在线视频解析"), false);
}

void QmlPlayerBridge::openOnlineSettings() {
    emit navigate(QStringLiteral("settings-online"));
}

// --- direct-URL resolution & launch -----------------------------------------
bool QmlPlayerBridge::openOnlineStreamUrl(const media::ClassifiedOnlineUrl& classified,
                                          bool startupFullscreen) {
    if (!classified.supported() || !acceptSourceRequest(startupFullscreen)) return false;
    stopOnlineStreamSession(false);

    auto& i = *impl_;
    const uint64_t gen = ++i.onlineResolveGen;
    i.onlineSourcePageUrl = classified.canonicalUrl;
    i.lastOnlineAttemptUrl = classified.canonicalUrl;
    i.lastOnlinePlatformLabel = classified.platformLabel;
    i.onlineFailed = false;
    i.lastOnlineError.clear();
    i.onlinePlaybackSession = 0;
    i.onlineResolving = true;
    i.onlineResolveStatus = tr("正在解析 %1…").arg(classified.platformLabel);
    emit onlineStreamChanged();

    veyra::log::info("online-stream", std::format("resolve start platform={} url={}",
        classified.platformId.toStdString(), media::redactUrlForLog(classified.canonicalUrl).toStdString()));

    // 1. Bilibili (native C++/Qt resolver — zero yt-dlp)
    if (classified.platform == media::OnlineStreamPlatform::BilibiliVideo ||
        classified.platform == media::OnlineStreamPlatform::BilibiliBangumi ||
        classified.platform == media::OnlineStreamPlatform::BilibiliLive) {
        if (!i.biliClient) setupOnlineStream();
        i.biliClient->resolve(classified, i.onlineAuth,
            [this, gen, classified, startupFullscreen](media::OnlineStreamResult result) {
                if (gen != impl_->onlineResolveGen) return;
                impl_->onlineResolving = false;
                impl_->onlineResolveStatus.clear();
                if (!result.ok || result.qualities.isEmpty()) {
                    setOnlineFailure(result.error.isEmpty() ? tr("B站视频解析失败") : result.error);
                    return;
                }
                const auto* q = result.activeQuality();
                auto refreshCb = makeBilibiliRefreshCallback(
                    result, impl_->onlineAuth, q ? q->qn : 0, q ? q->videoCodec : QString());
                openResolvedOnlineStream(result, -1.0, std::move(refreshCb));

                // Fetch subtitles & danmaku asynchronously after playback opens.
                if (result.platform == media::OnlineStreamPlatform::BilibiliLive && result.roomId > 0) {
                    impl_->biliClient->connectLiveDanmaku(result.roomId, impl_->onlineAuth);
                } else if (result.aid > 0 && result.cid > 0) {
                    const QString subsDir = onlineSubsDirectory(impl_->dataDir);
                    impl_->biliClient->fetchSubtitles(result.aid, result.cid, impl_->onlineAuth, subsDir,
                        [this, gen](QList<media::OnlineSubtitleOption> subs) {
                            if (gen != impl_->onlineResolveGen) return;
                            impl_->onlineActiveStream.subtitles = subs;
                            QStringList paths;
                            for (const auto& s : subs) {
                                if (!s.localPath.isEmpty() && QFileInfo::exists(s.localPath)) {
                                    paths << s.localPath;
                                }
                            }
                            if (!paths.isEmpty()) queueResolvedSubtitles(paths);
                        });
                    impl_->biliClient->fetchVodDanmaku(result.cid, result.durationSeconds, impl_->onlineAuth,
                        [this, gen](QVector<media::DanmakuItem> items) {
                            if (gen != impl_->onlineResolveGen) return;
                            impl_->danmakuScheduler.setVodItems(std::move(items));
                            emit onlineStreamChanged();
                        });
                }
            });
        return true;
    }

    // 2. Twitch Live (one-step Streamlink local HTTP relay on `best` + parallel background
    //    `--json` quality-ladder backfill + read-only IRC chat). Eliminates the 4-6 s
    //    serial probe stall before playback starts.
    if (classified.platform == media::OnlineStreamPlatform::TwitchLive) {
        refreshOnlineResolverTools();
        const QString streamlinkPath = i.onlineToolsCache.value(QStringLiteral("streamlinkPath")).toString();
        if (streamlinkPath.isEmpty()) {
            setOnlineFailure(tr("播放 Twitch 直播需要 Streamlink 组件，请前往「设置 → 在线视频平台」一键安装"));
            openOnlineSettings();
            return false;
        }
        const quint16 port = allocateEphemeralLoopbackPort();
        if (port == 0) {
            setOnlineFailure(tr("无法分配本地端口用于 Twitch 低延迟中继"));
            return false;
        }

        const QString relayUrl = QStringLiteral("http://127.0.0.1:%1/").arg(port);
        media::OnlineQualityOption bestOpt;
        bestOpt.id = QStringLiteral("twitch-best");
        bestOpt.formatId = QStringLiteral("best");
        bestOpt.label = tr("原画（最佳画质）");
        bestOpt.badge = tr("原画");
        bestOpt.videoUrl = relayUrl;

        media::OnlineStreamResult res;
        res.ok = true;
        res.platform = media::OnlineStreamPlatform::TwitchLive;
        res.sourcePageUrl = classified.canonicalUrl;
        res.resolvedPageUrl = classified.canonicalUrl;
        res.title = QStringLiteral("Twitch · %1").arg(classified.videoId);
        res.author = classified.videoId;
        res.isLive = true;
        res.usesStreamlinkRelay = true;
        res.qualities.push_back(std::move(bestOpt));
        res.selectedQualityIndex = 0;

        i.streamlinkRelayPort = port;
        i.onlineActiveStream = res;
        i.onlineResolveStatus = tr("正在启动 Streamlink 低延迟中继…");
        emit onlineStreamChanged();

        QStringList relayArgs;
        relayArgs << QStringLiteral("--player-external-http")
                  << QStringLiteral("--player-external-http-continuous=true")
                  << QStringLiteral("--player-external-http-interface") << QStringLiteral("127.0.0.1")
                  << QStringLiteral("--player-external-http-port") << QString::number(port)
                  << QStringLiteral("--twitch-low-latency")
                  << QStringLiteral("--twitch-supported-codecs=h264,h265,av1")
                  << QStringLiteral("--") << classified.canonicalUrl
                  << QStringLiteral("best");

        i.streamlinkRelayProcess = new QProcess(this);
        auto relayOpened = std::make_shared<bool>(false);
        auto relayLogTail = std::make_shared<QByteArray>();
        auto asyncProbeActive = std::make_shared<bool>(false);
        const QString expectedBind = QStringLiteral("127.0.0.1:%1").arg(port);
        auto failRelayEarly = [this, gen, relayOpened, relayLogTail] {
            if (*relayOpened || gen != impl_->onlineResolveGen) return;
            *relayOpened = true;
            if (impl_->streamlinkReadyTimer) impl_->streamlinkReadyTimer->stop();
            terminateChildProcess(impl_->streamlinkRelayProcess, impl_->streamlinkRelayJob, false);
            terminateChildProcess(impl_->streamlinkProbeProcess, impl_->streamlinkProbeJob, false);
            const QString errText = QString::fromUtf8(*relayLogTail);
            if (errText.contains(QLatin1String("No playable streams"), Qt::CaseInsensitive)) {
                setOnlineFailure(tr("该 Twitch 频道当前未开播"));
            } else {
                setOnlineFailure(tr("Streamlink 中继提前退出，频道可能已下播"));
            }
        };
        auto markRelayReady = [this, gen, classified, relayOpened] {
            if (*relayOpened || gen != impl_->onlineResolveGen) return;
            *relayOpened = true;
            if (impl_->streamlinkReadyTimer) impl_->streamlinkReadyTimer->stop();
            impl_->onlineResolving = false;
            impl_->onlineResolveStatus.clear();
            auto readyStream = impl_->onlineActiveStream;
            openResolvedOnlineStream(readyStream, -1.0, {});
            if (impl_->twitchChat && !classified.videoId.isEmpty()) {
                impl_->twitchChat->connectToChannel(classified.videoId);
            }
        };
        auto drainRelayPipe = [this, gen, relayOpened, relayLogTail, expectedBind, markRelayReady](const QByteArray& chunk) {
            if (chunk.isEmpty() || gen != impl_->onlineResolveGen) return;
            if (!*relayOpened) {
                relayLogTail->append(chunk);
                if (relayLogTail->size() > 8192) {
                    *relayLogTail = relayLogTail->right(4096);
                }
                const QString text = QString::fromUtf8(*relayLogTail);
                if (text.contains(QLatin1String("Starting server"), Qt::CaseInsensitive) ||
                    text.contains(expectedBind, Qt::CaseInsensitive)) {
                    markRelayReady();
                }
            }
        };
        connect(i.streamlinkRelayProcess, &QProcess::readyReadStandardOutput, this, [this, drainRelayPipe] {
            if (impl_->streamlinkRelayProcess) drainRelayPipe(impl_->streamlinkRelayProcess->readAllStandardOutput());
        });
        connect(i.streamlinkRelayProcess, &QProcess::readyReadStandardError, this, [this, drainRelayPipe] {
            if (impl_->streamlinkRelayProcess) drainRelayPipe(impl_->streamlinkRelayProcess->readAllStandardError());
        });
        connect(i.streamlinkRelayProcess, &QProcess::finished, this, [this, gen, drainRelayPipe, failRelayEarly](int, QProcess::ExitStatus) {
            if (gen != impl_->onlineResolveGen) return;
            if (impl_->streamlinkRelayProcess) {
                drainRelayPipe(impl_->streamlinkRelayProcess->readAllStandardOutput());
                drainRelayPipe(impl_->streamlinkRelayProcess->readAllStandardError());
            }
            failRelayEarly();
        });
        if (!startWindowlessProcess(i.streamlinkRelayProcess, i.streamlinkRelayJob, streamlinkPath, relayArgs)) {
            terminateChildProcess(i.streamlinkRelayProcess, i.streamlinkRelayJob, false);
            setOnlineFailure(tr("启动 Streamlink 失败，请检查组件路径"));
            return false;
        }

        // Watch for timeout or non-blocking loopback probe if Streamlink stays quiet.
        if (!i.streamlinkReadyTimer) {
            i.streamlinkReadyTimer = new QTimer(this);
        }
        i.streamlinkReadyTimer->setInterval(150);
        i.streamlinkReadyTimer->disconnect();
        auto startedAt = std::make_shared<QElapsedTimer>();
        startedAt->start();
        connect(i.streamlinkReadyTimer, &QTimer::timeout, this,
                [this, gen, port, startedAt, relayOpened, asyncProbeActive, markRelayReady, failRelayEarly] {
                    if (*relayOpened || gen != impl_->onlineResolveGen) {
                        impl_->streamlinkReadyTimer->stop();
                        return;
                    }
                    if (!impl_->streamlinkRelayProcess ||
                        impl_->streamlinkRelayProcess->state() == QProcess::NotRunning) {
                        failRelayEarly();
                        return;
                    }
                    if (startedAt->elapsed() > kStreamlinkReadyTimeoutMs) {
                        impl_->streamlinkReadyTimer->stop();
                        terminateChildProcess(impl_->streamlinkRelayProcess, impl_->streamlinkRelayJob, false);
                        terminateChildProcess(impl_->streamlinkProbeProcess, impl_->streamlinkProbeJob, false);
                        setOnlineFailure(tr("等待 Twitch 直播流就绪超时"));
                        return;
                    }
                    if (startedAt->elapsed() >= 800 && !*asyncProbeActive) {
                        *asyncProbeActive = true;
                        auto* probe = new QTcpSocket(this);
                        connect(probe, &QTcpSocket::connected, this,
                                [probe, asyncProbeActive, markRelayReady] {
                                    *asyncProbeActive = false;
                                    probe->abort();
                                    probe->deleteLater();
                                    markRelayReady();
                                });
                        connect(probe, &QTcpSocket::errorOccurred, this,
                                [probe, asyncProbeActive](QAbstractSocket::SocketError) {
                                    *asyncProbeActive = false;
                                    probe->deleteLater();
                                });
                        probe->connectToHost(QHostAddress::LocalHost, port);
                    }
                });
        i.streamlinkReadyTimer->start();

        // Concurrently query available quality tiers in the background and silently
        // backfill `onlineActiveStream.qualities` without interrupting playback.
        i.streamlinkProbeProcess = new QProcess(this);
        auto probeStdout = std::make_shared<QByteArray>();
        connect(i.streamlinkProbeProcess, &QProcess::readyReadStandardOutput, this, [this, probeStdout] {
            if (!impl_->streamlinkProbeProcess) return;
            if (probeStdout->size() < kStreamlinkProbeMaxBytes)
                probeStdout->append(impl_->streamlinkProbeProcess->readAllStandardOutput());
        });
        connect(i.streamlinkProbeProcess, &QProcess::readyReadStandardError, this, [this] {
            if (impl_->streamlinkProbeProcess) (void)impl_->streamlinkProbeProcess->readAllStandardError();
        });
        QTimer::singleShot(kStreamlinkProbeTimeoutMs, this, [this, gen] {
            if (gen != impl_->onlineResolveGen || !impl_->streamlinkProbeProcess) return;
            terminateChildProcess(impl_->streamlinkProbeProcess, impl_->streamlinkProbeJob, false);
        });
        connect(i.streamlinkProbeProcess, &QProcess::finished, this,
                [this, gen, classified, relayUrl, probeStdout](int exitCode, QProcess::ExitStatus exitStatus) {
                    if (gen != impl_->onlineResolveGen) return;
                    if (impl_->streamlinkProbeProcess) {
                        if (probeStdout->size() < kStreamlinkProbeMaxBytes)
                            probeStdout->append(impl_->streamlinkProbeProcess->readAllStandardOutput());
                        (void)impl_->streamlinkProbeProcess->readAllStandardError();
                    }
                    terminateChildProcess(impl_->streamlinkProbeProcess, impl_->streamlinkProbeJob, false);
                    if (exitStatus != QProcess::NormalExit || exitCode != 0) return;
                    auto qualities = media::parseStreamlinkJson(*probeStdout, classified.canonicalUrl);
                    if (qualities.isEmpty()) return;
                    if (!impl_->onlineActiveStream.usesStreamlinkRelay ||
                        impl_->onlineActiveStream.sourcePageUrl != classified.canonicalUrl) {
                        return;
                    }
                    // The relay is already playing `best` (the highest resolution/fps tier).
                    qualities[0].videoUrl = relayUrl;
                    impl_->onlineActiveStream.qualities = std::move(qualities);
                    impl_->onlineActiveStream.selectedQualityIndex = 0;
                    veyra::log::info("online-stream", std::format(
                        "twitch qualities backfilled count={} top={}",
                        impl_->onlineActiveStream.qualities.size(),
                        impl_->onlineActiveStream.qualities[0].formatId.toStdString()));
                    emit onlineStreamChanged();
                });
        const QStringList probeArgs = {
            QStringLiteral("--json"),
            QStringLiteral("--twitch-supported-codecs=h264,h265,av1"),
            QStringLiteral("--"),
            classified.canonicalUrl,
        };
        if (!startWindowlessProcess(i.streamlinkProbeProcess, i.streamlinkProbeJob, streamlinkPath, probeArgs)) {
            terminateChildProcess(i.streamlinkProbeProcess, i.streamlinkProbeJob, false);
        }
        return true;
    }

    // 3. YouTube & Twitch VOD/Clips (managed yt-dlp --onedir + Deno)
    refreshOnlineResolverTools();
    const QString ytDlpPath = i.onlineToolsCache.value(QStringLiteral("ytdlpPath")).toString();
    const QString denoPath = i.onlineToolsCache.value(QStringLiteral("denoPath")).toString();
    if (ytDlpPath.isEmpty()) {
        setOnlineFailure(tr("播放 %1 需要 yt-dlp 解析组件，请前往「设置 → 在线视频平台」一键安装")
                             .arg(classified.platformLabel));
        openOnlineSettings();
        return false;
    }

    const QString authMode = i.prefString("onlineYtAuthMode");
    const QString cookiesPath = i.prefString("onlineYtCookiesPath");
    const QString extractorArgs = i.prefString("onlineYtExtractorArgs");

    auto launchYtDlp = std::make_shared<std::function<bool(bool)>>();
    *launchYtDlp = [this, gen, classified, ytDlpPath, denoPath, authMode, cookiesPath, extractorArgs,
                    startupFullscreen, launchYtDlp](bool allowRemoteEjs) -> bool {
        if (gen != impl_->onlineResolveGen) return false;
        terminateChildProcess(impl_->ytDlpProcess, impl_->ytDlpJob, false);
        const QStringList args = buildYtDlpArgs(
            classified.canonicalUrl, denoPath, authMode, cookiesPath, extractorArgs, allowRemoteEjs);

        impl_->ytDlpProcess = new QProcess(this);
        auto stdoutBuf = std::make_shared<QByteArray>();
        auto stderrBuf = std::make_shared<QByteArray>();
        connect(impl_->ytDlpProcess, &QProcess::readyReadStandardOutput, this, [this, stdoutBuf] {
            if (!impl_->ytDlpProcess) return;
            if (stdoutBuf->size() < kYtDlpMaxStdoutBytes) {
                stdoutBuf->append(impl_->ytDlpProcess->readAllStandardOutput());
            } else {
                impl_->ytDlpProcess->kill();
            }
        });
        connect(impl_->ytDlpProcess, &QProcess::readyReadStandardError, this, [this, stderrBuf] {
            if (!impl_->ytDlpProcess) return;
            if (stderrBuf->size() < 65536) stderrBuf->append(impl_->ytDlpProcess->readAllStandardError());
        });
        QTimer::singleShot(kYtDlpTimeoutMs, this, [this, gen, allowRemoteEjs] {
            if (gen != impl_->onlineResolveGen || !impl_->ytDlpProcess) return;
            (void)allowRemoteEjs;
            terminateChildProcess(impl_->ytDlpProcess, impl_->ytDlpJob, false);
            setOnlineFailure(tr("在线视频解析超时（30 秒），请检查网络或代理设置"));
        });
        connect(impl_->ytDlpProcess, &QProcess::finished, this,
                [this, gen, classified, ytDlpPath, denoPath, authMode, cookiesPath, extractorArgs,
                 stdoutBuf, stderrBuf, allowRemoteEjs, launchYtDlp](int exitCode, QProcess::ExitStatus exitStatus) {
                    if (gen != impl_->onlineResolveGen) return;
                    if (impl_->ytDlpProcess) {
                        if (stdoutBuf->size() < kYtDlpMaxStdoutBytes)
                            stdoutBuf->append(impl_->ytDlpProcess->readAllStandardOutput());
                        if (stderrBuf->size() < 65536)
                            stderrBuf->append(impl_->ytDlpProcess->readAllStandardError());
                    }
                    terminateChildProcess(impl_->ytDlpProcess, impl_->ytDlpJob, false);

                    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
                        const QString rawErr = QString::fromUtf8(*stderrBuf).trimmed();
                        if (!allowRemoteEjs && !denoPath.isEmpty() && ytDlpNeedsRemoteEjsRetry(rawErr)) {
                            veyra::log::warn("online-stream", "yt-dlp reported EJS/challenge error; retrying with --remote-components ejs:github");
                            impl_->onlineResolveStatus = tr("正在通过远程求解器重试解析 %1…").arg(classified.platformLabel);
                            emit onlineStreamChanged();
                            (*launchYtDlp)(true);
                            return;
                        }
                        *launchYtDlp = {};
                        const QString firstLine = rawErr.section(QLatin1Char('\n'), 0, 0).left(180);
                        setOnlineFailure(firstLine.isEmpty()
                            ? tr("yt-dlp 解析失败（退出码 %1）").arg(exitCode)
                            : tr("yt-dlp 解析失败：%1").arg(firstLine));
                        return;
                    }
                    *launchYtDlp = {};
                    impl_->onlineResolving = false;
                    impl_->onlineResolveStatus.clear();

                    auto parsed = media::parseYtDlpJson(*stdoutBuf, classified.canonicalUrl, classified.platform);
                    if (!parsed.ok || parsed.qualities.isEmpty()) {
                        setOnlineFailure(parsed.error.isEmpty() ? tr("未解析出可播放的视频流") : parsed.error);
                        return;
                    }

                    const auto* q = parsed.activeQuality();
                    auto refreshCb = makeYtDlpRefreshCallback(
                        classified.canonicalUrl, classified.platform, ytDlpPath, denoPath,
                        authMode, cookiesPath, extractorArgs,
                        q ? q->id : QString(), q ? q->formatId : QString(), q ? q->height : 0);
                    openResolvedOnlineStream(parsed, -1.0, std::move(refreshCb));

                    // Asynchronously download top 2 VTT/SRT subtitle tracks into <dataDir>/subs/
                    if (!parsed.subtitles.isEmpty()) {
                        if (!impl_->onlineSubNam) impl_->onlineSubNam = new QNetworkAccessManager(this);
                        const QString subsDir = onlineSubsDirectory(impl_->dataDir);
                        QDir().mkpath(subsDir);
                        const int maxSubs = std::min<int>(2, parsed.subtitles.size());
                        for (int k = 0; k < maxSubs; ++k) {
                            const auto sub = parsed.subtitles[k];
                            if (sub.url.isEmpty()) continue;
                            QNetworkRequest req{QUrl(sub.url)};
                            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                                             QNetworkRequest::NoLessSafeRedirectPolicy);
                            if (!parsed.userAgent.isEmpty()) {
                                req.setRawHeader("User-Agent", parsed.userAgent.toUtf8());
                            }
                            QNetworkReply* reply = impl_->onlineSubNam->get(req);
                            connect(reply, &QNetworkReply::finished, this, [this, gen, reply, subsDir, sub, k] {
                                reply->deleteLater();
                                if (gen != impl_->onlineResolveGen || reply->error() != QNetworkReply::NoError) return;
                                const QByteArray bytes = reply->readAll();
                                if (bytes.isEmpty() || bytes.size() > 8 * 1024 * 1024) return;
                                const QString ext = sub.format == QLatin1String("srt")
                                    ? QStringLiteral("srt") : QStringLiteral("vtt");
                                const QString filePath = QDir(subsDir).filePath(
                                    QStringLiteral("online-%1-%2.%3")
                                        .arg(sanitizeSubtitleFileStem(sub.language))
                                        .arg(k)
                                        .arg(ext));
                                QSaveFile f(filePath);
                                if (f.open(QIODevice::WriteOnly)) {
                                    f.write(bytes);
                                    if (f.commit()) {
                                        if (k >= 0 && k < impl_->onlineActiveStream.subtitles.size()) {
                                            impl_->onlineActiveStream.subtitles[k].localPath = filePath;
                                        }
                                        queueResolvedSubtitles({filePath});
                                    }
                                }
                            });
                        }
                    }
                });

        if (!startWindowlessProcess(impl_->ytDlpProcess, impl_->ytDlpJob, ytDlpPath, args)) {
            terminateChildProcess(impl_->ytDlpProcess, impl_->ytDlpJob, false);
            *launchYtDlp = {};
            setOnlineFailure(tr("无法启动 yt-dlp 组件，请检查路径配置"));
            return false;
        }
        return true;
    };

    return (*launchYtDlp)(false);
}

bool QmlPlayerBridge::openResolvedOnlineStream(
    const media::OnlineStreamResult& result,
    double startPositionSec,
    std::shared_ptr<media::StreamRefreshCallback> customRefresh) {
    const auto* q = result.activeQuality();
    if (!result.ok || !q || q->videoUrl.isEmpty()) return false;

    auto& i = *impl_;
    i.onlineActiveStream = result;
    const QString canonicalPage = !result.sourcePageUrl.isEmpty() ? result.sourcePageUrl : q->videoUrl;
    i.onlineSourcePageUrl = canonicalPage;
    i.lastOnlineAttemptUrl = canonicalPage;
    if (i.lastOnlinePlatformLabel.isEmpty()) {
        i.lastOnlinePlatformLabel = media::classifyOnlineUrl(canonicalPage).platformLabel;
    }
    i.onlineFailed = false;
    i.lastOnlineError.clear();

    i.screenCropPreview = false;
    endExclusionMove(false);
    i.exclusionSelected = -1;
    i.playlistPath = canonicalPage;
    if (i.playlist) i.playlist->setPlayback(canonicalPage, QStringLiteral("opening"));
    rememberPosition(true);
    i.exportQueue.setSelectedId(0);
    ++i.liveOpenGen;
    i.pendingLiveText.clear();
    i.exportTrimStartSeconds = 0.0;
    i.exportTrimEndSeconds = 0.0;
    emit exportChanged();
    emit mediaOpenRequested();

    i.openingSource = true;
    i.openingSessionId = 0;
    // Another quality of the same page, or a retry, keeps the source resolution stated for it.
    const bool samePage = i.liveKind == QLatin1String("url") && i.sourceLabel == wideOf(canonicalPage);
    // Keep canonical source page URL (never ephemeral signed CDN URL) for Recent history & Replay!
    i.sourceLabel = wideOf(canonicalPage);
    i.liveKind = QStringLiteral("url");
    i.liveLabel = !result.title.isEmpty() ? result.title : QUrl(canonicalPage).host();

    ++i.thumbnailGeneration;
    emit thumbnailSourceChanged(QString());
    emit thumbnailGenerationChanged();

    if (i.currentPage.isEmpty() || i.currentPage == QLatin1String("home"))
        emit navigate(QStringLiteral("pro"));
    if (i.preOpen) i.preOpen();

    if (!samePage && i.selectSrSource({})) emit settingsChanged();
    auto options = i.options;
    options.softwareDecode = i.prefString("decode") == QLatin1String("software");
    options.hardwareDecodeOnly = i.prefString("decode") == QLatin1String("hardware");
    options.deinterlace = deinterlaceAvailable() && i.prefBool("deinterlace", true);
    options.network.level = media::networkBufferLevelFromId(i.prefString("networkBuffer").toStdString());
    options.network.startupPrebufferSeconds = i.prefs.value(QStringLiteral("networkPrebuffer"), -1).toInt();
    options.network.autoReconnect = i.prefBool("networkAutoReconnect", true);
    options.network.timeshiftSeconds = i.prefInt("networkTimeshift", 0);
    options.network.corrupt = media::corruptPolicyFromId(i.prefString("networkCorrupt").toStdString());

    // Wire separate DASH audio URL, per-quality sanitized HTTP headers, UA, same-tier
    // fallback variants, snappier online VOD startup buffer, and 403 refresh callback.
    options.audioPath = wideOf(q->audioUrl);
    const QString effectiveUa = !q->userAgent.isEmpty() ? q->userAgent : result.userAgent;
    const QString effectiveHeaders = !q->requestHeaders.isEmpty() ? q->requestHeaders : result.requestHeaders;
    options.network.userAgent = wideOf(effectiveUa);
    options.network.requestHeaders = wideOf(effectiveHeaders);
    options.network.onlineDirectStream = true;
    options.network.fallbackEndpoints.clear();
    for (const auto& fb : q->fallbacks) {
        if (fb.videoUrl.isEmpty()) continue;
        media::NetworkFallbackEndpoint ep;
        ep.videoUrl = wideOf(fb.videoUrl);
        ep.audioUrl = wideOf(fb.audioUrl);
        const QString fbUa = !fb.userAgent.isEmpty() ? fb.userAgent : effectiveUa;
        const QString fbHeaders = !fb.requestHeaders.isEmpty() ? fb.requestHeaders : effectiveHeaders;
        ep.userAgent = wideOf(fbUa);
        ep.requestHeaders = wideOf(fbHeaders);
        ep.label = (!fb.formatId.isEmpty() ? fb.formatId : fb.videoCodec).toStdString();
        if (fb.isHls) ep.label += ep.label.empty() ? "hls" : "-hls";
        options.network.fallbackEndpoints.push_back(std::move(ep));
    }
    options.network.refreshCallback = std::move(customRefresh);
    options.iptvHlgMode = static_cast<source::IptvHlgMode>(iptvHlgMode());

    veyra::log::info("online-stream", std::format(
        "open quality={} codec={} hdr={} separateAudio={} fallbacks={} live={} page={}",
        q->id.toStdString(), q->videoCodec.toStdString(), q->hdr ? 1 : 0,
        !q->audioUrl.isEmpty() ? 1 : 0, options.network.fallbackEndpoints.size(),
        result.isLive ? 1 : 0, media::redactUrlForLog(canonicalPage).toStdString()));

    i.engine.open(i.videoWindow, wideOf(q->videoUrl), options);
    bindOpeningSession(i.startupFullscreen.awaitingSession());
    i.onlinePlaybackSession = i.openingSessionId;
    i.playlistSession = i.openingSessionId;
    i.resumeSession = 0;
    i.resumeAt = 0.0;
    if (!result.isLive && startPositionSec >= 0.5 && i.openingSessionId) {
        i.resumeSession = i.openingSessionId;
        i.resumeAt = startPositionSec;
    }

    // Clear prior subtitles FIRST, then queue any pre-resolved local external subtitle files
    // so they are loaded AFTER refreshSubtitles() and never wiped!
    refreshSubtitles({}, {});
    QStringList readySubs;
    for (const auto& sub : result.subtitles) {
        if (!sub.localPath.isEmpty() && QFileInfo::exists(sub.localPath)) {
            readySubs << sub.localPath;
        }
    }
    if (!readySubs.isEmpty()) {
        queueResolvedSubtitles(readySubs);
    }

    if (!result.notice.isEmpty()) {
        emit notice(result.notice, false);
    }
    emit mediaStateChanged();
    emit onlineStreamChanged();
    return true;
}

bool QmlPlayerBridge::selectOnlineQuality(int index) {
    auto& i = *impl_;
    if (!i.onlineActiveStream.ok || index < 0 || index >= i.onlineActiveStream.qualities.size())
        return false;
    if (index == i.onlineActiveStream.selectedQualityIndex) return true;

    const double resumeSec = i.onlineActiveStream.isLive ? -1.0 : std::max(0.0, position());
    i.onlineActiveStream.selectedQualityIndex = index;
    const auto& q = i.onlineActiveStream.qualities[index];

    // Twitch Live: restart Streamlink local relay on a fresh ephemeral port for the chosen quality.
    if (i.onlineActiveStream.usesStreamlinkRelay) {
        refreshOnlineResolverTools();
        const QString streamlinkPath = i.onlineToolsCache.value(QStringLiteral("streamlinkPath")).toString();
        if (streamlinkPath.isEmpty()) return false;
        terminateChildProcess(i.streamlinkRelayProcess, i.streamlinkRelayJob, false);
        if (i.streamlinkReadyTimer) i.streamlinkReadyTimer->stop();

        const quint16 port = allocateEphemeralLoopbackPort();
        if (port == 0) return false;
        i.streamlinkRelayPort = port;
        i.onlineActiveStream.qualities[index].videoUrl = QStringLiteral("http://127.0.0.1:%1/").arg(port);
        i.onlineResolving = true;
        i.onlineResolveStatus = tr("正在切换至 %1…").arg(q.label);
        emit onlineStreamChanged();

        const uint64_t gen = ++i.onlineResolveGen;
        QStringList relayArgs;
        relayArgs << QStringLiteral("--player-external-http")
                  << QStringLiteral("--player-external-http-continuous=true")
                  << QStringLiteral("--player-external-http-interface") << QStringLiteral("127.0.0.1")
                  << QStringLiteral("--player-external-http-port") << QString::number(port)
                  << QStringLiteral("--twitch-low-latency")
                  << QStringLiteral("--twitch-supported-codecs=h264,h265,av1")
                  << QStringLiteral("--") << i.onlineActiveStream.sourcePageUrl << q.formatId;

        i.streamlinkRelayProcess = new QProcess(this);
        auto relayOpened = std::make_shared<bool>(false);
        auto relayLogTail = std::make_shared<QByteArray>();
        auto asyncProbeActive = std::make_shared<bool>(false);
        const QString expectedBind = QStringLiteral("127.0.0.1:%1").arg(port);
        auto markRelayReady = [this, gen, relayOpened] {
            if (*relayOpened || gen != impl_->onlineResolveGen) return;
            *relayOpened = true;
            if (impl_->streamlinkReadyTimer) impl_->streamlinkReadyTimer->stop();
            impl_->onlineResolving = false;
            impl_->onlineResolveStatus.clear();
            openResolvedOnlineStream(impl_->onlineActiveStream, -1.0, {});
        };
        auto drainRelayPipe = [this, gen, relayOpened, relayLogTail, expectedBind, markRelayReady](const QByteArray& chunk) {
            if (chunk.isEmpty() || gen != impl_->onlineResolveGen) return;
            if (!*relayOpened) {
                relayLogTail->append(chunk);
                if (relayLogTail->size() > 4096) *relayLogTail = relayLogTail->right(2048);
                const QString text = QString::fromUtf8(*relayLogTail);
                if (text.contains(QLatin1String("Starting server"), Qt::CaseInsensitive) ||
                    text.contains(expectedBind, Qt::CaseInsensitive)) {
                    markRelayReady();
                }
            }
        };
        connect(i.streamlinkRelayProcess, &QProcess::readyReadStandardOutput, this, [this, drainRelayPipe] {
            if (impl_->streamlinkRelayProcess) drainRelayPipe(impl_->streamlinkRelayProcess->readAllStandardOutput());
        });
        connect(i.streamlinkRelayProcess, &QProcess::readyReadStandardError, this, [this, drainRelayPipe] {
            if (impl_->streamlinkRelayProcess) drainRelayPipe(impl_->streamlinkRelayProcess->readAllStandardError());
        });
        if (!startWindowlessProcess(i.streamlinkRelayProcess, i.streamlinkRelayJob, streamlinkPath, relayArgs)) {
            terminateChildProcess(i.streamlinkRelayProcess, i.streamlinkRelayJob, false);
            i.onlineResolving = false;
            i.onlineResolveStatus.clear();
            emit onlineStreamChanged();
            return false;
        }
        if (!i.streamlinkReadyTimer) {
            i.streamlinkReadyTimer = new QTimer(this);
            i.streamlinkReadyTimer->setInterval(250);
        }
        i.streamlinkReadyTimer->disconnect();
        auto startedAt = std::make_shared<QElapsedTimer>();
        startedAt->start();
        connect(i.streamlinkReadyTimer, &QTimer::timeout, this,
                [this, gen, port, startedAt, relayOpened, asyncProbeActive, markRelayReady] {
                    if (*relayOpened || gen != impl_->onlineResolveGen) {
                        impl_->streamlinkReadyTimer->stop();
                        return;
                    }
                    if (startedAt->elapsed() > kStreamlinkReadyTimeoutMs || !impl_->streamlinkRelayProcess ||
                        impl_->streamlinkRelayProcess->state() == QProcess::NotRunning) {
                        impl_->streamlinkReadyTimer->stop();
                        terminateChildProcess(impl_->streamlinkRelayProcess, impl_->streamlinkRelayJob, false);
                        impl_->onlineResolving = false;
                        impl_->onlineResolveStatus.clear();
                        emit onlineStreamChanged();
                        emit notice(tr("切换 Twitch 直播画质超时或中继退出"), true);
                        return;
                    }
                    if (startedAt->elapsed() >= 2000 && !*asyncProbeActive) {
                        *asyncProbeActive = true;
                        auto* probe = new QTcpSocket(this);
                        connect(probe, &QTcpSocket::connected, this,
                                [probe, asyncProbeActive, markRelayReady] {
                                    *asyncProbeActive = false;
                                    probe->abort();
                                    probe->deleteLater();
                                    markRelayReady();
                                });
                        connect(probe, &QTcpSocket::errorOccurred, this,
                                [probe, asyncProbeActive](QAbstractSocket::SocketError) {
                                    *asyncProbeActive = false;
                                    probe->deleteLater();
                                });
                        probe->connectToHost(QHostAddress::LocalHost, port);
                    }
                });
        i.streamlinkReadyTimer->start();
        return true;
    }

    std::shared_ptr<media::StreamRefreshCallback> refreshCb;
    if (i.onlineActiveStream.platform == media::OnlineStreamPlatform::BilibiliVideo ||
        i.onlineActiveStream.platform == media::OnlineStreamPlatform::BilibiliBangumi ||
        i.onlineActiveStream.platform == media::OnlineStreamPlatform::BilibiliLive) {
        refreshCb = makeBilibiliRefreshCallback(i.onlineActiveStream, i.onlineAuth, q.qn, q.videoCodec);
    } else if (i.onlineActiveStream.platform == media::OnlineStreamPlatform::YouTube ||
               i.onlineActiveStream.platform == media::OnlineStreamPlatform::TwitchVod) {
        const QString ytDlpPath = i.onlineToolsCache.value(QStringLiteral("ytdlpPath")).toString();
        const QString denoPath = i.onlineToolsCache.value(QStringLiteral("denoPath")).toString();
        refreshCb = makeYtDlpRefreshCallback(
            i.onlineActiveStream.sourcePageUrl, i.onlineActiveStream.platform,
            ytDlpPath, denoPath, i.prefString("onlineYtAuthMode"),
            i.prefString("onlineYtCookiesPath"), i.prefString("onlineYtExtractorArgs"),
            q.id, q.formatId, q.height);
    }

    auto updated = i.onlineActiveStream;
    openResolvedOnlineStream(updated, resumeSec, std::move(refreshCb));
    emit notice(tr("已切换画质：%1").arg(q.label), false);
    return true;
}

// --- Bilibili QR-code login -------------------------------------------------
void QmlPlayerBridge::startBilibiliQrLogin() {
    if (!impl_->biliClient) setupOnlineStream();
    impl_->biliClient->startQrLogin();
}

void QmlPlayerBridge::cancelBilibiliQrLogin() {
    if (impl_->biliClient) impl_->biliClient->cancelQrLogin();
}

void QmlPlayerBridge::logoutBilibili() {
    auto& i = *impl_;
    if (i.biliClient) i.biliClient->cancelQrLogin();
    i.onlineAuth = {};
    i.biliQrState.clear();
    i.biliQrImage.clear();
    i.biliQrMessage.clear();
    media::clearOnlineAuth(onlineAuthFilePath(i.dataDir));
    emit onlineAuthChanged();
    emit notice(tr("已退出 B站账号登录"), false);
}

// --- Managed resolver component manager (yt-dlp --onedir + Deno + Streamlink) ---
void QmlPlayerBridge::refreshOnlineResolverTools() {
    auto& i = *impl_;
    const QString root = resolverRootPath(i.dataDir);
    bool ytdlpManaged = false, denoManaged = false, streamlinkManaged = false;
    const QString ytdlp = locateResolverExecutable(
        i.prefString("onlineYtDlpPath"), QDir(root).filePath(QStringLiteral("yt-dlp")),
        QStringLiteral("yt-dlp.exe"), &ytdlpManaged);
    const QString deno = locateResolverExecutable(
        i.prefString("onlineDenoPath"), QDir(root).filePath(QStringLiteral("deno")),
        QStringLiteral("deno.exe"), &denoManaged);
    const QString streamlink = locateResolverExecutable(
        i.prefString("onlineStreamlinkPath"), QDir(root).filePath(QStringLiteral("streamlink")),
        QStringLiteral("streamlink.exe"), &streamlinkManaged);

    i.onlineToolsCache = QVariantMap{
        {QStringLiteral("rootDir"), QDir::toNativeSeparators(root)},
        {QStringLiteral("ytdlpInstalled"), !ytdlp.isEmpty()},
        {QStringLiteral("ytdlpPath"), ytdlp},
        {QStringLiteral("ytdlpManaged"), ytdlpManaged},
        {QStringLiteral("ytdlpCustom"), i.prefString("onlineYtDlpPath")},
        {QStringLiteral("denoInstalled"), !deno.isEmpty()},
        {QStringLiteral("denoPath"), deno},
        {QStringLiteral("denoManaged"), denoManaged},
        {QStringLiteral("denoCustom"), i.prefString("onlineDenoPath")},
        {QStringLiteral("streamlinkInstalled"), !streamlink.isEmpty()},
        {QStringLiteral("streamlinkPath"), streamlink},
        {QStringLiteral("streamlinkManaged"), streamlinkManaged},
        {QStringLiteral("streamlinkCustom"), i.prefString("onlineStreamlinkPath")},
        {QStringLiteral("allReady"), !ytdlp.isEmpty() && !deno.isEmpty() && !streamlink.isEmpty()},
    };
    emit onlineToolsChanged();
}

void QmlPlayerBridge::chooseOnlineToolPath(const QString& toolId) {
    QString prefKey;
    QString title;
    QString filter = tr("可执行文件 (*.exe);;所有文件 (*.*)");
    if (toolId == QLatin1String("ytdlp")) {
        prefKey = QStringLiteral("onlineYtDlpPath");
        title = tr("选择 yt-dlp.exe");
    } else if (toolId == QLatin1String("deno")) {
        prefKey = QStringLiteral("onlineDenoPath");
        title = tr("选择 deno.exe");
    } else if (toolId == QLatin1String("streamlink")) {
        prefKey = QStringLiteral("onlineStreamlinkPath");
        title = tr("选择 streamlink.exe");
    } else if (toolId == QLatin1String("cookies")) {
        prefKey = QStringLiteral("onlineYtCookiesPath");
        title = tr("选择 Netscape cookies.txt");
        filter = tr("Cookies 文件 (*.txt);;所有文件 (*.*)");
    } else {
        return;
    }
    const QString picked = QFileDialog::getOpenFileName(nullptr, title, QString(), filter);
    if (!picked.isEmpty()) {
        setPreference(prefKey, QDir::toNativeSeparators(picked));
    }
}

void QmlPlayerBridge::clearOnlineToolPath(const QString& toolId) {
    if (toolId == QLatin1String("ytdlp")) setPreference(QStringLiteral("onlineYtDlpPath"), QString());
    else if (toolId == QLatin1String("deno")) setPreference(QStringLiteral("onlineDenoPath"), QString());
    else if (toolId == QLatin1String("streamlink")) setPreference(QStringLiteral("onlineStreamlinkPath"), QString());
    else if (toolId == QLatin1String("cookies")) setPreference(QStringLiteral("onlineYtCookiesPath"), QString());
}

void QmlPlayerBridge::cancelOnlineResolverInstall() {
    auto& i = *impl_;
    if (!i.onlineToolsBusy) return;
    i.onlineToolsCancel = true;
    ++i.onlineToolsGen;
    if (i.onlineToolReply) {
        i.onlineToolReply->abort();
        i.onlineToolReply = nullptr;
    }
    terminateChildProcess(i.onlineToolExtract, i.onlineToolExtractJob, false);
    i.onlineToolsBusy = false;
    i.onlineToolsPercent = 0;
    i.onlineToolsStatus = tr("已取消安装");
    emit onlineToolsChanged();
}

void QmlPlayerBridge::installOnlineResolverTools() {
    auto& i = *impl_;
    if (i.onlineToolsBusy) return;
    if (!i.onlineToolNam) i.onlineToolNam = new QNetworkAccessManager(this);

    const uint64_t gen = ++i.onlineToolsGen;
    i.onlineToolsBusy = true;
    i.onlineToolsCancel = false;
    i.onlineToolsPercent = 0;
    i.onlineToolsStatus = tr("正在查询最新组件版本…");
    emit onlineToolsChanged();

    const QString rootDir = resolverRootPath(i.dataDir);
    QDir().mkpath(rootDir);
    const QString stagingDir = QDir(rootDir).filePath(QStringLiteral(".staging"));
    QDir().mkpath(stagingDir);

    struct InstallState {
        QList<ManagedToolDownloadSpec> specs;
        int index = 0;
        QString routePref;
        QString rootDir;
        QString stagingDir;
        int succeeded = 0;
        QStringList failedNames;
    };
    auto st = std::make_shared<InstallState>();
    st->specs = managedToolSpecs();
    st->routePref = i.prefString("updateDownloadRoute");
    st->rootDir = rootDir;
    st->stagingDir = stagingDir;

    auto processNext = std::make_shared<std::function<void()>>();
    auto downloadFile = std::make_shared<std::function<void(
        const QStringList&, int, const QString&, const QString&,
        std::function<void(bool, const QString&)>)>>();
    auto breakCycles = [processNext, downloadFile]() {
        *processNext = {};
        *downloadFile = {};
    };

    *downloadFile = [this, gen, downloadFile, breakCycles](
        const QStringList& urls, int urlIdx, const QString& destPath, const QString& label,
        std::function<void(bool, const QString&)> done) {
        if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) {
            breakCycles();
            return;
        }
        if (urlIdx >= urls.size()) {
            done(false, tr("%1 下载失败").arg(label));
            return;
        }
        QNetworkRequest req{QUrl(urls[urlIdx])};
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setRawHeader("User-Agent", "Veyra-ResolverInstaller/1.0");
        QNetworkReply* reply = impl_->onlineToolNam->get(req);
        impl_->onlineToolReply = reply;

        auto file = std::make_shared<QSaveFile>(destPath);
        if (!file->open(QIODevice::WriteOnly)) {
            reply->abort();
            reply->deleteLater();
            done(false, tr("无法写入临时文件：%1").arg(QFileInfo(destPath).fileName()));
            return;
        }
        auto totalWritten = std::make_shared<qint64>(0);
        connect(reply, &QNetworkReply::readyRead, this, [this, gen, reply, file, totalWritten] {
            if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) return;
            const QByteArray chunk = reply->readAll();
            *totalWritten += chunk.size();
            if (*totalWritten > kMaxToolArchiveBytes) {
                reply->abort();
                return;
            }
            file->write(chunk);
        });
        connect(reply, &QNetworkReply::downloadProgress, this, [this, gen, label](qint64 rec, qint64 tot) {
            if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) return;
            if (tot > 0) {
                impl_->onlineToolsStatus = tr("正在下载 %1（%2%）").arg(label).arg(int((rec * 100) / tot));
                emit onlineToolsChanged();
            }
        });
        connect(reply, &QNetworkReply::finished, this,
                [this, gen, reply, file, urls, urlIdx, destPath, label, done, downloadFile, breakCycles] {
                    if (impl_->onlineToolReply == reply) impl_->onlineToolReply = nullptr;
                    const auto err = reply->error();
                    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    reply->deleteLater();
                    if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) {
                        file->cancelWriting();
                        breakCycles();
                        return;
                    }
                    if (err != QNetworkReply::NoError || (status >= 400 && status != 0)) {
                        file->cancelWriting();
                        (*downloadFile)(urls, urlIdx + 1, destPath, label, done);
                        return;
                    }
                    if (!file->commit()) {
                        done(false, tr("保存 %1 失败").arg(label));
                        return;
                    }
                    done(true, QString());
                });
    };

    *processNext = [this, gen, st, processNext, downloadFile, breakCycles] {
        if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) {
            breakCycles();
            return;
        }
        if (st->index >= st->specs.size()) {
            impl_->onlineToolsBusy = false;
            impl_->onlineToolsPercent = 100;
            QDir(st->stagingDir).removeRecursively();
            refreshOnlineResolverTools();
            if (st->failedNames.isEmpty()) {
                impl_->onlineToolsStatus = tr("全部在线解析组件安装完成");
                emit notice(tr("在线解析组件（yt-dlp + Deno + Streamlink）已安装就绪"), false);
            } else {
                impl_->onlineToolsStatus = tr("部分组件安装失败：%1").arg(st->failedNames.join(QStringLiteral("、")));
                emit notice(impl_->onlineToolsStatus, true);
            }
            emit onlineToolsChanged();
            breakCycles();
            return;
        }

        const auto spec = st->specs[st->index];
        impl_->onlineToolsPercent = int((st->index * 100) / st->specs.size());
        impl_->onlineToolsStatus = tr("正在获取 %1 发布信息…").arg(spec.displayName);
        emit onlineToolsChanged();

        QNetworkRequest apiReq{QUrl(spec.apiUrl)};
        apiReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        apiReq.setRawHeader("User-Agent", "Veyra-ResolverInstaller/1.0");
        apiReq.setRawHeader("Accept", "application/vnd.github+json");
        QNetworkReply* apiReply = impl_->onlineToolNam->get(apiReq);
        impl_->onlineToolReply = apiReply;

        connect(apiReply, &QNetworkReply::finished, this,
                [this, gen, st, spec, apiReply, processNext, downloadFile, breakCycles] {
                    if (impl_->onlineToolReply == apiReply) impl_->onlineToolReply = nullptr;
                    const auto err = apiReply->error();
                    const QByteArray payload = apiReply->readAll();
                    apiReply->deleteLater();
                    if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) {
                        breakCycles();
                        return;
                    }

                    if (err != QNetworkReply::NoError) {
                        st->failedNames << spec.displayName;
                        ++st->index;
                        (*processNext)();
                        return;
                    }

                    const QJsonObject releaseObj = QJsonDocument::fromJson(payload).object();
                    const QString releaseBody = releaseObj.value(QStringLiteral("body")).toString();
                    const QJsonArray assets = releaseObj.value(QStringLiteral("assets")).toArray();
                    QString assetUrl;
                    QString assetName;
                    QString expectedSha256;
                    QString checksumUrl;
                    for (const QJsonValue& v : assets) {
                        const QJsonObject a = v.toObject();
                        const QString name = a.value(QStringLiteral("name")).toString();
                        const QString dl = a.value(QStringLiteral("browser_download_url")).toString();
                        if (name.compare(spec.assetPattern, Qt::CaseInsensitive) == 0 ||
                            (assetUrl.isEmpty() && name.endsWith(spec.assetPattern, Qt::CaseInsensitive) &&
                             !name.contains(QLatin1String("arm64"), Qt::CaseInsensitive))) {
                            assetName = name;
                            assetUrl = dl;
                            const QString digest = a.value(QStringLiteral("digest")).toString();
                            if (digest.startsWith(QLatin1String("sha256:"), Qt::CaseInsensitive)) {
                                expectedSha256 = digest.mid(7).trimmed().toLower();
                            }
                        }
                        if (!spec.checksumAssetName.isEmpty() &&
                            name.compare(spec.checksumAssetName, Qt::CaseInsensitive) == 0) {
                            checksumUrl = dl;
                        }
                    }
                    if (expectedSha256.isEmpty() && !assetName.isEmpty()) {
                        expectedSha256 = media::extractSha256FromReleaseBody(releaseBody, assetName);
                    }

                    if (assetUrl.isEmpty()) {
                        st->failedNames << spec.displayName;
                        ++st->index;
                        (*processNext)();
                        return;
                    }

                    const QString zipDest = QDir(st->stagingDir).filePath(assetName);
                    auto downloadAndInstallWithSha = [this, gen, st, spec, assetUrl, zipDest,
                                                      downloadFile, processNext, breakCycles](
                                                         const QString& verifiedExpectedSha) {
                        if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) {
                            breakCycles();
                            return;
                        }
                        // Security: NEVER download from third-party mirrors without a verified SHA-256 checksum!
                        const QStringList dlUrls = !verifiedExpectedSha.isEmpty()
                            ? candidateDownloadUrls(assetUrl, st->routePref)
                            : QStringList{assetUrl};

                        (*downloadFile)(dlUrls, 0, zipDest, spec.displayName,
                            [this, gen, st, spec, zipDest, verifiedExpectedSha, processNext, breakCycles](
                                bool ok, const QString&) {
                                if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) {
                                    breakCycles();
                                    return;
                                }
                                if (!ok) {
                                    st->failedNames << spec.displayName;
                                    ++st->index;
                                    (*processNext)();
                                    return;
                                }
                                if (!verifiedExpectedSha.isEmpty()) {
                                    const QString actual = computeFileSha256Hex(zipDest);
                                    if (actual != verifiedExpectedSha) {
                                        veyra::log::warn("online-tools", std::format(
                                            "sha256 mismatch tool={} expected={} actual={}",
                                            spec.id.toStdString(), verifiedExpectedSha.toStdString(), actual.toStdString()));
                                        QFile::remove(zipDest);
                                        st->failedNames << tr("%1（校验失败）").arg(spec.displayName);
                                        ++st->index;
                                        (*processNext)();
                                        return;
                                    }
                                }

                                // Atomic extraction into `<targetDir>.new`, verified before swapping over `<targetDir>`.
                                const QString targetDir = QDir(st->rootDir).filePath(spec.targetSubDir);
                                const QString newDir = targetDir + QStringLiteral(".new");
                                const QString oldDir = targetDir + QStringLiteral(".old");
                                QDir(newDir).removeRecursively();
                                QDir().mkpath(newDir);

                                impl_->onlineToolsStatus = tr("正在解压 %1…").arg(spec.displayName);
                                emit onlineToolsChanged();

                                impl_->onlineToolExtract = new QProcess(this);
                                connect(impl_->onlineToolExtract, &QProcess::readyReadStandardOutput, this, [this] {
                                    if (impl_->onlineToolExtract) (void)impl_->onlineToolExtract->readAllStandardOutput();
                                });
                                connect(impl_->onlineToolExtract, &QProcess::readyReadStandardError, this, [this] {
                                    if (impl_->onlineToolExtract) (void)impl_->onlineToolExtract->readAllStandardError();
                                });
                                connect(impl_->onlineToolExtract, &QProcess::finished, this,
                                        [this, gen, st, spec, zipDest, targetDir, newDir, oldDir, processNext, breakCycles](
                                            int code, QProcess::ExitStatus status) {
                                            terminateChildProcess(impl_->onlineToolExtract, impl_->onlineToolExtractJob, false);
                                            QFile::remove(zipDest);
                                            if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) {
                                                QDir(newDir).removeRecursively();
                                                breakCycles();
                                                return;
                                            }
                                            bool installedOk = false;
                                            if (status == QProcess::NormalExit && code == 0 &&
                                                !findFileRecursive(newDir, spec.expectedExe, 3).isEmpty()) {
                                                QDir(oldDir).removeRecursively();
                                                QDir parentDir(st->rootDir);
                                                const bool hadExisting = QFileInfo::exists(targetDir);
                                                bool movedOld = !hadExisting || parentDir.rename(targetDir, oldDir);
                                                if (movedOld && parentDir.rename(newDir, targetDir)) {
                                                    if (hadExisting) QDir(oldDir).removeRecursively();
                                                    installedOk = true;
                                                } else {
                                                    // Restore previous working install if swap failed (e.g. locked exe).
                                                    if (hadExisting && movedOld && QFileInfo::exists(oldDir) && !QFileInfo::exists(targetDir)) {
                                                        parentDir.rename(oldDir, targetDir);
                                                    }
                                                    QDir(newDir).removeRecursively();
                                                }
                                            } else {
                                                QDir(newDir).removeRecursively();
                                            }
                                            if (installedOk) ++st->succeeded;
                                            else st->failedNames << spec.displayName;
                                            ++st->index;
                                            (*processNext)();
                                        });
                                // Windows 10/11 ships bsdtar (`tar.exe`) which extracts .zip cleanly with zero PowerShell console.
                                const QString tarExe = QStandardPaths::findExecutable(QStringLiteral("tar.exe"));
                                const QString prog = tarExe.isEmpty() ? QStringLiteral("tar.exe") : tarExe;
                                const QStringList tarArgs = {QStringLiteral("-xf"), zipDest, QStringLiteral("-C"), newDir};
                                if (!startWindowlessProcess(impl_->onlineToolExtract, impl_->onlineToolExtractJob, prog, tarArgs)) {
                                    terminateChildProcess(impl_->onlineToolExtract, impl_->onlineToolExtractJob, false);
                                    QFile::remove(zipDest);
                                    QDir(newDir).removeRecursively();
                                    st->failedNames << spec.displayName;
                                    ++st->index;
                                    (*processNext)();
                                }
                            });
                    };

                    if (!expectedSha256.isEmpty() || checksumUrl.isEmpty()) {
                        downloadAndInstallWithSha(expectedSha256);
                        return;
                    }
                    // Fetch checksum manifest ONLY from official GitHub (never unverified mirror).
                    const QString sumDest = QDir(st->stagingDir).filePath(spec.id + QStringLiteral(".sha256"));
                    (*downloadFile)(QStringList{checksumUrl}, 0, sumDest, spec.displayName + QStringLiteral(" SHA-256"),
                        [this, gen, sumDest, assetName, downloadAndInstallWithSha, breakCycles](bool sumOk, const QString&) {
                            if (gen != impl_->onlineToolsGen || impl_->onlineToolsCancel) {
                                breakCycles();
                                return;
                            }
                            QString sha;
                            if (sumOk) {
                                QFile f(sumDest);
                                if (f.open(QIODevice::ReadOnly)) {
                                    sha = media::parseSha256ForAsset(f.read(262144), assetName);
                                }
                                QFile::remove(sumDest);
                            }
                            downloadAndInstallWithSha(sha);
                        });
                });
    };

    (*processNext)();
}

// --- Post-refresh external subtitles & Layer 2 danmaku publishing -----------
void QmlPlayerBridge::queueResolvedSubtitles(const QStringList& localPaths) {
    auto& i = *impl_;
    for (const QString& p : localPaths) {
        if (!p.isEmpty() && QFileInfo::exists(p) && !i.onlinePendingSubFiles.contains(p)) {
            i.onlinePendingSubFiles.append(p);
        }
    }
    if (i.subFilePath.empty() && !i.onlinePendingSubFiles.isEmpty()) {
        const QString first = i.onlinePendingSubFiles.takeFirst();
        loadSubtitleFile(first);
    }
}

void QmlPlayerBridge::pushDanmakuItem(const media::DanmakuItem& item) {
    auto& i = *impl_;
    if (!i.danmakuClock.isValid()) i.danmakuClock.start();
    const int64_t nowMs = i.onlineActiveStream.isLive || i.snapshot.network.live
        ? i.danmakuClock.elapsed()
        : int64_t(std::llround(std::max(0.0, i.snapshot.position) * 1000.0));
    i.danmakuScheduler.pushLiveItem(item, nowMs);
}

void QmlPlayerBridge::tickOnlineStream() {
    auto& i = *impl_;
    const auto& s = i.snapshot;
    const bool activePlayback = s.running && !s.image && !s.failed;
    if (!danmakuEnabled() || !activePlayback || !i.danmakuScheduler.hasContent()) {
        if (i.danmakuPublished) {
            i.engine.displayOverlays().danmakuChat.publish({});
            i.danmakuPublished = false;
        }
        return;
    }
    if (s.transport == engine::TransportState::Paused) {
        return;
    }

    const int64_t tickNowMs = i.danmakuClock.isValid() ? i.danmakuClock.elapsed() : 0;
    if (i.danmakuLastPublishMs >= 0 && (tickNowMs - i.danmakuLastPublishMs) < 33) {
        return;
    }
    i.danmakuLastPublishMs = tickNowMs;

    uint64_t extent = i.engine.displayOverlays().danmakuChat.extent.load(std::memory_order_relaxed);
    if (extent == 0) extent = i.engine.displayOverlays().subtitles.extent.load(std::memory_order_relaxed);
    int dispW = int(extent >> 32);
    int dispH = int(uint32_t(extent));
    if (dispW <= 0 || dispH <= 0) {
        dispW = int(s.metrics.resolution.output.width);
        dispH = int(s.metrics.resolution.output.height);
    }
    if (dispW <= 0 || dispH <= 0) {
        dispW = 1280;
        dispH = 720;
    }

    int canvasW = dispW;
    int canvasH = dispH;
    if (canvasW > 1280 || canvasH > 720) {
        const double scale = std::min(1280.0 / double(canvasW), 720.0 / double(canvasH));
        canvasW = std::max(320, int(std::lround(canvasW * scale)));
        canvasH = std::max(180, int(std::lround(canvasH * scale)));
    }

    const int64_t mediaMs = (i.onlineActiveStream.isLive || s.network.live)
        ? tickNowMs
        : int64_t(std::llround(std::max(0.0, s.position) * 1000.0));

    DanmakuScheduler::MeasureFn measure;
    measure.ctx = &i.danmakuRenderer;
    measure.fn = [](const media::DanmakuItem& item, void* ctx) -> int {
        return static_cast<DanmakuOverlayRenderer*>(ctx)->measureSpriteWidth(item);
    };
    i.danmakuScheduler.step(mediaMs, canvasW, canvasH, measure);

    const double opacity = std::clamp(i.prefInt("danmakuOpacity", 85), 20, 100) / 100.0;
    auto img = i.danmakuRenderer.render(dispW, dispH, i.danmakuScheduler, opacity);
    if (img) {
        i.engine.displayOverlays().danmakuChat.publish(std::move(img));
        i.danmakuPublished = true;
    } else if (i.danmakuPublished) {
        i.engine.displayOverlays().danmakuChat.publish({});
        i.danmakuPublished = false;
    }
}

} // namespace veyra::ui
