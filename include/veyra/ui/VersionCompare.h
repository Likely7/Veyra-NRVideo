// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Settings -> Compare with original. Measures the original Veyra install and
// this build on the same scene, one after the other, and shows the two side by
// side (VersionComparePanel.qml).
//
// Each run samples one process for a fixed time: per-process CPU and working
// set once a second, a query-only nvidia-smi row once a second, and PresentMon
// for frame interval / present / display-time estimates when PresentMon.exe is
// available. The files have the collect-compare.ps1 layout, so
// `harness.py compare-hosts` reads the same session folder.
//
// Read only: no GPU clock, power, persistence, driver, preference or capture
// setting is changed. The only process it starts is the original Veyra (when
// asked to launch it) and the PresentMon / nvidia-smi samplers; it never
// closes Veyra. Everything is written under the session folder.
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <memory>

class QFile;
class QProcess;

namespace veyra::ui {

class SlowMoDelay;

class VersionCompare : public QObject {
    Q_OBJECT
    // idle | countdown | collecting | finishing
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // Seconds left before sampling starts, so the measured window can be brought
    // to the front (a picture behind the settings page presents differently).
    Q_PROPERTY(int countdownSeconds READ countdownSeconds NOTIFY tick)
    Q_PROPERTY(int startDelay READ startDelay WRITE setStartDelay NOTIFY changed)
    // "original" | "fork" while collecting, else ""
    Q_PROPERTY(QString side READ side NOTIFY changed)
    Q_PROPERTY(int elapsedSeconds READ elapsedSeconds NOTIFY tick)
    Q_PROPERTY(int seconds READ seconds WRITE setSeconds NOTIFY changed)
    Q_PROPERTY(QString originalExe READ originalExe WRITE setOriginalExe NOTIFY changed)
    Q_PROPERTY(bool originalExeValid READ originalExeValid NOTIFY changed)
    Q_PROPERTY(bool originalRunning READ originalRunning NOTIFY changed)
    Q_PROPERTY(QString presentMonPath READ presentMonPath WRITE setPresentMonPath NOTIFY changed)
    Q_PROPERTY(QString presentMonFound READ presentMonFound NOTIFY changed)
    Q_PROPERTY(bool nvidiaSmiAvailable READ nvidiaSmiAvailable NOTIFY changed)
    Q_PROPERTY(QString thisExe READ thisExe CONSTANT)
    Q_PROPERTY(QString workRoot READ workRoot CONSTANT)
    Q_PROPERTY(QString sessionFolder READ sessionFolder NOTIFY changed)
    // {measured, seconds, samples, presentRows, gpuName, when, exe, notes[]}
    Q_PROPERTY(QVariantMap original READ originalInfo NOTIFY changed)
    Q_PROPERTY(QVariantMap fork READ forkInfo NOTIFY changed)
    // [{key, label, unit, group, better, comparable, original{}, fork{}, delta{}, verdict{}}]
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    Q_PROPERTY(QVariantMap presentModes READ presentModes NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool messageIsError READ messageIsError NOTIFY changed)
    // The slow-motion camera test (SlowMoDelay.h) for the same session folder.
    Q_PROPERTY(QObject* slowMo READ slowMo CONSTANT)
public:
    explicit VersionCompare(QObject* parent = nullptr);
    ~VersionCompare() override;

    QString state() const { return state_; }
    QString side() const { return side_; }
    int elapsedSeconds() const;
    int seconds() const { return seconds_; }
    void setSeconds(int seconds);
    int countdownSeconds() const { return countdown_; }
    int startDelay() const { return startDelay_; }
    void setStartDelay(int seconds);
    QString originalExe() const { return originalExe_; }
    void setOriginalExe(const QString& path);
    bool originalExeValid() const;
    bool originalRunning() const { return originalRunning_; }
    QString presentMonPath() const { return presentMonPath_; }
    void setPresentMonPath(const QString& path);
    QString presentMonFound() const;
    bool nvidiaSmiAvailable() const { return !nvidiaSmi_.isEmpty(); }
    QString thisExe() const;
    QString workRoot() const { return workRoot_; }
    QString sessionFolder() const { return session_; }
    QVariantMap originalInfo() const { return originalInfo_; }
    QVariantMap forkInfo() const { return forkInfo_; }
    QVariantList results() const { return results_; }
    QVariantMap presentModes() const { return presentModes_; }
    QString message() const { return message_; }
    bool messageIsError() const { return messageIsError_; }
    QObject* slowMo() const;

    // First use of the page: settings, the newest session and the tool lookup.
    // Nothing runs at application start.
    Q_INVOKABLE void activate();
    // Re-checks whether the original exe is running (the page polls it while shown).
    Q_INVOKABLE void refreshRunning();
    // Opens the original exe. It is never closed from here.
    Q_INVOKABLE bool launchOriginal();
    // Samples the running original exe after the start delay.
    Q_INVOKABLE bool measureOriginal();
    // Samples this process.
    Q_INVOKABLE bool measureThisBuild();
    // Stops early; the part recorded so far is kept and compared.
    Q_INVOKABLE void stop();
    // Forgets the shown session; the next run starts a new folder.
    Q_INVOKABLE void newComparison();
    // The session folder, created when there is none yet (the picture-quality
    // grab, ImageQualityCompare.h, writes into the same session).
    Q_INVOKABLE QString prepareSession();
    Q_INVOKABLE void openFolder() const;
    Q_INVOKABLE void openReport() const;
    // The harness.py compare-hosts command for this session, copied to the clipboard.
    Q_INVOKABLE QString copyHarnessCommand() const;
    // QML FileDialog hands over file:// URLs.
    Q_INVOKABLE void setOriginalExeUrl(const QUrl& url);
    Q_INVOKABLE void setPresentMonUrl(const QUrl& url);

    // Pure helpers, public for the page and for tests.
    static QString localPath(const QUrl& url);

signals:
    void changed();
    void tick();
    void finished(bool ok);

private:
    struct Run;
    bool begin(const QString& side, quint32 pid, const QString& exe);
    void startSampling();
    void sample();
    void startPresentMon(bool legacyArguments);
    void finish(bool early);
    void finalize();
    void writeManifest();
    void refresh();
    void loadSettings();
    void saveSettings() const;
    void loadLatestSession();
    void setMessage(const QString& text, bool error = false);
    QString ensureSession();
    QString copyHarnessCommandText() const;
    QVariantMap readInfo(const QString& folder) const;

    QString state_ = QStringLiteral("idle");
    QString side_;
    QString originalExe_, presentMonPath_, nvidiaSmi_;
    QString workRoot_, session_;
    QString message_;
    bool messageIsError_ = false;
    bool activated_ = false;
    bool originalRunning_ = false;
    int seconds_ = 60;
    int startDelay_ = 10;
    int countdown_ = 0;
    QVariantMap originalInfo_, forkInfo_, presentModes_;
    QVariantList results_;
    QTimer sampleTimer_, countdownTimer_;
    std::unique_ptr<Run> run_;
    SlowMoDelay* slowMo_ = nullptr;
};

}  // namespace veyra::ui
