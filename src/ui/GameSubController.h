// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

namespace veyra::ui {

struct GameSubAppearance;
enum class GameSubSource;
class GameSubController final : public QObject {
    Q_OBJECT
public:
    static constexpr int workerStartupTimeoutMs = 60000;
    explicit GameSubController(QObject* parent = nullptr, const QString& startupError = {});
    bool startupBlocked() const;
    ~GameSubController() override;

    void setEnabled(bool enabled);
    void setLanguage(QString language);
    QString language() const;
    QString resourceManifest() const;
    QString runtimeDirectory() const;
    void pauseForSubtitleUpdate(bool pause);
    bool subtitleWorkerStopped() const;
    QVariantList availableLanguages() const;
    void setTraditionalChinese(bool traditionalChinese);
    void setSourceLabels(QString radioLabel, QString podcastLabel);
    void setOffsetMs(int offsetMs);
    void setNpcMode(int mode);
    void setMediaStereoFilter(bool enabled);
    void setAppearance(GameSubAppearance appearance);
    // Call on the UI thread. Pauses and source changes invalidate text immediately.
    void setPlaybackActive(bool active, quint64 sessionId = 0);
    bool enabled() const;
    QString sourceText() const;
    QString translatedText() const;
    GameSubSource captionSource() const;
    QString audioId() const;
    QVariantList channelCaptions() const;
    QVariantMap music() const;
    QVariantMap police() const;
    QString statusText() const;
    QString directory() const;
    QString databaseName() const;
    qint64 workerStartupMs() const;
    bool hasFailed() const;

signals:
    void changed();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
