// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "GameSubPaths.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <utility>
#include <windows.h>

namespace veyra::ui {
class GameSubUpdates final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool pending READ pending NOTIFY changed)
    Q_PROPERTY(qint64 plugin READ plugin NOTIFY changed)
    Q_PROPERTY(QVariantMap database READ database NOTIFY changed)
public:
    explicit GameSubUpdates(QObject* parent = nullptr)
        : QObject(parent), root_(QString::fromStdWString(gameSubRoot(
              QDir(QCoreApplication::applicationDirPath()).filesystemPath()).wstring())) {
        configure(process_);
        deadline_.setSingleShot(true);
        connect(&deadline_, &QTimer::timeout, this, [this] { process_.kill(); });
        connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) finish(false);
        });
        connect(&process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus state) {
            finish(state == QProcess::NormalExit && code == 0);
        });
    }
    ~GameSubUpdates() override {
        process_.disconnect(this);
        if (process_.state() != QProcess::NotRunning) {
            process_.kill();
            (void)process_.waitForFinished(1000);
        }
    }
    bool available() const { return QFileInfo(root_.filePath(pythonName)).isFile()
                                    && QFileInfo(root_.filePath(scriptName)).isFile(); }
    bool busy() const { return !action_.isEmpty(); }
    bool pending() const { return QFileInfo::exists(root_.filePath(QStringLiteral(".updates/pending.json"))); }
    qint64 plugin() const { return plugin_; }
    QVariantMap database() const { return database_; }
    Q_INVOKABLE void automaticCheck() {
        if (scheduled_ || !available()
            || QCoreApplication::arguments().contains(QStringLiteral("--portable-update-probe"))) return;
        scheduled_ = true;
        QTimer::singleShot(2500, this, [this] { if (!checked_) check(false); });
    }
    Q_INVOKABLE void check(bool manual = true) {
        if (!available() || busy()) return;
        checked_ = true;
        manual_ = manual;
        start(QStringLiteral("check"), {}, 25000);
    }
    Q_INVOKABLE void download() {
        if (!available() || busy() || pending() || !plugin_) return;
        start(QStringLiteral("stage"), {QString::number(plugin_)}, 120000);
    }
    Q_INVOKABLE void editSources() {
        if (!available() || busy()) return;
        start(QStringLiteral("config"), {}, 10000);
    }
    Q_INVOKABLE void openDatabase() const {
        const QUrl url(database_.value(QStringLiteral("url")).toString());
        if (url.isValid() && url.scheme() == QStringLiteral("https") && url.userInfo().isEmpty())
            QDesktopServices::openUrl(url);
    }

    // Runs before any GameSub code or QML is loaded, and only with a staged update.
    static void applyAtStartup(const std::filesystem::path& root) {
        QDir folder(QString::fromStdWString(root.wstring()));
        if (!QFileInfo::exists(folder.filePath(QStringLiteral(".updates/pending.json")))
                && !QFileInfo::exists(folder.filePath(QStringLiteral(".updates/transaction.json")))) return;
        QProcess process;
        configure(process);
        process.start(folder.filePath(pythonName), arguments(folder, QStringLiteral("apply"), {}));
        if (!process.waitForStarted(2500) || !process.waitForFinished(30000)) {
            process.kill();
            (void)process.waitForFinished(2500);
            qWarning("GameSub update could not finish at startup");
        } else if (process.exitCode() != 0) {
            qWarning("GameSub update failed at startup: %s", process.readAllStandardOutput().constData());
        }
    }

signals:
    void changed();
    void updateOffered();
    void notice(const QString& text, bool error);

private:
    static inline const QString pythonName = QStringLiteral("runtime/python.exe");
    static inline const QString scriptName = QStringLiteral("app/gamesub/update_manager.py");
    static void configure(QProcess& process) {
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
            args->flags |= CREATE_NO_WINDOW;
        });
    }
    static QStringList arguments(const QDir& root, const QString& action, const QStringList& tail) {
        return QStringList{QStringLiteral("-B"), QStringLiteral("-I"), root.filePath(scriptName),
                           action, root.absolutePath()} + tail;
    }
    void start(const QString& action, const QStringList& tail, int timeout) {
        action_ = action;
        emit changed();
        deadline_.start(timeout);
        process_.start(root_.filePath(pythonName), arguments(root_, action, tail));
    }
    void finish(bool valid) {
        if (action_.isEmpty()) return;
        deadline_.stop();
        const auto action = std::exchange(action_, QString{});
        const auto output = QJsonDocument::fromJson(process_.readAllStandardOutput()).object();
        const auto status = output.value(QStringLiteral("status")).toString();
        if (!valid || status.isEmpty()) {
            qWarning("GameSub update %s failed: %s", qPrintable(action),
                     qPrintable(output.value(QStringLiteral("detail")).toString()));
            if (action != QStringLiteral("check") || manual_)
                emit notice(action == QStringLiteral("check") ? tr("检查 GameSub 更新失败，请检查更新源或网络")
                           : tr("GameSub 更新未完成，现有文件未替换"), true);
        } else if (action == QStringLiteral("check")) {
            plugin_ = output.value(QStringLiteral("plugin")).toInteger();
            database_ = output.value(QStringLiteral("database")).toObject().toVariantMap();
            if (plugin_) emit updateOffered();
            if (!database_.isEmpty())
                emit notice(tr("字幕数据库有更新，请在「游戏字幕增强」设置查看"), false);
            else if (!plugin_ && manual_)
                emit notice(status == QStringLiteral("disabled") ? tr("GameSub 更新检查已停用")
                           : pending() ? tr("GameSub 更新已下载，下次启动生效") : tr("GameSub 没有可用更新"), false);
        } else if (action == QStringLiteral("stage")) {
            plugin_ = 0;
            emit notice(tr("GameSub 更新已下载，下次启动生效"), false);
        } else {
            QDesktopServices::openUrl(QUrl::fromLocalFile(root_.filePath(QStringLiteral("update-sources.json"))));
        }
        emit changed();
    }
    QDir root_;
    QProcess process_;
    QTimer deadline_;
    QString action_;
    QVariantMap database_;
    qint64 plugin_ = 0;
    bool scheduled_ = false;
    bool checked_ = false;
    bool manual_ = false;
};
} // namespace veyra::ui
