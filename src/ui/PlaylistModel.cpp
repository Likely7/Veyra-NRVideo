#include "veyra/ui/PlaylistModel.h"
#include "veyra/media/NetworkScheme.h"
#include "veyra/ui/NetworkHistory.h"
#include <QCollator>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QUrl>
#include <algorithm>
#include <utility>
#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace veyra::ui {
namespace {
constexpr int maxEntries = 10000, maxJobs = 16, maxVisited = 100000;
constexpr qint64 maxStorageSize = 16 * 1024 * 1024;

bool isNetworkPath(const QString& path) {
    const auto colon = path.indexOf(u':');
    return colon >= 3 && colon <= 5 && media::networkMediaInput(path.first(colon + 1).toStdWString());
}
bool reparse(const QFileInfo& info) {
    if (info.isSymLink()) return true;
#ifdef Q_OS_WIN
    const auto attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(info.absoluteFilePath().utf16()));
    return attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    return false;
#endif
}
}

PlaylistModel::PlaylistModel(QString storage, QObject* parent)
    : QAbstractListModel(parent), storage_(std::move(storage)) {
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(350);
    connect(&saveTimer_, &QTimer::timeout, this, [this] { save(); });
    load();
    worker_ = std::jthread([this](std::stop_token stop) { workerLoop(stop); });
}
PlaylistModel::~PlaylistModel() {
    worker_.request_stop();
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
    if (saveTimer_.isActive()) save();
}
int PlaylistModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }
QString PlaylistModel::normalizedPath(const QString& path) {
    return QDir::cleanPath(QFileInfo(QDir::fromNativeSeparators(path)).absoluteFilePath());
}
QString PlaylistModel::keyOf(const QString& path) {
    if (isNetworkPath(path)) return path;
    auto value = normalizedPath(path);
#ifdef Q_OS_WIN
    value = value.toCaseFolded();
#endif
    return value;
}
QString PlaylistModel::networkLabel(const QString& address) {
    // Paths may carry credentials too. Show only the endpoint in UI and tooltips.
    return QUrl(address).toDisplayString(QUrl::RemoveUserInfo | QUrl::RemovePath |
                                         QUrl::RemoveQuery | QUrl::RemoveFragment);
}
QString PlaylistModel::m3uSourceIdFor(const QString& location, bool isRemote) {
    if (!isRemote) return QStringLiteral("file:") + keyOf(location);
    const auto digest = QCryptographicHash::hash(location.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("url:") + QString::fromLatin1(digest.left(24));
}
std::string PlaylistModel::encodeProtectedHeaders(const QString& userAgent, const QString& requestHeaders) {
    if (userAgent.isEmpty() && requestHeaders.isEmpty()) return {};
    QJsonObject obj;
    if (!userAgent.isEmpty()) obj.insert(QStringLiteral("ua"), userAgent);
    if (!requestHeaders.isEmpty()) obj.insert(QStringLiteral("h"), requestHeaders);
    const QString compact = QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    const auto protectedBlob = protectSecretText(compact.toStdWString());
    return protectedBlob.value_or(std::string{});
}
void PlaylistModel::decodeProtectedHeaders(const std::string& blob, QString& userAgent, QString& requestHeaders) {
    userAgent.clear();
    requestHeaders.clear();
    if (blob.empty()) return;
    const auto plain = restoreSecretText(blob);
    if (!plain) return;
    QJsonParseError err;
    const auto doc = QJsonDocument::fromJson(QString::fromStdWString(*plain).toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return;
    const auto obj = doc.object();
    userAgent = obj.value(QStringLiteral("ua")).toString();
    requestHeaders = obj.value(QStringLiteral("h")).toString();
}
PlaylistModel::Entry PlaylistModel::networkEntry(const ProtectedNetworkAddress& address) {
    const auto path = QString::fromStdWString(address.address());
    Entry e;
    e.path = path;
    e.name = networkLabel(path);
    e.key = path;
    e.protectedAddress = address.storage();
    return e;
}
void PlaylistModel::noteNetworkAddress(const ProtectedNetworkAddress& address) {
    auto entry = networkEntry(address);
    if (count() >= maxEntries || keys_.contains(entry.key)) return;
    beginInsertRows({}, count(), count());
    keys_.insert(entry.key);
    entries_.push_back(std::move(entry));
    endInsertRows();
    emit countChanged();
    emit currentChanged();
    if (sort_ != Manual) sortBy(sort_);
    else saveTimer_.start();
}
bool PlaylistModel::supported(const QString& path) {
    static const QSet<QString> suffixes{
        "mp4", "mkv", "mov", "avi", "webm", "ts", "m2ts", "mts", "m4v", "wmv",
        "mpg", "mpeg", "vob", "flv", "ogv", "asf", "3gp", "strm",
        "jpg", "jpeg", "png", "bmp", "webp"
    };
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}
bool PlaylistModel::isM3uFile(const QString& path) {
    return !isNetworkPath(path) && media::hasM3uExtension(path.toStdWString());
}
PlaylistModel::PlaybackInfo PlaylistModel::playbackInfoFor(const QString& path) const {
    PlaybackInfo info;
    if (path.isEmpty()) return info;
    const auto key = keyOf(path);
    for (const auto& entry : entries_) {
        if (entry.key != key) continue;
        info.title = entry.name;
        info.group = entry.group;
        info.userAgent = entry.userAgent;
        info.requestHeaders = entry.requestHeaders;
        info.hasCustomTitle = entry.customName;
        return info;
    }
    return info;
}
std::optional<PlaylistModel::M3uSourceInfo> PlaylistModel::m3uSourceById(const QString& sourceId) const {
    for (const auto& s : m3uSources_) {
        if (s.id == sourceId) return M3uSourceInfo{s.id, s.label, s.location, s.isRemote};
    }
    return std::nullopt;
}
QVariantList PlaylistModel::m3uSources() const {
    QVariantList out;
    out.reserve(int(m3uSources_.size()));
    for (const auto& s : m3uSources_) {
        int chCount = 0;
        for (const auto& e : entries_) {
            if (e.sourceId == s.id) ++chCount;
        }
        out.push_back(QVariantMap{
            {QStringLiteral("id"), s.id},
            {QStringLiteral("label"), s.label},
            {QStringLiteral("isRemote"), s.isRemote},
            {QStringLiteral("count"), chCount}
        });
    }
    return out;
}
void PlaylistModel::setActiveGroup(const QString& group) {
    const QString clean = group.trimmed();
    const QString target = (clean.isEmpty() || groups_.contains(clean)) ? clean : QString();
    if (activeGroup_ == target) return;
    activeGroup_ = target;
    emit activeGroupChanged();
}
int PlaylistModel::groupCount(const QString& group) const {
    if (group.isEmpty()) return count();
    int total = 0;
    for (const auto& e : entries_) {
        if (e.group == group) ++total;
    }
    return total;
}
void PlaylistModel::rebuildGroups() {
    QStringList next;
    QSet<QString> seen;
    for (const auto& e : entries_) {
        if (!e.group.isEmpty() && !seen.contains(e.group)) {
            seen.insert(e.group);
            next.push_back(e.group);
        }
    }
    if (next != groups_) {
        groups_ = std::move(next);
        emit groupsChanged();
    }
    if (!activeGroup_.isEmpty() && !groups_.contains(activeGroup_)) {
        activeGroup_.clear();
        emit activeGroupChanged();
    }
}
void PlaylistModel::pruneUnusedM3uSources() {
    QSet<QString> used;
    for (const auto& e : entries_) {
        if (!e.sourceId.isEmpty()) used.insert(e.sourceId);
    }
    const size_t before = m3uSources_.size();
    m3uSources_.erase(std::remove_if(m3uSources_.begin(), m3uSources_.end(),
                                     [&](const StoredM3uSource& s) { return !used.contains(s.id); }),
                      m3uSources_.end());
    if (m3uSources_.size() != before) emit m3uSourcesChanged();
}
int PlaylistModel::importM3u(const media::M3uParseResult& parsed,
                             const QString& sourceId,
                             const QString& sourceLabel,
                             const QString& rawLocation,
                             bool isRemote,
                             bool replaceSource,
                             QString* firstImportedPath) {
    if (firstImportedPath) firstImportedPath->clear();
    if (parsed.kind != media::M3uKind::ChannelPlaylist || parsed.entries.empty()) return 0;

    // Build validated Entry objects first before mutating the model.
    std::vector<Entry> built;
    built.reserve(std::min<size_t>(parsed.entries.size(), size_t(maxEntries)));
    QSet<QString> batchKeys;
    for (const auto& item : parsed.entries) {
        Entry e;
        if (item.isNetwork) {
            const auto protectedAddr = ProtectedNetworkAddress::protect(item.url);
            if (!protectedAddr) continue;
            e.path = QString::fromStdWString(protectedAddr->address());
            e.key = e.path;
            e.protectedAddress = protectedAddr->storage();
            const QString title = QString::fromStdWString(item.title).trimmed();
            e.name = title.isEmpty() ? networkLabel(e.path) : title;
            e.customName = !title.isEmpty();
            e.group = QString::fromStdWString(item.group).trimmed();
            e.userAgent = QString::fromStdWString(item.userAgent);
            e.requestHeaders = QString::fromStdWString(item.requestHeaders);
            e.protectedHeaders = encodeProtectedHeaders(e.userAgent, e.requestHeaders);
            e.sourceId = sourceId;
        } else {
            const QString localPath = QString::fromStdWString(item.url);
            if (!QDir::isAbsolutePath(localPath) || !supported(localPath)) continue;
            const QString norm = normalizedPath(localPath);
            const QFileInfo fi(norm);
            e.path = norm;
            e.key = keyOf(norm);
            const QString title = QString::fromStdWString(item.title).trimmed();
            e.name = title.isEmpty() ? fi.fileName() : title;
            e.customName = !title.isEmpty() && title != fi.fileName();
            e.size = fi.exists() ? fi.size() : 0;
            e.modified = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
            e.group = QString::fromStdWString(item.group).trimmed();
            e.sourceId = sourceId;
        }
        if (batchKeys.contains(e.key)) continue;
        batchKeys.insert(e.key);
        built.push_back(std::move(e));
        if (int(built.size()) >= maxEntries) break;
    }
    if (built.empty()) return 0;

    // Update or register source metadata so user can 1-click refresh this M3U later.
    std::string protectedSourceUrl;
    if (isRemote && !rawLocation.isEmpty()) {
        if (const auto enc = protectSecretText(rawLocation.toStdWString())) protectedSourceUrl = *enc;
    }

    beginResetModel();
    int insertPos = int(entries_.size());
    if (replaceSource && !sourceId.isEmpty()) {
        bool foundFirst = false;
        std::vector<Entry> kept;
        kept.reserve(entries_.size());
        keys_.clear();
        for (int i = 0; i < int(entries_.size()); ++i) {
            if (entries_[i].sourceId == sourceId) {
                if (!foundFirst) { insertPos = int(kept.size()); foundFirst = true; }
                continue;
            }
            keys_.insert(entries_[i].key);
            kept.push_back(std::move(entries_[i]));
        }
        entries_ = std::move(kept);
    }

    int imported = 0;
    bool hitLimit = parsed.truncated;
    std::vector<Entry> toInsert;
    toInsert.reserve(built.size());
    for (auto& e : built) {
        if (keys_.contains(e.key)) {
            // Update metadata if the existing entry was a bare auto-recorded URL without custom title.
            for (auto& existing : entries_) {
                if (existing.key == e.key) {
                    if (firstImportedPath && firstImportedPath->isEmpty()) *firstImportedPath = existing.path;
                    if (!existing.customName && e.customName) {
                        existing.name = e.name;
                        existing.customName = true;
                    }
                    if (existing.group.isEmpty() && !e.group.isEmpty()) existing.group = e.group;
                    if (existing.userAgent.isEmpty() && !e.userAgent.isEmpty()) existing.userAgent = e.userAgent;
                    if (existing.requestHeaders.isEmpty() && !e.requestHeaders.isEmpty()) existing.requestHeaders = e.requestHeaders;
                    if (existing.protectedHeaders.empty() && !e.protectedHeaders.empty()) existing.protectedHeaders = e.protectedHeaders;
                    if (existing.sourceId.isEmpty()) existing.sourceId = e.sourceId;
                    break;
                }
            }
            continue;
        }
        if (int(entries_.size() + toInsert.size()) >= maxEntries) { hitLimit = true; break; }
        if (firstImportedPath && firstImportedPath->isEmpty()) *firstImportedPath = e.path;
        keys_.insert(e.key);
        toInsert.push_back(std::move(e));
        ++imported;
    }

    if (!toInsert.empty()) {
        insertPos = std::clamp(insertPos, 0, int(entries_.size()));
        entries_.insert(entries_.begin() + insertPos,
                        std::make_move_iterator(toInsert.begin()),
                        std::make_move_iterator(toInsert.end()));
    }
    if (sort_ != Manual && entries_.size() > 1) order(entries_, sort_);

    if (!sourceId.isEmpty()) {
        auto it = std::find_if(m3uSources_.begin(), m3uSources_.end(),
                               [&](const StoredM3uSource& s) { return s.id == sourceId; });
        StoredM3uSource src;
        src.id = sourceId;
        src.label = sourceLabel.isEmpty() ? (isRemote ? networkLabel(rawLocation) : QFileInfo(rawLocation).fileName()) : sourceLabel;
        src.location = rawLocation;
        src.protectedUrl = std::move(protectedSourceUrl);
        src.isRemote = isRemote;
        if (it != m3uSources_.end()) *it = std::move(src);
        else m3uSources_.push_back(std::move(src));
    }
    endResetModel();

    rebuildGroups();
    pruneUnusedM3uSources();
    emit m3uSourcesChanged();
    emit countChanged();
    emit currentChanged();
    saveTimer_.start();

    const int totalFromSource = [&] {
        if (sourceId.isEmpty()) return imported;
        int n = 0;
        for (const auto& e : entries_) if (e.sourceId == sourceId) ++n;
        return n;
    }();
    setStatus(tr("已导入 %1 个频道 · 列表共 %2 项").arg(totalFromSource).arg(count()));
    if (hitLimit) emit error(tr("已达到导入上限（最多10000项），其余频道未添加"));
    return totalFromSource;
}
bool PlaylistModel::removeM3uSource(const QString& sourceId) {
    if (sourceId.isEmpty()) return false;
    bool removedAny = false;
    beginResetModel();
    std::vector<Entry> kept;
    kept.reserve(entries_.size());
    keys_.clear();
    for (auto& e : entries_) {
        if (e.sourceId == sourceId) { removedAny = true; continue; }
        keys_.insert(e.key);
        kept.push_back(std::move(e));
    }
    entries_ = std::move(kept);
    const size_t srcBefore = m3uSources_.size();
    m3uSources_.erase(std::remove_if(m3uSources_.begin(), m3uSources_.end(),
                                     [&](const StoredM3uSource& s) { return s.id == sourceId; }),
                      m3uSources_.end());
    endResetModel();
    if (!removedAny && m3uSources_.size() == srcBefore) return false;
    rebuildGroups();
    emit m3uSourcesChanged();
    emit countChanged();
    emit currentChanged();
    setStatus({});
    saveTimer_.start();
    return true;
}
QVariant PlaylistModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) return {};
    const auto& entry = entries_[index.row()];
    switch (role) {
    case Qt::DisplayRole: case NameRole: return entry.name;
    case PathRole: return entry.isNetwork() ? entry.path : QDir::toNativeSeparators(entry.path);
    case SizeRole: return entry.isNetwork() ? QString() : QLocale().formattedDataSize(entry.size);
    case ModifiedRole: return entry.isNetwork() ? QString() : QDateTime::fromMSecsSinceEpoch(entry.modified).toString("yyyy-MM-dd HH:mm");
    case CurrentRole: return entry.key == currentKey_;
    case StateRole: return entry.key == currentKey_ ? state_ : QString();
    case NetworkRole: return entry.isNetwork();
    case GroupRole: return entry.group;
    case SubtitleRole: {
        if (!entry.isNetwork()) {
            return QLocale().formattedDataSize(entry.size) + QStringLiteral(" · ") +
                   QDateTime::fromMSecsSinceEpoch(entry.modified).toString("yyyy-MM-dd HH:mm");
        }
        const QString host = networkLabel(entry.path);
        if (!entry.group.isEmpty()) {
            return host.isEmpty() ? entry.group : (entry.group + QStringLiteral(" · ") + host);
        }
        return entry.customName ? host : QString();
    }
    default: return {};
    }
}
QHash<int, QByteArray> PlaylistModel::roleNames() const {
    return {{NameRole, "entryName"}, {PathRole, "entryPath"}, {SizeRole, "entrySize"},
            {ModifiedRole, "entryModified"}, {CurrentRole, "entryCurrent"}, {StateRole, "entryState"},
            {NetworkRole, "entryNetwork"}, {GroupRole, "entryGroup"}, {SubtitleRole, "entrySubtitle"}};
}
int PlaylistModel::currentIndex() const {
    if (!currentKey_.isEmpty())
        for (int i = 0; i < count(); ++i) if (entries_[i].key == currentKey_) return i;
    return -1;
}
void PlaylistModel::setPlayback(const QString& path, const QString& state) {
    if (path == currentPath_ && state == state_) return;
    const QString key = path.isEmpty() ? QString() : keyOf(path);
    currentPath_ = path;
    if (key == currentKey_ && state == state_) return;
    const int before = currentIndex();
    currentKey_ = key; state_ = state;
    const int after = currentIndex();
    if (before >= 0) emit dataChanged(index(before), index(before), {CurrentRole, StateRole});
    if (after >= 0 && after != before) emit dataChanged(index(after), index(after), {CurrentRole, StateRole});
    emit currentChanged();
}
void PlaylistModel::setAutoAdvance(bool enabled) {
    if (autoAdvance_ == enabled) return;
    autoAdvance_ = enabled; emit autoAdvanceChanged(); saveTimer_.start();
}
void PlaylistModel::setRepeatMode(int mode) {
    mode = std::clamp(mode, int(OrderStop), int(Shuffle));
    if (repeatMode_ == mode) return;
    repeatMode_ = mode;
    if (mode != OrderStop && !autoAdvance_) {
        autoAdvance_ = true;
        emit autoAdvanceChanged();
    }
    emit repeatModeChanged();
    saveTimer_.start();
}
void PlaylistModel::setStatus(QString text) {
    if (status_ == text) return;
    status_ = std::move(text); emit statusChanged();
}
void PlaylistModel::addUrls(const QList<QUrl>& urls) {
    QStringList paths;
    for (const auto& url : urls) {
        if (url.isLocalFile()) paths << url.toLocalFile();
    }
    addPaths(paths);
}
void PlaylistModel::addPaths(const QStringList& paths) {
    if (paths.isEmpty()) return;
    if (pending_ >= maxJobs || count() >= maxEntries) {
        emit error(tr("列表或导入任务已达上限，请稍后重试或移除部分条目")); return;
    }
    // No directory/file existence checks here: a network folder can be slow.
    Job job; job.generation = generation_.load();
    for (const auto& path : paths) {
        if (!path.trimmed().isEmpty() && job.paths.size() < maxEntries && !isNetworkPath(path))
            job.paths << normalizedPath(path);
    }
    if (job.paths.isEmpty()) return;
    const bool wasBusy = busy(); ++pending_;
    { std::lock_guard lock(mutex_); jobs_.push_back(std::move(job)); }
    if (!wasBusy) emit busyChanged();
    setStatus(tr("正在扫描文件夹…"));
    wake_.notify_one();
}
void PlaylistModel::order(std::vector<Entry>& entries, int mode) {
    QCollator collator; collator.setNumericMode(true); collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(entries.begin(), entries.end(), [&](const Entry& a, const Entry& b) {
        if ((mode == NewestFirst || mode == OldestFirst) && a.modified != b.modified)
            return mode == NewestFirst ? a.modified > b.modified : a.modified < b.modified;
        if ((mode == LargestFirst || mode == SmallestFirst) && a.size != b.size)
            return mode == LargestFirst ? a.size > b.size : a.size < b.size;
        const int compared = collator.compare(a.name, b.name);
        if (compared) return mode == NameDescending ? compared > 0 : compared < 0;
        return a.key < b.key;
    });
}
PlaylistModel::Result PlaylistModel::scan(const Job& job, std::stop_token stop) const {
    Result result;
    QSet<QString> visited, found;
    QStringList directories;
    int examined = 0;
    auto cancelled = [&] { return stop.stop_requested() || job.generation != generation_.load(); };
    auto file = [&](const QFileInfo& info) {
        if (!info.isFile() || !supported(info.filePath()) || reparse(info)) { ++result.skipped; return; }
        const auto path = normalizedPath(info.absoluteFilePath()), key = keyOf(path);
        if (found.contains(key)) return;
        found.insert(key);
        Entry e;
        e.path = path;
        e.name = info.fileName();
        e.key = key;
        e.size = info.size();
        e.modified = info.lastModified().toMSecsSinceEpoch();
        result.entries.push_back(std::move(e));
    };
    for (const auto& path : job.paths) {
        if (cancelled()) return {};
        const QFileInfo info(path);
        if (info.isDir() && !reparse(info)) {
            directories << path;
        } else if (info.isFile() && !reparse(info) && isM3uFile(info.filePath())) {
            // Explicitly added/dropped local .m3u/.m3u8 file: parse as M3U playlist off-thread.
            auto parsed = media::parseM3uFile(std::filesystem::path(info.absoluteFilePath().toStdWString()));
            if (parsed.kind == media::M3uKind::ChannelPlaylist && !parsed.entries.empty()) {
                const QString norm = normalizedPath(info.absoluteFilePath());
                result.m3uBatches.push_back({m3uSourceIdFor(norm, false), info.fileName(), norm, std::move(parsed)});
            } else {
                ++result.skipped;
            }
        } else {
            file(info);
        }
        if (int(result.entries.size()) >= maxEntries) { result.limited = true; break; }
    }
    while (!directories.isEmpty() && !result.limited && !cancelled()) {
        const auto path = directories.takeLast(), key = keyOf(path);
        if (visited.contains(key)) continue;
        visited.insert(key);
        QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::NoIteratorFlags);
        while (it.hasNext() && !cancelled()) {
            it.next(); const QFileInfo info = it.fileInfo();
            if (++examined > maxVisited) { result.limited = true; break; }
            if (info.isDir()) {
                if (!reparse(info) && directories.size() < maxEntries) directories << info.absoluteFilePath();
            } else file(info);
            if (int(result.entries.size()) >= maxEntries) { result.limited = true; break; }
        }
    }
    if (!cancelled()) order(result.entries, NameAscending);
    return result;
}
void PlaylistModel::workerLoop(std::stop_token stop) {
    while (!stop.stop_requested()) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            if (!wake_.wait(lock, stop, [this] { return !jobs_.empty(); })) return;
            job = std::move(jobs_.front()); jobs_.pop_front();
        }
        auto result = scan(job, stop);
        if (stop.stop_requested()) return;
        QMetaObject::invokeMethod(this, [this, result = std::move(result), generation = job.generation]() mutable {
            accept(std::move(result), generation);
        }, Qt::QueuedConnection);
    }
}
void PlaylistModel::accept(Result result, uint64_t generation) {
    if (generation != generation_.load()) return;
    --pending_;
    std::vector<Entry> added;
    for (auto& entry : result.entries) {
        if (keys_.contains(entry.key)) continue;
        if (count() + int(added.size()) >= maxEntries) { result.limited = true; break; }
        keys_.insert(entry.key); added.push_back(std::move(entry));
    }
    if (!added.empty()) {
        beginInsertRows({}, count(), count() + int(added.size()) - 1);
        for (auto& entry : added) entries_.push_back(std::move(entry));
        endInsertRows(); emit countChanged(); emit currentChanged();
        if (sort_ != Manual) sortBy(sort_);
        saveTimer_.start();
    }
    int m3uAdded = 0;
    for (const auto& batch : result.m3uBatches) {
        m3uAdded += importM3u(batch.parsed, batch.sourceId, batch.sourceLabel, batch.rawLocation,
                              /*isRemote=*/false, /*replaceSource=*/true);
    }
    if (!busy()) emit busyChanged();
    const int totalAdded = int(added.size()) + m3uAdded;
    setStatus(busy() ? tr("正在扫描文件夹…")
                    : tr("已添加 %1 项 · 列表共 %2 项").arg(totalAdded).arg(count()));
    if (result.limited) emit error(tr("已达到导入上限（最多10000项），其余文件未添加"));
    else if (totalAdded == 0 && !busy()) setStatus(tr("未添加新条目：文件已在列表中，或没有支持的媒体文件"));
}
QString PlaylistModel::pathAt(int row) const { return row >= 0 && row < count() ? entries_[row].path : QString(); }
int PlaylistModel::indexOfPath(const QString& path) const {
    const auto key = keyOf(path);
    for (int i = 0; i < count(); ++i) if (entries_[i].key == key) return i;
    return -1;
}
bool PlaylistModel::play(int row) {
    if (row < 0 || row >= count()) return false;
    const auto& entry = entries_[row];
    const QString path = entry.path;
    if (entry.isNetwork()) {
        emit playRequested(path);
        return true;
    }
    if (!QFileInfo(path).isFile()) { emit error(tr("文件不存在或已移动：%1").arg(QDir::toNativeSeparators(path))); return false; }
    emit playRequested(QDir::toNativeSeparators(path)); return true;
}
bool PlaylistModel::playFrom(int row, int direction, bool allowNetwork, bool respectGroup) {
    for (; row >= 0 && row < count(); row += direction) {
        const auto& e = entries_[row];
        if (respectGroup && !activeGroup_.isEmpty() && e.group != activeGroup_) continue;
        if (e.isNetwork()) {
            if (allowNetwork) return play(row);
            continue;
        }
        // Skip missing local files without opening a failed engine session for each.
        if (QFileInfo(e.path).isFile()) return play(row);
    }
    return false;
}
bool PlaylistModel::next() {
    const int at = currentIndex();
    return playFrom(at < 0 ? 0 : at + 1, 1, /*allowNetwork=*/true, /*respectGroup=*/true);
}
bool PlaylistModel::previous() {
    const int at = currentIndex();
    return playFrom(at < 0 ? count() - 1 : at - 1, -1, /*allowNetwork=*/true, /*respectGroup=*/true);
}
bool PlaylistModel::advanceAfterEnd() {
    const int row = currentIndex();
    if (!autoAdvance_ || row < 0 || entries_[row].isNetwork()) return false;
    if (repeatMode_ == RepeatOne) return play(row);
    if (repeatMode_ == Shuffle) {
        std::vector<int> candidates;
        candidates.reserve(entries_.size());
        for (int i = 0; i < count(); ++i) {
            if (i == row || entries_[i].isNetwork()) continue;
            if (QFileInfo(entries_[i].path).isFile()) candidates.push_back(i);
        }
        if (!candidates.empty()) {
            const auto pick = candidates[QRandomGenerator::global()->bounded(quint32(candidates.size()))];
            return play(pick);
        }
        return play(row);
    }
    if (playFrom(row + 1, 1, /*allowNetwork=*/false, /*respectGroup=*/false)) return true;
    if (repeatMode_ == RepeatAll) return playFrom(0, 1, /*allowNetwork=*/false, /*respectGroup=*/false);
    return false;
}
bool PlaylistModel::move(int from, int to) {
    if (from < 0 || to < 0 || from >= count() || to >= count() || from == to) return false;
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    auto entry = std::move(entries_[from]); entries_.erase(entries_.begin() + from);
    entries_.insert(entries_.begin() + to, std::move(entry)); endMoveRows();
    if (sort_ != Manual) { sort_ = Manual; emit sortModeChanged(); }
    emit currentChanged(); saveTimer_.start(); return true;
}
bool PlaylistModel::remove(int row) {
    if (row < 0 || row >= count()) return false;
    beginRemoveRows({}, row, row); keys_.remove(entries_[row].key); entries_.erase(entries_.begin() + row); endRemoveRows();
    rebuildGroups();
    pruneUnusedM3uSources();
    emit countChanged(); emit currentChanged(); setStatus({}); saveTimer_.start(); return true;
}
void PlaylistModel::clear() {
    ++generation_;
    { std::lock_guard lock(mutex_); jobs_.clear(); }
    const bool wasBusy = busy(); pending_ = 0;
    const bool hadSources = !m3uSources_.empty();
    beginResetModel(); entries_.clear(); keys_.clear(); m3uSources_.clear(); endResetModel();
    rebuildGroups();
    if (hadSources) emit m3uSourcesChanged();
    if (wasBusy) emit busyChanged();
    emit countChanged(); emit currentChanged();
    setStatus({}); saveTimer_.start();
}
void PlaylistModel::sortBy(int mode) {
    if (mode < Manual || mode > SmallestFirst) return;
    if (mode != Manual && count() > 1) {
        // A layout change keeps the identity of any persistent model indices.
        emit layoutAboutToBeChanged();
        const auto indices = persistentIndexList(); QStringList paths;
        for (const auto& item : indices) paths << entries_[item.row()].key;
        order(entries_, mode);
        QModelIndexList replacements;
        for (const auto& key : paths) {
            const auto it = std::find_if(entries_.begin(), entries_.end(), [&](const auto& e) { return e.key == key; });
            replacements << index(int(it - entries_.begin()));
        }
        changePersistentIndexList(indices, replacements); emit layoutChanged(); emit currentChanged();
    }
    if (sort_ != mode) { sort_ = mode; emit sortModeChanged(); }
    saveTimer_.start();
}
bool PlaylistModel::save() {
    saveTimer_.stop();
    if (storage_.isEmpty()) return true;
    if (unreadable_) return false;   // status_ already tells the user the file was not loaded
    QJsonArray array;
    for (const auto& entry : entries_) {
        if (entry.isNetwork()) {
            QJsonObject obj{{"protectedAddress", QString::fromStdString(entry.protectedAddress)}};
            if (entry.customName) obj.insert(QStringLiteral("title"), entry.name);
            if (!entry.group.isEmpty()) obj.insert(QStringLiteral("group"), entry.group);
            if (!entry.protectedHeaders.empty()) obj.insert(QStringLiteral("protectedHeaders"), QString::fromStdString(entry.protectedHeaders));
            if (!entry.sourceId.isEmpty()) obj.insert(QStringLiteral("sourceId"), entry.sourceId);
            array.append(obj);
        } else {
            QJsonObject obj{{"path", entry.path}, {"size", double(entry.size)}, {"modified", double(entry.modified)}};
            if (entry.customName) obj.insert(QStringLiteral("title"), entry.name);
            if (!entry.group.isEmpty()) obj.insert(QStringLiteral("group"), entry.group);
            if (!entry.sourceId.isEmpty()) obj.insert(QStringLiteral("sourceId"), entry.sourceId);
            array.append(obj);
        }
    }
    QJsonObject root{
        {"version", 1}, {"sort", sort_}, {"autoAdvance", autoAdvance_}, {"repeatMode", repeatMode_}, {"entries", array}
    };
    if (!m3uSources_.empty()) {
        QJsonArray srcArr;
        for (const auto& s : m3uSources_) {
            QJsonObject obj{{"id", s.id}, {"label", s.label}, {"isRemote", s.isRemote}};
            if (s.isRemote) {
                if (!s.protectedUrl.empty()) obj.insert(QStringLiteral("protectedUrl"), QString::fromStdString(s.protectedUrl));
            } else {
                obj.insert(QStringLiteral("path"), s.location);
            }
            srcArr.append(obj);
        }
        root.insert(QStringLiteral("m3uSources"), srcArr);
    }
    const auto bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (bytes.size() > maxStorageSize) {
        emit error(tr("播放列表保存失败：%1").arg(QStringLiteral("%1 > %2 bytes").arg(bytes.size()).arg(maxStorageSize)));
        return false;
    }
    QSaveFile file(storage_);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        emit error(tr("播放列表保存失败：%1").arg(file.errorString())); return false;
    }
    return true;
}
void PlaylistModel::load() {
    if (storage_.isEmpty()) return;
    QFile file(storage_);
    if (!file.exists()) return;
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxStorageSize) {
        unreadable_ = true; status_ = tr("播放列表文件无法读取，已使用空列表"); return;
    }
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(file.readAll(), &error);
    const auto object = doc.object();
    if (error.error != QJsonParseError::NoError || object.value("version").toInt() != 1 || !object.value("entries").isArray()) {
        unreadable_ = true; status_ = tr("播放列表文件损坏，已使用空列表"); return;
    }
    sort_ = std::clamp(object.value("sort").toInt(), int(Manual), int(SmallestFirst));
    autoAdvance_ = object.value("autoAdvance").toBool(true);
    repeatMode_ = std::clamp(object.value("repeatMode").toInt(int(OrderStop)), int(OrderStop), int(Shuffle));
    for (const auto& value : object.value("entries").toArray()) {
        const auto stored = value.toObject();
        Entry entry;
        if (stored.contains("protectedAddress")) {
            const auto network = ProtectedNetworkAddress::restore(stored.value("protectedAddress").toString().toStdString());
            if (!network) continue;
            entry = networkEntry(*network);
            const QString title = stored.value(QStringLiteral("title")).toString().trimmed();
            if (!title.isEmpty()) {
                entry.name = title;
                entry.customName = true;
            }
            entry.group = stored.value(QStringLiteral("group")).toString().trimmed();
            entry.sourceId = stored.value(QStringLiteral("sourceId")).toString();
            const std::string hdrBlob = stored.value(QStringLiteral("protectedHeaders")).toString().toStdString();
            if (!hdrBlob.empty()) {
                entry.protectedHeaders = hdrBlob;
                decodeProtectedHeaders(hdrBlob, entry.userAgent, entry.requestHeaders);
            }
        } else {
            const auto path = stored.value("path").toString();
            if (path.isEmpty() || !QDir::isAbsolutePath(path) || isNetworkPath(path) || !supported(path)) continue;
            const auto normalized = normalizedPath(path);
            entry.path = normalized;
            const QString title = stored.value(QStringLiteral("title")).toString().trimmed();
            entry.name = title.isEmpty() ? QFileInfo(normalized).fileName() : title;
            entry.customName = !title.isEmpty() && title != QFileInfo(normalized).fileName();
            entry.key = keyOf(normalized);
            entry.size = std::max(qint64(0), stored.value("size").toInteger());
            entry.modified = stored.value("modified").toInteger();
            entry.group = stored.value(QStringLiteral("group")).toString().trimmed();
            entry.sourceId = stored.value(QStringLiteral("sourceId")).toString();
        }
        if (keys_.contains(entry.key)) continue;
        keys_.insert(entry.key);
        entries_.push_back(std::move(entry));
        if (count() >= maxEntries) break;
    }
    if (object.value(QStringLiteral("m3uSources")).isArray()) {
        for (const auto& v : object.value(QStringLiteral("m3uSources")).toArray()) {
            const auto obj = v.toObject();
            StoredM3uSource src;
            src.id = obj.value(QStringLiteral("id")).toString();
            src.label = obj.value(QStringLiteral("label")).toString();
            src.isRemote = obj.value(QStringLiteral("isRemote")).toBool(false);
            if (src.id.isEmpty()) continue;
            if (src.isRemote) {
                src.protectedUrl = obj.value(QStringLiteral("protectedUrl")).toString().toStdString();
                if (const auto restored = restoreSecretText(src.protectedUrl)) {
                    src.location = QString::fromStdWString(*restored);
                } else {
                    continue;
                }
            } else {
                src.location = obj.value(QStringLiteral("path")).toString();
                if (src.location.isEmpty() || !QDir::isAbsolutePath(src.location)) continue;
            }
            m3uSources_.push_back(std::move(src));
        }
    }
    rebuildGroups();
    pruneUnusedM3uSources();
}
}
