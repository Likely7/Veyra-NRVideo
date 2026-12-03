#pragma once
#include "veyra/base/WindowsArchitecture.h"

#include <QByteArray>
#include <QString>
#include <QUrl>
#include <optional>

namespace veyra::portable {

inline constexpr qint64 maxManifestBytes = 64 * 1024;
inline constexpr qint64 maxArchiveBytes = 3ll << 30;
inline constexpr qint64 maxExpandedBytes = 8ll << 30;
#if VEYRA_NATIVE_WINDOWS_ARM64
inline constexpr auto manifestAsset = "Veyra-portable-update-arm64-v1.json";
inline constexpr auto updateArchitecture = "windows-arm64";
inline constexpr auto assetPlatform = "win-arm64";
#else
inline constexpr auto manifestAsset = "Veyra-portable-update-v1.json";
inline constexpr auto updateArchitecture = "windows-x64";
inline constexpr auto assetPlatform = "win64";
#endif

struct UpdatePackage {
    QString version;
    QString flavor;
    QString asset;
    QString notes;
    QByteArray digest;
    qint64 archiveBytes = 0;
    qint64 expandedBytes = 0;
};

QByteArray updatePublicKey();
QString releaseVersion(const QString& displayVersion);
enum class DownloadRoute { GitHub, GhProxy, GhFast };
std::optional<DownloadRoute> parseDownloadRoute(const QString& name);
QUrl releaseApiUrl(DownloadRoute route = DownloadRoute::GitHub);
QUrl assetUrl(const QString& version, const QString& asset, DownloadRoute route = DownloadRoute::GitHub);
bool allowedRedirect(const QUrl& url);
QString packageAssetName(const QString& version, const QString& flavor);
std::optional<UpdatePackage> readUpdateManifest(
    const QByteArray& envelope, const QString& flavor, const QString& installed,
    const QString& selectedVersion, const QByteArray& publicKey);

} // namespace veyra::portable
