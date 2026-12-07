// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Settings -> Compare with original -> Slow-motion delay test
// (SlowMoDelayPanel.qml). The only end-to-end delay measurement that works for
// both apps: a phone films the controller (or mouse) and the monitor in slow
// motion, and each press is matched with the first change on screen.
//
// Per side ("original" | "fork") it keeps the imported clip, the two regions
// the user marked on its preview, the camera frame rate, and the trials. The
// clip is decoded once, on a low-priority worker thread with at most three
// FFmpeg decoder threads (SlowMoVideo.h); the page shows progress and can
// cancel. Results go to the comparison session folder:
//   <side>/photon-camera.csv   accepted trials, harness columns first
//   <side>/slowmo/slowmo.json  every trial with its frames and the reason a
//                              trial was rejected (schema veyra-slowmo-delay/1)
//   <side>/slowmo/*.png        the preview and one frame strip per trial
//
// Nothing runs until a clip is imported: no timer, thread or decoder exists
// before that. It never touches the capture, processing or present path.
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <vector>

class QThread;

namespace veyra::diagnostics::slowmo {
struct Analysis;
}

namespace veyra::ui {

class SlowMoDelay : public QObject {
    Q_OBJECT
    // Per side: {video, videoName, preview, width, height, declaredFps,
    // timestampFps, fpsOverride, fps, inputRegion, screenRegion, canAnalyze,
    // analyzed, warnings[], trials[], stats{}}
    Q_PROPERTY(QVariantMap original READ original NOTIFY changed)
    Q_PROPERTY(QVariantMap fork READ fork NOTIFY changed)
    // {original{}, fork{}, comparable, delta, low, high, clear, enough, resolutionMs}
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
    // The side a job runs for, "" when idle; phase is "opening" | "analyzing".
    Q_PROPERTY(QString busySide READ busySide NOTIFY changed)
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool messageIsError READ messageIsError NOTIFY changed)
    // Accepted trials per side below which the page asks for more.
    Q_PROPERTY(int minimumTrials READ minimumTrials CONSTANT)

public:
    explicit SlowMoDelay(QObject* parent = nullptr);
    ~SlowMoDelay() override;

    // ensureSession creates (if needed) and returns the comparison session
    // folder; canRun says whether a job may start (no measurement running).
    void setHooks(std::function<QString()> ensureSession, std::function<bool()> canRun);
    // Loads both sides of a session folder; "" forgets everything.
    void setSession(const QString& path);
    bool busy() const { return !busySide_.isEmpty(); }

    QVariantMap original() const { return sideMap(0); }
    QVariantMap fork() const { return sideMap(1); }
    QVariantMap summary() const;
    QString busySide() const { return busySide_; }
    QString phase() const { return phase_; }
    double progress() const { return progress_; }
    QString message() const { return message_; }
    bool messageIsError() const { return messageIsError_; }
    static int minimumTrials() { return 10; }

    Q_INVOKABLE void importVideo(const QString& side, const QUrl& url);
    // which: "input" | "screen"; normalized to the preview picture.
    Q_INVOKABLE void setRegion(const QString& side, const QString& which, double x, double y, double width, double height);
    // The rate the camera really filmed at; 0 uses the file's own rate.
    Q_INVOKABLE void setFpsOverride(const QString& side, double fps);
    Q_INVOKABLE bool analyze(const QString& side);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void setAccepted(const QString& side, int index, bool accepted);
    // Moves a trial's press or response ("press" | "response") by whole camera frames.
    Q_INVOKABLE void nudge(const QString& side, int index, const QString& edge, int frames);
    // A trial counted by hand in any frame-stepping player.
    Q_INVOKABLE bool addManual(const QString& side, int frames, double fps);
    Q_INVOKABLE void removeTrial(const QString& side, int index);
    Q_INVOKABLE void clearTrials(const QString& side);
    Q_INVOKABLE void openFolder(const QString& side);

signals:
    void changed();
    void progressChanged();
    // photon-camera.csv was rewritten.
    void saved();

private:
    struct Grids;
    struct Job;
    struct Trial {
        QString method;   // video-auto | video-adjusted | manual
        QString video;    // full path of the clip, "" for manual
        int press = -1, response = -1;
        int frames = 0;
        double fps = 0;
        bool accepted = false;
        QString reason;   // why it was rejected, or a caution
        double inputStrength = 0, screenStrength = 0;
    };
    struct Side {
        QString video;
        QString codec;
        int width = 0, height = 0, rotation = 0;
        double declaredFps = 0, timestampFps = 0, fpsOverride = 0, durationSeconds = 0;
        double duplicateFraction = -1;
        QRectF input, screen;
        std::vector<Trial> trials;
        std::shared_ptr<const Grids> grids;   // the last analysed clip, for nudges and strips
        int revision = 0;                     // image cache key for the page
    };

    int indexOf(const QString& side) const;
    QString sideName(int side) const { return side == 0 ? QStringLiteral("original") : QStringLiteral("fork"); }
    QString folder(int side) const;
    double fpsFor(const Side& side) const;
    QVariantMap sideMap(int side) const;
    void run(int side, const QString& what, std::function<std::function<void()>(Job&)> work);
    void finishJob();
    // Replaces the clip's detected trials; returns how many were accepted.
    int replaceTrials(int side, const Grids& grids, const diagnostics::slowmo::Analysis& analysis, double rate);
    void detect(int side);
    void writeStrip(int side, std::size_t index) const;
    void writeStrips(int side) const;
    void save(int side);
    void load(int side);
    void setMessage(const QString& text, bool error = false);

    std::function<QString()> ensureSession_;
    std::function<bool()> canRun_;
    QString session_;
    Side sides_[2];
    QString busySide_, phase_, message_;
    bool messageIsError_ = false;
    double progress_ = 0;
    std::shared_ptr<Job> job_;
    QPointer<QThread> thread_;
    QTimer progressTimer_;
};

}  // namespace veyra::ui
