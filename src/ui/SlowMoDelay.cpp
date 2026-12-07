// SPDX-License-Identifier: GPL-3.0-only
// Settings -> Compare with original -> Slow-motion delay test (SlowMoDelay.h).
#include "veyra/ui/SlowMoDelay.h"

#include "SlowMoVideo.h"
#include "veyra/diagnostics/SlowMoDelay.h"
#include "veyra/diagnostics/VersionCompareReport.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QSaveFile>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace veyra::ui {
namespace sm = veyra::diagnostics::slowmo;
namespace vc = veyra::diagnostics::version_compare;

namespace {

constexpr const char* kSchema = "veyra-slowmo-delay/1";
// Strip colours match Theme.accentFrom (press) and Theme.padCross (screen).
constexpr QRgb kPressColour = 0xFFF0B17B;
constexpr QRgb kResponseColour = 0xFF6F9BE8;

QJsonArray rectJson(const QRectF& r) {
    if (r.isEmpty()) return {};
    return {r.x(), r.y(), r.width(), r.height()};
}

QRectF rectFrom(const QJsonValue& value) {
    const auto a = value.toArray();
    if (a.size() != 4) return {};
    return QRectF(a[0].toDouble(), a[1].toDouble(), a[2].toDouble(), a[3].toDouble()).intersected(QRectF(0, 0, 1, 1));
}

QVariant rectMap(const QRectF& r) {
    if (r.isEmpty()) return {};
    return QVariantMap{{QStringLiteral("x"), r.x()}, {QStringLiteral("y"), r.y()}, {QStringLiteral("w"), r.width()}, {QStringLiteral("h"), r.height()}};
}

sm::Params paramsFor(double fps) {
    sm::Params params;
    params.fps = fps;
    return params;
}

QImage gridImage(const sm::Track& track, std::size_t frame) {
    QImage image(track.cols, track.rows, QImage::Format_Grayscale8);
    const auto* cells = track.frame(frame);
    for (int r = 0; r < track.rows; ++r)
        std::copy(cells + std::ptrdiff_t(r) * track.cols, cells + std::ptrdiff_t(r + 1) * track.cols, image.scanLine(r));
    return image;
}

}  // namespace

struct SlowMoDelay::Grids {
    QString video;
    sm::Track input, screen;
};

struct SlowMoDelay::Job {
    std::atomic_bool cancel{false};
    std::atomic<int> permille{0};
};

SlowMoDelay::SlowMoDelay(QObject* parent) : QObject(parent) {
    progressTimer_.setInterval(100);
    connect(&progressTimer_, &QTimer::timeout, this, [this] {
        if (!job_) return;
        const double value = job_->permille.load(std::memory_order_relaxed) / 1000.0;
        if (std::abs(value - progress_) < 1e-9) return;
        progress_ = value;
        emit progressChanged();
    });
}

SlowMoDelay::~SlowMoDelay() {
    if (job_) job_->cancel = true;
    if (thread_) thread_->wait();
}

void SlowMoDelay::setHooks(std::function<QString()> ensureSession, std::function<bool()> canRun) {
    ensureSession_ = std::move(ensureSession);
    canRun_ = std::move(canRun);
}

int SlowMoDelay::indexOf(const QString& side) const {
    if (side == QLatin1String("original")) return 0;
    if (side == QLatin1String("fork")) return 1;
    return -1;
}

QString SlowMoDelay::folder(int side) const {
    if (session_.isEmpty()) return {};
    return QDir(session_).filePath(sideName(side));
}

double SlowMoDelay::fpsFor(const Side& side) const {
    if (side.fpsOverride > 0) return side.fpsOverride;
    if (side.declaredFps > 0) return side.declaredFps;
    return side.timestampFps;
}

void SlowMoDelay::setMessage(const QString& text, bool error) {
    message_ = text;
    messageIsError_ = error;
    emit changed();
}

void SlowMoDelay::setSession(const QString& path) {
    const auto clean = path.isEmpty() ? QString() : QDir::cleanPath(path);
    if (clean == session_) return;
    cancel();
    session_ = clean;
    for (int s = 0; s < 2; ++s) {
        sides_[s] = Side{};
        load(s);
    }
    message_.clear();
    messageIsError_ = false;
    emit changed();
}

// --- jobs ---------------------------------------------------------------

void SlowMoDelay::run(int side, const QString& what, std::function<std::function<void()>(Job&)> work) {
    auto job = std::make_shared<Job>();
    job_ = job;
    busySide_ = sideName(side);
    phase_ = what;
    progress_ = 0;
    message_.clear();
    messageIsError_ = false;
    progressTimer_.start();
    QThread* thread = QThread::create([this, job, work = std::move(work)] {
        auto apply = work(*job);
        QMetaObject::invokeMethod(
            this,
            [this, job, apply = std::move(apply)] {
                if (job_ != job) return;   // cancelled or replaced
                finishJob();
                if (!job->cancel.load() && apply) apply();
            },
            Qt::QueuedConnection);
    });
    thread_ = thread;
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    // Below the capture, processing and present threads; FFmpeg's own decoder
    // threads are capped at three (SlowMoVideo.cpp).
    thread->start(QThread::LowestPriority);
    emit changed();
    emit progressChanged();
}

void SlowMoDelay::finishJob() {
    job_.reset();
    progressTimer_.stop();
    busySide_.clear();
    phase_.clear();
    progress_ = 0;
    emit progressChanged();
    emit changed();
}

void SlowMoDelay::cancel() {
    if (!job_) return;
    job_->cancel = true;
    finishJob();
    setMessage(tr("Analysis cancelled."));
}

// --- user actions -------------------------------------------------------

void SlowMoDelay::importVideo(const QString& sideKey, const QUrl& url) {
    const int s = indexOf(sideKey);
    if (s < 0) return;
    if (busy() || (thread_ && thread_->isRunning())) {
        setMessage(tr("Wait for the current analysis to finish, or cancel it."), true);
        return;
    }
    if (canRun_ && !canRun_()) {
        setMessage(tr("A measurement is running. Import the video when it has finished."), true);
        return;
    }
    const auto path = url.isLocalFile() ? url.toLocalFile() : url.toString();
    if (!QFileInfo(path).isFile()) {
        setMessage(tr("The video was not found: %1").arg(QDir::toNativeSeparators(path)), true);
        return;
    }
    if (ensureSession_) session_ = QDir::cleanPath(ensureSession_());
    if (session_.isEmpty() || !QDir().mkpath(QDir(folder(s)).filePath(QStringLiteral("slowmo")))) {
        setMessage(tr("Could not create the results folder."), true);
        return;
    }
    const auto preview = QDir(folder(s)).filePath(QStringLiteral("slowmo/preview.png"));
    run(s, QStringLiteral("opening"), [this, s, path, preview](Job&) -> std::function<void()> {
        auto info = std::make_shared<slowmo_video::Info>(slowmo_video::probe(path));
        if (info->ok && !info->preview.save(preview, "PNG")) {
            info->ok = false;
            info->error = QStringLiteral("The preview picture could not be saved.");
        }
        return [this, s, path, info] {
            if (!info->ok) {
                setMessage(tr("Could not read the video: %1").arg(info->error), true);
                return;
            }
            auto& side = sides_[s];
            const bool sameFraming = side.width == info->width && side.height == info->height;
            side.video = path;
            side.codec = info->codec;
            side.width = info->width;
            side.height = info->height;
            side.rotation = info->rotation;
            side.declaredFps = info->declaredFps;
            side.timestampFps = 0;
            side.durationSeconds = info->durationSeconds;
            side.duplicateFraction = -1;
            side.grids.reset();
            // A second clip filmed from the same spot keeps its boxes.
            if (!sameFraming) {
                side.input = {};
                side.screen = {};
            }
            ++side.revision;
            save(s);
            setMessage(side.input.isEmpty() || side.screen.isEmpty() ? tr("Drag a box around the button, then one around the part of the screen that changes.")
                                                                     : tr("Boxes kept from the last clip. Check them, then press Analyze."));
        };
    });
}

void SlowMoDelay::setRegion(const QString& sideKey, const QString& which, double x, double y, double width, double height) {
    const int s = indexOf(sideKey);
    if (s < 0 || busy()) return;
    const QRectF rect = QRectF(x, y, width, height).normalized().intersected(QRectF(0, 0, 1, 1));
    if (rect.width() < 0.002 || rect.height() < 0.002) return;
    auto& side = sides_[s];
    if (which == QLatin1String("input")) side.input = rect;
    else if (which == QLatin1String("screen")) side.screen = rect;
    else return;
    side.grids.reset();   // the boxes changed: the old grids no longer match
    save(s);
    emit changed();
}

void SlowMoDelay::setFpsOverride(const QString& sideKey, double fps) {
    const int s = indexOf(sideKey);
    if (s < 0 || busy()) return;
    if (!(fps >= 0) || fps > 10000) return;
    auto& side = sides_[s];
    if (std::abs(side.fpsOverride - fps) < 1e-9) return;
    side.fpsOverride = fps;
    const double rate = fpsFor(side);
    if (side.grids && side.grids->video == side.video && rate > 0) {
        // The detector's time windows depend on the rate: detect again.
        detect(s);
        return;
    }
    for (auto& trial : side.trials) {
        if (trial.method != QLatin1String("manual") && trial.video == side.video && rate > 0) trial.fps = rate;
    }
    save(s);
    emit changed();
}

bool SlowMoDelay::analyze(const QString& sideKey) {
    const int s = indexOf(sideKey);
    if (s < 0) return false;
    if (busy() || (thread_ && thread_->isRunning())) {
        setMessage(tr("Wait for the current analysis to finish, or cancel it."), true);
        return false;
    }
    if (canRun_ && !canRun_()) {
        setMessage(tr("A measurement is running. Analyze when it has finished, so the numbers stay clean."), true);
        return false;
    }
    const auto& side = sides_[s];
    if (side.video.isEmpty() || !QFileInfo(side.video).isFile()) {
        setMessage(tr("Import the slow-motion video first."), true);
        return false;
    }
    if (side.input.isEmpty() || side.screen.isEmpty()) {
        setMessage(tr("Mark both boxes on the picture first: the button, and the part of the screen that changes."), true);
        return false;
    }
    const double rate = fpsFor(side);
    if (!(rate > 0)) {
        setMessage(tr("The video has no frame rate. Pick the camera's rate first."), true);
        return false;
    }
    const auto path = side.video;
    const auto input = side.input;
    const auto screen = side.screen;
    run(s, QStringLiteral("analyzing"), [this, s, path, input, screen, rate](Job& job) -> std::function<void()> {
        auto scan = std::make_shared<slowmo_video::Scan>(slowmo_video::scan(
            path, input, screen, [&job](double value) { job.permille.store(int(value * 1000.0), std::memory_order_relaxed); }, job.cancel));
        if (!scan->ok) {
            return [this, scan] {
                if (!scan->cancelled) setMessage(tr("The video could not be analysed: %1").arg(scan->error), true);
            };
        }
        auto grids = std::make_shared<Grids>();
        grids->video = path;
        grids->input = std::move(scan->input);
        grids->screen = std::move(scan->screen);
        auto analysis = std::make_shared<sm::Analysis>(sm::analyze(grids->input, grids->screen, paramsFor(rate)));
        const double timestampFps = scan->timestampFps;
        return [this, s, grids, analysis, rate, timestampFps] {
            auto& target = sides_[s];
            target.timestampFps = timestampFps;
            target.grids = grids;
            target.duplicateFraction = analysis->duplicateFraction;
            const int accepted = replaceTrials(s, *grids, *analysis, rate);
            ++target.revision;
            writeStrips(s);
            save(s);
            if (analysis->trials.empty())
                setMessage(tr("No presses were found. Check that the input box covers the button and that the phone did not move."), true);
            else
                setMessage(tr("%1 presses found, %2 with a screen response. Check each strip below and reject any that look wrong.")
                               .arg(analysis->trials.size())
                               .arg(accepted));
        };
    });
    return true;
}

int SlowMoDelay::replaceTrials(int s, const Grids& grids, const sm::Analysis& analysis, double rate) {
    auto& side = sides_[s];
    // A clip analysed again replaces its own trials; other clips and manual trials stay.
    std::erase_if(side.trials, [&](const Trial& t) { return t.method != QLatin1String("manual") && t.video == grids.video; });
    int accepted = 0;
    for (const auto& found : analysis.trials) {
        Trial trial;
        trial.method = QStringLiteral("video-auto");
        trial.video = grids.video;
        trial.press = found.press;
        trial.response = found.response;
        trial.frames = std::max(0, found.frames());
        trial.fps = rate;
        trial.accepted = found.accepted();
        trial.inputStrength = found.inputThreshold > 0 ? found.inputPeak / found.inputThreshold : 0;
        trial.screenStrength = found.screenThreshold > 0 ? found.screenPeak / found.screenThreshold : 0;
        if (found.outcome == sm::Outcome::NoResponse)
            trial.reason = tr("No screen change within %1 ms").arg(int(paramsFor(rate).maxResponseMs));
        else if (found.outcome == sm::Outcome::SameFrame)
            trial.reason = tr("The screen box changed in the press frame: camera shake, or the box sees your hand");
        else if (trial.screenStrength < 1.5)
            trial.reason = tr("Weak screen change: check the strip");
        accepted += trial.accepted ? 1 : 0;
        side.trials.push_back(trial);
    }
    return accepted;
}

void SlowMoDelay::detect(int s) {
    auto grids = sides_[s].grids;
    const double rate = fpsFor(sides_[s]);
    if (!grids || !(rate > 0)) return;
    run(s, QStringLiteral("analyzing"), [this, s, grids, rate](Job&) -> std::function<void()> {
        auto analysis = std::make_shared<sm::Analysis>(sm::analyze(grids->input, grids->screen, paramsFor(rate)));
        return [this, s, grids, analysis, rate] {
            auto& side = sides_[s];
            if (side.grids != grids) return;
            replaceTrials(s, *grids, *analysis, rate);
            ++side.revision;
            writeStrips(s);
            save(s);
            setMessage(tr("Frame rate changed, so the presses were detected again at %1 fps.").arg(rate, 0, 'f', 0));
        };
    });
}

void SlowMoDelay::setAccepted(const QString& sideKey, int index, bool accepted) {
    const int s = indexOf(sideKey);
    if (s < 0 || busy() || index < 0 || std::size_t(index) >= sides_[s].trials.size()) return;
    auto& trial = sides_[s].trials[std::size_t(index)];
    if (accepted && (trial.frames <= 0 || !(trial.fps > 0))) {
        setMessage(tr("This trial has no screen response to keep. Move its edges first, or reject it."), true);
        return;
    }
    if (trial.accepted == accepted) return;
    trial.accepted = accepted;
    if (!accepted) trial.reason = tr("Rejected by you");
    else if (trial.reason == tr("Rejected by you")) trial.reason.clear();
    save(s);
    emit changed();
}

void SlowMoDelay::nudge(const QString& sideKey, int index, const QString& edge, int frames) {
    const int s = indexOf(sideKey);
    if (s < 0 || busy() || index < 0 || std::size_t(index) >= sides_[s].trials.size() || frames == 0) return;
    auto& side = sides_[s];
    auto& trial = side.trials[std::size_t(index)];
    if (!side.grids || trial.video != side.grids->video || trial.press < 0) return;
    const int last = int(std::min(side.grids->input.frames(), side.grids->screen.frames())) - 1;
    if (edge == QLatin1String("press")) {
        trial.press = std::clamp(trial.press + frames, 0, last);
    } else if (edge == QLatin1String("response")) {
        const int from = trial.response >= 0 ? trial.response : trial.press;
        trial.response = std::clamp(from + frames, 0, last);
    } else {
        return;
    }
    trial.method = QStringLiteral("video-adjusted");
    if (trial.response > trial.press) {
        trial.frames = trial.response - trial.press;
        trial.accepted = true;
        trial.reason.clear();
    } else {
        trial.frames = 0;
        trial.accepted = false;
        trial.reason = tr("The screen change must come after the press");
    }
    ++side.revision;
    writeStrip(s, std::size_t(index));
    save(s);
    emit changed();
}

bool SlowMoDelay::addManual(const QString& sideKey, int frames, double fps) {
    const int s = indexOf(sideKey);
    if (s < 0 || busy()) return false;
    if (frames <= 0 || !(fps >= 1) || fps > 10000) {
        setMessage(tr("Enter the frame count (1 or more) and the camera's frame rate."), true);
        return false;
    }
    if (session_.isEmpty() && ensureSession_) session_ = QDir::cleanPath(ensureSession_());
    if (session_.isEmpty() || !QDir().mkpath(folder(s))) {
        setMessage(tr("Could not create the results folder."), true);
        return false;
    }
    Trial trial;
    trial.method = QStringLiteral("manual");
    trial.frames = frames;
    trial.fps = fps;
    trial.accepted = true;
    sides_[s].trials.push_back(trial);
    ++sides_[s].revision;
    writeStrips(s);
    save(s);
    message_.clear();
    emit changed();
    return true;
}

void SlowMoDelay::removeTrial(const QString& sideKey, int index) {
    const int s = indexOf(sideKey);
    if (s < 0 || busy() || index < 0 || std::size_t(index) >= sides_[s].trials.size()) return;
    sides_[s].trials.erase(sides_[s].trials.begin() + index);
    ++sides_[s].revision;
    writeStrips(s);
    save(s);
    emit changed();
}

void SlowMoDelay::clearTrials(const QString& sideKey) {
    const int s = indexOf(sideKey);
    if (s < 0 || busy()) return;
    sides_[s].trials.clear();
    ++sides_[s].revision;
    writeStrips(s);
    save(s);
    emit changed();
}

void SlowMoDelay::openFolder(const QString& sideKey) {
    const int s = indexOf(sideKey);
    if (s < 0) return;
    if (session_.isEmpty() && ensureSession_) session_ = QDir::cleanPath(ensureSession_());
    if (session_.isEmpty()) return;
    QDir().mkpath(folder(s));
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder(s)));
}

// --- strips -------------------------------------------------------------

void SlowMoDelay::writeStrip(int s, std::size_t index) const {
    const auto& side = sides_[s];
    const auto path = QDir(folder(s)).filePath(QStringLiteral("slowmo/trial-%1.png").arg(index + 1, 2, 10, QLatin1Char('0')));
    const auto& trial = side.trials[index];
    if (!side.grids || trial.video != side.grids->video || trial.press < 0) {
        QFile::remove(path);
        return;
    }
    const auto& grids = *side.grids;
    const int n = int(std::min(grids.input.frames(), grids.screen.frames()));
    // A few frames either side of the press and the response, one column per
    // camera frame; a long gap in between is shown as a narrow empty column.
    std::vector<int> columns;
    const int first = std::max(0, trial.press - 3);
    const int last = std::min(n - 1, trial.response >= 0 ? trial.response + 3 : trial.press + 24);
    if (last - first + 1 <= 36) {
        for (int f = first; f <= last; ++f) columns.push_back(f);
    } else {
        for (int f = first; f <= trial.press + 12; ++f) columns.push_back(f);
        columns.push_back(-1);
        for (int f = std::max(trial.press + 13, last - 15); f <= last; ++f) columns.push_back(f);
    }
    constexpr int cellH = 34, pad = 3, gapW = 10;
    const auto widthFor = [](const sm::Track& t) { return std::clamp(int(std::lround(double(cellH) * t.cols / std::max(1, t.rows))), 14, 80); };
    const int columnW = std::max(widthFor(grids.input), widthFor(grids.screen)) + 2 * pad;
    int width = pad;
    for (const int f : columns) width += f < 0 ? gapW : columnW;
    width += pad;
    QImage strip(width, 2 * cellH + 6 * pad, QImage::Format_RGB32);
    strip.fill(QColor(0x10, 0x10, 0x14));
    QPainter painter(&strip);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    int x = pad;
    for (const int f : columns) {
        if (f < 0) {
            painter.fillRect(QRect(x + gapW / 2 - 1, pad, 2, strip.height() - 2 * pad), QColor(0x50, 0x50, 0x58));
            x += gapW;
            continue;
        }
        const QRect inputRect(x + pad, 2 * pad, columnW - 2 * pad, cellH);
        const QRect screenRect(x + pad, 4 * pad + cellH, columnW - 2 * pad, cellH);
        painter.drawImage(inputRect, gridImage(grids.input, std::size_t(f)));
        painter.drawImage(screenRect, gridImage(grids.screen, std::size_t(f)));
        const QRect column(x + 1, 1, columnW - 2, strip.height() - 2);
        if (f == trial.press) painter.setPen(QPen(QColor::fromRgb(kPressColour), 2));
        else if (f == trial.response) painter.setPen(QPen(QColor::fromRgb(kResponseColour), 2));
        else painter.setPen(Qt::NoPen);
        if (f == trial.press || f == trial.response) painter.drawRect(column);
        x += columnW;
    }
    painter.end();
    strip.save(path, "PNG");
}

void SlowMoDelay::writeStrips(int s) const {
    if (session_.isEmpty()) return;
    const QDir dir(QDir(folder(s)).filePath(QStringLiteral("slowmo")));
    for (const auto& name : dir.entryList({QStringLiteral("trial-*.png")}, QDir::Files)) QFile::remove(dir.filePath(name));
    for (std::size_t i = 0; i < sides_[s].trials.size(); ++i) writeStrip(s, i);
}

// --- files --------------------------------------------------------------

void SlowMoDelay::save(int s) {
    if (session_.isEmpty()) return;
    const auto& side = sides_[s];
    const QDir dir(folder(s));
    QDir().mkpath(dir.filePath(QStringLiteral("slowmo")));
    const sm::Params params = paramsFor(fpsFor(side));
    QJsonArray trials;
    std::vector<sm::CsvTrial> rows;
    int number = 0;
    for (const auto& t : side.trials) {
        const auto name = QFileInfo(t.video).fileName();
        trials.push_back(QJsonObject{{QStringLiteral("trial"), ++number},
                                     {QStringLiteral("method"), t.method},
                                     {QStringLiteral("video"), t.video},
                                     {QStringLiteral("press_frame"), t.press},
                                     {QStringLiteral("response_frame"), t.response},
                                     {QStringLiteral("frames"), t.frames},
                                     {QStringLiteral("camera_fps"), t.fps},
                                     {QStringLiteral("delay_ms"), sm::delayMs(t.frames, t.fps)},
                                     {QStringLiteral("accepted"), t.accepted},
                                     {QStringLiteral("reason"), t.reason},
                                     {QStringLiteral("input_strength"), t.inputStrength},
                                     {QStringLiteral("screen_strength"), t.screenStrength}});
        if (t.accepted && t.frames > 0 && t.fps > 0) rows.push_back({t.fps, t.frames, t.method.toStdString(), name.toStdString(), t.press, t.response});
    }
    const QJsonObject json{
        {QStringLiteral("schema"), QString::fromLatin1(kSchema)},
        {QStringLiteral("side"), sideName(s)},
        {QStringLiteral("video"), side.video},
        {QStringLiteral("codec"), side.codec},
        {QStringLiteral("width"), side.width},
        {QStringLiteral("height"), side.height},
        {QStringLiteral("rotation"), side.rotation},
        {QStringLiteral("declared_fps"), side.declaredFps},
        {QStringLiteral("timestamp_fps"), side.timestampFps},
        {QStringLiteral("fps_override"), side.fpsOverride},
        {QStringLiteral("duration_s"), side.durationSeconds},
        {QStringLiteral("duplicate_fraction"), side.duplicateFraction},
        {QStringLiteral("input_region"), rectJson(side.input)},
        {QStringLiteral("screen_region"), rectJson(side.screen)},
        {QStringLiteral("detector"), QJsonObject{{QStringLiteral("max_response_ms"), params.maxResponseMs},
                                                 {QStringLiteral("rest_ms"), params.restMs},
                                                 {QStringLiteral("min_press_gap_ms"), params.minPressGapMs},
                                                 {QStringLiteral("pre_window_ms"), params.preWindowMs},
                                                 {QStringLiteral("input_k"), params.inputK},
                                                 {QStringLiteral("input_floor"), params.inputFloor},
                                                 {QStringLiteral("screen_k"), params.screenK},
                                                 {QStringLiteral("screen_floor"), params.screenFloor},
                                                 {QStringLiteral("screen_motion_factor"), params.screenMotionFactor}}},
        {QStringLiteral("uncertainty"), QStringLiteral("Each trial is whole camera frames: +/- one camera frame (1000 / camera_fps ms). "
                                                       "The panel adds up to one refresh depending on where the screen box sits.")},
        {QStringLiteral("trials"), trials},
    };
    QSaveFile file(dir.filePath(QStringLiteral("slowmo/slowmo.json")));
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(json).toJson(QJsonDocument::Indented));
        file.commit();
    }
    QSaveFile csv(dir.filePath(QStringLiteral("photon-camera.csv")));
    if (csv.open(QIODevice::WriteOnly)) {
        const auto text = sm::photonCsv(rows);
        csv.write(text.data(), qint64(text.size()));
        csv.commit();
    }
    emit saved();
}

void SlowMoDelay::load(int s) {
    if (session_.isEmpty()) return;
    auto& side = sides_[s];
    const QDir dir(folder(s));
    QFile file(dir.filePath(QStringLiteral("slowmo/slowmo.json")));
    if (file.open(QIODevice::ReadOnly)) {
        const auto json = QJsonDocument::fromJson(file.readAll()).object();
        if (json.value(QStringLiteral("schema")).toString() == QLatin1String(kSchema)) {
            side.video = json.value(QStringLiteral("video")).toString();
            side.codec = json.value(QStringLiteral("codec")).toString();
            side.width = json.value(QStringLiteral("width")).toInt();
            side.height = json.value(QStringLiteral("height")).toInt();
            side.rotation = json.value(QStringLiteral("rotation")).toInt();
            side.declaredFps = json.value(QStringLiteral("declared_fps")).toDouble();
            side.timestampFps = json.value(QStringLiteral("timestamp_fps")).toDouble();
            side.fpsOverride = json.value(QStringLiteral("fps_override")).toDouble();
            side.durationSeconds = json.value(QStringLiteral("duration_s")).toDouble();
            side.duplicateFraction = json.value(QStringLiteral("duplicate_fraction")).toDouble(-1);
            side.input = rectFrom(json.value(QStringLiteral("input_region")));
            side.screen = rectFrom(json.value(QStringLiteral("screen_region")));
            for (const auto& value : json.value(QStringLiteral("trials")).toArray()) {
                const auto o = value.toObject();
                Trial t;
                t.method = o.value(QStringLiteral("method")).toString(QStringLiteral("manual"));
                t.video = o.value(QStringLiteral("video")).toString();
                t.press = o.value(QStringLiteral("press_frame")).toInt(-1);
                t.response = o.value(QStringLiteral("response_frame")).toInt(-1);
                t.frames = o.value(QStringLiteral("frames")).toInt();
                t.fps = o.value(QStringLiteral("camera_fps")).toDouble();
                t.accepted = o.value(QStringLiteral("accepted")).toBool();
                t.reason = o.value(QStringLiteral("reason")).toString();
                t.inputStrength = o.value(QStringLiteral("input_strength")).toDouble();
                t.screenStrength = o.value(QStringLiteral("screen_strength")).toDouble();
                side.trials.push_back(t);
            }
            return;
        }
    }
    // No analysis yet: a photon-camera.csv filled by hand (the harness format)
    // shows up as manual trials.
    QFile csvFile(dir.filePath(QStringLiteral("photon-camera.csv")));
    if (!csvFile.open(QIODevice::ReadOnly)) return;
    const auto bytes = csvFile.readAll();
    const auto csv = vc::parseCsv(std::string_view(bytes.constData(), std::size_t(bytes.size())));
    const int fps = vc::column(csv, {"camera_fps"});
    const int frames = vc::column(csv, {"frames_from_marker_to_panel"});
    if (fps < 0 || frames < 0) return;
    for (const auto& row : csv.rows) {
        const auto f = vc::number(vc::cell(row, fps));
        const auto n = vc::number(vc::cell(row, frames));
        if (!f || !n || *f <= 0) continue;
        Trial t;
        t.method = QStringLiteral("manual");
        t.fps = *f;
        t.frames = int(std::lround(*n));
        t.accepted = t.frames > 0;
        side.trials.push_back(t);
    }
}

// --- page model ---------------------------------------------------------

QVariantMap SlowMoDelay::sideMap(int s) const {
    const auto& side = sides_[s];
    const double rate = fpsFor(side);
    QVariantMap out;
    out[QStringLiteral("video")] = QDir::toNativeSeparators(side.video);
    out[QStringLiteral("videoName")] = QFileInfo(side.video).fileName();
    out[QStringLiteral("codec")] = side.codec;
    out[QStringLiteral("width")] = side.width;
    out[QStringLiteral("height")] = side.height;
    out[QStringLiteral("declaredFps")] = side.declaredFps;
    out[QStringLiteral("timestampFps")] = side.timestampFps;
    out[QStringLiteral("fpsOverride")] = side.fpsOverride;
    out[QStringLiteral("fps")] = rate;
    out[QStringLiteral("frameMs")] = sm::frameMs(rate);
    out[QStringLiteral("durationSeconds")] = side.durationSeconds;
    out[QStringLiteral("inputRegion")] = rectMap(side.input);
    out[QStringLiteral("screenRegion")] = rectMap(side.screen);
    const bool videoThere = !side.video.isEmpty() && QFileInfo(side.video).isFile();
    out[QStringLiteral("videoFound")] = videoThere;
    out[QStringLiteral("canAnalyze")] = videoThere && !side.input.isEmpty() && !side.screen.isEmpty() && rate > 0;
    out[QStringLiteral("analyzed")] = side.grids && side.grids->video == side.video;
    const auto preview = QDir(folder(s)).filePath(QStringLiteral("slowmo/preview.png"));
    out[QStringLiteral("preview")] = !session_.isEmpty() && !side.video.isEmpty() && QFileInfo::exists(preview)
                                         ? QUrl::fromLocalFile(preview).toString() + QStringLiteral("?r=%1").arg(side.revision)
                                         : QString();

    QVariantList trials;
    std::vector<double> delays;
    for (std::size_t i = 0; i < side.trials.size(); ++i) {
        const auto& t = side.trials[i];
        const auto strip = QDir(folder(s)).filePath(QStringLiteral("slowmo/trial-%1.png").arg(int(i) + 1, 2, 10, QLatin1Char('0')));
        const bool hasStrip = side.grids && t.video == side.grids->video && t.press >= 0 && QFileInfo::exists(strip);
        trials.push_back(QVariantMap{{QStringLiteral("index"), int(i)},
                                     {QStringLiteral("method"), t.method},
                                     {QStringLiteral("videoName"), QFileInfo(t.video).fileName()},
                                     {QStringLiteral("press"), t.press},
                                     {QStringLiteral("response"), t.response},
                                     {QStringLiteral("frames"), t.frames},
                                     {QStringLiteral("fps"), t.fps},
                                     {QStringLiteral("delayMs"), sm::delayMs(t.frames, t.fps)},
                                     {QStringLiteral("frameMs"), sm::frameMs(t.fps)},
                                     {QStringLiteral("accepted"), t.accepted},
                                     {QStringLiteral("reason"), t.reason},
                                     {QStringLiteral("canNudge"), hasStrip},
                                     {QStringLiteral("strip"), hasStrip ? QUrl::fromLocalFile(strip).toString() + QStringLiteral("?r=%1").arg(side.revision)
                                                                        : QString()}});
        if (t.accepted && t.frames > 0 && t.fps > 0) delays.push_back(sm::delayMs(t.frames, t.fps));
    }
    out[QStringLiteral("trials")] = trials;
    const auto d = vc::distribution(delays);
    out[QStringLiteral("stats")] = QVariantMap{{QStringLiteral("count"), qulonglong(d.samples)}, {QStringLiteral("median"), d.p50},
                                               {QStringLiteral("p95"), d.p95},       {QStringLiteral("mean"), d.mean},
                                               {QStringLiteral("min"), d.min},       {QStringLiteral("max"), d.max}};

    QStringList warnings;
    const bool askedForRate = videoThere && side.fpsOverride <= 0 && side.declaredFps > 0 && side.declaredFps < 100;
    if (askedForRate)
        warnings << tr("The file says %1 fps. Phones often save slow motion at a 30 fps playback rate. If you filmed at 240 fps, pick 240 above.")
                        .arg(side.declaredFps, 0, 'f', 0);
    if (side.duplicateFraction > 0.3)
        warnings << tr("%1% of frames repeat the one before. This looks like a converted copy, not the camera's own file, so delays would be off by whole frames. Copy the original clip from the phone.")
                        .arg(int(std::lround(side.duplicateFraction * 100)));
    if (side.timestampFps > 0 && side.declaredFps > 0 && side.fpsOverride <= 0 && std::abs(side.timestampFps / side.declaredFps - 1.0) > 0.05)
        warnings << tr("The frame timestamps average %1 fps, the file says %2 fps (variable frame rate). Delays use %2 fps.")
                        .arg(side.timestampFps, 0, 'f', 1)
                        .arg(side.declaredFps, 0, 'f', 1);
    if (videoThere && rate > 0 && rate < 100 && !askedForRate)
        warnings << tr("At %1 fps a trial is only good to ±%2 ms. Use 240 fps if the phone has it.").arg(rate, 0, 'f', 0).arg(sm::frameMs(rate), 0, 'f', 1);
    if (!side.video.isEmpty() && !videoThere) warnings << tr("The video file has moved. Import it again to re-analyse; the trials below are kept.");
    if (!side.trials.empty() && d.samples < std::size_t(minimumTrials()))
        warnings << tr("%1 accepted trials. At least %2 are needed for a trustworthy median; 20 is better.").arg(d.samples).arg(minimumTrials());
    out[QStringLiteral("warnings")] = warnings;
    return out;
}

QVariantMap SlowMoDelay::summary() const {
    std::vector<double> sides[2];
    double resolution = 0;
    for (int s = 0; s < 2; ++s) {
        for (const auto& t : sides_[s].trials) {
            if (!t.accepted || t.frames <= 0 || t.fps <= 0) continue;
            sides[s].push_back(sm::delayMs(t.frames, t.fps));
            resolution = std::max(resolution, sm::frameMs(t.fps));
        }
    }
    QVariantMap out;
    const auto stats = [](const std::vector<double>& v) {
        const auto d = vc::distribution(v);
        return QVariantMap{{QStringLiteral("count"), qulonglong(d.samples)}, {QStringLiteral("median"), d.p50}, {QStringLiteral("p95"), d.p95}};
    };
    out[QStringLiteral("original")] = stats(sides[0]);
    out[QStringLiteral("fork")] = stats(sides[1]);
    out[QStringLiteral("resolutionMs")] = resolution;
    const bool comparable = !sides[0].empty() && !sides[1].empty();
    out[QStringLiteral("comparable")] = comparable;
    out[QStringLiteral("enough")] = sides[0].size() >= std::size_t(minimumTrials()) && sides[1].size() >= std::size_t(minimumTrials());
    if (comparable) {
        const auto diff = sm::compareMedians(sides[0], sides[1], resolution);
        out[QStringLiteral("delta")] = diff.delta;
        out[QStringLiteral("low")] = diff.low;
        out[QStringLiteral("high")] = diff.high;
        out[QStringLiteral("clear")] = diff.clear;
    }
    return out;
}

}  // namespace veyra::ui
