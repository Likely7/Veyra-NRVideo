#include "veyra/ui/PlaylistModel.h"
#include "veyra/ui/NetworkHistory.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPersistentModelIndex>
#include <QThread>
#include <QUrl>
#include <cstdio>
#include <functional>

using veyra::ui::PlaylistModel;
namespace {
int assertions = 0, failures = 0;
void check(bool condition, const char* message) {
    ++assertions;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL %s\n", message); }
}
bool wait(const std::function<bool()>& ready) {
    QElapsedTimer timer; timer.start();
    do { QCoreApplication::processEvents(); if (ready()) return true; QThread::msleep(1); } while (timer.elapsed() < 15000);
    return false;
}
void make(const QString& path, int size, qint64 modified) {
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path); check(file.open(QIODevice::WriteOnly), "fixture create");
    check(file.write(QByteArray(size, 'x')) == size, "fixture bytes");
    check(file.setFileTime(QDateTime::fromMSecsSinceEpoch(modified), QFileDevice::FileModificationTime), "fixture date");
}
QString name(PlaylistModel& model, int row) { return model.data(model.index(row), PlaylistModel::NameRole).toString(); }
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc != 2) return 2;
    const QString root = QString::fromLocal8Bit(argv[1]);
    if (!QDir::isAbsolutePath(root) || QFileInfo(root).exists()) { std::fprintf(stderr, "Use a fresh absolute fixture directory\n"); return 2; }
    QDir().mkpath(root);
    const auto folder = root + "/影片 α";
    const qint64 time = 1700000000000LL;
    for (int i = 320; i >= 1; --i) make(folder + QString("/movie%1.MKV").arg(i), i, time + i * 2000);
    make(folder + "/子文件夹/中文片名.mp4", 900, time + 900000);
    make(folder + "/notes.txt", 12, time);
    const QString storage = root + "/playlist.json";
    QString playing, error;
    PlaylistModel model(storage);
    QObject::connect(&model, &PlaylistModel::playRequested, &app, [&](const auto& path) { playing = path; });
    QObject::connect(&model, &PlaylistModel::error, &app, [&](const auto& text) { error = text; });
    QElapsedTimer elapsed; elapsed.start(); model.addPaths({folder});
    const auto submitted = elapsed.elapsed();
    check(submitted < 50, "folder import returns to GUI within 50ms");
    check(model.busy() && model.count() == 0, "enumeration is queued off GUI thread");
    int heartbeats = 0; QTimer pulse; pulse.setInterval(1); QObject::connect(&pulse, &QTimer::timeout, [&] { ++heartbeats; }); pulse.start();
    check(wait([&] { return !model.busy(); }), "321 entries imported");
    const auto scanned = elapsed.elapsed();
    check(model.count() == 321 && heartbeats > 0, "200+ import includes nested media while UI timer runs");
    check(name(model, 0) == "movie1.MKV" && name(model, 1) == "movie2.MKV", "natural names keep 2 before 10");
    check(playing.isEmpty(), "import never starts playback");
    for (int i = 0; i < 320; ++i) check(name(model, i) == QString("movie%1.MKV").arg(i + 1), "all naturally ordered files present once");
    model.addPaths({folder, folder + "/movie2.MKV"});
    check(wait([&] { return !model.busy(); }) && model.count() == 321, "overlapping folder/file drops deduplicate");
    const QString chosen = model.pathAt(9);
    model.setPlayback(chosen, "playing");
    check(model.currentIndex() == 9 && model.data(model.index(9), PlaylistModel::StateRole) == "playing", "actual playback marker");
    QPersistentModelIndex persistent(model.index(9));
    check(model.move(9, 0) && model.currentIndex() == 0 && persistent.row() == 0, "drag reorder preserves current and persistent index");
    model.sortBy(PlaylistModel::LargestFirst);
    check(name(model, 0) == QString::fromUtf8("中文片名.mp4") && model.pathAt(persistent.row()) == chosen, "size sort preserves file identity");
    model.sortBy(PlaylistModel::SmallestFirst); check(name(model, 0) == "movie1.MKV", "smallest first");
    model.sortBy(PlaylistModel::NewestFirst); check(name(model, 0) == QString::fromUtf8("中文片名.mp4"), "newest first");
    model.sortBy(PlaylistModel::OldestFirst); check(name(model, 0) == "movie1.MKV", "oldest first");
    model.sortBy(PlaylistModel::NameDescending); check(name(model, model.count() - 1) == "movie1.MKV", "descending names");
    model.sortBy(PlaylistModel::NameAscending); check(name(model, 1) == "movie2.MKV", "ascending names");
    model.setPlayback(chosen, "paused"); check(model.data(model.index(model.currentIndex()), PlaylistModel::StateRole) == "paused", "paused is not falsely playing");
    const auto kept = model.pathAt(3);
    check(model.remove(3) && QFileInfo::exists(kept) && model.count() == 320, "remove never deletes disk file");
    check(model.pathAt(model.currentIndex()) == chosen, "removing another row preserves playing file");
    make(root + "/other/extra.mp4", 44, time);
    model.addUrls({QUrl::fromLocalFile(root + "/other"), QUrl("https://invalid.example/test.mkv")});
    check(wait([&] { return !model.busy(); }) && model.count() == 321 && playing.isEmpty(), "another folder appends without play and remote URLs ignored");
    check(model.pathAt(model.currentIndex()) == chosen, "append plus sort preserves current path");
    check(model.play(model.currentIndex()) && PlaylistModel::normalizedPath(playing) == chosen, "selection invokes shared playback command");
    playing.clear(); model.setAutoAdvance(false);
    check(!model.advanceAfterEnd() && playing.isEmpty(), "auto advance toggle off");
    model.setAutoAdvance(true); model.sortBy(PlaylistModel::NameAscending);
    model.setPlayback(model.pathAt(0), "ended");
    check(model.advanceAfterEnd() && playing.endsWith("movie1.MKV"), "next follows current list order");
    model.setPlayback(model.pathAt(model.count() - 1), "ended"); playing.clear();
    check(!model.advanceAfterEnd() && playing.isEmpty(), "last item does not wrap");
    model.setPlayback(chosen, "playing");
    const int before = model.count(); model.remove(model.currentIndex());
    check(model.currentIndex() == -1 && model.count() == before - 1 && !model.advanceAfterEnd(), "removing active item does not mislabel its successor");
    model.setAutoAdvance(false);
    check(model.save(), "atomic JSON save");
    {
        PlaylistModel restored(storage);
        check(restored.count() == model.count() && !restored.autoAdvance() && restored.currentIndex() == -1, "restore order/options without fake playing marker");
        for (int i = 0; i < model.count(); ++i) check(restored.pathAt(i) == model.pathAt(i), "persistent list order exact");
    }
    // Missing files remain visible after restart; playing one gives an error,
    // rather than silently deleting the user's list or opening a dead session.
    const QString missing = root + "/missing.json";
    QFile out(missing); out.open(QIODevice::WriteOnly);
    out.write(QJsonDocument(QJsonObject{{"version", 1}, {"entries", QJsonArray{QJsonObject{{"path", root + "/gone.mp4"}}}}}).toJson()); out.close();
    PlaylistModel absent(missing);
    QObject::connect(&absent, &PlaylistModel::error, [&](const auto& text) { error = text; });
    check(absent.count() == 1 && !absent.play(0) && !error.isEmpty(), "missing media is explicit, retained, and never played");
    const QString address = QStringLiteral("https://synthetic-user:synthetic-password@history.example:8443/"
                                           "synthetic-path/index.m3u8?token=MiXeD%2B%2F%3D&selection=2");
    auto otherAddress = address;
    otherAddress.replace("MiXeD", "mixed");
    const auto network = veyra::ui::ProtectedNetworkAddress::protect(address.toStdWString());
    const auto other = veyra::ui::ProtectedNetworkAddress::protect(otherAddress.toStdWString());
    check(network && other, "Windows protects synthetic URLs");
    if (!network || !other) return 1;
    check(!veyra::ui::ProtectedNetworkAddress::protect(L"C:\\movie.mp4") &&
          !veyra::ui::ProtectedNetworkAddress::restore("not a protected address"),
          "storage rejects local paths and invalid blobs");

    const auto sequenceStore = root + "/network.json";
    const auto first = PlaylistModel::normalizedPath(folder + "/movie1.MKV");
    const auto second = PlaylistModel::normalizedPath(folder + "/movie2.MKV");
    {
        PlaylistModel sequence(sequenceStore);
        sequence.addPaths({first});
        check(wait([&] { return !sequence.busy(); }), "first local item available");
        sequence.noteNetworkAddress(*network);
        sequence.noteNetworkAddress(*network);
        sequence.noteNetworkAddress(*other);
        sequence.addPaths({second, address});
        check(wait([&] { return !sequence.busy(); }) && sequence.count() == 4, "network dedup keeps case-sensitive query variants and directory jobs stay local");
        check(sequence.pathAt(1) == address && sequence.pathAt(2) == otherAddress,
              "network identity excludes neither credentials nor signed query");
        check(name(sequence, 1) == "https://history.example:8443" &&
              sequence.data(sequence.index(1), PlaylistModel::NetworkRole).toBool() &&
              sequence.data(sequence.index(1), PlaylistModel::SizeRole).toString().isEmpty(),
              "visible network metadata shows the endpoint only");
        check(sequence.save(), "mixed playlist saves atomically");
    }
    QJsonObject store;
    {
        QFile stored(sequenceStore);
        check(stored.open(QIODevice::ReadOnly), "read stored mixed playlist");
        const auto bytes = stored.readAll();
        check(!bytes.contains("synthetic-") && !bytes.contains("MiXeD") && !bytes.contains("history.example") &&
              bytes.contains("protectedAddress") && bytes.contains("movie1.MKV"),
              "stored playlist encrypts the network address and preserves legacy local paths");
        store = QJsonDocument::fromJson(bytes).object();
        const auto entries = store.value("entries").toArray();
        check(entries.size() == 4 && entries.at(1).toObject().value("path").isUndefined(),
              "legacy reader skips protected network entries");
    }
    {
        PlaylistModel sequence(sequenceStore);
        QString requested;
        QObject::connect(&sequence, &PlaylistModel::playRequested, [&](const auto& path) { requested = path; });
        check(sequence.count() == 4 && sequence.play(1) && requested == address, "restored network row opens the exact address");
        sequence.setPlayback(address, "ended");
        requested.clear();
        check(!sequence.advanceAfterEnd() && requested.isEmpty(), "ending a network item keeps the queue stopped");
        sequence.setPlayback(first, "ended");
        check(sequence.advanceAfterEnd() && PlaylistModel::normalizedPath(requested) == second,
              "automatic advance skips both network rows");
    }
    auto entries = store.value("entries").toArray();
    entries[1] = QJsonObject{{"protectedAddress", "AA=="}};
    store["entries"] = entries;
    QFile corruptEntry(sequenceStore);
    check(corruptEntry.open(QIODevice::WriteOnly | QIODevice::Truncate), "create unreadable network row fixture");
    corruptEntry.write(QJsonDocument(store).toJson());
    corruptEntry.close();
    {
        PlaylistModel sequence(sequenceStore);
        check(sequence.count() == 3 && sequence.pathAt(0) == first && sequence.pathAt(1) == otherAddress &&
              sequence.pathAt(2) == second, "unreadable protected address leaves the other entries intact");
        sequence.clear();
        check(sequence.save(), "mixed playlist can be cleared on disk");
    }
    check(PlaylistModel(sequenceStore).count() == 0, "cleared network and file rows stay cleared after restart");
    QFile damaged(root + "/bad.json"); damaged.open(QIODevice::WriteOnly); damaged.write("{broken"); damaged.close();
    PlaylistModel invalid(root + "/bad.json"); check(invalid.count() == 0 && !invalid.status().isEmpty(), "invalid JSON handled");
    check(!invalid.save(), "a playlist that did not load is never overwritten");
    QFile keptDamaged(root + "/bad.json");
    check(keptDamaged.open(QIODevice::ReadOnly) && keptDamaged.readAll() == "{broken",
        "the unreadable playlist file keeps its bytes");
    model.clear(); check(model.count() == 0 && !model.busy(), "clear leaves no list or scan state");
    model.addPaths({folder}); model.clear(); model.addPaths({root + "/other"});
    check(wait([&] { return !model.busy(); }) && model.count() == 1 && name(model, 0) == "extra.mp4", "clear cancels stale queued scan results");
    model.clear(); model.addPaths({folder}); model.addPaths({root + "/other"});
    check(wait([&] { return !model.busy(); }) && model.count() == 322, "queued folder jobs both append");
    { PlaylistModel closing; closing.addPaths({folder}); } // joins without use-after-free callbacks
    QCoreApplication::processEvents();
    check(!model.move(-1, 1) && !model.remove(9000) && !model.play(-1), "invalid selections safely rejected");

    // --- M3U / M3U8 IPTV playlist import, groups, DPAPI headers, zapping, refresh & removal ---
    {
        const QString m3uStore = root + "/iptv_playlist.json";
        const QString localM3uFile = root + "/china_iptv.m3u8";
        {
            QFile f(localM3uFile);
            check(f.open(QIODevice::WriteOnly), "create local m3u8 fixture");
            f.write(
                "#EXTM3U\r\n"
                "#EXTINF:-1 group-title=\"4K 超高清\",CCTV-4K\r\n"
                "#EXTVLCOPT:http-user-agent=VeyraTestUA/1.0\r\n"
                "#EXTVLCOPT:http-referrer=https://secret-ref.example/tv\r\n"
                "http://192.168.10.2:4022/rtp/239.1.1.1:5000\r\n"
                "#EXTINF:-1 group-title=\"4K 超高清\",CCTV-16 4K\r\n"
                "http://192.168.10.2:4022/rtp/239.1.1.2:5000\r\n"
                "#EXTINF:-1 group-title=\"卫视\",湖南卫视\r\n"
                "https://cdn.example/hunan.m3u8|User-Agent=Kodi%20Test&Cookie=tok%3D999\r\n");
            f.close();
        }
        PlaylistModel iptvModel(m3uStore);
        QString zapped;
        QObject::connect(&iptvModel, &PlaylistModel::playRequested, [&](const QString& p) { zapped = p; });
        iptvModel.addPaths({localM3uFile});
        check(wait([&] { return !iptvModel.busy(); }) && iptvModel.count() == 3, "local .m3u8 dropped via addPaths parses 3 IPTV channels off-thread");
        check(iptvModel.groups().size() == 2 && iptvModel.groups().at(0) == QString::fromUtf8("4K 超高清") &&
              iptvModel.groups().at(1) == QString::fromUtf8("卫视"), "M3U groups preserved in order");
        check(iptvModel.m3uSourceCount() == 1, "M3U source tracked for refresh");
        check(name(iptvModel, 0) == "CCTV-4K" && iptvModel.data(iptvModel.index(0), PlaylistModel::GroupRole).toString() == QString::fromUtf8("4K 超高清"),
              "channel title and group exposed via roles");
        const auto pinfo = iptvModel.playbackInfoFor(iptvModel.pathAt(0));
        check(pinfo.hasCustomTitle && pinfo.title == "CCTV-4K" &&
              pinfo.userAgent == "VeyraTestUA/1.0" &&
              pinfo.requestHeaders == "Referer: https://secret-ref.example/tv\r\n",
              "per-channel User-Agent and Referer recovered for playback");

        // Manual zapping respects activeGroup and allows network channels.
        iptvModel.setActiveGroup(QString::fromUtf8("4K 超高清"));
        iptvModel.setPlayback(iptvModel.pathAt(0), "playing");
        check(iptvModel.next() && zapped == iptvModel.pathAt(1), "manual next zaps to next channel in active group");
        iptvModel.setPlayback(iptvModel.pathAt(1), "playing");
        zapped.clear();
        check(!iptvModel.next() && zapped.isEmpty(), "manual next stops at end of active group");
        iptvModel.setActiveGroup({});
        check(iptvModel.next() && zapped == iptvModel.pathAt(2), "clearing group filter zaps across all channels");

        // Remote subscription M3U import encrypts source URL + channel headers on disk.
        const QString remoteUrl = QStringLiteral("https://user:pass@iptv-sub.example/list.m3u8?token=SecretSubTok");
        const auto remoteParsed = veyra::media::parseM3u(
            "#EXTM3U\n#EXTINF:-1 group-title=\"体育\",CCTV-5+\nhttps://sport.example/c5.m3u8|Referer=https://secret-sport.example/\n",
            remoteUrl.toStdWString(), true);
        const QString remoteSrcId = PlaylistModel::m3uSourceIdFor(remoteUrl, true);
        QString firstPath;
        check(iptvModel.importM3u(remoteParsed, remoteSrcId, "iptv-sub.example", remoteUrl, true, true, &firstPath) == 1 &&
              firstPath == "https://sport.example/c5.m3u8", "remote M3U import succeeds");
        check(iptvModel.count() == 4 && iptvModel.m3uSourceCount() == 2, "both local and remote M3U sources coexist");
        check(iptvModel.save(), "IPTV playlist saves cleanly");
        {
            QFile sf(m3uStore);
            check(sf.open(QIODevice::ReadOnly), "read saved IPTV playlist JSON");
            const QByteArray bytes = sf.readAll();
            check(!bytes.contains("SecretSubTok") && !bytes.contains("secret-ref.example") &&
                  !bytes.contains("secret-sport.example") && !bytes.contains("VeyraTestUA"),
                  "saved playlist encrypts remote subscription URL and per-channel HTTP headers with DPAPI");
        }
        {
            PlaylistModel reloaded(m3uStore);
            check(reloaded.count() == 4 && reloaded.m3uSourceCount() == 2 && reloaded.groups().size() == 3,
                  "reloaded IPTV playlist preserves channels, groups, and M3U sources");
            const auto restoredInfo = reloaded.playbackInfoFor("http://192.168.10.2:4022/rtp/239.1.1.1:5000");
            check(restoredInfo.userAgent == "VeyraTestUA/1.0" &&
                  restoredInfo.requestHeaders == "Referer: https://secret-ref.example/tv\r\n",
                  "reloaded channel restores DPAPI-encrypted headers");
            const auto restoredSrc = reloaded.m3uSourceById(remoteSrcId);
            check(restoredSrc.has_value() && restoredSrc->isRemote && restoredSrc->location == remoteUrl,
                  "reloaded remote M3U source restores exact subscription URL for 1-click refresh");
            // Replace/refresh remote source with updated channel list
            const auto refreshed = veyra::media::parseM3u(
                "#EXTM3U\n#EXTINF:-1 group-title=\"体育\",CCTV-5 4K\nhttps://sport.example/c5-4k.m3u8\n",
                remoteUrl.toStdWString(), true);
            check(reloaded.importM3u(refreshed, remoteSrcId, "iptv-sub.example", remoteUrl, true, true) == 1 &&
                  reloaded.count() == 4 && reloaded.indexOfPath("https://sport.example/c5.m3u8") == -1 &&
                  reloaded.indexOfPath("https://sport.example/c5-4k.m3u8") >= 0,
                  "refreshing M3U source replaces old channels in place without touching other sources");
            check(reloaded.removeM3uSource(remoteSrcId) && reloaded.count() == 3 && reloaded.m3uSourceCount() == 1,
                  "removing M3U source removes only its channels");
        }
    }
    std::printf("%s playlist assertions=%d importReturnMs=%lld scan321Ms=%lld uiHeartbeats=%d\n",
                failures ? "FAIL" : "PASS", assertions, submitted, scanned, heartbeats);
    return failures ? 1 : 0;
}
