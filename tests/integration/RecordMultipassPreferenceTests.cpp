#include "veyra/Log.h"
#include "veyra/engine/EngineController.h"
#include "veyra/gfx/GpuSchedulingPriority.h"
#include "veyra/ui/QmlPlayerBridge.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>
#include <filesystem>
#include <memory>

namespace {
int checks = 0, failures = 0;
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) ++failures;
    std::printf("%s: %s\n", condition ? "PASS" : "FAIL", message);
}
QJsonObject readPrefs(const QString& directory) {
    QFile file(directory + "/qml-preferences.v1.json");
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}
QString readLog(const QString& path) {
    veyra::Logger::instance().flush();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(file.readAll());
}
}

// 设置 → 播放 → 二次编码 writes recordMultipass. The key has to round-trip
// through the same preference file the bridge reloads, without moving bitrate,
// frame-rate, or encoder defaults.
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (argc != 2) return 2;
    const QString root = app.arguments().at(1);
    if (!QDir::isAbsolutePath(root) || QFile::exists(root) || !QDir().mkpath(root)) return 2;
    const QString profile = root + "/profile";
    const QString logPath = root + "/bridge.log";
    if (!veyra::Logger::instance().openFile(logPath.toStdWString(), false)) return 2;

    auto engine = std::make_unique<veyra::engine::EngineController>();
    auto makeBridge = [&](const QString& directory) {
        return std::make_unique<veyra::ui::QmlPlayerBridge>(*engine, std::filesystem::path(directory.toStdWString()));
    };
    using veyra::gfx::GpuPriority;
    const auto checkPriority = [](const veyra::ui::QmlPlayerBridge& bridge, const QString& mode,
                                  GpuPriority requested, bool automatic, const char* message) {
        const auto status = veyra::gfx::gpuPriorityStatus();
        check(bridge.property("gpuPriorityMode").toString() == mode &&
              status.requested == requested && status.automatic == automatic, message);
    };

    {
        auto bridge = makeBridge(profile);
        checkPriority(*bridge, QStringLiteral("realtime"), GpuPriority::Realtime, false,
                      "fresh profile selects and requests Realtime");
        check(!bridge->preferences().contains(QStringLiteral("recordMultipass")), "fresh profile leaves two-pass unset");
        check(bridge->recordingBitrateMbps() == 0 && bridge->recordingFpsLimit() == 0 && !bridge->recordingHevc(),
              "bitrate, fps, and encoder defaults stay automatic H.264");
        check(!bridge->replayEnabled(), "replay stays off");
        check(!bridge->setPreference(QStringLiteral("recordMultipass"), 3), "3 is outside 0..2");
        check(!bridge->setPreference(QStringLiteral("recordMultipass"), -1), "negative two-pass is refused");
        check(!bridge->setPreference(QStringLiteral("recordMultipass"), QStringLiteral("quarter")), "a label is not a mode");
        check(!bridge->preferences().contains(QStringLiteral("recordMultipass")), "refused values are not stored");
        check(!readLog(logPath).contains(QStringLiteral("recordMultipass=")), "refused values write no ui-prefs line");

        const int replayLogs = readLog(logPath).count(QStringLiteral("[ui-replay]"));
        check(bridge->setPreference(QStringLiteral("recordMultipass"), 1), "quarter-resolution two-pass is stored");
        check(readLog(logPath).count(QStringLiteral("[ui-replay]")) > replayLogs, "saving two-pass re-arms replay with the recording options");
        check(bridge->preferences().value(QStringLiteral("recordMultipass")).toInt() == 1, "memory reads the stored mode back");
        check(readPrefs(profile).value(QStringLiteral("recordMultipass")).toInt() == 1, "preference file reads the stored mode back");
        check(readLog(logPath).contains(QStringLiteral("[ui-prefs] recordMultipass=1")), "accepted mode is logged");
        check(bridge->recordingBitrateMbps() == 0 && bridge->recordingFpsLimit() == 0 && !bridge->recordingHevc() && !bridge->replayEnabled(),
              "storing two-pass does not change recording or replay defaults");

        check(bridge->setPreference(QStringLiteral("recordMultipass"), 2.0), "QML number 2 stores the full-resolution pass");
        check(bridge->setPreference("recordPsychoAq", true), "recording adaptive quantization is a writable option");
        check(bridge->setPreference("nrStudioPinned", true) &&
              bridge->setPreference("nrStudioWidth", 1240) && bridge->setPreference("nrStudioHeight", 820) &&
              !bridge->setPreference("nrStudioWidth", 759) && !bridge->setPreference("nrStudioHeight", 1401),
              "NR tuning window accepts valid sizes and preserves them after invalid edits");
        check(bridge->preferences().value(QStringLiteral("recordMultipass")).toInt() == 2, "full-resolution mode is current");
        check(!bridge->setPreference(QStringLiteral("notARecordingKey"), 1), "unknown keys stay refused");
        check(bridge->preferences().value(QStringLiteral("recordMultipass")).toInt() == 2, "a refused key leaves the stored mode");
    }
    {
        auto bridge = makeBridge(profile);
        check(bridge->preferences().value(QStringLiteral("recordMultipass")).toInt() == 2, "reloaded profile keeps full-resolution two-pass");
        const auto saved = bridge->preferences();
        check(saved.value("recordPsychoAq").toBool() && bridge->setPreference("recordPsychoAq", false) &&
              !readPrefs(profile).value("recordPsychoAq").toBool(true), "recording AQ survives restart and can be switched off");
        check(saved.value("nrStudioPinned").toBool() && saved.value("nrStudioWidth").toInt() == 1240 &&
              saved.value("nrStudioHeight").toInt() == 820, "NR tuning window size and pin survive restart");
        check(bridge->setPreference(QStringLiteral("recordMultipass"), 0), "off is stored again");
        check(bridge->preferences().value(QStringLiteral("recordMultipass")).toInt() == 0, "off reads back as 0");
        check(readPrefs(profile).value(QStringLiteral("recordMultipass")).toInt() == 0, "preference file reads off back as 0");
        check(bridge->recordingBitrateMbps() == 0 && bridge->recordingFpsLimit() == 0 && !bridge->recordingHevc() && !bridge->replayEnabled(),
              "turning two-pass off leaves the other recording defaults");
    }
    // HDR screenshot mode preference (AutoSdr "sdr" default, "both", "hdr", invalid rejection, restart persistence).
    {
        auto bridge = makeBridge(profile);
        check(bridge->hdrScreenshotMode() == QStringLiteral("sdr"), "fresh profile defaults hdrScreenshotMode to sdr");
        check(!bridge->setPreference(QStringLiteral("hdrScreenshotMode"), QStringLiteral("avif")), "invalid hdrScreenshotMode is refused");
        check(bridge->hdrScreenshotMode() == QStringLiteral("sdr"), "refused hdrScreenshotMode preserves default");
        check(bridge->setPreference(QStringLiteral("hdrScreenshotMode"), QStringLiteral("both")), "both mode is accepted");
        check(bridge->hdrScreenshotMode() == QStringLiteral("both"), "memory reads both mode back");
        check(readPrefs(profile).value(QStringLiteral("hdrScreenshotMode")).toString() == QStringLiteral("both"), "preference file stores both mode");
    }
    {
        auto bridge = makeBridge(profile);
        check(bridge->hdrScreenshotMode() == QStringLiteral("both"), "reloaded profile preserves both hdrScreenshotMode");
        check(bridge->setPreference(QStringLiteral("hdrScreenshotMode"), QStringLiteral("hdr")), "hdr-only mode is accepted");
        check(bridge->hdrScreenshotMode() == QStringLiteral("hdr"), "memory reads hdr-only mode back");
        check(bridge->setPreference(QStringLiteral("hdrScreenshotMode"), QStringLiteral("sdr")), "auto-sdr mode restores cleanly");
        check(bridge->hdrScreenshotMode() == QStringLiteral("sdr"), "memory reads sdr mode back");
    }
    const auto gpuPriorityKey = QStringLiteral("gpuPriority");
    {
        auto bridge = makeBridge(profile);
        check(!readPrefs(profile).contains(gpuPriorityKey), "saving unrelated preferences leaves GPU priority unset");
        checkPriority(*bridge, QStringLiteral("realtime"), GpuPriority::Realtime, false,
                      "existing profile without GPU priority requests Realtime");
        bridge->setPresentationFullscreen(true);
        bridge->setPresentationFullscreen(false);
        checkPriority(*bridge, QStringLiteral("realtime"), GpuPriority::Realtime, false,
                      "default Realtime survives leaving fullscreen");
        check(!bridge->setPreference(gpuPriorityKey, QStringLiteral("invalid")), "invalid GPU priority is refused");
    }
    const struct {
        const char* mode;
        GpuPriority requested;
        bool automatic;
    } savedModes[] = {{"auto", GpuPriority::High, true}, {"normal", GpuPriority::Normal, false},
                      {"high", GpuPriority::High, false}, {"realtime", GpuPriority::Realtime, false}};
    for (const auto& entry : savedModes) {
        const auto mode = QString::fromLatin1(entry.mode);
        {
            auto bridge = makeBridge(profile);
            check(bridge->setPreference(gpuPriorityKey, mode) && readPrefs(profile).value(gpuPriorityKey) == mode,
                  "GPU priority selection is saved");
            checkPriority(*bridge, mode, entry.requested, entry.automatic, "GPU priority selection is applied");
        }
        auto bridge = makeBridge(profile);
        checkPriority(*bridge, mode, entry.requested, entry.automatic, "saved GPU priority survives restart");
        if (entry.automatic) {
            bridge->setPresentationFullscreen(true);
            checkPriority(*bridge, mode, GpuPriority::Realtime, true, "saved Auto requests Realtime in fullscreen");
            bridge->setPresentationFullscreen(false);
            checkPriority(*bridge, mode, GpuPriority::High, true, "saved Auto requests High in a window");
        }
    }
    {
        auto prefs = readPrefs(profile);
        prefs.insert(gpuPriorityKey, QStringLiteral("invalid"));
        QFile file(profile + "/qml-preferences.v1.json");
        const auto bytes = QJsonDocument(prefs).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return 2;
        file.close();
        auto bridge = makeBridge(profile);
        checkPriority(*bridge, QStringLiteral("realtime"), GpuPriority::Realtime, false,
                      "invalid persisted GPU priority falls back to Realtime");
    }
    // fgSmooth <-> ContentRate::Capture60To30 (5) binding across toggles, presets, and restart.
    {
        using veyra::engine::ContentRate;
        const int compat60To30 = int(ContentRate::Capture60To30);
        const int fixed60To30 = int(ContentRate::Capture60To30Original);
        const int dedupOff = int(ContentRate::Transport);
        const QString smoothProfile = root + "/fg-smooth-profile";
        {
            auto bridge = makeBridge(smoothProfile);
            check(!bridge->fgSmooth() && bridge->contentRate() == dedupOff,
                  "fresh profile starts with fgSmooth off and dedup off");
            bridge->setContentRate(fixed60To30);
            check(!bridge->fgSmooth() && bridge->contentRate() == fixed60To30,
                  "selecting fixed 60->30 keeps fgSmooth off");
            bridge->setFgSmooth(true);
            check(bridge->fgSmooth() && bridge->contentRate() == compat60To30,
                  "enabling fgSmooth auto-switches contentRate to 60->30 smart compat");
            const auto saved = readPrefs(smoothProfile);
            check(saved.value(QStringLiteral("fgSmooth")).toBool() &&
                  saved.value(QStringLiteral("contentRate")).toInt() == compat60To30,
                  "enabling fgSmooth persists both fgSmooth and 60->30 smart compat");
        }
        {
            auto bridge = makeBridge(smoothProfile);
            check(bridge->fgSmooth() && bridge->contentRate() == compat60To30,
                  "reloaded profile keeps fgSmooth bound to 60->30 smart compat");
            bridge->setFgSmooth(false);
            check(!bridge->fgSmooth() && bridge->contentRate() == compat60To30,
                  "disabling fgSmooth keeps 60->30 smart compat selected");
            bridge->setFgSmooth(true);
            bridge->setContentRate(fixed60To30);
            check(!bridge->fgSmooth() && bridge->contentRate() == fixed60To30,
                  "switching contentRate away from 60->30 smart compat auto-disables fgSmooth");
            const auto saved = readPrefs(smoothProfile);
            check(!saved.value(QStringLiteral("fgSmooth")).toBool() &&
                  saved.value(QStringLiteral("contentRate")).toInt() == fixed60To30,
                  "switching contentRate persists fgSmooth=false");
            bridge->setFgSmooth(true);
            check(bridge->fgSmooth() && bridge->contentRate() == compat60To30,
                  "re-enabling fgSmooth switches back to 60->30 smart compat");
            bridge->setContentRate(dedupOff);
            check(!bridge->fgSmooth() && bridge->contentRate() == dedupOff,
                  "disabling dedup auto-disables fgSmooth");
            bridge->setFgSmooth(true);
            check(bridge->applyScenarioPreset(QStringLiteral("console30")),
                  "console30 scenario preset applies");
            check(!bridge->fgSmooth() && bridge->contentRate() == fixed60To30,
                  "scenario preset with non-compat contentRate auto-disables fgSmooth");
        }
        {
            auto prefs = readPrefs(smoothProfile);
            prefs.insert(QStringLiteral("fgSmooth"), true);
            prefs.insert(QStringLiteral("contentRate"), fixed60To30);
            QFile file(smoothProfile + "/qml-preferences.v1.json");
            const auto bytes = QJsonDocument(prefs).toJson();
            if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return 2;
            file.close();
            auto bridge = makeBridge(smoothProfile);
            check(bridge->fgSmooth() && bridge->contentRate() == compat60To30,
                  "startup reconciles persisted fgSmooth=true to 60->30 smart compat");
            check(readPrefs(smoothProfile).value(QStringLiteral("contentRate")).toInt() == compat60To30,
                  "startup reconciliation persists 60->30 smart compat");
        }
    }
    std::printf("SUMMARY: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
