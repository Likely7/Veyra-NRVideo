// SPDX-License-Identifier: GPL-3.0-only
#include "GameSubController.h"
#include "GameSubDatabase.h"
#include "veyra/base/PortableLayout.h"
#include "GameSubSubtitlePolicy.h"
#include "veyra/ui/GameSubLayout.h"
#include "AsrAudioTap.h"
#include "AsrModels.h"
#include "AsrProtocol.h"
#include "veyra/Log.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTimer>
#include <cstdlib>
#include <utility>

namespace veyra::ui {
namespace {
constexpr int stopTimeoutMs = 1000;
constexpr int audioIdleMs = 750;
constexpr int idleNoticeMs = 1500;
constexpr int creditTimeoutMs = 3000;
constexpr qint64 discontinuityUs = 150000;
constexpr qsizetype maxOutputBytes = 256 * 1024;
constexpr qsizetype maxStderrBytes = 2048;
constexpr qint64 maxPipeBytes = 16 * 1024;
constexpr uint32_t maxPcmBlockBytes = asr::AudioTap::blockFrames * sizeof(float);
}

struct GameSubController::Impl {
    explicit Impl(GameSubController& owner) : q(owner) {
        clock.start();
        timer.setInterval(20);
        process.setProcessChannelMode(QProcess::SeparateChannels);
#ifdef Q_OS_WIN
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
            args->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
        });
#endif
        QObject::connect(&timer, &QTimer::timeout, &q, [this] { tick(); });
        QObject::connect(&process, &QProcess::started, &q, [this] {
            if (stopping || !enabled) quitWorker();
        });
        QObject::connect(&process, &QProcess::readyReadStandardOutput, &q, [this] { readOutput(); });
        QObject::connect(&process, &QProcess::readyReadStandardError, &q, [this] { readError(); });
        QObject::connect(&process, &QProcess::errorOccurred, &q, [this](QProcess::ProcessError e) {
            if (enabled && !stopping && !failed && e == QProcess::FailedToStart)
                fail(q.tr("无法启动电台/播客字幕：%1").arg(process.errorString()));
        });
        QObject::connect(&process, &QProcess::finished, &q, [this](int code, QProcess::ExitStatus) {
            const bool askedToStop = std::exchange(stopping, false);
            if (enabled && !failed && !askedToStop) {
                readError();
                readOutput(); // Keep the worker's diagnostic, if it sent one before exiting.
                if (!failed) {
                    const auto detail = QString::fromUtf8(stderrTail).simplified().right(200);
                    auto message = q.tr("电台/播客字幕进程退出（%1）").arg(code);
                    if (!detail.isEmpty()) message += QStringLiteral("：") + detail;
                    fail(std::move(message));
                }
            }
            ready = false;
        });
    }

    ~Impl() {
        timer.stop();
        process.disconnect(&q);
        detachTap();
        if (process.state() != QProcess::NotRunning) {
            if (!stopping) quitWorker();
            if (!process.waitForFinished(200)) {
                process.kill();
                process.waitForFinished(200);
            }
        }
    }

    void setEnabled(bool value) {
        if (enabled == value) return;
        enabled = value;
        failed = false;
        if (enabled) {
            setStatus(q.tr("正在启动电台/播客字幕…"));
            timer.start();
        } else {
            detachTap();
            resetStream();
            stopWorker();
            setStatus({});
        }
        emit q.changed();
    }

    void setPlaybackActive(bool value, quint64 session) {
        if (active == value && sessionId == session) return;
        active = value;
        sessionId = session;
        detachTap();
        resetStream();
        if (active && ready) attachTap();
        if (enabled && ready) setWaitingStatus();
    }

    void setOffsetMs(int value) {
        const int clamped = clampGameSubOffsetMs(value);
        if (offsetMs == clamped) return;
        offsetMs = clamped;
        configPending = true;
        // Keep the audio lock; only the cue for the old offset is invalid.
        setCaption({}, {}, {}, 0);
    }

    void setTraditionalChinese(bool value) {
        if (traditionalChinese == value) return;
        traditionalChinese = value;
        if (!enabled) {
            emit q.changed();
            return;
        }
        // Never mix captions or pending matches from two language libraries.
        detachTap();
        resetStream();
        stopWorker();
        setStatus(q.tr("正在启动电台/播客字幕…"));
    }

    void setSourceLabels(QString radio, QString podcast) {
        if (radioLabel == radio && podcastLabel == podcast) return;
        radioLabel = std::move(radio);
        podcastLabel = std::move(podcast);
        appearancePending = true;
    }

    GameSubPaths currentPaths() const {
        const auto player = QDir(QCoreApplication::applicationDirPath()).filesystemPath();
        const auto portableRoot = portable::rootFromVersionDirectory(player);
        return resolveGameSubPaths(player, portableRoot, traditionalChinese);
    }

    void startWorker() {
        const auto paths = currentPaths();
        const QDir root(paths.runtimeRoot);
        const auto python = root.absoluteFilePath(QStringLiteral("runtime/python.exe"));
        const auto database = QString::fromStdWString(paths.database.wstring());
        const auto config = root.absoluteFilePath(QStringLiteral("engine.json"));
        if (!QFileInfo(python).isFile() || !QFileInfo(database).isFile() || !QFileInfo(config).isFile()) {
            fail(q.tr("电台/播客字幕未就绪：请检查 GameSub 文件夹中的运行时、字幕库和 engine.json"));
            return;
        }
        auto environment = QProcessEnvironment::systemEnvironment();
        // Keep the recognition process from oversubscribing cores needed by playback.
        environment.insert(QStringLiteral("OPENBLAS_NUM_THREADS"), QStringLiteral("1"));
        environment.insert(QStringLiteral("OMP_NUM_THREADS"), QStringLiteral("1"));
        process.setProcessEnvironment(environment);
        process.setWorkingDirectory(root.absolutePath());
        log::info("gamesub", "caption library=" + QFileInfo(database).fileName().toStdString());
        stdoutLines.clear();
        stderrTail.clear();
        ready = false;
        startupMs = -1;
        resetPending = true;
        configPending = true;
        gapPending = waitingForGap = false;
        inFlightBytes = 0;
        startedAtMs = clock.elapsed();
        process.start(python, {QStringLiteral("-X"), QStringLiteral("utf8"), QStringLiteral("-u"),
            QStringLiteral("-m"), QStringLiteral("gamesub"), QStringLiteral("--db"), database,
            QStringLiteral("--config"), config, QStringLiteral("veyra-worker")});
    }

    void quitWorker() {
        if (process.state() != QProcess::Running) return;
        const auto data = asr::frame(asr::FrameType::Quit, epoch, 0);
        process.write(data);
        process.closeWriteChannel();
    }

    void stopWorker() {
        ready = false;
        if (process.state() == QProcess::NotRunning || stopping) return;
        stopping = true;
        stopAtMs = clock.elapsed();
        quitWorker();
    }

    void fail(QString message) {
        if (failed) return;
        failed = true;
        enabled = false; // Release the supplemental caption slot; ordinary live captions can resume.
        log::warn("gamesub", message.toStdString());
        detachTap();
        resetStream();
        stopWorker();
        setStatus(std::move(message));
    }

    void attachTap() {
        if (tap) return;
        tap = std::make_shared<asr::AudioTap>();
        sink::addRecordingAudioSink(tap);
        lastPcmAtMs = clock.elapsed();
    }

    void detachTap() {
        if (!tap) return;
        sink::removeRecordingAudioSink(tap.get());
        tap.reset();
    }

    void setStatus(QString value) {
        if (status == value) return;
        status = std::move(value);
        emit q.changed();
    }

    void setWaitingStatus() {
        setStatus(active ? q.tr("正在等待 Veyra 音频…") : q.tr("播放或连接片源后开始匹配"));
    }

    void setCaption(QString original, QString translation, QString id, qint64 untilUs, GameSubSource kind = GameSubSource::Unknown) {
        expiresUs = untilUs;
        if (source == original && translated == translation && audioId == id && captionKind == kind) return;
        source = std::move(original);
        translated = std::move(translation);
        audioId = std::move(id);
        captionKind = kind;
        emit q.changed();
    }

    void resetHistory() {
        resampler.reset();
        renderer = nullptr;
        lastAudioEndUs = 0;
        setCaption({}, {}, {}, 0);
    }

    void resetStream() {
        ++epoch;
        resetPending = true;
        configPending = true;
        gapPending = waitingForGap = false;
        resetHistory();
    }

    void invalidateGap() {
        if (waitingForGap) {
            // A second discontinuity before the first gap acknowledgement must
            // not allow the old acknowledgement to unlock new results.
            resetStream();
            return;
        }
        resetHistory();
        if (!resetPending) gapPending = waitingForGap = true;
    }

    bool writeFrame(asr::FrameType type, qint64 playoutUs, QByteArrayView payload = {}) {
        const auto data = asr::frame(type, epoch, playoutUs, payload);
        if (!data.isEmpty() && process.write(data) == data.size()) return true;
        fail(q.tr("无法将音频送入电台/播客字幕进程"));
        return false;
    }

    bool sendMarker() {
        if (resetPending || gapPending) {
            if (process.bytesToWrite() > maxPipeBytes - qint64(sizeof(asr::FrameHeader))) return false;
            const auto type = resetPending ? asr::FrameType::Reset : asr::FrameType::Gap;
            if (!writeFrame(type, 0)) return false;
            resetPending = gapPending = false;
        }
        if (configPending || appearancePending) {
            QJsonObject cfg{{QStringLiteral("offset_ms"), offsetMs},
                            {QStringLiteral("caption_size"), appearance.size},
                            {QStringLiteral("caption_position"), static_cast<int>(appearance.position)}};
            if (!radioLabel.isEmpty()) cfg.insert(QStringLiteral("radio_label"), radioLabel);
            if (!podcastLabel.isEmpty()) cfg.insert(QStringLiteral("podcast_label"), podcastLabel);
            const auto body = QJsonDocument(cfg).toJson(QJsonDocument::Compact);
            if (process.bytesToWrite() > maxPipeBytes - qint64(sizeof(asr::FrameHeader)) - body.size()) return false;
            if (!writeFrame(asr::FrameType::Config, 0, body)) return false;
            configPending = appearancePending = false;
        }
        return true;
    }

    void tick() {
        const auto now = clock.elapsed();
        if (stopping) {
            if (process.state() == QProcess::NotRunning) stopping = false;
            else {
                if (now - stopAtMs >= stopTimeoutMs) process.kill(); // Only this controller's child.
                return;
            }
        }
        if (!enabled || failed) {
            timer.stop();
            return;
        }
        if (process.state() == QProcess::NotRunning) {
            startWorker();
            return;
        }
        if (!ready) {
            if (now - startedAtMs >= GameSubController::workerStartupTimeoutMs) {
                log::warn("gamesub", "caption worker ready timeout startup_ms=" + std::to_string(now - startedAtMs));
                fail(q.tr("电台/播客字幕库加载超时"));
            }
            return;
        }
        if (inFlightBytes && now - lastCreditAtMs >= creditTimeoutMs) {
            fail(q.tr("字幕进程未能及时处理音频，已停止匹配"));
            return;
        }
        if (expiresUs && sink::recordingClockUs() >= expiresUs) setCaption({}, {}, {}, 0);
        if (!active) {
            sendMarker();
            return;
        }
        attachTap();
        if (tap->takeDrops()) {
            // Discard the whole old ring when the consumer could not keep up;
            // the renderer resumes writing into a fresh bounded queue.
            detachTap();
            attachTap();
            invalidateGap();
        }
        if (!sendMarker()) return;

        asr::AudioTap::Block block;
        bool discardedOld = false;
        for (int i = 0; i < 12 && inFlightBytes + maxPcmBlockBytes <= asr::audioCreditBytes &&
             process.bytesToWrite() <= maxPipeBytes - maxPcmBlockBytes - qint64(sizeof(asr::FrameHeader)) &&
             tap->pop(block); ++i) {
            if (sink::recordingClockUs() - block.playoutUs > asr::maxAudioAgeUs) {
                if (!discardedOld) invalidateGap();
                discardedOld = true;
                continue;
            }
            if (renderer && (renderer != block.renderer || format != block.format)) resetStream();
            else if (lastAudioEndUs && std::abs(block.playoutUs - lastAudioEndUs) > discontinuityUs) invalidateGap();
            if (!sendMarker()) return;
            renderer = block.renderer;
            format = block.format;
            lastAudioEndUs = block.playoutUs + qint64(block.frames) * 1000000 / asr::inputRate;
            lastPcmAtMs = now;
            if (!resampler.convert(block, samples)) {
                fail(q.tr("字幕音频重采样失败"));
                return;
            }
            if (samples.empty()) continue;
            const QByteArrayView payload(reinterpret_cast<const char*>(samples.data()),
                                         qsizetype(samples.size() * sizeof(float)));
            if (payload.size() > maxPcmBlockBytes) {
                fail(q.tr("字幕音频块超过大小限制"));
                return;
            }
            if (!inFlightBytes) lastCreditAtMs = now;
            inFlightBytes += uint32_t(payload.size());
            // The audio tap supplies the compensated playout time. Only the
            // user's subtitle trim is sent separately, in Config.
            if (!writeFrame(asr::FrameType::Audio, block.playoutUs, payload)) return;
        }
        if (renderer && now - lastPcmAtMs >= audioIdleMs) invalidateGap();
        if (now - lastPcmAtMs >= idleNoticeMs)
            setStatus(q.tr("当前片源没有可匹配的 PCM 音频"));
        else if (renderer) setStatus(q.tr("正在匹配 Veyra 音频…"));
    }

    void readError() {
        stderrTail += process.readAllStandardError();
        if (stderrTail.size() > maxStderrBytes) stderrTail = stderrTail.last(maxStderrBytes);
    }

    void readOutput() {
        auto bytes = process.readAllStandardOutput();
        if (!enabled || stopping || failed || bytes.isEmpty()) return;
        stdoutLines += bytes;
        if (stdoutLines.size() > maxOutputBytes) {
            fail(q.tr("字幕进程返回的数据超过大小限制"));
            return;
        }
        for (qsizetype end; (end = stdoutLines.indexOf('\n')) >= 0;) {
            const auto line = stdoutLines.first(end).trimmed();
            stdoutLines.remove(0, end + 1);
            if (line.isEmpty()) continue;
            const auto doc = QJsonDocument::fromJson(line);
            if (!doc.isObject()) {
                fail(q.tr("无法读取字幕进程返回的数据"));
                return;
            }
            const auto event = doc.object();
            const auto type = event.value("event").toString();
            if (type == QLatin1String("error")) {
                fail(q.tr("电台/播客字幕：%1").arg(event.value("message").toString().simplified().left(240)));
                return;
            }
            if (type == QLatin1String("ready") && !ready) {
                ready = true;
                startupMs = clock.elapsed() - startedAtMs;
                if (active) attachTap();
                setWaitingStatus();
                log::info("gamesub", "caption worker ready startup_ms=" + std::to_string(startupMs));
                continue;
            }
            if (type == QLatin1String("credit")) {
                const auto consumed = event.value("bytes").toInteger();
                if (consumed <= 0 || consumed > inFlightBytes) {
                    fail(q.tr("字幕进程返回了无效的音频确认"));
                    return;
                }
                inFlightBytes -= uint32_t(consumed);
                lastCreditAtMs = clock.elapsed();
                continue;
            }
            if (type != QLatin1String("caption") || !ready || !active ||
                event.value("epoch").toInteger() != qint64(epoch)) continue;
            if (waitingForGap) {
                if (gapPending || event.value("reason").toString() != QLatin1String("gap")) continue;
                waitingForGap = false;
            }
            // All results, including queued cues for an older offset, share
            // this playback epoch. The worker echoes the offset it used.
            if (configPending || event.value("offset_ms").toInteger(gameSubOffsetLimitMs + 1) != offsetMs) continue;
            const auto original = event.value("source").toString();
            const auto translation = event.value("translation").toString();
            const auto untilUs = event.value("valid_until_us").toInteger();
            if ((original.isEmpty() && translation.isEmpty()) || untilUs <= sink::recordingClockUs())
                setCaption({}, {}, {}, 0);
            else {
                const auto kind = event.value("source_kind").toString();
                setCaption(original, translation, event.value("audio_id").toString(), untilUs,
                           kind == QLatin1String("radio") ? GameSubSource::Radio :
                           kind == QLatin1String("podcast") ? GameSubSource::Podcast : GameSubSource::Unknown);
            }
        }
    }

    GameSubController& q;
    QProcess process;
    QTimer timer;
    QElapsedTimer clock;
    QByteArray stdoutLines, stderrTail;
    QString source, translated, audioId, status;
    QString radioLabel, podcastLabel;
    GameSubSource captionKind = GameSubSource::Unknown;
    bool enabled = false, active = false, ready = false, stopping = false, failed = false;
    bool traditionalChinese = false;
    bool resetPending = true, gapPending = false, waitingForGap = false;
    bool configPending = true;
    bool appearancePending = false;  // Browser presentation changes do not invalidate pending matches.
    GameSubAppearance appearance;
    int offsetMs = 0;
    quint64 sessionId = 0, epoch = 1;
    qint64 expiresUs = 0, startedAtMs = 0, startupMs = -1, stopAtMs = 0, lastCreditAtMs = 0;
    qint64 lastAudioEndUs = 0, lastPcmAtMs = 0;
    uint32_t inFlightBytes = 0;
    const void* renderer = nullptr;
    sink::AudioFormat format;
    std::shared_ptr<asr::AudioTap> tap;
    asr::Resampler resampler;
    std::vector<float> samples;
};

GameSubController::GameSubController(QObject* parent) : QObject(parent), impl_(std::make_unique<Impl>(*this)) {}
GameSubController::~GameSubController() = default;
void GameSubController::setEnabled(bool enabled) { impl_->setEnabled(enabled); }
void GameSubController::setTraditionalChinese(bool value) { impl_->setTraditionalChinese(value); }
void GameSubController::setSourceLabels(QString radioLabel, QString podcastLabel) {
    impl_->setSourceLabels(std::move(radioLabel), std::move(podcastLabel));
}
void GameSubController::setOffsetMs(int offsetMs) { impl_->setOffsetMs(offsetMs); }
void GameSubController::setAppearance(GameSubAppearance appearance) {
    if (impl_->appearance == appearance) return;
    impl_->appearance = appearance;
    impl_->appearancePending = true;
}
void GameSubController::setPlaybackActive(bool active, quint64 sessionId) { impl_->setPlaybackActive(active, sessionId); }
bool GameSubController::enabled() const { return impl_->enabled; }
QString GameSubController::sourceText() const { return impl_->source; }
QString GameSubController::translatedText() const { return impl_->translated; }
GameSubSource GameSubController::captionSource() const { return impl_->captionKind; }
QString GameSubController::audioId() const { return impl_->audioId; }
QString GameSubController::statusText() const { return impl_->status; }
QString GameSubController::directory() const {
    return QDir::toNativeSeparators(QString::fromStdWString(impl_->currentPaths().userRoot.wstring()));
}
QString GameSubController::databaseName() const {
    const auto db = impl_->currentPaths().database;
    return db.empty() ? QString{} : QString::fromStdWString(db.filename().wstring());
}
qint64 GameSubController::workerStartupMs() const { return impl_->startupMs; }
bool GameSubController::hasFailed() const { return impl_->failed; }

}
