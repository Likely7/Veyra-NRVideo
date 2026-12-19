// M3U / M3U8 IPTV playlist import (local files, remote HTTP/HTTPS URLs, and 1-click refresh).
#include "../QmlPlayerBridge_p.h"
#include "veyra/media/M3uPlaylist.h"
#include "veyra/media/NetworkScheme.h"
#include "veyra/ui/PlaylistModel.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QNetworkRequest>
#include <QUrl>
#include <filesystem>

namespace veyra::ui {
namespace {

QString remoteM3uLabel(const QUrl& url) {
    const QString path = url.path();
    const int slash = path.lastIndexOf(u'/');
    const QString base = slash >= 0 ? path.mid(slash + 1) : path;
    if (!base.isEmpty() && media::hasM3uExtension(base.toStdWString())) {
        return url.host().isEmpty() ? base : (url.host() + QStringLiteral(" / ") + base);
    }
    return PlaylistModel::networkLabel(url.toString(QUrl::FullyEncoded));
}

bool contentTypeLooksNonText(const QString& contentType) {
    const QString low = contentType.section(u';', 0, 0).trimmed().toLower();
    if (low.isEmpty()) return false;
    return low.startsWith(QLatin1String("video/")) ||
           low.startsWith(QLatin1String("audio/")) ||
           low.startsWith(QLatin1String("image/"));
}

} // namespace

bool QmlPlayerBridge::m3uBusy() const {
    return impl_->m3uBusy;
}

void QmlPlayerBridge::importM3uFileDialog() {
    const QString path = QFileDialog::getOpenFileName(
        nullptr, tr("导入 M3U / M3U8 播放列表"), QString(),
        tr("M3U 播放列表 (*.m3u *.m3u8);;所有文件 (*)"));
    if (!path.isEmpty()) importM3uFile(path, false);
}

bool QmlPlayerBridge::importM3uFile(const QString& path, bool autoPlayFirst) {
    return importM3uFileInternal(path, autoPlayFirst, false);
}

bool QmlPlayerBridge::importM3uFileInternal(const QString& path, bool autoPlayFirst, bool startupFullscreen) {
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty() || !impl_->playlist) return false;
    const QFileInfo fi(trimmed);
    if (!fi.isFile()) {
        emit notice(tr("无法读取 M3U 文件：%1").arg(fi.fileName().isEmpty() ? trimmed : fi.fileName()), true);
        return false;
    }
    const QString norm = PlaylistModel::normalizedPath(fi.absoluteFilePath());
    const auto parsed = media::parseM3uFile(std::filesystem::path(norm.toStdWString()));
    if (parsed.kind == media::M3uKind::HlsMediaStream) {
        if (!autoPlayFirst) emit notice(tr("该文件为 HLS 媒体流，已直接打开播放"), false);
        openDirectPath(norm, startupFullscreen);
        return true;
    }
    if (parsed.kind != media::M3uKind::ChannelPlaylist || parsed.entries.empty()) {
        emit notice(tr("无法解析 M3U 播放列表，或未包含有效播放地址"), true);
        return false;
    }
    const QString sourceId = PlaylistModel::m3uSourceIdFor(norm, false);
    QString firstPath;
    const int imported = impl_->playlist->importM3u(parsed, sourceId, fi.fileName(), norm,
                                                    /*isRemote=*/false, /*replaceSource=*/true, &firstPath);
    if (imported <= 0) {
        emit notice(tr("M3U 播放列表中未找到可播放的有效频道"), true);
        return false;
    }
    veyra::log::info("ui-m3u", std::format("imported local m3u file={} channels={} skipped={}",
                                           fi.fileName().toStdString(), imported, parsed.skippedEntries));
    emit playlistRequested();
    emit notice(tr("已导入 %1 个频道").arg(imported), false);
    if (autoPlayFirst && !firstPath.isEmpty()) {
        openDirectPath(firstPath, startupFullscreen);
    }
    return true;
}

bool QmlPlayerBridge::importM3uUrl(const QString& address, bool autoPlayFirst) {
    return importM3uUrlInternal(address, autoPlayFirst, /*fallbackDirectStream=*/false, /*startupFullscreen=*/false);
}

bool QmlPlayerBridge::importM3uUrlInternal(const QString& address, bool autoPlayFirst,
                                           bool fallbackDirectStream, bool startupFullscreen) {
    const QString trimmed = address.trimmed();
    const QUrl url(trimmed, QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || url.host().isEmpty() ||
        (scheme != QLatin1String("http") && scheme != QLatin1String("https"))) {
        emit notice(tr("请输入有效的 HTTP 或 HTTPS M3U / M3U8 地址"), true);
        return false;
    }
    const QString encodedUrl = url.adjusted(QUrl::RemoveFragment).toString(QUrl::FullyEncoded);
    if (!impl_->m3uNam) {
        impl_->m3uNam = new QNetworkAccessManager(this);
    }
    if (impl_->m3uReply) {
        impl_->m3uReply->disconnect(this);
        impl_->m3uReply->abort();
        impl_->m3uReply->deleteLater();
        impl_->m3uReply = nullptr;
    }
    const uint64_t gen = ++impl_->m3uFetchGen;
    if (!impl_->m3uBusy) {
        impl_->m3uBusy = true;
        emit m3uStateChanged();
    }

    QNetworkRequest req(QUrl::fromEncoded(encodedUrl.toUtf8()));
    req.setTransferTimeout(15000);
    req.setMaximumRedirectsAllowed(5);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Veyra/%1").arg(version()));

    QNetworkReply* reply = impl_->m3uNam->get(req);
    reply->setReadBufferSize(256 * 1024);
    impl_->m3uReply = reply;

    struct FetchState {
        QByteArray buffer;
        bool abortedForDirect = false;
        bool abortedForSize = false;
    };
    auto state = std::make_shared<FetchState>();

    connect(reply, &QNetworkReply::metaDataChanged, this, [this, reply, state, gen, fallbackDirectStream]() {
        if (gen != impl_->m3uFetchGen) return;
        const QString ct = reply->header(QNetworkRequest::ContentTypeHeader).toString();
        if (fallbackDirectStream && contentTypeLooksNonText(ct)) {
            state->abortedForDirect = true;
            reply->abort();
        }
    });

    connect(reply, &QNetworkReply::readyRead, this, [this, reply, state, gen, fallbackDirectStream]() {
        if (gen != impl_->m3uFetchGen) return;
        const QByteArray chunk = reply->readAll();
        if (state->buffer.size() + chunk.size() > qsizetype(media::kMaxM3uBytes)) {
            state->abortedForSize = true;
            reply->abort();
            return;
        }
        state->buffer.append(chunk);
        if (fallbackDirectStream && state->buffer.size() >= 16 && state->buffer.contains('\0')) {
            state->abortedForDirect = true;
            reply->abort();
        }
    });

    connect(reply, &QNetworkReply::finished, this,
            [this, reply, state, gen, encodedUrl, autoPlayFirst, fallbackDirectStream, startupFullscreen]() {
        reply->deleteLater();
        if (gen != impl_->m3uFetchGen) return;
        impl_->m3uReply = nullptr;
        if (impl_->m3uBusy) {
            impl_->m3uBusy = false;
            emit m3uStateChanged();
        }

        if (state->abortedForDirect) {
            openDirectPath(encodedUrl, startupFullscreen);
            return;
        }
        if (state->abortedForSize) {
            if (fallbackDirectStream) {
                openDirectPath(encodedUrl, startupFullscreen);
            } else {
                emit notice(tr("M3U 播放列表体积超过 16 MiB 上限"), true);
            }
            return;
        }
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || (httpStatus >= 400 && httpStatus < 600)) {
            if (fallbackDirectStream) {
                veyra::log::info("ui-m3u", std::format("m3u probe fallback to direct stream status={} err={}",
                                                       httpStatus, reply->errorString().toStdString()));
                openDirectPath(encodedUrl, startupFullscreen);
            } else {
                const QString detail = httpStatus >= 400
                    ? QStringLiteral("HTTP %1").arg(httpStatus)
                    : reply->errorString();
                emit notice(tr("M3U 播放列表加载失败：%1").arg(detail), true);
            }
            return;
        }

        state->buffer.append(reply->readAll());
        const QUrl finalUrl = reply->url().isValid() ? reply->url() : QUrl::fromEncoded(encodedUrl.toUtf8());
        const QString finalUrlStr = finalUrl.adjusted(QUrl::RemoveFragment).toString(QUrl::FullyEncoded);
        const std::string_view raw(state->buffer.constData(), size_t(state->buffer.size()));
        const auto parsed = media::parseM3u(raw, finalUrlStr.toStdWString(), /*baseIsRemote=*/true);

        if (parsed.kind == media::M3uKind::HlsMediaStream) {
            if (!fallbackDirectStream) {
                emit notice(tr("该地址为 HLS 直播流，已直接打开播放"), false);
            }
            openDirectPath(encodedUrl, startupFullscreen);
            return;
        }
        if (parsed.kind != media::M3uKind::ChannelPlaylist || parsed.entries.empty()) {
            if (fallbackDirectStream) {
                openDirectPath(encodedUrl, startupFullscreen);
            } else {
                emit notice(tr("无法解析 M3U 播放列表，或未包含有效频道地址"), true);
            }
            return;
        }

        const QString sourceId = PlaylistModel::m3uSourceIdFor(encodedUrl, true);
        const QString label = remoteM3uLabel(finalUrl);
        QString firstPath;
        const int imported = impl_->playlist
            ? impl_->playlist->importM3u(parsed, sourceId, label, encodedUrl,
                                         /*isRemote=*/true, /*replaceSource=*/true, &firstPath)
            : 0;
        if (imported <= 0) {
            if (fallbackDirectStream) {
                openDirectPath(encodedUrl, startupFullscreen);
            } else {
                emit notice(tr("M3U 播放列表中未找到可播放的有效频道"), true);
            }
            return;
        }
        veyra::log::info("ui-m3u", std::format("imported remote m3u host={} channels={} skipped={}",
                                               finalUrl.host().toStdString(), imported, parsed.skippedEntries));
        emit playlistRequested();
        emit notice(tr("已导入 %1 个频道").arg(imported), false);
        if (autoPlayFirst && !firstPath.isEmpty()) {
            openDirectPath(firstPath, startupFullscreen);
        }
    });
    return true;
}

bool QmlPlayerBridge::refreshM3uSource(const QString& sourceId) {
    if (!impl_->playlist || sourceId.isEmpty()) return false;
    const auto src = impl_->playlist->m3uSourceById(sourceId);
    if (!src) {
        emit notice(tr("未找到对应的 M3U 频道源"), true);
        return false;
    }
    if (src->isRemote) {
        return importM3uUrlInternal(src->location, /*autoPlayFirst=*/false,
                                    /*fallbackDirectStream=*/false, /*startupFullscreen=*/false);
    }
    return importM3uFileInternal(src->location, /*autoPlayFirst=*/false, /*startupFullscreen=*/false);
}

bool QmlPlayerBridge::removeM3uSource(const QString& sourceId) {
    if (!impl_->playlist || sourceId.isEmpty()) return false;
    const bool ok = impl_->playlist->removeM3uSource(sourceId);
    if (ok) emit notice(tr("已移除该 M3U 频道源"), false);
    return ok;
}

} // namespace veyra::ui
