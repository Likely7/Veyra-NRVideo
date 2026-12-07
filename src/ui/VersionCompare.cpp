// SPDX-License-Identifier: GPL-3.0-only
// Settings -> Compare with original (VersionCompare.h).
#include "veyra/ui/VersionCompare.h"

#include "veyra/diagnostics/VersionCompareReport.h"
#include "veyra/ui/ImageQualityCompare.h"
#include "veyra/ui/SlowMoDelay.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QStandardPaths>
#include <QTextStream>

#include <algorithm>
#include <iterator>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace veyra::ui {
namespace vc = veyra::diagnostics::version_compare;

namespace {

constexpr int kDisplayWidth = 2560;    // collect-compare.ps1 defaults: the declared
constexpr int kDisplayHeight = 1440;   // panel, recorded as detected: false.
constexpr int kDisplayHz = 200;
constexpr int kPresentMonGraceMs = 15000;

const char* const kGpuHeader = "unix_s,utilization_gpu_percent,utilization_memory_percent,clock_sm_mhz,clock_mem_mhz,memory_used_mib,memory_total_mib,power_w,temperature_c";
const char* const kCpuHeader = "unix_s,pid,process_name,cpu_percent_of_one_core,working_set_mib";
const char* const kPhoneHeader = "trial,camera_fps,frames_from_marker_to_panel";
const char* const kGpuQuery = "--query-gpu=utilization.gpu,utilization.memory,clocks.sm,clocks.mem,memory.used,memory.total,power.draw,temperature.gpu";

QString number(double value) { return QString::number(value, 'g', 9); }

QString unixNow() { return QString::number(double(QDateTime::currentMSecsSinceEpoch()) / 1000.0, 'f', 3); }

QString csvField(QString text) {
    if (text.contains(QLatin1Char(',')) || text.contains(QLatin1Char('"')) || text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r')))
        return QLatin1Char('"') + text.replace(QLatin1String("\""), QLatin1String("\"\"")) + QLatin1Char('"');
    return text;
}

std::optional<std::string> readText(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const auto bytes = file.readAll();
    return std::string(bytes.constData(), std::size_t(bytes.size()));
}

QString samePath(const QString& path) {
    const QFileInfo info(path);
    const auto canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
}

bool pathsEqual(const QString& a, const QString& b) {
    return samePath(a).compare(samePath(b), Qt::CaseInsensitive) == 0;
}

QVariantMap distributionMap(const vc::Distribution& d) {
    if (d.samples == 0) return {{QStringLiteral("samples"), 0}};
    return {{QStringLiteral("samples"), qulonglong(d.samples)}, {QStringLiteral("min"), d.min},
            {QStringLiteral("mean"), d.mean}, {QStringLiteral("p50"), d.p50}, {QStringLiteral("p95"), d.p95},
            {QStringLiteral("p99"), d.p99}, {QStringLiteral("max"), d.max}};
}

const char* betterName(vc::Better better) {
    return better == vc::Better::Lower ? "lower" : better == vc::Better::Higher ? "higher" : "neutral";
}

#ifdef _WIN32
QString processImagePath(HANDLE process) {
    wchar_t buffer[32768];
    DWORD size = DWORD(std::size(buffer));
    if (!QueryFullProcessImageNameW(process, 0, buffer, &size)) return {};
    return QString::fromWCharArray(buffer, int(size));
}

// Every process whose image is `exe`, except this one.
QList<quint32> processesFor(const QString& exe) {
    QList<quint32> found;
    std::vector<DWORD> ids(4096);
    DWORD bytes = 0;
    if (!EnumProcesses(ids.data(), DWORD(ids.size() * sizeof(DWORD)), &bytes)) return found;
    const DWORD self = GetCurrentProcessId();
    const auto wanted = samePath(exe);
    for (DWORD i = 0; i < bytes / sizeof(DWORD); ++i) {
        const DWORD pid = ids[i];
        if (pid == 0 || pid == self) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) continue;
        const auto image = processImagePath(process);
        CloseHandle(process);
        if (!image.isEmpty() && samePath(image).compare(wanted, Qt::CaseInsensitive) == 0) found.push_back(quint32(pid));
    }
    return found;
}

double fileTimeSeconds(const FILETIME& time) {
    ULARGE_INTEGER value;
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return double(value.QuadPart) / 1e7;
}
#endif

}  // namespace

struct VersionCompare::Run {
    QString side, exe, folder;
    quint32 pid = 0;
#ifdef _WIN32
    HANDLE process = nullptr;
#endif
    double previousCpu = -1;
    double previousWall = 0;
    QElapsedTimer clock;
    int cpuRows = 0, gpuRows = 0;
    QFile gpu, cpu;
    QPointer<QProcess> presentMon, smi, smiName;
    QString presentMonExe;
    QStringList presentMonArguments;
    bool presentMonLegacyTried = false;
    bool presentMonStarted = false;
    QString smiPendingUnix;
    QString gpuName;
    QStringList notes;
    bool early = false;

    ~Run() {
#ifdef _WIN32
        if (process) CloseHandle(process);
#endif
        // deleteLater: a run can end inside one of these processes' own signals.
        for (auto* p : {presentMon.data(), smi.data(), smiName.data()}) {
            if (!p) continue;
            if (p->state() != QProcess::NotRunning) {
                p->kill();
                p->waitForFinished(1000);
            }
            p->deleteLater();
        }
    }
};

VersionCompare::VersionCompare(QObject* parent) : QObject(parent) {
    auto documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (documents.isEmpty()) documents = QDir::homePath();
    workRoot_ = QDir(documents).filePath(QStringLiteral("Veyra Compare"));
    sampleTimer_.setInterval(1000);
    sampleTimer_.setTimerType(Qt::CoarseTimer);
    connect(&sampleTimer_, &QTimer::timeout, this, &VersionCompare::sample);
    countdownTimer_.setInterval(1000);
    connect(&countdownTimer_, &QTimer::timeout, this, [this] {
        if (--countdown_ <= 0) {
            countdownTimer_.stop();
            startSampling();
        }
        emit tick();
    });
    // Owns no thread, timer or decoder until a clip is imported.
    slowMo_ = new SlowMoDelay(this);
    slowMo_->setHooks(
        [this] {
            const auto session = ensureSession();
            emit changed();
            return session;
        },
        [this] { return state_ == QLatin1String("idle"); });
    // The camera trials land in <side>/photon-camera.csv: recompute the table.
    connect(slowMo_, &SlowMoDelay::saved, this, &VersionCompare::refresh);
}

QObject* VersionCompare::slowMo() const { return slowMo_; }

VersionCompare::~VersionCompare() = default;

int VersionCompare::elapsedSeconds() const {
    return run_ && run_->clock.isValid() ? int(run_->clock.elapsed() / 1000) : 0;
}

void VersionCompare::setSeconds(int seconds) {
    seconds = std::clamp(seconds, 5, 1800);
    if (seconds == seconds_) return;
    seconds_ = seconds;
    saveSettings();
    emit changed();
}

void VersionCompare::setStartDelay(int seconds) {
    seconds = std::clamp(seconds, 0, 60);
    if (seconds == startDelay_) return;
    startDelay_ = seconds;
    saveSettings();
    emit changed();
}

void VersionCompare::setOriginalExe(const QString& path) {
    const auto clean = path.isEmpty() ? QString() : QDir::toNativeSeparators(QDir::cleanPath(path));
    if (clean == originalExe_) return;
    originalExe_ = clean;
    saveSettings();
    refreshRunning();
    emit changed();
}

bool VersionCompare::originalExeValid() const {
    return !originalExe_.isEmpty() && QFileInfo(originalExe_).isFile() && !pathsEqual(originalExe_, thisExe());
}

void VersionCompare::setPresentMonPath(const QString& path) {
    const auto clean = path.isEmpty() ? QString() : QDir::toNativeSeparators(QDir::cleanPath(path));
    if (clean == presentMonPath_) return;
    presentMonPath_ = clean;
    saveSettings();
    emit changed();
}

QString VersionCompare::presentMonFound() const {
    if (!presentMonPath_.isEmpty()) return QFileInfo(presentMonPath_).isFile() ? presentMonPath_ : QString();
    for (const auto* name : {"PresentMon", "PresentMon64", "PresentMon-x64"}) {
        const auto found = QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (!found.isEmpty()) return QDir::toNativeSeparators(found);
    }
    // Next to this program, as a user may drop it there.
    const QDir here(QCoreApplication::applicationDirPath());
    const auto local = here.entryList({QStringLiteral("PresentMon*.exe")}, QDir::Files, QDir::Name);
    if (!local.isEmpty()) return QDir::toNativeSeparators(here.filePath(local.first()));
    return {};
}

QString VersionCompare::thisExe() const {
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
}

QString VersionCompare::localPath(const QUrl& url) {
    if (url.isLocalFile()) return url.toLocalFile();
    return url.toString();
}

void VersionCompare::setOriginalExeUrl(const QUrl& url) { setOriginalExe(localPath(url)); }
void VersionCompare::setPresentMonUrl(const QUrl& url) { setPresentMonPath(localPath(url)); }

void VersionCompare::setMessage(const QString& text, bool error) {
    message_ = text;
    messageIsError_ = error;
    emit changed();
}

void VersionCompare::activate() {
    if (activated_) return;
    activated_ = true;
    loadSettings();
    nvidiaSmi_ = QStandardPaths::findExecutable(QStringLiteral("nvidia-smi"));
#ifdef _WIN32
    if (nvidiaSmi_.isEmpty()) {
        const auto system = QDir(qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows"))).filePath(QStringLiteral("System32/nvidia-smi.exe"));
        if (QFileInfo(system).isFile()) nvidiaSmi_ = system;
    }
#endif
    loadLatestSession();
    refreshRunning();
    emit changed();
}

void VersionCompare::refreshRunning() {
    bool running = false;
#ifdef _WIN32
    if (originalExeValid()) running = !processesFor(originalExe_).isEmpty();
#endif
    if (running != originalRunning_) {
        originalRunning_ = running;
        emit changed();
    }
}

bool VersionCompare::launchOriginal() {
    if (state_ != QLatin1String("idle")) return false;
    if (!originalExeValid()) {
        setMessage(tr("Pick the original Veyra program (veyra_qml_ui.exe) first. It must be a different install from this one."), true);
        return false;
    }
    refreshRunning();
    if (originalRunning_) {
        setMessage(tr("The original Veyra is already running."));
        return true;
    }
    qint64 pid = 0;
    if (!QProcess::startDetached(originalExe_, {}, QFileInfo(originalExe_).absolutePath(), &pid)) {
        setMessage(tr("The original Veyra could not be started: %1").arg(originalExe_), true);
        return false;
    }
    setMessage(tr("Original Veyra opened. Stop the capture in this window, open the same input there, then press Measure."));
    QTimer::singleShot(2000, this, &VersionCompare::refreshRunning);
    return true;
}

bool VersionCompare::measureOriginal() {
    if (state_ != QLatin1String("idle")) return false;
    if (!originalExeValid()) {
        setMessage(tr("Pick the original Veyra program (veyra_qml_ui.exe) first. It must be a different install from this one."), true);
        return false;
    }
#ifdef _WIN32
    const auto running = processesFor(originalExe_);
    originalRunning_ = !running.isEmpty();
    if (running.isEmpty()) {
        setMessage(tr("The original Veyra is not running. Press Open original first."), true);
        return false;
    }
    if (running.size() > 1) {
        setMessage(tr("%1 copies of the original Veyra are running. Close the extra ones first.").arg(running.size()), true);
        return false;
    }
    return begin(QStringLiteral("original"), running.first(), originalExe_);
#else
    setMessage(tr("Measuring needs Windows."), true);
    return false;
#endif
}

bool VersionCompare::measureThisBuild() {
    if (state_ != QLatin1String("idle")) return false;
#ifdef _WIN32
    const bool originalOpen = originalExeValid() && !processesFor(originalExe_).isEmpty();
    if (!begin(QStringLiteral("fork"), quint32(GetCurrentProcessId()), thisExe())) return false;
    if (originalOpen) {
        // Allowed, but GPU numbers are for the whole adapter.
        run_->notes << QStringLiteral("The original Veyra was still open while this build was measured. GPU rows include it.");
        setMessage(tr("The original Veyra is still open. Close it for clean GPU numbers."), true);
    }
    return true;
#else
    return begin(QStringLiteral("fork"), quint32(QCoreApplication::applicationPid()), thisExe());
#endif
}

QString VersionCompare::prepareSession() {
    const bool had = !session_.isEmpty();
    const auto session = ensureSession();
    if (session.isEmpty()) setMessage(tr("Could not create the results folder %1").arg(QDir::toNativeSeparators(workRoot_)), true);
    else if (!had) emit changed();
    return session;
}

QString VersionCompare::ensureSession() {
    if (!session_.isEmpty() && QFileInfo(session_).isDir()) return session_;
    const auto name = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
    const auto path = QDir(workRoot_).filePath(name);
    if (!QDir().mkpath(path)) return {};
    session_ = QDir::toNativeSeparators(path);
    return session_;
}

bool VersionCompare::begin(const QString& side, quint32 pid, const QString& exe) {
    if (slowMo_->busy()) {
        // The analysis decodes video on this process's CPU: it would be counted.
        setMessage(tr("The slow-motion analysis is still running. Let it finish or cancel it, then measure."), true);
        return false;
    }
    const auto session = ensureSession();
    if (session.isEmpty()) {
        setMessage(tr("Could not create the results folder %1").arg(QDir::toNativeSeparators(workRoot_)), true);
        return false;
    }
    auto run = std::make_unique<Run>();
    run->side = side;
    run->pid = pid;
    run->exe = exe;
    run->folder = QDir(session).filePath(side);
    if (!QDir().mkpath(run->folder)) {
        setMessage(tr("Could not create %1").arg(QDir::toNativeSeparators(run->folder)), true);
        return false;
    }
    // A new run of the same side replaces the previous files.
    for (const auto* name : {"presentmon.csv", "gpu.csv", "cpu.csv", "collect-manifest.json"})
        QFile::remove(QDir(run->folder).filePath(QString::fromLatin1(name)));
#ifdef _WIN32
    run->process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ | SYNCHRONIZE, FALSE, DWORD(pid));
    if (!run->process) run->process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, DWORD(pid));
    if (!run->process) {
        setMessage(tr("Could not open the process to measure (error %1).").arg(qulonglong(GetLastError())), true);
        return false;
    }
#endif
    run_ = std::move(run);
    side_ = side;
    if (side == QLatin1String("original")) originalInfo_.clear();
    else forkInfo_.clear();
    results_.clear();
    presentModes_.clear();
    countdown_ = startDelay_;
    if (countdown_ > 0) {
        state_ = QStringLiteral("countdown");
        message_.clear();
        messageIsError_ = false;
        countdownTimer_.start();
        emit changed();
        emit tick();
    } else {
        startSampling();
    }
    return true;
}

void VersionCompare::startSampling() {
    if (!run_) return;
    auto& run = *run_;
    run.gpu.setFileName(QDir(run.folder).filePath(QStringLiteral("gpu.csv")));
    run.cpu.setFileName(QDir(run.folder).filePath(QStringLiteral("cpu.csv")));
    if (!run.cpu.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        run_.reset();
        state_ = QStringLiteral("idle");
        side_.clear();
        setMessage(tr("Could not write to %1").arg(QDir::toNativeSeparators(run.folder)), true);
        return;
    }
    run.cpu.write(QByteArray(kCpuHeader) + "\n");
    if (!nvidiaSmi_.isEmpty() && run.gpu.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        run.gpu.write(QByteArray(kGpuHeader) + "\n");
        run.smiName = new QProcess(this);
        auto* nameProcess = run.smiName.data();
        connect(nameProcess, &QProcess::finished, this, [this, nameProcess] {
            if (!run_ || run_->smiName != nameProcess) return;
            const auto lines = QString::fromLocal8Bit(nameProcess->readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            if (!lines.isEmpty()) run_->gpuName = lines.first().trimmed();
            if (lines.size() > 1) run_->notes << QStringLiteral("nvidia-smi listed more than one GPU. Only the first row is sampled.");
        });
        nameProcess->start(nvidiaSmi_, {QStringLiteral("--query-gpu=name"), QStringLiteral("--format=csv,noheader")});
    } else if (nvidiaSmi_.isEmpty()) {
        run.notes << QStringLiteral("nvidia-smi was not on PATH. GPU rows were not written.");
    }
    run.presentMonExe = presentMonFound();
    if (!run.presentMonExe.isEmpty()) startPresentMon(false);
    else run.notes << QStringLiteral("PresentMon was not found. Frame time, present mode, and displayed-time estimates were not collected.");
    run.clock.start();
    run.previousWall = 0;
#ifdef _WIN32
    FILETIME created, exited, kernel, user;
    if (GetProcessTimes(run.process, &created, &exited, &kernel, &user)) run.previousCpu = fileTimeSeconds(kernel) + fileTimeSeconds(user);
#endif
    state_ = QStringLiteral("collecting");
    sampleTimer_.start();
    emit changed();
    emit tick();
}

void VersionCompare::startPresentMon(bool legacyArguments) {
    auto& run = *run_;
    const auto csv = QDir::toNativeSeparators(QDir(run.folder).filePath(QStringLiteral("presentmon.csv")));
    const auto remaining = std::max(5, seconds_ - elapsedSeconds());
    if (legacyArguments) {
        run.presentMonArguments = {QStringLiteral("-process_id"), QString::number(run.pid), QStringLiteral("-output_file"), csv,
                                   QStringLiteral("-timed"), QString::number(remaining), QStringLiteral("-terminate_after_timed")};
    } else {
        run.presentMonArguments = {QStringLiteral("--session_name"), QStringLiteral("VeyraHostCompare"), QStringLiteral("--stop_existing_session"),
                                   QStringLiteral("--process_id"), QString::number(run.pid), QStringLiteral("--output_file"), csv,
                                   QStringLiteral("--timed"), QString::number(remaining), QStringLiteral("--terminate_after_timed"),
                                   QStringLiteral("--no_console_stats")};
    }
    auto* process = new QProcess(this);
    run.presentMon = process;
    process->setProcessChannelMode(QProcess::MergedChannels);
    connect(process, &QProcess::finished, this, [this, process, csv](int code, QProcess::ExitStatus) {
        if (!run_ || run_->presentMon != process) return;
        const bool wrote = QFileInfo(csv).size() > 0;
        const bool earlyExit = state_ == QLatin1String("collecting") && elapsedSeconds() < seconds_ - 2;
        if (earlyExit && !wrote && !run_->presentMonLegacyTried) {
            // PresentMon 1.x does not know the 2.x option names.
            run_->presentMonLegacyTried = true;
            process->deleteLater();
            run_->presentMon = nullptr;
            startPresentMon(true);
            return;
        }
        if (!wrote) {
            const auto output = QString::fromLocal8Bit(process->readAll()).simplified().left(300);
            run_->notes << QStringLiteral("PresentMon exited with code %1 and wrote no rows. It needs administrator rights or membership in the Performance Log Users group. %2")
                               .arg(code).arg(output);
        }
        if (state_ == QLatin1String("finishing")) finalize();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !run_ || run_->presentMon != process) return;
        run_->notes << QStringLiteral("PresentMon could not be started: %1").arg(process->errorString());
        run_->presentMonStarted = false;
    });
    run.presentMonStarted = true;
    process->start(run.presentMonExe, run.presentMonArguments);
}

void VersionCompare::sample() {
    if (!run_ || state_ != QLatin1String("collecting")) return;
    auto& run = *run_;
    const double wall = double(run.clock.nsecsElapsed()) / 1e9;
    const auto stamp = unixNow();
    bool exited = false;
    QString cpuValue, workingSet, name = QFileInfo(run.exe).completeBaseName();
#ifdef _WIN32
    exited = WaitForSingleObject(run.process, 0) == WAIT_OBJECT_0;
    FILETIME created, exitedAt, kernel, user;
    if (!exited && GetProcessTimes(run.process, &created, &exitedAt, &kernel, &user)) {
        const double cpu = fileTimeSeconds(kernel) + fileTimeSeconds(user);
        const double step = wall - run.previousWall;
        // 100 means this process occupied one logical core for the whole step.
        if (run.previousCpu >= 0 && step > 0) cpuValue = number((cpu - run.previousCpu) / step * 100.0);
        run.previousCpu = cpu;
    }
    PROCESS_MEMORY_COUNTERS memory{};
    memory.cb = sizeof(memory);
    if (!exited && GetProcessMemoryInfo(run.process, &memory, sizeof(memory))) workingSet = number(double(memory.WorkingSetSize) / 1048576.0);
#endif
    run.previousWall = wall;
    if (exited) {
        run.notes << QStringLiteral("The measured process exited after %1 s.").arg(int(wall));
        finish(true);
        return;
    }
    run.cpu.write((QStringList{stamp, QString::number(run.pid), csvField(name), cpuValue, workingSet}.join(QLatin1Char(',')) + QLatin1Char('\n')).toUtf8());
    run.cpu.flush();
    ++run.cpuRows;
    if (run.gpu.isOpen() && (!run.smi || run.smi->state() == QProcess::NotRunning)) {
        if (run.smi) run.smi->deleteLater();
        auto* smi = new QProcess(this);
        run.smi = smi;
        run.smiPendingUnix = stamp;
        connect(smi, &QProcess::finished, this, [this, smi] {
            if (!run_ || run_->smi != smi || !run_->gpu.isOpen()) return;
            const auto lines = QString::fromLocal8Bit(smi->readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            const auto parts = lines.isEmpty() ? QStringList{} : lines.first().split(QLatin1Char(','));
            QStringList row{run_->smiPendingUnix};
            for (int i = 0; i < 8; ++i) {
                const auto token = i < parts.size() ? parts[i].trimmed() : QString();
                bool ok = false;
                const double value = QLocale::c().toDouble(token, &ok);
                row << (ok ? number(value) : QString());
            }
            run_->gpu.write((row.join(QLatin1Char(',')) + QLatin1Char('\n')).toUtf8());
            run_->gpu.flush();
            ++run_->gpuRows;
        });
        smi->start(nvidiaSmi_, {QString::fromLatin1(kGpuQuery), QStringLiteral("--format=csv,noheader,nounits")});
    }
    emit tick();
    if (wall >= seconds_) finish(false);
}

void VersionCompare::stop() {
    if (state_ == QLatin1String("countdown")) {
        countdownTimer_.stop();
        run_.reset();
        state_ = QStringLiteral("idle");
        side_.clear();
        refresh();
        setMessage(tr("Measurement cancelled."));
        return;
    }
    if (state_ == QLatin1String("collecting")) finish(true);
}

void VersionCompare::finish(bool early) {
    if (!run_) return;
    sampleTimer_.stop();
    run_->early = early;
    state_ = QStringLiteral("finishing");
    emit changed();
    auto* presentMon = run_->presentMon.data();
    if (presentMon && presentMon->state() != QProcess::NotRunning) {
        if (early) {
            presentMon->kill();
            run_->notes << QStringLiteral("Stopped early. PresentMon was stopped with the run.");
        } else {
            QTimer::singleShot(kPresentMonGraceMs, this, [this, presentMon] {
                if (!run_ || run_->presentMon != presentMon || presentMon->state() == QProcess::NotRunning) return;
                presentMon->kill();
                run_->notes << QStringLiteral("PresentMon was still running after the timed window. Only that PresentMon process was stopped.");
            });
        }
        return;   // finalize() runs from PresentMon's finished signal
    }
    finalize();
}

void VersionCompare::finalize() {
    if (!run_ || state_ != QLatin1String("finishing")) return;
    auto& run = *run_;
    if (run.smi && run.smi->state() != QProcess::NotRunning) run.smi->waitForFinished(3000);
    run.cpu.close();
    run.gpu.close();
    const auto phone = QDir(run.folder).filePath(QStringLiteral("photon-camera.csv"));
    if (!QFileInfo::exists(phone)) {
        QFile file(phone);
        if (file.open(QIODevice::WriteOnly)) file.write(QByteArray(kPhoneHeader) + "\n");
        run.notes << QStringLiteral("photon-camera.csv has a header only. Use the slow-motion delay test on the compare page, or fill trial, camera_fps, and frames_from_marker_to_panel from a phone slow-motion count.");
    }
    writeManifest();
    const bool ok = run.cpuRows > 0;
    const auto side = run.side;
    run_.reset();
    state_ = QStringLiteral("idle");
    side_.clear();
    refresh();
    if (!ok) setMessage(tr("Nothing was recorded."), true);
    else if (!originalInfo_.value(QStringLiteral("measured")).toBool()) setMessage(tr("This build is measured. Now measure the original Veyra."));
    else if (!forkInfo_.value(QStringLiteral("measured")).toBool()) setMessage(tr("Original measured. Close it, then measure this build."));
    else setMessage(tr("Comparison ready."));
    emit finished(ok);
}

void VersionCompare::writeManifest() {
    auto& run = *run_;
    QJsonObject manifest{
        {QStringLiteral("schema"), QStringLiteral("veyra-host-collect/1")},
        {QStringLiteral("collector"), QStringLiteral("veyra-in-app/1")},
        {QStringLiteral("app"), run.side},
        {QStringLiteral("exe_name"), QFileInfo(run.exe).fileName()},
        {QStringLiteral("exe_path"), QDir::toNativeSeparators(run.exe)},
        {QStringLiteral("pid"), qint64(run.pid)},
        {QStringLiteral("seconds_requested"), seconds_},
        {QStringLiteral("seconds_recorded"), run.clock.isValid() ? double(run.clock.elapsed()) / 1000.0 : 0.0},
        {QStringLiteral("stopped_early"), run.early},
        {QStringLiteral("started_local"), QDateTime::currentDateTime().addMSecs(run.clock.isValid() ? -run.clock.elapsed() : 0).toString(Qt::ISODate)},
        {QStringLiteral("display"), QJsonObject{{QStringLiteral("width"), kDisplayWidth}, {QStringLiteral("height"), kDisplayHeight},
                                                {QStringLiteral("refresh_hz"), kDisplayHz}, {QStringLiteral("detected"), false}}},
        {QStringLiteral("presentmon_started"), run.presentMonStarted},
        {QStringLiteral("presentmon_command"), QJsonArray::fromStringList(run.presentMonExe.isEmpty() ? QStringList{} : QStringList{run.presentMonExe} + run.presentMonArguments)},
        {QStringLiteral("nvidia_smi_query"), QJsonArray{QStringLiteral("nvidia-smi"), QString::fromLatin1(kGpuQuery), QStringLiteral("--format=csv,noheader,nounits")}},
        {QStringLiteral("gpu_name"), run.gpuName},
        {QStringLiteral("changed_driver_settings"), false},
        {QStringLiteral("notes"), QJsonArray::fromStringList(QStringList{
             QStringLiteral("Query only. GPU clocks, persistence, and power limits were not changed."),
             QStringLiteral("Collected from Settings > Compare with original in the CodyKoInABox build.")} + run.notes)},
    };
    QFile file(QDir(run.folder).filePath(QStringLiteral("collect-manifest.json")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) file.write(QJsonDocument(manifest).toJson(QJsonDocument::Indented));
}

QVariantMap VersionCompare::readInfo(const QString& folder) const {
    QVariantMap info{{QStringLiteral("measured"), false}};
    QFile file(QDir(folder).filePath(QStringLiteral("collect-manifest.json")));
    if (!file.open(QIODevice::ReadOnly)) return info;
    const auto manifest = QJsonDocument::fromJson(file.readAll()).object();
    if (manifest.value(QStringLiteral("schema")).toString() != QLatin1String("veyra-host-collect/1")) return info;
    info[QStringLiteral("measured")] = QFileInfo::exists(QDir(folder).filePath(QStringLiteral("cpu.csv")));
    info[QStringLiteral("exe")] = manifest.value(QStringLiteral("exe_path")).toString(manifest.value(QStringLiteral("exe_name")).toString());
    info[QStringLiteral("seconds")] = manifest.value(QStringLiteral("seconds_recorded")).toDouble(manifest.value(QStringLiteral("seconds_requested")).toDouble());
    info[QStringLiteral("stoppedEarly")] = manifest.value(QStringLiteral("stopped_early")).toBool();
    info[QStringLiteral("when")] = manifest.value(QStringLiteral("started_local")).toString();
    info[QStringLiteral("gpuName")] = manifest.value(QStringLiteral("gpu_name")).toString();
    info[QStringLiteral("presentMon")] = manifest.value(QStringLiteral("presentmon_started")).toBool();
    info[QStringLiteral("notes")] = manifest.value(QStringLiteral("notes")).toArray().toVariantList();
    return info;
}

void VersionCompare::refresh() {
    results_.clear();
    presentModes_.clear();
    slowMo_->setSession(session_);
    if (session_.isEmpty()) {
        originalInfo_ = {{QStringLiteral("measured"), false}};
        forkInfo_ = {{QStringLiteral("measured"), false}};
        emit changed();
        return;
    }
    const QDir session(session_);
    originalInfo_ = readInfo(session.filePath(QStringLiteral("original")));
    forkInfo_ = readInfo(session.filePath(QStringLiteral("fork")));
    const auto files = [&](const QString& side) {
        const QDir dir(session.filePath(side));
        return vc::CollectionFiles{readText(dir.filePath(QStringLiteral("presentmon.csv"))), readText(dir.filePath(QStringLiteral("gpu.csv"))),
                                   readText(dir.filePath(QStringLiteral("cpu.csv"))), readText(dir.filePath(QStringLiteral("photon-camera.csv")))};
    };
    const auto original = vc::readSide(files(QStringLiteral("original")));
    const auto fork = vc::readSide(files(QStringLiteral("fork")));
    originalInfo_[QStringLiteral("presentRows")] = qulonglong(original.presentRows);
    forkInfo_[QStringLiteral("presentRows")] = qulonglong(fork.presentRows);
    const auto rows = vc::compare(original, fork);
    QJsonArray jsonRows;
    QString markdown;
    QTextStream md(&markdown);
    md << "# Veyra: original vs this build\n\n"
       << "Delta is this build minus the original. Lower is better for latency, CPU, GPU load, power and memory.\n"
       << "PresentMon display times are operating-system estimates, not a photodetector. GPU rows are for the whole adapter.\n\n"
       << "| metric | unit | original p50 | this build p50 | delta p50 | original p95 | this build p95 | delta p95 | samples (orig / this) |\n"
       << "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |\n";
    const auto fmt = [](const vc::Distribution& d, double value) { return d.samples ? QString::number(value, 'f', 3) : QStringLiteral("n/a"); };
    for (const auto& row : rows) {
        QVariantMap item{{QStringLiteral("key"), QString::fromLatin1(row.info.key)},
                         {QStringLiteral("label"), QString::fromUtf8(row.info.label)},
                         {QStringLiteral("unit"), QString::fromUtf8(row.info.unit)},
                         {QStringLiteral("group"), QString::fromLatin1(row.info.group)},
                         {QStringLiteral("better"), QString::fromLatin1(betterName(row.info.better))},
                         {QStringLiteral("comparable"), row.comparable},
                         {QStringLiteral("original"), distributionMap(row.original)},
                         {QStringLiteral("fork"), distributionMap(row.fork)}};
        if (row.comparable) {
            item[QStringLiteral("delta")] = QVariantMap{{QStringLiteral("mean"), row.delta.mean}, {QStringLiteral("p50"), row.delta.p50},
                                                       {QStringLiteral("p95"), row.delta.p95}, {QStringLiteral("p99"), row.delta.p99}};
            item[QStringLiteral("verdict")] = QVariantMap{
                {QStringLiteral("mean"), vc::verdict(row, row.original.mean, row.delta.mean)},
                {QStringLiteral("p50"), vc::verdict(row, row.original.p50, row.delta.p50)},
                {QStringLiteral("p95"), vc::verdict(row, row.original.p95, row.delta.p95)},
                {QStringLiteral("p99"), vc::verdict(row, row.original.p99, row.delta.p99)}};
        }
        results_.push_back(item);
        jsonRows.push_back(QJsonObject::fromVariantMap(item));
        md << "| " << row.info.key << " | " << QString::fromUtf8(row.info.unit) << " | " << fmt(row.original, row.original.p50) << " | "
           << fmt(row.fork, row.fork.p50) << " | " << (row.comparable ? QString::number(row.delta.p50, 'f', 3) : QStringLiteral("n/a")) << " | "
           << fmt(row.original, row.original.p95) << " | " << fmt(row.fork, row.fork.p95) << " | "
           << (row.comparable ? QString::number(row.delta.p95, 'f', 3) : QStringLiteral("n/a")) << " | " << row.original.samples << " / "
           << row.fork.samples << " |\n";
    }
    const auto modes = [](const vc::Side& side) {
        QVariantMap out;
        for (const auto& [mode, count] : side.presentModes) out.insert(QString::fromStdString(mode), count);
        return out;
    };
    presentModes_ = {{QStringLiteral("original"), modes(original)}, {QStringLiteral("fork"), modes(fork)}};
    if (originalInfo_.value(QStringLiteral("measured")).toBool() && forkInfo_.value(QStringLiteral("measured")).toBool()) {
        QJsonObject report{{QStringLiteral("schema"), QStringLiteral("veyra-in-app-compare/1")},
                           {QStringLiteral("generated_local"), QDateTime::currentDateTime().toString(Qt::ISODate)},
                           {QStringLiteral("delta_definition"), QStringLiteral("this build (fork) minus original, in the metric's unit")},
                           {QStringLiteral("original"), QJsonObject::fromVariantMap(originalInfo_)},
                           {QStringLiteral("fork"), QJsonObject::fromVariantMap(forkInfo_)},
                           {QStringLiteral("present_mode"), QJsonObject::fromVariantMap(presentModes_)},
                           {QStringLiteral("metrics"), jsonRows}};
        ImageQualityCompare::addToReport(session_, report);
        QFile json(session.filePath(QStringLiteral("in-app-compare.json")));
        if (json.open(QIODevice::WriteOnly | QIODevice::Truncate)) json.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
        md << "\nFull report with definitions: " << copyHarnessCommandText() << "\n" << ImageQualityCompare::reportMarkdown(session_);
        md.flush();
        QFile file(session.filePath(QStringLiteral("in-app-compare.md")));
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) file.write(markdown.toUtf8());
    }
    emit changed();
}

void VersionCompare::newComparison() {
    if (state_ != QLatin1String("idle")) return;
    session_.clear();
    message_.clear();
    messageIsError_ = false;
    refresh();
}

void VersionCompare::openFolder() const {
    const auto path = !session_.isEmpty() && QFileInfo(session_).isDir() ? session_ : workRoot_;
    QDir().mkpath(path);
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void VersionCompare::openReport() const {
    const auto path = QDir(session_).filePath(QStringLiteral("in-app-compare.md"));
    if (!session_.isEmpty() && QFileInfo::exists(path)) QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    else openFolder();
}

QString VersionCompare::copyHarnessCommandText() const {
    const auto session = QDir::toNativeSeparators(session_.isEmpty() ? workRoot_ : session_);
    return QStringLiteral("py -3 tools\\measurement_harness\\harness.py compare-hosts --work-dir \"%1\"").arg(session);
}

QString VersionCompare::copyHarnessCommand() const {
    const auto command = copyHarnessCommandText();
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(command);
    return command;
}

void VersionCompare::loadSettings() {
    QFile file(QDir(workRoot_).filePath(QStringLiteral("compare-settings.json")));
    if (!file.open(QIODevice::ReadOnly)) return;
    const auto settings = QJsonDocument::fromJson(file.readAll()).object();
    originalExe_ = settings.value(QStringLiteral("originalExe")).toString();
    presentMonPath_ = settings.value(QStringLiteral("presentMonPath")).toString();
    seconds_ = std::clamp(settings.value(QStringLiteral("seconds")).toInt(seconds_), 5, 1800);
    startDelay_ = std::clamp(settings.value(QStringLiteral("startDelay")).toInt(startDelay_), 0, 60);
}

void VersionCompare::saveSettings() const {
    if (!activated_) return;
    if (!QDir().mkpath(workRoot_)) return;
    QFile file(QDir(workRoot_).filePath(QStringLiteral("compare-settings.json")));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("originalExe"), originalExe_},
                                         {QStringLiteral("presentMonPath"), presentMonPath_},
                                         {QStringLiteral("seconds"), seconds_},
                                         {QStringLiteral("startDelay"), startDelay_}})
                   .toJson(QJsonDocument::Indented));
}

void VersionCompare::loadLatestSession() {
    const QDir root(workRoot_);
    const auto names = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
    for (const auto& name : names) {
        const QDir dir(root.filePath(name));
        if (QFileInfo::exists(dir.filePath(QStringLiteral("original/collect-manifest.json")))
            || QFileInfo::exists(dir.filePath(QStringLiteral("fork/collect-manifest.json")))
            || QFileInfo::exists(dir.filePath(QStringLiteral("original/slowmo/slowmo.json")))
            || QFileInfo::exists(dir.filePath(QStringLiteral("fork/slowmo/slowmo.json")))
            || ImageQualityCompare::hasCapture(dir.absolutePath())) {
            session_ = QDir::toNativeSeparators(dir.absolutePath());
            break;
        }
    }
    refresh();
}

}  // namespace veyra::ui
