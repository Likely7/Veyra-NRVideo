// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Settings -> Compare with original -> Picture quality (ImageQualityPanel.qml).
// Grabs the picture of the original Veyra and of this build from the screen,
// one after the other, on the same paused game frame, and compares the two.
//
// Each grab takes a few frames of the program's window from the screen
// (ImageQualityCapture.h: DXGI Desktop Duplication), keeps the frame most like
// the others and writes it as a PNG under <session>/image-quality/. With both
// sides there it resizes, aligns and measures the pair
// (veyra/diagnostics/ImageQuality.h) and writes the aligned pictures, a
// difference heatmap and image-quality.json. Capture, PNG coding and the
// arithmetic run on a pool thread; nothing runs until a grab is asked for.
//
// Read only, as VersionCompare: no capture, picture or driver setting is
// touched and no process is started or closed.
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

class QJsonObject;

namespace veyra::ui {

class ImageQualityCompare : public QObject {
    Q_OBJECT
    // idle | countdown | capturing | analyzing
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // "original" | "fork" while a grab runs, else ""
    Q_PROPERTY(QString side READ side NOTIFY changed)
    Q_PROPERTY(int countdownSeconds READ countdownSeconds NOTIFY tick)
    // The VersionCompare session the pictures belong to; the page binds it.
    Q_PROPERTY(QString sessionFolder READ sessionFolder WRITE setSessionFolder NOTIFY changed)
    // {captured, width, height, when, frames, unchangedFrames, stablePsnr, hdr, format, windowTitle, notes[]}
    Q_PROPERTY(QVariantMap original READ originalInfo NOTIFY changed)
    Q_PROPERTY(QVariantMap fork READ forkInfo NOTIFY changed)
    // {available, ssim, psnrY, psnrRgb, maeY, changedPercent, maxLumaDiff, width, height,
    //  resized, aspectDiffers, shiftX, shiftY, alignment, aligned}
    Q_PROPERTY(QVariantMap similarity READ similarity NOTIFY changed)
    // [{key, label, unit, better, original, fork, delta, verdict, spreadOriginal, spreadFork}]
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    // Aligned, same-size pictures for the viewer ("" until both sides exist).
    Q_PROPERTY(QUrl originalImage READ originalImage NOTIFY changed)
    Q_PROPERTY(QUrl forkImage READ forkImage NOTIFY changed)
    Q_PROPERTY(QUrl differenceImage READ differenceImage NOTIFY changed)
    Q_PROPERTY(QStringList notes READ notes NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool messageIsError READ messageIsError NOTIFY changed)
public:
    explicit ImageQualityCompare(QObject* parent = nullptr);
    ~ImageQualityCompare() override;

    QString state() const { return state_; }
    QString side() const { return side_; }
    int countdownSeconds() const { return countdown_; }
    QString sessionFolder() const { return session_; }
    void setSessionFolder(const QString& folder);
    QVariantMap originalInfo() const { return originalInfo_; }
    QVariantMap forkInfo() const { return forkInfo_; }
    QVariantMap similarity() const { return similarity_; }
    QVariantList results() const { return results_; }
    QUrl originalImage() const { return originalImage_; }
    QUrl forkImage() const { return forkImage_; }
    QUrl differenceImage() const { return differenceImage_; }
    QStringList notes() const { return notes_; }
    QString message() const { return message_; }
    bool messageIsError() const { return messageIsError_; }

    // Grabs the running original exe's window after `delaySeconds`, into `session`.
    Q_INVOKABLE bool captureOriginal(const QString& originalExe, int delaySeconds, const QString& session);
    // Grabs this program's window.
    Q_INVOKABLE bool captureThisBuild(int delaySeconds, const QString& session);
    // Cancels a countdown. A grab in progress takes under a second and is kept.
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void openFolder() const;

    // For VersionCompare's in-app-compare.json/.md: the image-quality.json of
    // `session` under "image_quality" (nothing when absent, so older readers
    // see the same file), and a pointer line for the markdown report.
    static void addToReport(const QString& session, QJsonObject& report);
    static QString reportMarkdown(const QString& session);
    // A session folder with at least one grabbed picture.
    static bool hasCapture(const QString& session);

signals:
    void changed();
    void tick();
    void finished(bool ok);

private:
    bool start(const QString& side, quint32 pid, const QString& exe, int delaySeconds, const QString& session);
    void runGrab();
    void grabDone(int generation, const QString& error, const QString& side);
    void refresh();
    void setMessage(const QString& text, bool error = false);

    QString state_ = QStringLiteral("idle");
    QString side_, session_, exe_;
    quint32 pid_ = 0;
    int countdown_ = 0;
    int generation_ = 0;
    int revision_ = 0;
    QVariantMap originalInfo_, forkInfo_, similarity_;
    QVariantList results_;
    QUrl originalImage_, forkImage_, differenceImage_;
    QStringList notes_;
    QString message_;
    bool messageIsError_ = false;
    QTimer countdownTimer_;
};

}  // namespace veyra::ui
