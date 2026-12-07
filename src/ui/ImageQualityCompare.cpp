// SPDX-License-Identifier: GPL-3.0-only
// Settings -> Compare with original -> Picture quality (ImageQualityCompare.h).
#include "veyra/ui/ImageQualityCompare.h"

#include "ImageQualityCapture.h"
#include "veyra/diagnostics/ImageQuality.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QStringList>
#include <QTextStream>
#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <cmath>
#include <optional>

namespace veyra::ui {
namespace iq = veyra::diagnostics::image_quality;

namespace {

constexpr int kFramesPerSide = 6;
constexpr int kFrameIntervalMs = 80;
// Below this the frames of one grab differ visibly: the game was not paused.
constexpr double kStablePsnrDb = 40.0;

const QString kFolder = QStringLiteral("image-quality");

QString sideFile(const QString& side, const char* suffix) { return side + QLatin1String(suffix); }

QJsonValue optionalNumber(const std::optional<double>& value) { return value ? QJsonValue(*value) : QJsonValue(QJsonValue::Null); }

QJsonObject statsJson(const iq::Stats& s) {
    QJsonObject out;
    for (const auto& info : iq::metricInfo()) out.insert(QString::fromLatin1(info.key), s.*info.field);
    return out;
}

double statValue(const QJsonObject& stats, const iq::MetricInfo& info) { return stats.value(QString::fromLatin1(info.key)).toDouble(); }

bool writeJson(const QString& path, const QJsonObject& object) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return file.write(QJsonDocument(object).toJson(QJsonDocument::Indented)) > 0;
}

QJsonObject readJson(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool savePng(const iq::Image& image, const QString& path) {
    if (image.empty()) return false;
    const QImage view(image.rgb.data(), image.width, image.height, image.width * 3, QImage::Format_RGB888);
    return view.save(path, "PNG");
}

iq::Image loadPng(const QString& path) {
    QImage image(path);
    if (image.isNull()) return {};
    image = image.convertToFormat(QImage::Format_RGB888);
    iq::Image out{image.width(), image.height(), std::vector<std::uint8_t>(std::size_t(image.width()) * std::size_t(image.height()) * 3)};
    for (int y = 0; y < image.height(); ++y)
        std::copy_n(image.constScanLine(y), std::size_t(image.width()) * 3, out.rgb.data() + std::size_t(y) * std::size_t(image.width()) * 3);
    return out;
}

// Both sides are in `folder`: align, measure, write the pair files.
QString analyzePair(const QString& folder) {
    const QDir dir(folder);
    const auto originalMeta = readJson(dir.filePath(QStringLiteral("original.json")));
    const auto forkMeta = readJson(dir.filePath(QStringLiteral("fork.json")));
    const auto original = loadPng(dir.filePath(QStringLiteral("original.png")));
    const auto fork = loadPng(dir.filePath(QStringLiteral("fork.png")));
    if (original.empty() || fork.empty()) return QStringLiteral("A grabbed picture could not be read back.");
    const auto pair = iq::comparePair(original, fork);
    if (pair.width < 16 || pair.height < 16) return QStringLiteral("The two pictures do not overlap.");
    savePng(pair.alignedOriginal, dir.filePath(QStringLiteral("aligned-original.png")));
    savePng(pair.alignedFork, dir.filePath(QStringLiteral("aligned-fork.png")));
    savePng(pair.difference, dir.filePath(QStringLiteral("difference.png")));

    const auto spreadO = originalMeta.value(QStringLiteral("spread")).toObject();
    const auto spreadF = forkMeta.value(QStringLiteral("spread")).toObject();
    QJsonArray rows;
    for (const auto& info : iq::metricInfo()) {
        const auto key = QString::fromLatin1(info.key);
        const double o = pair.original.*info.field, f = pair.fork.*info.field;
        const double so = spreadO.value(key).toDouble(), sf = spreadF.value(key).toDouble();
        rows.push_back(QJsonObject{{QStringLiteral("key"), key},
                                   {QStringLiteral("label"), QString::fromUtf8(info.label)},
                                   {QStringLiteral("unit"), QString::fromUtf8(info.unit)},
                                   {QStringLiteral("better"), info.better == iq::Better::Lower ? QStringLiteral("lower")
                                                              : info.better == iq::Better::Higher ? QStringLiteral("higher")
                                                                                                  : QStringLiteral("neutral")},
                                   {QStringLiteral("original"), o},
                                   {QStringLiteral("fork"), f},
                                   {QStringLiteral("delta"), f - o},
                                   {QStringLiteral("spread_original"), so},
                                   {QStringLiteral("spread_fork"), sf},
                                   {QStringLiteral("verdict"), iq::verdict(info, o, f, so, sf)}});
    }
    QJsonArray notes;
    if (!pair.aligned)
        notes.push_back(QStringLiteral("The two pictures do not line up (correlation %1). They are probably not the same frame; pause the game on one frame and grab both again.")
                            .arg(pair.shift.score, 0, 'f', 2));
    if (pair.resized)
        notes.push_back(QStringLiteral("The grabs differ in size (original %1x%2, this build %3x%4); both were area-scaled to %5x%6 before comparing.")
                            .arg(pair.originalWidth).arg(pair.originalHeight).arg(pair.forkWidth).arg(pair.forkHeight)
                            .arg(std::min(pair.originalWidth, pair.forkWidth)).arg(std::min(pair.originalHeight, pair.forkHeight)));
    if (pair.aspectDiffers) notes.push_back(QStringLiteral("The windows have different shapes, so part of one picture is stretched or cut off. Use the same window or fullscreen on both."));
    if (originalMeta.value(QStringLiteral("hdr")).toBool() != forkMeta.value(QStringLiteral("hdr")).toBool())
        notes.push_back(QStringLiteral("One grab was taken with the desktop in HDR and one in SDR; brightness and colour numbers are not comparable."));
    for (const auto* side : {"original", "fork"}) {
        const auto& meta = QLatin1String(side) == QLatin1String("original") ? originalMeta : forkMeta;
        const auto worst = meta.value(QStringLiteral("worst_frame_psnr_db"));
        if (worst.isDouble() && worst.toDouble() < kStablePsnrDb)
            notes.push_back(QStringLiteral("The %1 picture changed while it was grabbed (frames %2 dB apart). Pause the game for a still frame.")
                                .arg(QLatin1String(side) == QLatin1String("original") ? QStringLiteral("original") : QStringLiteral("this build's"))
                                .arg(worst.toDouble(), 0, 'f', 1));
    }
    if (pair.shift.dx != 0 || pair.shift.dy != 0) {
        // candidate(x + dx, y + dy) shows reference(x, y): this build's picture sits dx right, dy down.
        QStringList parts;
        if (pair.shift.dx) parts << QStringLiteral("%1 px %2").arg(std::abs(pair.shift.dx)).arg(pair.shift.dx > 0 ? QStringLiteral("right") : QStringLiteral("left"));
        if (pair.shift.dy) parts << QStringLiteral("%1 px %2").arg(std::abs(pair.shift.dy)).arg(pair.shift.dy > 0 ? QStringLiteral("down") : QStringLiteral("up"));
        notes.push_back(QStringLiteral("This build's picture sits %1 of the original's; the pair was cropped to the overlap before comparing.")
                            .arg(parts.join(QStringLiteral(" and "))));
    }

    const auto& s = pair.similarity;
    const QJsonObject report{
        {QStringLiteral("schema"), QStringLiteral("veyra-image-quality/1")},
        {QStringLiteral("generated_local"), QDateTime::currentDateTime().toString(Qt::ISODate)},
        {QStringLiteral("method"), QStringLiteral("DXGI Desktop Duplication grab of each program's window on the same paused frame; "
                                                  "the frame most like the others of each grab. BT.709 coded luma; Gaussian SSIM "
                                                  "(11x11, sigma 1.5); PSNR against 255; area resize to the smaller grab, integer offset "
                                                  "with the best normalised cross-correlation (+-24 px), crop to the overlap. "
                                                  "Proxies, not perceived quality.")},
        {QStringLiteral("reference"), QStringLiteral("original")},
        {QStringLiteral("delta_definition"), QStringLiteral("this build (fork) minus original")},
        {QStringLiteral("original_size"), QJsonArray{pair.originalWidth, pair.originalHeight}},
        {QStringLiteral("fork_size"), QJsonArray{pair.forkWidth, pair.forkHeight}},
        {QStringLiteral("compared_size"), QJsonArray{pair.width, pair.height}},
        {QStringLiteral("resized"), pair.resized},
        {QStringLiteral("aspect_differs"), pair.aspectDiffers},
        {QStringLiteral("shift"), QJsonObject{{QStringLiteral("dx"), pair.shift.dx}, {QStringLiteral("dy"), pair.shift.dy},
                                              {QStringLiteral("score"), pair.shift.score}}},
        {QStringLiteral("aligned"), pair.aligned},
        {QStringLiteral("similarity"), QJsonObject{{QStringLiteral("ssim_y"), optionalNumber(s.ssimY)},
                                                   {QStringLiteral("psnr_y"), optionalNumber(s.psnrY)},
                                                   {QStringLiteral("psnr_rgb"), optionalNumber(s.psnrRgb)},
                                                   {QStringLiteral("mse_y"), s.mseY},
                                                   {QStringLiteral("mse_rgb"), s.mseRgb},
                                                   {QStringLiteral("mae_y"), s.maeY},
                                                   {QStringLiteral("changed_percent"), s.changedPercent},
                                                   {QStringLiteral("max_luma_diff"), s.maxLumaDiff}}},
        {QStringLiteral("metrics"), rows},
        {QStringLiteral("notes"), notes},
        {QStringLiteral("files"), QJsonObject{{QStringLiteral("original"), QStringLiteral("original.png")},
                                              {QStringLiteral("fork"), QStringLiteral("fork.png")},
                                              {QStringLiteral("aligned_original"), QStringLiteral("aligned-original.png")},
                                              {QStringLiteral("aligned_fork"), QStringLiteral("aligned-fork.png")},
                                              {QStringLiteral("difference"), QStringLiteral("difference.png")}}},
    };
    if (!writeJson(dir.filePath(QStringLiteral("image-quality.json")), report)) return QStringLiteral("Could not write image-quality.json.");

    QString markdown;
    QTextStream md(&markdown);
    const auto num = [](const std::optional<double>& v, int digits) { return v ? QString::number(*v, 'f', digits) : QStringLiteral("identical"); };
    md << "# Veyra picture quality: original vs this build\n\n"
       << "Same paused frame, grabbed from the screen. Proxies, not perceived quality: SSIM and PSNR say how alike the pictures are, "
          "not which looks better; sharpness also rises with over-sharpening and the noise estimate counts fine texture as noise.\n\n"
       << "- Compared size: " << pair.width << "x" << pair.height << (pair.resized ? " (resized)" : "") << "\n"
       << "- SSIM (luma): " << num(s.ssimY, 4) << "\n"
       << "- PSNR (luma): " << num(s.psnrY, 2) << " dB, RGB " << num(s.psnrRgb, 2) << " dB\n"
       << "- Pixels changed by more than " << iq::kChangedLevels << " levels: " << QString::number(s.changedPercent, 'f', 2) << "%\n\n"
       << "| metric | unit | original | this build | delta | verdict |\n| --- | --- | ---: | ---: | ---: | --- |\n";
    for (const auto& row : rows) {
        const auto o = row.toObject();
        const int v = o.value(QStringLiteral("verdict")).toInt();
        md << "| " << o.value(QStringLiteral("label")).toString() << " | " << o.value(QStringLiteral("unit")).toString() << " | "
           << QString::number(o.value(QStringLiteral("original")).toDouble(), 'f', 3) << " | "
           << QString::number(o.value(QStringLiteral("fork")).toDouble(), 'f', 3) << " | "
           << QString::number(o.value(QStringLiteral("delta")).toDouble(), 'f', 3) << " | "
           << (v < 0 ? "better" : v > 0 ? "worse" : "same") << " |\n";
    }
    for (const auto& note : notes) md << "\n- " << note.toString();
    md << "\n";
    md.flush();
    QFile file(dir.filePath(QStringLiteral("image-quality.md")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) file.write(markdown.toUtf8());

    // Keep the session report current when the performance side already wrote it.
    const auto session = QFileInfo(folder).absolutePath();
    const auto inApp = QDir(session).filePath(QStringLiteral("in-app-compare.json"));
    if (QFileInfo::exists(inApp)) {
        auto existing = readJson(inApp);
        if (!existing.isEmpty()) {
            existing.insert(QStringLiteral("image_quality"), report);
            writeJson(inApp, existing);
        }
    }
    return {};
}

// One side: grab, pick the steady frame, write <side>.png and <side>.json.
QString grabSide(const QString& side, quint32 pid, const QString& exe, const QString& folder) {
    if (!QDir().mkpath(folder)) return QStringLiteral("Could not create %1").arg(QDir::toNativeSeparators(folder));
    auto grab = image_capture::grabWindow(pid, kFramesPerSide, kFrameIntervalMs);
    if (!grab.error.empty()) return QString::fromStdString(grab.error) + QLatin1Char('.');
    std::vector<iq::Image> frames;
    std::vector<iq::Plane> lumas;
    for (auto& f : grab.frames) {
        frames.push_back(iq::Image{f.width, f.height, std::move(f.rgb)});
        lumas.push_back(iq::luma(frames.back()));
    }
    std::optional<double> worst;
    const auto chosen = iq::medoid(lumas, &worst);
    lumas.clear();
    std::vector<iq::Stats> perFrame;
    for (const auto& f : frames) perFrame.push_back(iq::stats(f));
    QJsonObject spread;
    for (const auto& info : iq::metricInfo()) {
        std::vector<double> values;
        for (const auto& s : perFrame) values.push_back(s.*info.field);
        spread.insert(QString::fromLatin1(info.key), iq::relativeSpread(values));
    }
    const auto& picture = frames[chosen];
    const auto& stats = perFrame[chosen];
    QJsonArray notes;
    if (stats.meanLuma < 1.0 && stats.contrast < 0.5)
        notes.push_back(QStringLiteral("The picture is black. The video may be stopped, or the window keeps itself out of screen captures."));
    if (grab.hdr) notes.push_back(QStringLiteral("The desktop was in HDR: the picture is stored PQ-coded (BT.2100), so it looks darker than on screen."));
    const QDir dir(folder);
    if (!savePng(picture, dir.filePath(sideFile(side, ".png")))) return QStringLiteral("Could not write the picture to %1").arg(QDir::toNativeSeparators(folder));
    const QJsonObject meta{
        {QStringLiteral("schema"), QStringLiteral("veyra-image-grab/1")},
        {QStringLiteral("side"), side},
        {QStringLiteral("exe_path"), QDir::toNativeSeparators(exe)},
        {QStringLiteral("pid"), qint64(pid)},
        {QStringLiteral("grabbed_local"), QDateTime::currentDateTime().toString(Qt::ISODate)},
        {QStringLiteral("method"), QStringLiteral("DXGI Desktop Duplication, window client area")},
        {QStringLiteral("format"), QString::fromStdString(grab.format)},
        {QStringLiteral("hdr"), grab.hdr},
        {QStringLiteral("window_title"), QString::fromStdString(grab.windowTitle)},
        {QStringLiteral("window_x"), grab.windowX},
        {QStringLiteral("window_y"), grab.windowY},
        {QStringLiteral("monitor_width"), grab.monitorWidth},
        {QStringLiteral("monitor_height"), grab.monitorHeight},
        {QStringLiteral("width"), picture.width},
        {QStringLiteral("height"), picture.height},
        {QStringLiteral("frames"), int(frames.size())},
        {QStringLiteral("unchanged_frames"), grab.unchangedFrames},
        {QStringLiteral("chosen_frame"), int(chosen)},
        {QStringLiteral("worst_frame_psnr_db"), optionalNumber(worst)},
        {QStringLiteral("stats"), statsJson(stats)},
        {QStringLiteral("spread"), spread},
        {QStringLiteral("notes"), notes},
    };
    if (!writeJson(dir.filePath(sideFile(side, ".json")), meta)) return QStringLiteral("Could not write %1.json").arg(side);
    return {};
}

QUrl fileUrl(const QString& path, int revision) {
    if (!QFileInfo::exists(path)) return {};
    auto url = QUrl::fromLocalFile(path);
    // The query changes the URL after a new grab so QML reloads the picture;
    // a file URL ignores it when opening.
    url.setQuery(QStringLiteral("r=%1").arg(revision));
    return url;
}

QVariantMap sideInfo(const QJsonObject& meta) {
    if (meta.value(QStringLiteral("schema")).toString() != QLatin1String("veyra-image-grab/1")) return {{QStringLiteral("captured"), false}};
    const auto worst = meta.value(QStringLiteral("worst_frame_psnr_db"));
    return {{QStringLiteral("captured"), true},
            {QStringLiteral("width"), meta.value(QStringLiteral("width")).toInt()},
            {QStringLiteral("height"), meta.value(QStringLiteral("height")).toInt()},
            {QStringLiteral("when"), meta.value(QStringLiteral("grabbed_local")).toString()},
            {QStringLiteral("frames"), meta.value(QStringLiteral("frames")).toInt()},
            {QStringLiteral("unchangedFrames"), meta.value(QStringLiteral("unchanged_frames")).toInt()},
            {QStringLiteral("stablePsnr"), worst.isDouble() ? QVariant(worst.toDouble()) : QVariant()},
            {QStringLiteral("steady"), !worst.isDouble() || worst.toDouble() >= kStablePsnrDb},
            {QStringLiteral("hdr"), meta.value(QStringLiteral("hdr")).toBool()},
            {QStringLiteral("format"), meta.value(QStringLiteral("format")).toString()},
            {QStringLiteral("windowTitle"), meta.value(QStringLiteral("window_title")).toString()},
            {QStringLiteral("notes"), meta.value(QStringLiteral("notes")).toArray().toVariantList()}};
}

}  // namespace

ImageQualityCompare::ImageQualityCompare(QObject* parent) : QObject(parent) {
    originalInfo_ = forkInfo_ = {{QStringLiteral("captured"), false}};
    similarity_ = {{QStringLiteral("available"), false}};
    countdownTimer_.setInterval(1000);
    connect(&countdownTimer_, &QTimer::timeout, this, [this] {
        if (--countdown_ <= 0) {
            countdownTimer_.stop();
            runGrab();
        }
        emit tick();
    });
}

ImageQualityCompare::~ImageQualityCompare() = default;

void ImageQualityCompare::setSessionFolder(const QString& folder) {
    if (folder == session_) return;
    session_ = folder;
    if (state_ == QLatin1String("countdown")) cancel();
    ++generation_;  // a grab still running belongs to the old session
    if (state_ != QLatin1String("idle")) {
        state_ = QStringLiteral("idle");
        side_.clear();
    }
    message_.clear();
    messageIsError_ = false;
    refresh();
}

void ImageQualityCompare::setMessage(const QString& text, bool error) {
    message_ = text;
    messageIsError_ = error;
    emit changed();
}

bool ImageQualityCompare::captureOriginal(const QString& originalExe, int delaySeconds, const QString& session) {
    if (state_ != QLatin1String("idle")) return false;
    const auto running = image_capture::processesFor(QDir::toNativeSeparators(originalExe).toStdWString());
    if (running.empty()) {
        setMessage(tr("The original Veyra is not running. Open it, start the capture there and pause the game first."), true);
        return false;
    }
    if (running.size() > 1) {
        setMessage(tr("%1 copies of the original Veyra are running. Close the extra ones first.").arg(running.size()), true);
        return false;
    }
    return start(QStringLiteral("original"), running.front(), originalExe, delaySeconds, session);
}

bool ImageQualityCompare::captureThisBuild(int delaySeconds, const QString& session) {
    if (state_ != QLatin1String("idle")) return false;
    return start(QStringLiteral("fork"), quint32(QCoreApplication::applicationPid()), QCoreApplication::applicationFilePath(), delaySeconds,
                 session);
}

bool ImageQualityCompare::start(const QString& side, quint32 pid, const QString& exe, int delaySeconds, const QString& session) {
#ifndef _WIN32
    Q_UNUSED(side) Q_UNUSED(pid) Q_UNUSED(exe) Q_UNUSED(delaySeconds) Q_UNUSED(session)
    setMessage(tr("Grabbing the picture needs Windows."), true);
    return false;
#else
    if (session.isEmpty()) {
        setMessage(tr("Could not create the results folder."), true);
        return false;
    }
    if (session != session_) {
        session_ = session;
        ++generation_;
        refresh();
    }
    side_ = side;
    pid_ = pid;
    exe_ = exe;
    countdown_ = std::clamp(delaySeconds, 0, 60);
    message_.clear();
    messageIsError_ = false;
    if (countdown_ > 0) {
        state_ = QStringLiteral("countdown");
        countdownTimer_.start();
        emit changed();
        emit tick();
    } else {
        runGrab();
    }
    return true;
#endif
}

void ImageQualityCompare::cancel() {
    if (state_ != QLatin1String("countdown")) return;
    countdownTimer_.stop();
    countdown_ = 0;
    state_ = QStringLiteral("idle");
    side_.clear();
    setMessage(tr("Picture grab cancelled."));
}

void ImageQualityCompare::runGrab() {
    state_ = QStringLiteral("capturing");
    emit changed();
    const auto folder = QDir(session_).filePath(kFolder);
    const auto side = side_;
    const auto pid = pid_;
    const auto exe = exe_;
    const int generation = generation_;
    QPointer<ImageQualityCompare> self(this);
    QThreadPool::globalInstance()->start([self, folder, side, pid, exe, generation] {
        // Below the player's threads: a grab can run while this build plays.
        auto* thread = QThread::currentThread();
        const auto priority = thread->priority();
        thread->setPriority(QThread::LowPriority);
        auto error = grabSide(side, pid, exe, folder);
        const QDir dir(folder);
        const bool pair = error.isEmpty() && QFileInfo::exists(dir.filePath(QStringLiteral("original.png")))
                          && QFileInfo::exists(dir.filePath(QStringLiteral("fork.png")));
        if (pair) {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation] {
                if (self && self->generation_ == generation && self->state_ == QLatin1String("capturing")) {
                    self->state_ = QStringLiteral("analyzing");
                    emit self->changed();
                }
            }, Qt::QueuedConnection);
            error = analyzePair(folder);
        }
        thread->setPriority(priority == QThread::InheritPriority ? QThread::NormalPriority : priority);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation, error, side] {
            if (self) self->grabDone(generation, error, side);
        }, Qt::QueuedConnection);
    });
}

void ImageQualityCompare::grabDone(int generation, const QString& error, const QString& side) {
    if (generation != generation_) return;
    state_ = QStringLiteral("idle");
    side_.clear();
    ++revision_;
    refresh();
    if (!error.isEmpty()) setMessage(error, true);
    else if (!forkInfo_.value(QStringLiteral("captured")).toBool()) setMessage(tr("Original picture grabbed. Close the original, start the capture here on the same paused frame, then grab this build."));
    else if (!originalInfo_.value(QStringLiteral("captured")).toBool()) setMessage(tr("This build's picture grabbed. Now grab the original on the same paused frame."));
    else if (!similarity_.value(QStringLiteral("aligned")).toBool()) setMessage(tr("The two pictures do not line up. Make sure both show the same paused frame."), true);
    else setMessage(side == QLatin1String("fork") ? tr("Picture comparison ready.") : tr("Picture comparison updated."));
    emit finished(error.isEmpty());
}

void ImageQualityCompare::refresh() {
    originalInfo_ = forkInfo_ = {{QStringLiteral("captured"), false}};
    similarity_ = {{QStringLiteral("available"), false}};
    results_.clear();
    notes_.clear();
    originalImage_ = forkImage_ = differenceImage_ = QUrl();
    if (session_.isEmpty()) {
        emit changed();
        return;
    }
    const QDir dir(QDir(session_).filePath(kFolder));
    originalInfo_ = sideInfo(readJson(dir.filePath(QStringLiteral("original.json"))));
    forkInfo_ = sideInfo(readJson(dir.filePath(QStringLiteral("fork.json"))));
    const auto report = readJson(dir.filePath(QStringLiteral("image-quality.json")));
    const bool both = originalInfo_.value(QStringLiteral("captured")).toBool() && forkInfo_.value(QStringLiteral("captured")).toBool();
    if (both && report.value(QStringLiteral("schema")).toString() == QLatin1String("veyra-image-quality/1")) {
        const auto s = report.value(QStringLiteral("similarity")).toObject();
        const auto shift = report.value(QStringLiteral("shift")).toObject();
        const auto size = report.value(QStringLiteral("compared_size")).toArray();
        similarity_ = {{QStringLiteral("available"), true},
                       {QStringLiteral("ssim"), s.value(QStringLiteral("ssim_y")).toVariant()},
                       {QStringLiteral("psnrY"), s.value(QStringLiteral("psnr_y")).toVariant()},
                       {QStringLiteral("psnrRgb"), s.value(QStringLiteral("psnr_rgb")).toVariant()},
                       {QStringLiteral("maeY"), s.value(QStringLiteral("mae_y")).toDouble()},
                       {QStringLiteral("changedPercent"), s.value(QStringLiteral("changed_percent")).toDouble()},
                       {QStringLiteral("maxLumaDiff"), s.value(QStringLiteral("max_luma_diff")).toDouble()},
                       {QStringLiteral("width"), size.at(0).toInt()},
                       {QStringLiteral("height"), size.at(1).toInt()},
                       {QStringLiteral("resized"), report.value(QStringLiteral("resized")).toBool()},
                       {QStringLiteral("aspectDiffers"), report.value(QStringLiteral("aspect_differs")).toBool()},
                       {QStringLiteral("shiftX"), shift.value(QStringLiteral("dx")).toInt()},
                       {QStringLiteral("shiftY"), shift.value(QStringLiteral("dy")).toInt()},
                       {QStringLiteral("alignment"), shift.value(QStringLiteral("score")).toDouble()},
                       {QStringLiteral("aligned"), report.value(QStringLiteral("aligned")).toBool()}};
        const auto rows = report.value(QStringLiteral("metrics")).toArray();
        for (const auto& value : rows) {
            const auto row = value.toObject();
            results_.push_back(QVariantMap{{QStringLiteral("key"), row.value(QStringLiteral("key")).toString()},
                                           {QStringLiteral("label"), row.value(QStringLiteral("label")).toString()},
                                           {QStringLiteral("unit"), row.value(QStringLiteral("unit")).toString()},
                                           {QStringLiteral("better"), row.value(QStringLiteral("better")).toString()},
                                           {QStringLiteral("original"), row.value(QStringLiteral("original")).toDouble()},
                                           {QStringLiteral("fork"), row.value(QStringLiteral("fork")).toDouble()},
                                           {QStringLiteral("delta"), row.value(QStringLiteral("delta")).toDouble()},
                                           {QStringLiteral("verdict"), row.value(QStringLiteral("verdict")).toInt()},
                                           {QStringLiteral("spreadOriginal"), row.value(QStringLiteral("spread_original")).toDouble()},
                                           {QStringLiteral("spreadFork"), row.value(QStringLiteral("spread_fork")).toDouble()}});
        }
        for (const auto& note : report.value(QStringLiteral("notes")).toArray()) notes_ << note.toString();
        originalImage_ = fileUrl(dir.filePath(QStringLiteral("aligned-original.png")), revision_);
        forkImage_ = fileUrl(dir.filePath(QStringLiteral("aligned-fork.png")), revision_);
        differenceImage_ = fileUrl(dir.filePath(QStringLiteral("difference.png")), revision_);
    }
    for (const auto* info : {&originalInfo_, &forkInfo_})
        for (const auto& note : info->value(QStringLiteral("notes")).toList()) notes_ << note.toString();
    notes_.removeDuplicates();
    emit changed();
}

void ImageQualityCompare::openFolder() const {
    const auto folder = session_.isEmpty() ? QString() : QDir(session_).filePath(kFolder);
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) return;
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void ImageQualityCompare::addToReport(const QString& session, QJsonObject& report) {
    if (session.isEmpty()) return;
    const auto quality = readJson(QDir(QDir(session).filePath(kFolder)).filePath(QStringLiteral("image-quality.json")));
    if (quality.value(QStringLiteral("schema")).toString() == QLatin1String("veyra-image-quality/1"))
        report.insert(QStringLiteral("image_quality"), quality);
}

QString ImageQualityCompare::reportMarkdown(const QString& session) {
    if (session.isEmpty() || !QFileInfo::exists(QDir(QDir(session).filePath(kFolder)).filePath(QStringLiteral("image-quality.md")))) return {};
    return QStringLiteral("\nPicture quality (same paused frame, grabbed from the screen): image-quality/image-quality.md\n");
}

bool ImageQualityCompare::hasCapture(const QString& session) {
    const QDir dir(QDir(session).filePath(kFolder));
    return QFileInfo::exists(dir.filePath(QStringLiteral("original.json"))) || QFileInfo::exists(dir.filePath(QStringLiteral("fork.json")));
}

}  // namespace veyra::ui
