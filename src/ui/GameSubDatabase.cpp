// SPDX-License-Identifier: GPL-3.0-only
#include "GameSubDatabase.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <map>

namespace veyra::ui {
namespace {
namespace fs = std::filesystem;

QJsonObject readObject(const fs::path& path) {
    if (path.empty()) return {};
    QFile file(QString::fromStdU16String(path.u16string()));
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

std::vector<fs::directory_entry> entries(const fs::path& path) {
    std::error_code ec;
    std::vector<fs::directory_entry> result;
    for (fs::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec))
        result.push_back(*it);
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.path() < b.path(); });
    return result;
}

bool subtitleFile(const fs::directory_entry& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file.symlink_status(ec)) || file.path().extension() != L".sqlite") return false;
    const auto id = file.path().stem().u8string();
    return !id.empty() && id.find_first_not_of(u8"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")
        == std::u8string::npos;
}
} // namespace

std::vector<GameSubLanguageInfo> scanGameSubLanguages(const fs::path& userRoot, const fs::path& bundledRoot) {
    std::map<std::string, GameSubLanguageInfo> languages;
    const auto insert = [&](QString id, QString nativeName = {}) {
        auto locale = id.toStdString();
        if (!isValidGameSubLocale(locale)) return;
        const auto key = id.toLower().toStdString();
        if (key == "zh-hans") {
            locale = "zh-Hans";
            nativeName = QStringLiteral("\u7b80\u4f53\u4e2d\u6587");
        } else if (key == "zh-hant") {
            locale = "zh-Hant";
            nativeName = QStringLiteral("\u7e41\u9ad4\u4e2d\u6587");
        }
        const auto name = nativeName.simplified().toStdString();
        languages.try_emplace(key, GameSubLanguageInfo{locale, name.empty() ? locale : name + " (" + locale + ")"});
    };
    const auto scan = [&](const fs::path& root) {
        if (root.empty()) return;
        const auto packs = root / L"languages";
        std::error_code ec;
        if (fs::is_directory(fs::symlink_status(packs, ec))) {
            for (const auto& pack : entries(packs)) {
                if (!fs::is_directory(pack.symlink_status(ec))) continue;
                const auto locale = QString::fromStdU16String(pack.path().filename().u16string());
                if (!isValidGameSubLocale(locale.toStdString())) continue;
                const auto files = entries(pack.path());
                if (!std::any_of(files.begin(), files.end(), subtitleFile)) continue;
                const auto meta = readObject(pack.path() / L"pack.json");
                insert(locale, meta.value("native_name").toString());
            }
        }
        const auto manifest = readObject(findGameSubResources(root));
        if (manifest.value("version").toInt() == 1) {
            for (const auto& value : manifest.value("resources").toArray()) {
                const auto row = value.toObject();
                if (!row.value("enabled").toBool(true)) continue;
                const auto subtitles = row.value("subtitles").toObject();
                for (auto it = subtitles.begin(); it != subtitles.end(); ++it) {
                    if (!it.value().toString().isEmpty()) insert(it.key());
                }
            }
        }
        if (fs::is_regular_file(root / L"Radio_library_CHS.sqlite", ec)) insert(QStringLiteral("zh-Hans"));
        if (fs::is_regular_file(root / L"Radio_library_CHT.sqlite", ec)) insert(QStringLiteral("zh-Hant"));
    };
    scan(userRoot);
    if (bundledRoot != userRoot) scan(bundledRoot);
    std::vector<GameSubLanguageInfo> result;
    for (auto& [key, info] : languages) result.push_back(std::move(info));
    return result;
}
} // namespace veyra::ui
