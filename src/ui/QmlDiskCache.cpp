#include "veyra/ui/QmlDiskCache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QStringList>

namespace veyra::ui {

QmlDiskCacheChoice chooseQmlDiskCache(const QString& moduleDir, const QString& cacheRoot,
                                      const QByteArray& explicitPath, const QByteArray& disableCache,
                                      const QStringList& extraDirs) {
    QmlDiskCacheChoice choice;
    if (!explicitPath.isEmpty()) {
        choice.note = QStringLiteral("QML_DISK_CACHE_PATH is set; kept");
        return choice;
    }
    if (!disableCache.isEmpty() && disableCache != "0") {
        choice.note = QStringLiteral("QML_DISABLE_DISK_CACHE is set; no disk cache");
        return choice;
    }
    if (cacheRoot.isEmpty()) {
        choice.note = QStringLiteral("no cache folder; Qt default kept");
        return choice;
    }
    const QDir module(moduleDir);
    if (!module.exists()) {
        choice.note = QStringLiteral("no QML module at ") + moduleDir + QStringLiteral("; Qt default kept");
        return choice;
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    // Only what Qt compiles into the disk cache feeds the digest: QML, JS
    // modules and qmldir. The module also carries ~5 MB of backdrop, wordmark
    // and icon images that the cache never holds; hashing them cost most of
    // this startup step (about 7.1 MB read and SHA-256'd before the window,
    // now about 1.8 MB) without making the folder choice any safer.
    static const QStringList compiled{QStringLiteral("*.qml"), QStringLiteral("*.js"), QStringLiteral("*.mjs"), QStringLiteral("qmldir")};
    auto hashDirectory = [&](const QDir& dir, const QString& prefix) -> bool {
        QStringList files;
        QDirIterator it(dir.absolutePath(), compiled, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext()) files << dir.relativeFilePath(it.next());
        files.sort();   // the same tree gives the same digest whatever the listing order
        for (const QString& name : files) {
            QFile file(dir.filePath(name));
            if (!file.open(QIODevice::ReadOnly)) {
                choice.note = QStringLiteral("cannot read ") + prefix + name + QStringLiteral("; Qt default kept");
                return false;
            }
            const QByteArray header = (prefix + name).toUtf8() + '\0' + QByteArray::number(file.size()) + '\0';
            hash.addData(header);
            if (!hash.addData(&file)) {
                choice.note = QStringLiteral("cannot read ") + prefix + name + QStringLiteral("; Qt default kept");
                return false;
            }
            ++choice.files;
            choice.bytes += file.size();
        }
        return true;
    };

    if (!hashDirectory(module, QString())) return choice;
    for (int i = 0; i < extraDirs.size(); ++i) {
        if (extraDirs[i].isEmpty()) continue;
        const QDir extra(extraDirs[i]);
        if (!extra.exists()) continue;
        if (!hashDirectory(extra, QStringLiteral("extra%1/").arg(i))) return choice;
    }
    choice.digest = QString::fromLatin1(hash.result().toHex().left(16));
    choice.directory = QDir(cacheRoot).filePath(QStringLiteral("qmlcache-") + choice.digest);
    return choice;
}

} // namespace veyra::ui
