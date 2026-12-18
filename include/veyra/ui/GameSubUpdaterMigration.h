// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "veyra/base/PortableFiles.h"

#include <QCryptographicHash>
#include <QSaveFile>

namespace veyra::ui {

enum class GameSubMigration { Skipped, Updated, WriteFailed };

// 2.2.5 RadioSub keeps its updater outside the replaceable app directory.
// Match both the distributed CRLF script and the LF source, never a local fork.
inline GameSubMigration upgradeGameSubUpdater(const std::filesystem::path& root,
                                            std::string_view hostVersion) {
    using enum GameSubMigration;
    if (hostVersion != "2.2.6" || !portable::plainPath(root, true)) return Skipped;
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
    if (ec || (size != 16951 && size != 16570)) return Skipped;
    const auto original = portable::readSmallFile(script, 16951);
    auto updated = QByteArray::fromStdString(original);
    const auto sha = QCryptographicHash::hash(updated, QCryptographicHash::Sha256).toHex();
    if (sha != "f322f792572c47a5719f2d0d951e7c15136a61bd17460738465608533f1b2da8"
        && sha != "282b8d22d21ce5563f7e025bd3671c83ae4879ddd7e45c58561333bcc700e952")
        return Skipped;

    updated.replace("HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5'))",
                    "HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6'))");
    QSaveFile output(QString::fromStdWString(script.wstring()));
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly) || output.write(updated) != updated.size())
        return WriteFailed;
    if (portable::readSmallFile(script, 16951) != original) return Skipped;
    return output.commit() ? Updated : WriteFailed;
}

} // namespace veyra::ui
