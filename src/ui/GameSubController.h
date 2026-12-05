#pragma once
#include "veyra/ui/GameSubLayout.h"
#include <QObject>
#include <QString>

namespace veyra::ui {

class GameSubController final : public QObject {
    Q_OBJECT
public:
    static constexpr int workerStartupTimeoutMs = 60000;
    explicit GameSubController(QObject* parent = nullptr) : QObject(parent) {}
    void setEnabled(bool) {}
    void setTraditionalChinese(bool) {}
    void setSourceLabels(QString, QString) {}
    void setOffsetMs(int) {}
    void setAppearance(GameSubAppearance) {}
    void setPlaybackActive(bool, quint64 = 0) {}
    bool enabled() const { return false; }
    QString sourceText() const { return {}; }
    QString translatedText() const { return {}; }
    GameSubSource captionSource() const { return GameSubSource::Unknown; }
    QString audioId() const { return {}; }
    QString statusText() const { return {}; }
    QString directory() const { return {}; }
    QString databaseName() const { return {}; }
    qint64 workerStartupMs() const { return 0; }
    bool hasFailed() const { return false; }
signals:
    void changed();
};

}
