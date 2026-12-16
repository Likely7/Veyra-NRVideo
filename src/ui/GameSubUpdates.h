// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "GameSubController.h"
#include "GameSubPaths.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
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
    Q_PROPERTY(bool subtitleAvailable READ subtitleAvailable NOTIFY changed)
    Q_PROPERTY(bool subtitleInstalling READ subtitleInstalling NOTIFY changed)
    Q_PROPERTY(QString subtitleLanguage READ subtitleLanguage NOTIFY changed)
    Q_PROPERTY(QVariantMap subtitleResult READ subtitleResult NOTIFY changed)
    Q_PROPERTY(bool recognitionAvailable READ recognitionAvailable NOTIFY changed)
    Q_PROPERTY(bool recognitionPending READ recognitionPending NOTIFY changed)
    Q_PROPERTY(QVariantMap recognitionResult READ recognitionResult NOTIFY changed)
    Q_PROPERTY(QVariantList publishedLanguages READ publishedLanguages NOTIFY changed)
public:
    explicit GameSubUpdates(GameSubController& controller, QObject* parent = nullptr)
        : QObject(parent), controller_(controller), root_(QString::fromStdWString(gameSubRoot(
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
    bool available() const { return !controller_.startupBlocked() && QFileInfo(root_.filePath(pythonName)).isFile()
                                    && QFileInfo(root_.filePath(scriptName)).isFile(); }
    bool busy() const { return !action_.isEmpty(); }
    bool pending() const { return QFileInfo::exists(root_.filePath(QStringLiteral(".updates/pending.json"))); }
    qint64 plugin() const { return plugin_; }
    QVariantMap database() const { return database_; }
    bool subtitleAvailable() const {
        const QDir runtime(controller_.runtimeDirectory());
        return !controller_.resourceManifest().isEmpty() && QFileInfo(runtime.filePath(pythonName)).isFile()
            && QFileInfo(runtime.filePath(QStringLiteral("app/gamesub/subtitle_updates.py"))).isFile();
    }
    bool subtitleInstalling() const { return action_ == QLatin1String("subtitle-install"); }
    QString subtitleLanguage() const { return subtitleLanguage_; }
    QVariantMap subtitleResult() const { return subtitleResult_; }
    bool recognitionAvailable() const {
        // Only the managed portable launcher can install with the player stopped.
        return available() && QCoreApplication::arguments().contains(QStringLiteral("--managed-portable"))
            && QDir::cleanPath(QDir::fromNativeSeparators(controller_.resourceManifest())).compare(
                root_.absoluteFilePath(QStringLiteral("resources.json")), Qt::CaseInsensitive) == 0
            && QFileInfo(root_.filePath(QStringLiteral("app/gamesub/recognition_queue.py"))).isFile();
    }
    bool recognitionPending() const {
        return recognitionAvailable()
            && QFileInfo(root_.filePath(QStringLiteral(".updates/recognition-pending.json"))).isFile();
    }
    QVariantMap recognitionResult() const { return recognitionResult_; }
    QVariantList publishedLanguages() const { return publishedLanguages_; }
    void setSubtitleLanguage(const QString& language) {
        if (subtitleLanguage_ == language) return;
        subtitleLanguage_ = language;
        subtitleResult_.clear();
        emit changed();
    }
    Q_INVOKABLE void checkSubtitles() {
        const bool subtitles = subtitleAvailable() && !subtitleLanguage_.isEmpty();
        if (busy() || (!subtitles && !recognitionAvailable())) return;
        requestLanguage_ = subtitleLanguage_;
        if (subtitles) subtitleResult_ = {{QStringLiteral("status"), QStringLiteral("checking")}};
        if (recognitionAvailable()) {
            recognitionResult_ = {{QStringLiteral("status"), QStringLiteral("checking")}};
            startRecognitionProcess(QStringLiteral("recognition-check"), QStringLiteral("check-online"), {}, 45000);
        } else {
            startSubtitleCheck();
        }
    }
    Q_INVOKABLE void queueRecognition() {
        if (busy() || !recognitionAvailable() || recognitionPending()) return;
        const auto resources = recognitionResult_.value(QStringLiteral("resources")).toMap();
        QStringList args;
        for (auto it = resources.cbegin(); it != resources.cend(); ++it) {
            const auto item = it.value().toMap();
            const auto selection = item.value(QStringLiteral("selection")).toString();
            if (item.value(QStringLiteral("mode")).toString() == QLatin1String("available") && !selection.isEmpty())
                args << QStringLiteral("--pick") << it.key() << selection;
        }
        if (!args.isEmpty())
            startRecognitionProcess(QStringLiteral("recognition-queue"), QStringLiteral("queue"), args, 15000);
    }
    Q_INVOKABLE void openFullRecognition() const {
        const auto resources = recognitionResult_.value(QStringLiteral("resources")).toMap();
        for (const auto& value : resources) {
            const auto item = value.toMap();
            if (item.value(QStringLiteral("mode")).toString() != QLatin1String("full-required")) continue;
            const QUrl url(item.value(QStringLiteral("full_url")).toString());
            if (url.isValid() && url.scheme() == QStringLiteral("https") && url.userInfo().isEmpty()) {
                QDesktopServices::openUrl(url);
                return;
            }
        }
    }
    Q_INVOKABLE void installSubtitles() {
        if (busy() || !subtitleAvailable() || subtitleLanguage_.isEmpty()) return;
        const auto resources = subtitleResult_.value(QStringLiteral("resources")).toMap();
        bool offered = false;
        for (const auto& resource : resources)
            if (resource.toMap().value(QStringLiteral("mode")).toString() == QLatin1String("available")) offered = true;
        if (!offered) return;
        requestLanguage_ = subtitleLanguage_;
        action_ = QStringLiteral("subtitle-install");
        controller_.pauseForSubtitleUpdate(true);
        workerWait_.start();
        emit changed();
        waitForSubtitleWorker();
    }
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
        start(QStringLiteral("stage"), {QString::number(plugin_)}, 300000);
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

    // Returns a reason to disable GameSub for this session if the state is
    // still uncertain. The player itself can start.
    static QString applyAtStartup(const std::filesystem::path& root, bool apply) {
        const QDir folder(QString::fromStdWString(root.wstring()));
        const bool interrupted = gameSubTransactionUnresolved(root);
        if (!apply)
            return interrupted ? tr("无法确认字幕组件更新已经恢复") : QString{};
        if (!interrupted && !QFileInfo::exists(folder.filePath(QStringLiteral(".updates/pending.json"))))
            return {};

        QString detail;
        if (!interrupted) {
            detail = runStartupCommand(folder, QStringLiteral("apply"));
            if (!detail.isEmpty()) qWarning("GameSub update: %s", qPrintable(detail));
        }
        // runStartupCommand has joined the child before returning, including
        // after a timeout. Recovery never starts alongside a writer.
        if (!gameSubTransactionUnresolved(root)) return {};
        const auto recovery = runStartupCommand(folder, QStringLiteral("recover"));
        if (!gameSubTransactionUnresolved(root)) return {};
        return recovery.isEmpty() ? tr("字幕组件更新事务仍未完成") : recovery;
    }

signals:
    void changed();
    void updateOffered();
    void subtitlesInstalled();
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
    static QString runStartupCommand(const QDir& folder, const QString& action) {
        QProcess process;
        configure(process);
        process.start(folder.filePath(pythonName), arguments(folder, action, {}));
        if (!process.waitForStarted(2500) || !process.waitForFinished(30000)) {
            const auto error = process.errorString();
            if (process.state() != QProcess::NotRunning) {
                process.kill();
                // QProcess also joins on destruction if this wait times out.
                (void)process.waitForFinished(2500);
            }
            return error;
        }
        if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) return {};
        const auto detail = QJsonDocument::fromJson(process.readAllStandardOutput()).object()
            .value(QStringLiteral("detail")).toString();
        return detail.isEmpty() ? tr("字幕组件更新进程退出（%1）").arg(process.exitCode()) : detail;
    }
    void start(const QString& action, const QStringList& tail, int timeout) {
        action_ = action;
        emit changed();
        deadline_.start(timeout);
        process_.start(root_.filePath(pythonName), arguments(root_, action, tail));
    }
    void startSubtitleProcess(const QString& command, int timeout) {
        const auto manifest = controller_.resourceManifest();
        if (manifest.isEmpty()) { finish(false); return; }
        const QDir runtime(controller_.runtimeDirectory());
        deadline_.start(timeout);
        process_.start(runtime.filePath(pythonName),
            {QStringLiteral("-B"), QStringLiteral("-I"), QStringLiteral("-m"),
             QStringLiteral("gamesub.subtitle_updates"), command, root_.absolutePath(),
             requestLanguage_, manifest});
    }
    void startSubtitleCheck() {
        action_ = QStringLiteral("subtitle-check");
        emit changed();
        startSubtitleProcess(QStringLiteral("check"), 45000);
    }
    void startRecognitionProcess(const QString& action, const QString& command, const QStringList& tail, int timeout) {
        action_ = action;
        emit changed();
        deadline_.start(timeout);
        const QStringList args{QStringLiteral("-B"), QStringLiteral("-I"), QStringLiteral("-m"),
            QStringLiteral("gamesub.data_updates"), command, QStringLiteral("--kind"), QStringLiteral("recognition"),
            QStringLiteral("--resources"), root_.absoluteFilePath(QStringLiteral("resources.json")),
            QStringLiteral("--install-root"), root_.absolutePath()};
        process_.start(root_.filePath(pythonName), args + tail);
    }
    void waitForSubtitleWorker() {
        if (requestLanguage_ != subtitleLanguage_ || workerWait_.hasExpired(4000)) {
            finish(false);
        } else if (controller_.subtitleWorkerStopped()) {
            startSubtitleProcess(QStringLiteral("install"), 15 * 60 * 1000);
        } else {
            QTimer::singleShot(50, this, [this] { waitForSubtitleWorker(); });
        }
    }
    void finish(bool valid) {
        if (action_.isEmpty()) return;
        deadline_.stop();
        const auto action = std::exchange(action_, QString{});
        const auto output = QJsonDocument::fromJson(process_.readAllStandardOutput()).object();
        const auto status = output.value(QStringLiteral("status")).toString();
        if (action == QLatin1String("recognition-check") || action == QLatin1String("recognition-queue")) {
            const bool checking = action == QLatin1String("recognition-check");
            if (valid && !status.isEmpty()) {
                recognitionResult_ = output.toVariantMap();
            } else {
                recognitionResult_ = {{QStringLiteral("status"), QStringLiteral("error")}};
                qWarning("GameSub %s failed: %s", qPrintable(action),
                         qPrintable(output.value(QStringLiteral("detail")).toString()));
            }
            // A failed recognition-feed request must not prevent checking the language pack.
            if (checking && subtitleAvailable() && !requestLanguage_.isEmpty()
                && requestLanguage_ == subtitleLanguage_) {
                startSubtitleCheck();
                return;
            }
        } else if (action == QLatin1String("subtitle-check") || action == QLatin1String("subtitle-install")) {
            const bool installing = action == QLatin1String("subtitle-install");
            if (valid && output.contains(QStringLiteral("locales")))
                publishedLanguages_ = output.value(QStringLiteral("locales")).toArray().toVariantList();
            if (requestLanguage_ == subtitleLanguage_) {
                if (valid && !status.isEmpty()) {
                    subtitleResult_ = output.toVariantMap();
                } else {
                    subtitleResult_.clear();
                    subtitleResult_[QStringLiteral("status")] = QStringLiteral("error");
                    qWarning("GameSub subtitle %s failed: %s", qPrintable(action),
                             qPrintable(output.value(QStringLiteral("detail")).toString()));
                }
            }
            if (installing) {
                controller_.pauseForSubtitleUpdate(false);
                emit subtitlesInstalled();
            }
        } else if (!valid || status.isEmpty()) {
            qWarning("GameSub update %s failed: %s", qPrintable(action),
                     qPrintable(output.value(QStringLiteral("detail")).toString()));
            if (action != QStringLiteral("check") || manual_)
                emit notice(action == QStringLiteral("check") ? tr("检查字幕组件更新失败，请检查更新源或网络")
                           : tr("LocalizationPlus 更新未完成，现有文件未替换"), true);
        } else if (action == QStringLiteral("check")) {
            plugin_ = output.value(QStringLiteral("plugin")).toInteger();
            database_ = output.value(QStringLiteral("database")).toObject().toVariantMap();
            if (plugin_) emit updateOffered();
            if (!database_.isEmpty())
                emit notice(tr("语音识别库有更新，请在「游戏字幕增强」设置查看"), false);
            else if (!plugin_ && manual_)
                emit notice(status == QStringLiteral("disabled") ? tr("字幕组件更新检查已停用")
                           : pending() ? tr("字幕组件更新已下载，下次启动生效") : tr("字幕组件已是最新"), false);
        } else if (action == QStringLiteral("stage")) {
            plugin_ = 0;
            emit notice(tr("字幕组件更新已下载，下次启动生效"), false);
        } else {
            QDesktopServices::openUrl(QUrl::fromLocalFile(root_.filePath(QStringLiteral("update-sources.json"))));
        }
        emit changed();
    }
    GameSubController& controller_;
    QDir root_;
    QProcess process_;
    QTimer deadline_;
    QString action_;
    QVariantMap database_;
    QString subtitleLanguage_;
    QString requestLanguage_;
    QVariantMap subtitleResult_;
    QVariantMap recognitionResult_;
    QVariantList publishedLanguages_;
    QElapsedTimer workerWait_;
    qint64 plugin_ = 0;
    bool scheduled_ = false;
    bool checked_ = false;
    bool manual_ = false;
};
} // namespace veyra::ui
