#pragma once
#include <QObject>
#include <QRectF>
#include <QString>

namespace veyra::ui {
class LiveTranslation final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool supported READ sourceSupported NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString caption READ caption NOTIFY captionChanged)
    Q_PROPERTY(QString translated READ translated NOTIFY captionChanged)
public:
    explicit LiveTranslation(const QString&, QObject* parent = nullptr) : QObject(parent) {}
    bool sourceSupported() const { return false; }
    bool screenTextWanted() const { return false; }
    QRectF screenTextRect() const { return {}; }
    bool screenTextCentered() const { return true; }
    QString screenTextLanguage() const { return {}; }
    int screenTextIntervalMs() const { return 0; }
    bool enabled() const { return false; }
    QString status() const { return {}; }
    struct DisplayCaption { QString original, translated, draft; };
    DisplayCaption displayCaption() const { return {}; }
    QString caption() const { return {}; }
    QString translated() const { return {}; }
    void setEnabled(bool) {}
    void setPlayback(quint64, bool, bool) {}
signals:
    void changed();
    void captionChanged();
};
}
