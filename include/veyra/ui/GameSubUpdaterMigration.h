// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "veyra/base/PortableFiles.h"

#include <QCryptographicHash>
#include <QSaveFile>

namespace veyra::ui {

enum class GameSubMigration { Skipped, Updated, WriteFailed };

// 2.2.5 / 2.2.6 RadioSub keep their updater outside the replaceable app directory.
// Match only exact distributed stock scripts (both CRLF and LF), never a local fork.
inline GameSubMigration upgradeGameSubUpdater(const std::filesystem::path& root,
                                            std::string_view hostVersion) {
    using enum GameSubMigration;
    const bool is226 = hostVersion == "2.2.6";
    const bool is227 = hostVersion == "2.2.7";
    if ((!is226 && !is227) || !portable::plainPath(root, true)) return Skipped;
    const auto app = root / L"app";
    const auto folder = app / L"gamesub";
    const auto script = folder / L"update_manager.py";
    std::error_code ec;
    // A managed plug-in already selects its own host via update-version.json.
    if (std::filesystem::exists(root / L"update-version.json", ec) || ec
        || !portable::plainPath(root / L"engine.json", false)
        || !portable::plainPath(root / L"runtime", true)
        || !portable::plainPath(root / L"runtime" / L"python.exe", false)
        || !portable::plainPath(app, true) || !portable::plainPath(folder, true)
        || !portable::plainPath(script, false)) return Skipped;

    const auto size = std::filesystem::file_size(script, ec);
    if (ec || (size != 16951 && size != 16570 && size != 16960 && size != 16579)) return Skipped;
    const auto original = portable::readSmallFile(script, 16960);
    auto updated = QByteArray::fromStdString(original);
    const auto sha = QCryptographicHash::hash(updated, QCryptographicHash::Sha256).toHex();
    const bool stock225 = sha == "f322f792572c47a5719f2d0d951e7c15136a61bd17460738465608533f1b2da8"
        || sha == "282b8d22d21ce5563f7e025bd3671c83ae4879ddd7e45c58561333bcc700e952";
    const bool stock226 = sha == "07d78be961a74f653ed5615bfa243ae6836186373d8c6b1130c6d624692ced54"
        || sha == "34383b644c36ea012410fb9386dbb3ebccca7894d09a6daa27b07cdacca25d76";
    if (is226) {
        if (!stock225) return Skipped;
        updated.replace("HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5'))",
                        "HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6'))");
    } else {
        if (stock225) {
            updated.replace("HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5'))",
                            "HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6', '2.2.7'))");
        } else if (stock226) {
            updated.replace("HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6'))",
                            "HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6', '2.2.7'))");
        } else {
            return Skipped;
        }
    }
    QSaveFile output(QString::fromStdWString(script.wstring()));
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly) || output.write(updated) != updated.size())
        return WriteFailed;
    if (portable::readSmallFile(script, 16960) != original) return Skipped;
    return output.commit() ? Updated : WriteFailed;
}

} // namespace veyra::ui
