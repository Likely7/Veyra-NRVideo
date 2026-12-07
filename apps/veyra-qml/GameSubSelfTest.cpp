// SPDX-License-Identifier: GPL-3.0-only
#include "GameSubSelfTest.h"
#include "../../src/ui/GameSubController.h"
#include "veyra/sink/RecordingAudioTap.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cstdio>

namespace veyra::ui {
namespace {
constexpr int rate = 48000;
constexpr int blockFrames = 480;
constexpr int frameBytes = 4;
constexpr int maxWavSeconds = 20;
constexpr qsizetype maxWavBytes = rate * frameBytes * maxWavSeconds + 4096;
constexpr int tapTimeoutMs = GameSubController::workerStartupTimeoutMs + 2000;
constexpr int selfTestTimeoutMs = tapTimeoutMs + maxWavSeconds * 1000 + 2000;

QByteArray readFixture(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxWavBytes) return {};
    const auto bytes = file.readAll();
    if (bytes.size() < 44 || bytes.first(4) != "RIFF" || bytes.sliced(8, 4) != "WAVE") return {};
    bool formatValid = false;
    QByteArray data;
    for (qsizetype at = 12; at + 8 <= bytes.size();) {
        const auto tag = bytes.sliced(at, 4);
        const auto size = qsizetype(qFromLittleEndian<quint32>(bytes.constData() + at + 4));
        at += 8;
        if (size > bytes.size() - at) return {};
        const auto* chunk = bytes.constData() + at;
        if (tag == "fmt " && size >= 16) {
            formatValid = qFromLittleEndian<quint16>(chunk) == 1 &&
                qFromLittleEndian<quint16>(chunk + 2) == 2 && qFromLittleEndian<quint32>(chunk + 4) == rate &&
                qFromLittleEndian<quint16>(chunk + 12) == frameBytes && qFromLittleEndian<quint16>(chunk + 14) == 16;
        } else if (tag == "data" && data.isEmpty()) data = bytes.sliced(at, size);
        at += size + (size % 2);
    }
    return formatValid && data.size() % frameBytes == 0 && data.size() <= rate * maxWavSeconds * frameBytes ? data : QByteArray{};
}

int writeResult(const QString& path, const QJsonObject& result, int code) {
    QSaveFile file(path);
    const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) return 3;
    return code;
}
}

int runGameSubSelfTest(int argc, char** argv) {
    // Separate from QApplication, profiles, capture devices and the graphics engine.
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    const bool testGap = args.size() == 5 && args[4] == QStringLiteral("--pcm-gap");
    if (args.size() != 4 && !testGap) {
        std::fputs("Usage: veyra_qml_ui.exe --gamesub-self-test <48 kHz stereo PCM16 WAV> <result.json> [--pcm-gap]\n", stderr);
        return 2;
    }
    QJsonObject result{{"version", VEYRA_GAMESUB_SELFTEST_VERSION},
                       {"executable", QCoreApplication::applicationFilePath()}, {"pass", false}};
    const auto fixture = readFixture(args[2]);
    if (fixture.isEmpty()) {
        result.insert("error", "Expected a nonempty 48 kHz stereo PCM16 WAV of at most 20 seconds");
        return writeResult(args[3], result, 2);
    }

    GameSubController sub;
    QTimer timer;
    timer.setTimerType(Qt::PreciseTimer);
    timer.setInterval(10);
    QElapsedTimer elapsed;
    elapsed.start();
    const auto frameCount = fixture.size() / frameBytes;
    qsizetype sent = 0, dropped = 0;
    qint64 startUs = 0;
    qint64 firstCaptionUs = 0, gapUs = 0;
    QString firstCaption;
    int renderer = 0; // An identity token; no render endpoint is opened.
    int code = 1;
    auto finish = [&](bool pass, const QString& reason) {
        timer.stop();
        result.insert("pass", pass);
        result.insert("status", sub.statusText());
        result.insert("sent_frames_48k", sent - dropped);
        result.insert("elapsed_ms", elapsed.elapsed());
        if (!reason.isEmpty()) {
            result.insert("error", reason);
            result.insert("enabled_after_failure", sub.enabled());
        }
        sub.setEnabled(false);
        code = writeResult(args[3], result, pass ? 0 : 1);
        app.quit();
    };

    QObject::connect(&timer, &QTimer::timeout, &app, [&] {
        const auto now = sink::recordingClockUs();
        const auto original = sub.sourceText();
        const auto translated = sub.translatedText();
        const auto music = sub.music();
        const bool hasLyric = music.value("visible").toBool() && music.value("currentIndex", -1).toInt() >= 0;
        if (testGap) {
            if (!firstCaptionUs && !original.isEmpty()) {
                firstCaptionUs = now;
                firstCaption = original;
                result.insert("first_caption_ms", (now - startUs) / 1000);
            }
            if (firstCaptionUs && (!gapUs || now < gapUs + 1200000) && original != firstCaption) {
                result.insert("first_caption_visible_ms", (now - firstCaptionUs) / 1000);
                finish(false, QStringLiteral("The first caption disappeared before its cue end"));
                return;
            }
        }
        const bool matched = !original.isEmpty() || !translated.isEmpty() || hasLyric;
        const bool recovered = gapUs && !original.isEmpty() && original != firstCaption;
        if (testGap ? recovered : matched) {
            if (testGap) {
                result.insert("pcm_gap_survived_and_recognized_next_cue", true);
                result.insert("next_caption_ms", (now - startUs) / 1000);
            }
            result.insert("audio_id", sub.audioId());
            result.insert("original_chars", original.size());
            result.insert("translation_chars", translated.size());
            if (hasLyric) result.insert("music", QJsonObject::fromVariantMap(music));
            result.insert("pcm_before_caption_ms", qint64(sent - dropped) * 1000 / rate);
            sub.setPlaybackActive(false, 1);
            const bool cleared = sub.sourceText().isEmpty() && sub.translatedText().isEmpty()
                && sub.music().isEmpty()
                && !sink::recordingAudioActive();
            result.insert("pause_clears_and_detaches", cleared);
            finish(cleared, cleared ? QString{} : QStringLiteral("Pause did not clear and detach"));
            return;
        }
        auto sink = sink::recordingAudioSink();
        if (!sink) {
            if (sub.hasFailed() || elapsed.elapsed() >= tapTimeoutMs || sent)
                finish(false, QStringLiteral("GameSub audio tap unavailable"));
            return;
        }
        if (!startUs) {
            startUs = now;
            result.insert("tap_started", true);
            result.insert("worker_ready_ms", sub.workerStartupMs());
        }
        if (sent >= frameCount) {
            if (now >= startUs + qint64(frameCount) * 1000000 / rate + 1000000)
                finish(false, testGap ? QStringLiteral("No new caption after the gap")
                                      : QStringLiteral("No caption matched this fixture"));
            return;
        }
        std::array<float, blockFrames * 2> pcm;
        for (int burst = 0; burst < 5 && sent < frameCount; ++burst) {
            const qint64 stamp = startUs + qint64(sent) * 1000000 / rate;
            if (stamp > now) break;
            if (testGap && firstCaptionUs && !gapUs && stamp >= firstCaptionUs + 1200000) {
                // Drop samples without rewriting timestamps. Both sides see a
                // real gap, and the rest of the source can still be recognized.
                constexpr int gapMs = 220;
                dropped = std::min(frameCount - sent, qsizetype(rate * gapMs / 1000));
                sent += dropped;
                gapUs = stamp;
                result.insert("pcm_gap_ms", gapMs);
                break;
            }
            const auto frames = std::min<qsizetype>(blockFrames, frameCount - sent);
            const auto* samples = fixture.constData() + sent * frameBytes;
            for (qsizetype i = 0; i < frames * 2; ++i)
                pcm[i] = qFromLittleEndian<qint16>(samples + i * 2) / 32768.0f;
            sink->renderedPcm(pcm.data(), size_t(frames), sink::AudioFormat{}, stamp, &renderer);
            sent += frames;
        }
    });
    QTimer::singleShot(selfTestTimeoutMs, &app, [&] { finish(false, QStringLiteral("GameSub self-test timed out")); });
    sub.setEnabled(true);
    sub.setPlaybackActive(true, 1);
    timer.start();
    app.exec();
    return code;
}
}
