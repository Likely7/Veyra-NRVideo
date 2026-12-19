#pragma once
#include "veyra/media/M3uPlaylist.h"
#include <QAbstractListModel>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QUrl>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace veyra::ui {
class ProtectedNetworkAddress;
// UI-owned metadata only. Directory enumeration and local M3U parsing run on
// one cancellable worker; playback continues through QmlPlayerBridge's existing
// openPath/transport.
class PlaylistModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(int sortMode READ sortMode NOTIFY sortModeChanged)
    Q_PROPERTY(bool autoAdvance READ autoAdvance WRITE setAutoAdvance NOTIFY autoAdvanceChanged)
    Q_PROPERTY(int repeatMode READ repeatMode WRITE setRepeatMode NOTIFY repeatModeChanged)
    Q_PROPERTY(QStringList groups READ groups NOTIFY groupsChanged)
    Q_PROPERTY(QString activeGroup READ activeGroup WRITE setActiveGroup NOTIFY activeGroupChanged)
    Q_PROPERTY(QVariantList m3uSources READ m3uSources NOTIFY m3uSourcesChanged)
    Q_PROPERTY(int m3uSourceCount READ m3uSourceCount NOTIFY m3uSourcesChanged)
public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        PathRole,
        SizeRole,
        ModifiedRole,
        CurrentRole,
        StateRole,
        NetworkRole,
        GroupRole,
        SubtitleRole
    };
    enum Sort { Manual, NameAscending, NameDescending, NewestFirst, OldestFirst, LargestFirst, SmallestFirst };
    enum RepeatMode { OrderStop = 0, RepeatAll = 1, RepeatOne = 2, Shuffle = 3 };
    Q_ENUM(Sort)
    Q_ENUM(RepeatMode)

    struct PlaybackInfo {
        QString title;
        QString group;
        QString userAgent;
        QString requestHeaders;
        bool hasCustomTitle = false;
    };

    struct M3uSourceInfo {
        QString id;
        QString label;
        QString location; // Local path or remote URL (plaintext in memory; DPAPI-protected on disk when remote)
        bool isRemote = false;
    };

    explicit PlaylistModel(QString storageFile = {}, QObject* parent = nullptr);
    ~PlaylistModel() override;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(entries_.size()); }
    bool busy() const { return pending_ > 0; }
    QString status() const { return status_; }
    int currentIndex() const;
    int sortMode() const { return sort_; }
    bool autoAdvance() const { return autoAdvance_; }
    void setAutoAdvance(bool enabled);
    int repeatMode() const { return repeatMode_; }
    void setRepeatMode(int mode);
    QStringList groups() const { return groups_; }
    QString activeGroup() const { return activeGroup_; }
    void setActiveGroup(const QString& group);
    QVariantList m3uSources() const;
    int m3uSourceCount() const { return int(m3uSources_.size()); }

    static bool supported(const QString& path);
    static bool isM3uFile(const QString& path);
    static QString normalizedPath(const QString& path);
    static QString networkLabel(const QString& address);
    static QString m3uSourceIdFor(const QString& location, bool isRemote);

    void noteNetworkAddress(const ProtectedNetworkAddress& address);
    bool containsPath(const QString& path) const { return keys_.contains(keyOf(path)); }
    PlaybackInfo playbackInfoFor(const QString& path) const;
    std::optional<M3uSourceInfo> m3uSourceById(const QString& sourceId) const;
    // Imports parsed M3U/M3U8 entries. When replaceSource is true and sourceId already exists,
    // replaces prior channels from that source in place while preserving other entries.
    // Returns the number of entries now present from this import.
    int importM3u(const media::M3uParseResult& parsed,
                  const QString& sourceId,
                  const QString& sourceLabel,
                  const QString& rawLocation,
                  bool isRemote,
                  bool replaceSource = true,
                  QString* firstImportedPath = nullptr);
    void setPlayback(const QString& path, const QString& state);
    // Returns false at the ends: never silently wraps or restarts the same file.
    bool advanceAfterEnd();
    Q_INVOKABLE void addPaths(const QStringList& paths);
    Q_INVOKABLE void addUrls(const QList<QUrl>& urls);
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE int indexOfPath(const QString& path) const;
    Q_INVOKABLE int groupCount(const QString& group) const;
    Q_INVOKABLE bool removeM3uSource(const QString& sourceId);
    Q_INVOKABLE bool play(int row);
    Q_INVOKABLE bool next();
    Q_INVOKABLE bool previous();
    Q_INVOKABLE bool move(int from, int to);
    Q_INVOKABLE bool remove(int row);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void sortBy(int mode);
    Q_INVOKABLE bool save();
signals:
    void countChanged();
    void busyChanged();
    void statusChanged();
    void currentChanged();
    void sortModeChanged();
    void autoAdvanceChanged();
    void repeatModeChanged();
    void groupsChanged();
    void activeGroupChanged();
    void m3uSourcesChanged();
    void playRequested(const QString& path);
    void error(const QString& text);
private:
    struct Entry {
        QString path, name, key;
        qint64 size = 0, modified = 0;
        std::string protectedAddress;
        QString group;
        QString userAgent;
        QString requestHeaders;
        std::string protectedHeaders;
        QString sourceId;
        bool customName = false;
        bool isNetwork() const { return !protectedAddress.empty(); }
    };
    struct StoredM3uSource {
        QString id;
        QString label;
        QString location;
        std::string protectedUrl;
        bool isRemote = false;
    };
    struct Job { QStringList paths; uint64_t generation = 0; };
    struct ImportedM3uBatch {
        QString sourceId;
        QString sourceLabel;
        QString rawLocation;
        media::M3uParseResult parsed;
    };
    struct Result {
        std::vector<Entry> entries;
        std::vector<ImportedM3uBatch> m3uBatches;
        int skipped = 0;
        bool limited = false;
    };
    static QString keyOf(const QString& path);
    static Entry networkEntry(const ProtectedNetworkAddress& address);
    static void order(std::vector<Entry>& entries, int mode);
    static std::string encodeProtectedHeaders(const QString& userAgent, const QString& requestHeaders);
    static void decodeProtectedHeaders(const std::string& blob, QString& userAgent, QString& requestHeaders);
    Result scan(const Job& job, std::stop_token stop) const;
    void workerLoop(std::stop_token stop);
    void accept(Result result, uint64_t generation);
    void setStatus(QString text);
    void rebuildGroups();
    void pruneUnusedM3uSources();
    void load();
    bool playFrom(int row, int direction, bool allowNetwork, bool respectGroup);
    QString storage_, status_, currentPath_, currentKey_, state_, activeGroup_;
    QStringList groups_;
    std::vector<Entry> entries_;
    std::vector<StoredM3uSource> m3uSources_;
    QSet<QString> keys_;
    QTimer saveTimer_;
    int pending_ = 0, sort_ = Manual, repeatMode_ = OrderStop;
    bool autoAdvance_ = true;
    bool unreadable_ = false;   // the stored list was not loaded; never overwrite it with this one
    std::atomic<uint64_t> generation_{1};
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<Job> jobs_;
    // Declared last; destructor explicitly joins before QObject destruction.
    std::jthread worker_;
};
}
