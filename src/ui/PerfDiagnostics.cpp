// SPDX-License-Identifier: GPL-3.0-only
// Performance diagnostics session: see include/veyra/ui/PerfDiagnostics.h and docs/PERF_DIAGNOSTICS.md.
#include "veyra/ui/PerfDiagnostics.h"
#include "PerfDiagnosticsSystem.h"
#include "veyra/Log.h"
#include "veyra/diagnostics/DiagnosticTrace.h"
#include "veyra/ui/UiLanguage.h"
#include <windows.h>
#include <shellapi.h>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QMetaProperty>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>

namespace veyra::ui {
namespace {
std::atomic<bool> g_cancelWorker{false};
std::atomic<HANDLE> g_workerChild{nullptr};

QString analyzerExe() { return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("veyra_frame_analyzer.exe")); }

std::wstring quoted(const QString& text) { return L"\"" + QDir::toNativeSeparators(text).toStdWString() + L"\""; }

// Runs a child with only its log file inherited; returns the exit code or -1.
int runChild(const QString& exe, const std::wstring& arguments, const QString& workingDir, const QString& logPath,
             DWORD timeoutMs, DWORD priorityClass) {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    const HANDLE log = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(logPath).utf16()), FILE_APPEND_DATA,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (log == INVALID_HANDLE_VALUE) return -1;
    SIZE_T attributeBytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeBytes);
    std::vector<BYTE> attributeBuffer(attributeBytes);
    auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeBuffer.data());
    HANDLE handles[1] = {log};
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attributeBytes) ||
        !UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof(handles), nullptr, nullptr)) {
        CloseHandle(log);
        return -1;
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdOutput = log;
    startup.StartupInfo.hStdError = log;
    std::wstring command = quoted(exe) + L" " + arguments;
    PROCESS_INFORMATION process{};
    const std::wstring cwd = QDir::toNativeSeparators(workingDir).toStdWString();
    const BOOL created = CreateProcessW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(exe).utf16()), command.data(),
                                        nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | priorityClass,
                                        nullptr, cwd.empty() ? nullptr : cwd.c_str(), &startup.StartupInfo, &process);
    DeleteProcThreadAttributeList(attributes);
    CloseHandle(log);
    if (!created) return -1;
    CloseHandle(process.hThread);
    g_workerChild = process.hProcess;
    DWORD waited = 0, wait = WAIT_TIMEOUT;
    while (waited < timeoutMs) {
        wait = WaitForSingleObject(process.hProcess, 250);
        if (wait != WAIT_TIMEOUT || g_cancelWorker) break;
        waited += 250;
    }
    if (wait != WAIT_OBJECT_0) { TerminateProcess(process.hProcess, 124); WaitForSingleObject(process.hProcess, 3000); }
    DWORD code = DWORD(-1);
    GetExitCodeProcess(process.hProcess, &code);
    g_workerChild = nullptr;
    CloseHandle(process.hProcess);
    return wait == WAIT_OBJECT_0 ? int(code) : -1;
}

bool sensitiveName(const QString& name) {
    // camelCase words: remotePlayPin -> remote play pin
    static const QRegularExpression split(QStringLiteral("(?<=[a-z0-9])(?=[A-Z])"));
    static const QSet<QString> words = {QStringLiteral("pin"), QStringLiteral("host"), QStringLiteral("account"), QStringLiteral("token"),
        QStringLiteral("password"), QStringLiteral("secret"), QStringLiteral("credential"), QStringLiteral("email"), QStringLiteral("serial"),
        QStringLiteral("address"), QStringLiteral("ip"), QStringLiteral("mac"), QStringLiteral("psn"), QStringLiteral("regist"),
        QStringLiteral("registration"), QStringLiteral("cookie"), QStringLiteral("code"), QStringLiteral("url"), QStringLiteral("login")};
    for (const auto& word : name.split(split)) if (words.contains(word.toLower())) return true;
    return false;
}

QJsonValue simpleValue(const QVariant& value) {
    switch (value.metaType().id()) {
    case QMetaType::Bool: return value.toBool();
    case QMetaType::Int: case QMetaType::UInt: case QMetaType::LongLong: case QMetaType::ULongLong:
        return double(value.toLongLong());
    case QMetaType::Double: case QMetaType::Float: return value.toDouble();
    case QMetaType::QString: {
        const QString text = value.toString();
        return text.size() > 400 ? perfdiag::redactText(text.left(400)) + QStringLiteral("…") : perfdiag::redactText(text);
    }
    default: return QJsonValue(QJsonValue::Undefined);
    }
}

QString causeText(const QString& id) {
    if (id == QLatin1String("input")) return PerfDiagnostics::tr("Input gap (capture or decoding did not deliver a new frame on time)");
    if (id == QLatin1String("engine")) return PerfDiagnostics::tr("Engine queue (CPU-side processing late)");
    if (id == QLatin1String("gpu")) return PerfDiagnostics::tr("GPU processing ran late");
    if (id == QLatin1String("present")) return PerfDiagnostics::tr("Present call blocked (driver, system or overlay)");
    if (id == QLatin1String("pacing")) return PerfDiagnostics::tr("Pacing wait");
    if (id == QLatin1String("discard")) return PerfDiagnostics::tr("Generated frames skipped or discarded (frame generation fell behind)");
    if (id == QLatin1String("reset")) return PerfDiagnostics::tr("Rebuild (setting change, switch or seek)");
    return PerfDiagnostics::tr("Not attributed");
}

QString formatCompactNumber(double value, int maxDecimals) {
    if (std::abs(value - std::round(value)) < 0.05) return QString::number(std::round(value), 'f', 0);
    return QString::number(value, 'f', maxDecimals);
}

QVariantMap buildScanoutSummary(const QJsonObject& scanout, bool noFrames) {
    if (scanout.isEmpty() || noFrames) return {};
    using P = PerfDiagnostics;
    const bool rawHasData = scanout.value(QStringLiteral("hasData")).toBool();
    const bool supported = scanout.value(QStringLiteral("supported")).toBool();
    const QString unsupportedReason = scanout.value(QStringLiteral("unsupportedReason")).toString();
    const bool hasData = rawHasData || (!supported && (unsupportedReason == QLatin1String("tearing") ||
                                                       unsupportedReason == QLatin1String("xess")));
    if (!hasData) return {};

    const double fpsMean = scanout.value(QStringLiteral("fpsMean")).toDouble(-1.0);
    const double low1FpsP50 = scanout.value(QStringLiteral("low1FpsP50")).toDouble(-1.0);
    const double low1FpsMin = scanout.value(QStringLiteral("low1FpsMin")).toDouble(-1.0);
    const qint64 dropsTotal = scanout.value(QStringLiteral("dropsTotal")).toInteger(0);
    const qint64 drops = scanout.contains(QStringLiteral("dropsSteady"))
        ? scanout.value(QStringLiteral("dropsSteady")).toInteger(0) : dropsTotal;
    const double dropsPerMinute = scanout.value(QStringLiteral("dropsPerMinute")).toDouble(0.0);
    const qint64 repeatsTotal = scanout.value(QStringLiteral("repeatsTotal")).toInteger(0);
    const qint64 repeats = scanout.contains(QStringLiteral("repeatsSteady"))
        ? scanout.value(QStringLiteral("repeatsSteady")).toInteger(0) : repeatsTotal;
    const qint64 multiRepeats = scanout.value(QStringLiteral("multiRepeatsSteady")).toInteger(0);
    const double refreshHz = scanout.value(QStringLiteral("refreshHz")).toDouble(0.0);
    const bool composed = scanout.value(QStringLiteral("composed")).toBool();
    const bool displayLockActive = scanout.value(QStringLiteral("displayLockActive")).toBool();
    const bool lowRefreshTarget = scanout.value(QStringLiteral("lowRefreshTarget")).toBool();

    QString verdict = scanout.value(QStringLiteral("verdict")).toString();
    if (!supported) {
        verdict = QStringLiteral("unsupported");
    } else if (verdict != QLatin1String("pass") && verdict != QLatin1String("warn") &&
               verdict != QLatin1String("fail") && verdict != QLatin1String("inconclusive") &&
               verdict != QLatin1String("unsupported")) {
        verdict = QStringLiteral("pass");
    }

    QString verdictText;
    if (verdict == QLatin1String("pass")) {
        verdictText = P::tr("Pass · No drops");
    } else if (verdict == QLatin1String("warn")) {
        verdictText = drops > 0 ? P::tr("Scanout drops") : P::tr("Scanout pacing unstable");
    } else if (verdict == QLatin1String("fail")) {
        verdictText = drops > 0 ? P::tr("Scanout drops detected") : P::tr("Scanout degraded");
    } else {
        verdictText = P::tr("Not measured");
    }

    QString metricsText;
    QString detail;
    if (supported) {
        const QString fpsText = fpsMean > 0.0 ? QString::number(fpsMean, 'f', 1) : QStringLiteral("—");
        const QString low1Text = low1FpsP50 > 0.0 ? QString::number(low1FpsP50, 'f', 1) : QStringLiteral("—");
        metricsText = P::tr("Display %1 fps · 1% low %2 · Drops %3 · Repeats %4")
                          .arg(fpsText)
                          .arg(low1Text)
                          .arg(scanout.value(QStringLiteral("dropsSteady")).isNull() ? QStringLiteral("—") : QString::number(drops))
                          .arg(scanout.value(QStringLiteral("repeatsSteady")).isNull() ? QStringLiteral("—") : QString::number(repeats));
        if (composed && drops > 0) {
            detail = P::tr("System composition detected · Fullscreen avoids dropped frames");
        } else if (displayLockActive && refreshHz > 0.0) {
            detail = P::tr("%1 Hz fixed refresh · Display lock active").arg(formatCompactNumber(refreshHz, 2));
        } else if (displayLockActive) {
            detail = P::tr("Fixed-refresh display lock active");
        } else if (multiRepeats > 0) {
            detail = P::tr("Stalls repeating ≥3 refreshes: %1").arg(multiRepeats);
        }
    } else if (unsupportedReason == QLatin1String("tearing")) {
        detail = P::tr("True display scanout cannot be measured in Allow tearing mode");
    } else if (unsupportedReason == QLatin1String("xess")) {
        detail = P::tr("True display scanout cannot be measured in XeSS mode");
    } else {
        detail = P::tr("No true display scanout data was captured in this session");
    }

    QVariantMap out;
    out.insert(QStringLiteral("hasData"), true);
    out.insert(QStringLiteral("supported"), supported);
    out.insert(QStringLiteral("unsupportedReason"), unsupportedReason);
    out.insert(QStringLiteral("verdict"), verdict);
    out.insert(QStringLiteral("verdictText"), verdictText);
    out.insert(QStringLiteral("metricsText"), metricsText);
    out.insert(QStringLiteral("detail"), detail);
    out.insert(QStringLiteral("fps"), fpsMean);
    out.insert(QStringLiteral("low1Fps"), low1FpsP50);
    out.insert(QStringLiteral("low1FpsMin"), low1FpsMin);
    out.insert(QStringLiteral("drops"), drops);
    out.insert(QStringLiteral("dropsTotal"), dropsTotal);
    out.insert(QStringLiteral("dropsPerMinute"), dropsPerMinute);
    out.insert(QStringLiteral("repeats"), repeats);
    out.insert(QStringLiteral("repeatsTotal"), repeatsTotal);
    out.insert(QStringLiteral("multiRepeats"), multiRepeats);
    out.insert(QStringLiteral("refreshHz"), refreshHz);
    out.insert(QStringLiteral("displayLockActive"), displayLockActive);
    out.insert(QStringLiteral("composed"), composed);
    out.insert(QStringLiteral("lowRefreshTarget"), lowRefreshTarget);
    return out;
}

// The dialog shows each rule in the interface language; the report files stay
// in Chinese with the same rule IDs (docs/PERF_DIAGNOSTICS.md).
std::pair<QString, QString> findingText(const QString& id, const QJsonObject& params) {
    using P = PerfDiagnostics;
    if (id == QLatin1String("R1")) return {P::tr("NVIDIA Smooth Motion is acting on Veyra"), P::tr("In NVIDIA App → Graphics → Program Settings, turn Smooth Motion off for Veyra (veyra_qml_ui.exe).")};
    if (id == QLatin1String("R2")) return {P::tr("%1 is injected into Veyra").arg(params.value(QStringLiteral("product")).toString()), P::tr("Close it, or add veyra_qml_ui.exe to its exclusion list.")};
    if (id == QLatin1String("R3")) return {P::tr("The driver may be forcing V-Sync off (tearing)"), P::tr("NVIDIA Control Panel → Manage 3D settings → Program Settings: set “Vertical sync” for veyra_qml_ui.exe to “Use the 3D application setting”.")};
    if (id == QLatin1String("R4")) return {P::tr("The display's variable refresh is following Veyra"), P::tr("If the picture flickers or looks wobbly: set “Monitor technology: Fixed refresh” for Veyra in the NVIDIA Control Panel, or turn on variable refresh in Veyra.")};
    if (id == QLatin1String("R5")) return {P::tr("Stutters repeat at a fixed period (about every %1 s)").arg(params.value(QStringLiteral("periodSeconds")).toDouble(), 0, 'f', 1), P::tr("Usually a beat between the output frame rate and a refresh rate that is not a whole multiple: make the output rate equal to the refresh rate or a whole fraction of it, or turn on variable refresh.")};
    if (id == QLatin1String("R6")) return {P::tr("The capture card delivers frames unevenly"), P::tr("Use another USB port (a USB 3 port on the PC itself) or cable and turn off USB selective suspend; compare with another capture card.")};
    if (id == QLatin1String("R7")) return {P::tr("The capture card's clock drifts against the system clock"), P::tr("If the frame rate halves after hours, unplug and replug the capture card; you can also report it to the card's maker.")};
    if (id == QLatin1String("R8")) return {P::tr("Deduplication decisions are unstable"), P::tr("For 30 fps games use “60→30” instead, or switch the capture format to NV12/P010 and try automatic deduplication again.")};
    if (id == QLatin1String("R9")) return {P::tr("Frame generation exceeds the GPU budget"), P::tr("Lower the frame generation tier (VFG High → Medium) or multiplier, use one NR layer less, or set the internal processing resolution to 1080p or Auto.")};
    if (id == QLatin1String("R10")) return {P::tr("Another program is using the GPU heavily"), P::tr("Close or pause these programs (games, recorders, wallpapers…) and check again; when a game runs on the same PC, cap its frame rate.")};
    if (id == QLatin1String("R11")) return {P::tr("GPU clocks are held down (power source, power limit or temperature)"), P::tr("Plug in the laptop, set the Windows power mode to “Best performance” and check the cooling.")};
    if (id == QLatin1String("R12")) return {P::tr("CPU is short or the engine thread is held up"), P::tr("Close programs that use the CPU in the background; a game running on the same PC can take all of it.")};
    if (id == QLatin1String("R13")) return {P::tr("Settings changed or playback jumped several times; each one rebuilds the pipeline"), P::tr("These pauses are normal rebuilds; to judge smoothness, look at a stretch without setting changes.")};
    if (id == QLatin1String("R14")) return {P::tr("The picture is composed by the system (windowed)"), P::tr("Fullscreen saves about one frame of display latency and keeps the compositor from dropping generated frames.")};
    if (id == QLatin1String("R15")) return {P::tr("Compiling took a long time at start-up or on first use of an effect"), P::tr("Shaders are recompiled on first run or after a driver update; let it finish once. If it is slow every time, check the driver's shader cache setting.")};
    if (id == QLatin1String("R16")) return {P::tr("Video memory is tight"), P::tr("Lower the processing resolution or the frame generation tier, and close games or other programs using video memory.")};
    if (id == QLatin1String("R17")) return {P::tr("The “1% low” readout jumps in steps while frame times are steady"), P::tr("The interface's 1% low is the 99th percentile of the last 10 s of frame intervals; it jumps in steps when the number of long intervals just crosses the threshold, which does not mean it got worse.")};
    if (id == QLatin1String("R18")) return {P::tr("Most stutters happen in GPU processing"), P::tr("Lower the enhancement tier or resolution; the report's “GPU stages” shows which step costs the most.")};
    if (id == QLatin1String("R21")) {
        const qint64 drops = params.value(QStringLiteral("drops")).toInteger(0);
        const double dropsPerMin = params.value(QStringLiteral("dropsPerMinute")).toDouble(0.0);
        const bool composed = params.value(QStringLiteral("composed")).toBool(false);
        const QString title = drops > 0
            ? (dropsPerMin > 0.0
                ? P::tr("True display scanout dropped frames (%1 steady, ~%2/min)").arg(drops).arg(dropsPerMin, 0, 'f', 1)
                : P::tr("True display scanout dropped frames (%1 steady)").arg(drops))
            : P::tr("True display scanout dropped frames");
        const QString advice = composed
            ? P::tr("Windowed system composition easily overwrites generated frames; switch to fullscreen playback, keep Sync set to Auto, and avoid extra overlays.")
            : P::tr("Some frames were presented late and overwritten by the next frame or caused repeated refreshes; verify Sync is “Auto”, use fullscreen, and reduce GPU load.");
        return {title, advice};
    }
    if (id == QLatin1String("R22")) {
        const double scanoutLow1 = params.value(QStringLiteral("scanoutLow1Fps")).toDouble(-1.0);
        const double threshold = params.value(QStringLiteral("threshold")).toDouble(-1.0);
        const double submitLow1 = params.value(QStringLiteral("submitLow1Fps")).toDouble(-1.0);
        const QString title = (scanoutLow1 > 0.0 && threshold > 0.0)
            ? P::tr("True display 1% low is low (median %1 fps, target %2 fps)")
                  .arg(scanoutLow1, 0, 'f', 1)
                  .arg(formatCompactNumber(threshold, 1))
            : (scanoutLow1 > 0.0
                ? P::tr("True display 1% low is low (median %1 fps)").arg(scanoutLow1, 0, 'f', 1)
                : P::tr("True display 1% low is low"));
        const QString advice = (submitLow1 > 0.0 && scanoutLow1 > 0.0 && submitLow1 - scanoutLow1 >= 5.0)
            ? P::tr("Submit-side 1% low looks high (%1 fps), yet the screen still had noticeable long intervals; switch to fullscreen, confirm Sync is “Auto”, and reduce GPU load.")
                  .arg(submitLow1, 0, 'f', 1)
            : P::tr("Noticeable long intervals occurred on the display; confirm fullscreen playback and Sync set to “Auto”, and lower the frame generation tier or processing resolution if needed.");
        return {title, advice};
    }
    if (id == QLatin1String("G0")) return {P::tr("Smooth overall"), P::tr("No obvious problem in this recording.")};
    if (id == QLatin1String("G1")) return {P::tr("Recording incomplete"), P::tr("The data can still be analysed; if this keeps happening, use a shorter recording.")};
    if (id == QLatin1String("G4")) return {P::tr("Nothing was playing during the recording"), P::tr("Start diagnostics while a video or capture is playing; this time only system load and the log were recorded.")};
    if (id == QLatin1String("G2")) return {P::tr("Most stutters happen in: %1").arg(causeText(params.value(QStringLiteral("cause")).toString())), P::tr("Please send the package to the developer so the cause can be found.")};
    return {};
}

QString stamp() { return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HHmmss")); }

bool writeJson(const QString& path, const QJsonDocument& doc) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write(doc.toJson(QJsonDocument::Indented));
    return file.commit();
}

// The tail of the log written since `offset` (handles one rotation to *.old.log),
// plus the start of the current session for context.
void copyLog(const QString& logPath, qint64 offset, const QString& outSlice, const QString& outHead) {
    QFile out(outSlice);
    if (!out.open(QIODevice::WriteOnly)) return;
    QFileInfo info(logPath);
    const QString oldPath = info.dir().filePath(info.completeBaseName() + QStringLiteral(".old.") + info.suffix());
    QFile log(logPath);
    if (!log.open(QIODevice::ReadOnly)) return;
    const auto redact = [](const QByteArray& bytes) { return perfdiag::redactText(QString::fromUtf8(bytes)).toUtf8(); };
    if (log.size() < offset) {
        // Rotated during the recording: the earlier part moved to *.old.log.
        QFile old(oldPath);
        if (old.open(QIODevice::ReadOnly) && old.size() > offset) { old.seek(offset); out.write(redact(old.readAll())); }
        out.write(redact(log.readAll()));
    } else {
        log.seek(offset);
        while (!log.atEnd()) out.write(redact(log.read(8 << 20)));
    }
    // Context: the lines of this run before the recording started, from its
    // "[app] Veyra QML session started" marker (at most 4 MB).
    QFile head(outHead);
    if (!head.open(QIODevice::WriteOnly)) return;
    const qint64 window = std::min<qint64>(offset, 4 << 20);
    if (window <= 0 || log.size() < offset) return;
    log.seek(offset - window);
    const QByteArray before = log.read(window);
    qsizetype start = before.lastIndexOf("[app] Veyra QML session started");
    if (start >= 0) {
        // Include the [app] lines that precede the marker in the same run.
        qsizetype back = start;
        for (int lines = 0; lines < 12 && back > 0; ++lines) {
            const auto previous = before.lastIndexOf('\n', back - 1);
            if (previous < 0) { back = 0; break; }
            if (before.indexOf("[app]", previous) > before.indexOf('\n', previous + 1)) break;
            back = previous;
        }
        start = back > 0 ? back + 1 : 0;
    } else {
        start = std::max<qsizetype>(0, before.indexOf('\n') + 1);
    }
    head.write(redact(before.mid(start)));
}
} // namespace

PerfDiagnostics::PerfDiagnostics(Hooks hooks, QObject* parent) : QObject(parent), hooks_(std::move(hooks)) {
    timer_.setInterval(1000);
    connect(&timer_, &QTimer::timeout, this, [this] {
        emit tick();
        if (elapsedSeconds() >= durationSeconds_) finish(false);
        else if (elapsedSeconds() % 2 == 0) bridgeChanged();
    });
    sampleTimer_.setInterval(250);
    connect(&sampleTimer_, &QTimer::timeout, this, &PerfDiagnostics::sampleEngine);
}

PerfDiagnostics::~PerfDiagnostics() { shutdown(); }

int PerfDiagnostics::elapsedSeconds() const {
    if (state_ != QLatin1String("recording") || !startedHost_) return 0;
    return int((diagnostics::traceHostNow() - startedHost_) / 10000000);
}

QString PerfDiagnostics::outputRoot() const {
    const QString root = hooks_.outputRoot ? hooks_.outputRoot() : QString();
    return QDir(root.isEmpty() ? QDir::homePath() : root).filePath(QStringLiteral("Diagnostics"));
}

bool PerfDiagnostics::analyzerAvailable() const { return QFileInfo::exists(analyzerExe()); }

bool PerfDiagnostics::start(int minutes) { return begin(outputRoot(), std::clamp(minutes, 1, 30) * 60, false); }

bool PerfDiagnostics::startIn(const QString& root, int seconds) { return begin(root, std::clamp(seconds, 30, 1800), true); }

void PerfDiagnostics::setState(const QString& state, const QString& message) {
    state_ = state;
    message_ = message;
    emit changed();
}

bool PerfDiagnostics::begin(const QString& root, int seconds, bool quiet) {
    if (state_ == QLatin1String("recording") || state_ == QLatin1String("analyzing")) return false;
    if (worker_.joinable()) worker_.join();
    findings_.clear(); scanoutSummary_.clear(); headline_.clear(); zip_.clear(); events_ = {}; marks_ = 0; changeCounts_.clear();
    quiet_ = quiet;
    QDir rootDir(root);
    QString name = QStringLiteral("Veyra-diagnostics_%1").arg(stamp());
    for (int n = 2; rootDir.exists(name) || QFileInfo::exists(rootDir.filePath(name + QStringLiteral(".zip"))); ++n)
        name = QStringLiteral("Veyra-diagnostics_%1-%2").arg(stamp()).arg(n);
    if (!rootDir.mkpath(QStringLiteral("."))) {
        setState(QStringLiteral("failed"), tr("Cannot create the diagnostics folder: %1").arg(QDir::toNativeSeparators(rootDir.filePath(name))));
        return false;
    }
    rootDir.mkpath(name + QStringLiteral("/raw"));
    folder_ = rootDir.filePath(name);
    const QString raw = QDir(folder_).filePath(QStringLiteral("raw"));

    // Environment and settings first: they describe the state the recording starts in.
    QJsonObject snapshot;
    snapshot["schema"] = QStringLiteral("veyra-diagnostic-snapshot/1");
    snapshot["requestedSeconds"] = seconds;
    snapshot["system"] = perfdiag::systemSnapshot();
    if (hooks_.context) snapshot["veyra"] = hooks_.context();
    lastProperties_ = bridgeProperties();
    snapshot["interface"] = lastProperties_;
    writeJson(QDir(raw).filePath(QStringLiteral("snapshot.json")), QJsonDocument(snapshot));

    logPath_ = hooks_.logFile ? hooks_.logFile() : QString();
    if (hooks_.flushLog) hooks_.flushLog();
    logOffset_ = QFileInfo(logPath_).size();
    veyra::log::info("perf-diagnostics", std::format("recording started seconds={} folder={}", seconds,
        perfdiag::redactText(QDir::toNativeSeparators(folder_)).toStdString()));

    const auto trace = std::filesystem::path(QDir::toNativeSeparators(QDir(raw).filePath(QStringLiteral("trace.csv"))).toStdWString());
    // The trace's own limit is a safety net past the interface timer.
    if (!diagnostics::startDiagnosticTrace(trace, std::chrono::seconds(seconds + 60))) {
        setState(QStringLiteral("failed"), tr("Diagnostics could not start (another recording may be running)"));
        return false;
    }
    startedHost_ = diagnostics::diagnosticTraceStatus().startedHost;
    sampler_ = std::make_unique<perfdiag::TelemetrySampler>();
    const auto telemetry = std::filesystem::path(QDir::toNativeSeparators(QDir(raw).filePath(QStringLiteral("telemetry.csv"))).toStdWString());
    if (!sampler_->start(telemetry)) veyra::log::warn("perf-diagnostics", "telemetry file could not be created");
    durationSeconds_ = seconds;
    sampleEngine();
    timer_.start();
    sampleTimer_.start();
    setState(QStringLiteral("recording"));
    emit tick();
    return true;
}

void PerfDiagnostics::sampleEngine() {
    if (!sampler_ || !hooks_.sample) return;
    sampler_->push(hooks_.sample());
}

void PerfDiagnostics::mark() {
    if (state_ != QLatin1String("recording")) return;
    ++marks_;
    diagnostics::recordDiagnosticMark(uint32_t(marks_));
    QJsonObject event{{"type", "mark"}, {"number", marks_}, {"host", double(diagnostics::traceHostNow())},
                      {"utcMs", double(QDateTime::currentMSecsSinceEpoch())}};
    events_.append(event);
    veyra::log::info("perf-diagnostics", std::format("mark {}", marks_));
    emit changed();
    emit marked(marks_);
}

void PerfDiagnostics::stop() {
    if (state_ == QLatin1String("recording")) finish(true);
}

QJsonObject PerfDiagnostics::bridgeProperties() const {
    QJsonObject out;
    const QObject* bridge = parent();
    if (!bridge) return out;
    const QMetaObject* meta = bridge->metaObject();
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        const QMetaProperty property = meta->property(i);
        const QString name = QString::fromLatin1(property.name());
        if (!property.isReadable() || sensitiveName(name)) continue;
        const int type = property.metaType().id();
        if (type != QMetaType::Bool && type != QMetaType::Int && type != QMetaType::UInt && type != QMetaType::Double &&
            type != QMetaType::Float && type != QMetaType::QString && type != QMetaType::LongLong && type != QMetaType::ULongLong)
            continue;
        const QJsonValue value = simpleValue(property.read(bridge));
        if (!value.isUndefined()) out.insert(name, value);
    }
    return out;
}

// Every 2 s while recording: which interface settings changed, with old and new
// value and the trace time. Values that change all the time (statistics) are
// dropped after a few changes so only settings remain.
void PerfDiagnostics::bridgeChanged() {
    if (state_ != QLatin1String("recording")) return;
    const QJsonObject now = bridgeProperties();
    const double host = double(diagnostics::traceHostNow());
    for (auto it = now.begin(); it != now.end(); ++it) {
        const QJsonValue before = lastProperties_.value(it.key());
        if (before == it.value() || it.value().isDouble() && !before.isUndefined() && std::abs(before.toDouble() - it.value().toDouble()) < 1e-9)
            continue;
        int& count = changeCounts_[it.key()];
        if (++count > 6) continue;   // a statistic, not a setting
        events_.append(QJsonObject{{"type", "setting"}, {"name", it.key()}, {"previous", before}, {"value", it.value()},
                                   {"host", host}, {"utcMs", double(QDateTime::currentMSecsSinceEpoch())},
                                   {"volatile", count == 6}});
    }
    lastProperties_ = now;
}

void PerfDiagnostics::finish(bool early) {
    if (state_ != QLatin1String("recording")) return;
    timer_.stop();
    sampleTimer_.stop();
    bridgeChanged();
    events_.append(QJsonObject{{"type", early ? "stopped-early" : "completed"}, {"host", double(diagnostics::traceHostNow())},
                               {"utcMs", double(QDateTime::currentMSecsSinceEpoch())}, {"elapsedSeconds", elapsedSeconds()}});
    QJsonObject events{{"events", events_}, {"interfaceAtEnd", bridgeProperties()}};
    veyra::log::info("perf-diagnostics", std::format("recording ended early={} marks={}", early, marks_));
    if (hooks_.flushLog) hooks_.flushLog();
    setState(QStringLiteral("analyzing"), tr("Analysing…"));
    if (worker_.joinable()) worker_.join();
    g_cancelWorker = false;
    worker_ = std::thread([this, events, log = logPath_, early] { finishWorker(events, log, early); });
}

void PerfDiagnostics::finishWorker(QJsonObject events, QString logFile, bool early) {
    const auto status = diagnostics::stopDiagnosticTrace();
    if (sampler_) sampler_->stop();
    const QDir folder(folder_);
    const QString raw = folder.filePath(QStringLiteral("raw"));
    events["trace"] = QJsonObject{{"published", status.published}, {"recorded", double(status.recorded)}, {"dropped", double(status.dropped)},
                                  {"startedHost", double(status.startedHost)}, {"endedHost", double(status.endedHost)},
                                  {"startedUtcMs", double(status.startedUtcMs)}, {"durationReached", status.durationReached},
                                  {"telemetryRows", double(sampler_ ? sampler_->rows() : 0)},
                                  {"telemetrySources", QString::fromStdString(sampler_ ? sampler_->sources() : std::string())},
                                  {"early", early}};
    writeJson(QDir(raw).filePath(QStringLiteral("events.json")), QJsonDocument(events));
    if (!logFile.isEmpty())
        copyLog(logFile, logOffset_, QDir(raw).filePath(QStringLiteral("veyra-log.txt")), QDir(raw).filePath(QStringLiteral("veyra-log-head.txt")));

    QString message;
    bool analysed = false;
    if (g_cancelWorker) {
        message = tr("The program exited before analysis; the raw data was kept");
    } else if (!QFileInfo::exists(analyzerExe())) {
        message = tr("Analyzer veyra_frame_analyzer.exe not found; the raw data was kept");
    } else {
        const int code = runChild(analyzerExe(), L"analyze " + quoted(folder_) + L" --quiet", folder_,
                                  QDir(raw).filePath(QStringLiteral("analyzer.log")), 180000, BELOW_NORMAL_PRIORITY_CLASS);
        analysed = code == 0 && QFileInfo::exists(folder.filePath(QStringLiteral("report.json")));
        if (!analysed) message = tr("Analysis failed (code %1); the raw data was kept").arg(code);
    }
    // Pack with Windows' own tar.exe. Names inside are ASCII and relative so the
    // archive does not depend on the code page; the result is renamed after.
    QString zip;
    if (!g_cancelWorker) {
        wchar_t system[MAX_PATH]{};
        GetSystemDirectoryW(system, MAX_PATH);
        const QString tar = QString::fromWCharArray(system) + QStringLiteral("\\tar.exe");
        const QString temporary = QStringLiteral("veyra-diagnostic-%1-partial.zip").arg(GetCurrentProcessId());
        QStringList entries;
        for (const QString& entry : {QStringLiteral("report.html"), QStringLiteral("report.json"), QStringLiteral("SUMMARY.md"),
                                     QStringLiteral("frames.csv"), QStringLiteral("raw")})
            if (QFileInfo::exists(folder.filePath(entry))) entries << entry;
        std::wstring arguments = L"-a -c -f ..\\" + temporary.toStdWString();
        for (const auto& entry : entries) arguments += L" " + entry.toStdWString();
        QFile::remove(folder.filePath(QStringLiteral("../") + temporary));
        const int code = runChild(tar, arguments, folder_, QDir(raw).filePath(QStringLiteral("zip.log")), 180000, BELOW_NORMAL_PRIORITY_CLASS);
        const QString target = folder_ + QStringLiteral(".zip");
        const QString built = QDir(folder.filePath(QStringLiteral(".."))).absoluteFilePath(temporary);
        if (code == 0 && QFileInfo(built).size() > 0 && QFile::rename(built, target)) {
            zip = target;
        } else {
            QFile::remove(built);
            if (message.isEmpty()) message = tr("Packing failed; the data in the folder is still usable");
        }
    }
    QMetaObject::invokeMethod(this, [this, analysed, message, zip] { finished_(analysed, message, zip); }, Qt::QueuedConnection);
}

void PerfDiagnostics::finished_(bool ok, QString message, QString zip) {
    if (worker_.joinable()) worker_.join();
    sampler_.reset();
    zip_ = zip;
    findings_.clear();
    scanoutSummary_.clear();
    headline_.clear();
    QFile file(QDir(folder_).filePath(QStringLiteral("report.json")));
    if (ok && file.open(QIODevice::ReadOnly)) {
        const QJsonObject report = QJsonDocument::fromJson(file.readAll()).object();
        const QJsonObject summary = report.value(QStringLiteral("summary")).toObject();
        const bool chinese = i18n::current().startsWith(QLatin1String("zh"));
        const bool noFrames = summary.value(QStringLiteral("noFrames")).toBool();
        if (noFrames) headline_ = tr("Nothing was playing during the recording; no frame data");
        else headline_ = tr("Average %1 fps · slowest 1% average %2 fps · %3 stutters")
                        .arg(summary.value(QStringLiteral("averageFps")).toDouble(), 0, 'f', 1)
                        .arg(summary.value(QStringLiteral("low1FpsSlowestAverage")).toDouble(), 0, 'f', 1)
                        .arg(summary.value(QStringLiteral("hitches")).toInt());
        const QJsonValue scanoutValue = report.value(QStringLiteral("display")).toObject().value(QStringLiteral("scanout"));
        if (scanoutValue.isObject()) scanoutSummary_ = buildScanoutSummary(scanoutValue.toObject(), noFrames);
        for (const auto& value : report.value(QStringLiteral("findings")).toArray()) {
            const QJsonObject finding = value.toObject();
            if (finding.value(QStringLiteral("severity")).toString() == QLatin1String("pass")) continue;
            QVariantMap item;
            const QString id = finding.value(QStringLiteral("id")).toString();
            const auto [title, advice] = findingText(id, finding.value(QStringLiteral("params")).toObject());
            item["id"] = id;
            item["severity"] = finding.value(QStringLiteral("severity")).toString();
            item["title"] = title.isEmpty() ? finding.value(QStringLiteral("title")).toString() : title;
            item["advice"] = advice.isEmpty() ? finding.value(QStringLiteral("advice")).toString() : advice;
            // The evidence is written by the analyzer in Chinese; other languages
            // see it in the report instead.
            item["evidence"] = chinese ? finding.value(QStringLiteral("evidence")).toString() : QString();
            findings_ << item;
            if (findings_.size() == 3) break;
        }
    }
    veyra::log::info("perf-diagnostics", std::format("finished analysed={} findings={} zip={}", ok, findings_.size(), !zip.isEmpty()));
    setState(ok ? QStringLiteral("done") : QStringLiteral("failed"), message);
    emit finished(ok);
}

void PerfDiagnostics::openReport() const {
    const QString report = QDir(folder_).filePath(QStringLiteral("report.html"));
    if (QFileInfo::exists(report)) QDesktopServices::openUrl(QUrl::fromLocalFile(report));
    else openFolder();
}

void PerfDiagnostics::openFolder() const {
    if (!zip_.isEmpty() && QFileInfo::exists(zip_)) {
        // Select the package in Explorer.
        const std::wstring args = L"/select,\"" + QDir::toNativeSeparators(zip_).toStdWString() + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }
    const QString target = folder_.isEmpty() ? outputRoot() : folder_;
    QDir().mkpath(target);
    QDesktopServices::openUrl(QUrl::fromLocalFile(target));
}

void PerfDiagnostics::copyPath() {
    if (auto* clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(QDir::toNativeSeparators(zip_.isEmpty() ? folder_ : zip_));
        emit notice(tr("Path copied"), false);
    }
}

void PerfDiagnostics::dismiss() {
    if (state_ == QLatin1String("done") || state_ == QLatin1String("failed")) {
        scanoutSummary_.clear();
        setState(QStringLiteral("idle"));
    }
}

void PerfDiagnostics::shutdown() {
    if (state_ == QLatin1String("recording")) {
        timer_.stop();
        sampleTimer_.stop();
        g_cancelWorker = true;
        events_.append(QJsonObject{{"type", "application-exit"}, {"host", double(diagnostics::traceHostNow())}});
        QJsonObject events{{"events", events_}};
        if (hooks_.flushLog) hooks_.flushLog();
        state_ = QStringLiteral("analyzing");
        finishWorker(events, logPath_, true);   // raw data only, synchronously
    } else if (worker_.joinable()) {
        g_cancelWorker = true;
        if (HANDLE child = g_workerChild.load()) TerminateProcess(child, 125);
    }
    if (worker_.joinable()) worker_.join();
    if (sampler_) sampler_->stop();
}

}
