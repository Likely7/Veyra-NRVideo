// SPDX-License-Identifier: GPL-3.0-only
// Settings -> Compare with original -> Slow-motion delay test (SlowMoVideo.h).
#include "SlowMoVideo.h"

#include <QThread>
#include <QTransform>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

namespace veyra::ui::slowmo_video {
namespace {

// Longest side of the luma picture the regions are sampled from.
constexpr int kWorkLongSide = 960;

struct Media {
    AVFormatContext* format = nullptr;
    AVCodecContext* decoder = nullptr;
    AVPacket* packet = nullptr;
    AVFrame* frame = nullptr;
    SwsContext* sws = nullptr;
    int stream = -1;
    int rotation = 0;
    QString error;

    ~Media() {
        sws_freeContext(sws);
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&decoder);
        avformat_close_input(&format);
    }

    bool open(const QString& path, int threads) {
        const QByteArray encoded = path.toUtf8();
        if (avformat_open_input(&format, encoded.constData(), nullptr, nullptr) < 0) {
            error = QStringLiteral("The file could not be opened as a video.");
            return false;
        }
        if (avformat_find_stream_info(format, nullptr) < 0) {
            error = QStringLiteral("The file has no readable stream information.");
            return false;
        }
        stream = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        if (stream < 0) {
            error = QStringLiteral("The file has no video track.");
            return false;
        }
        AVStream* picture = format->streams[stream];
        const AVCodec* codec = avcodec_find_decoder(picture->codecpar->codec_id);
        if (!codec) {
            error = QStringLiteral("This build has no decoder for %1 video.").arg(QString::fromLatin1(avcodec_get_name(picture->codecpar->codec_id)));
            return false;
        }
        decoder = avcodec_alloc_context3(codec);
        if (!decoder || avcodec_parameters_to_context(decoder, picture->codecpar) < 0) {
            error = QStringLiteral("The video decoder could not be set up.");
            return false;
        }
        decoder->thread_count = threads;
        decoder->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
        if (avcodec_open2(decoder, codec, nullptr) < 0) {
            error = QStringLiteral("The video decoder could not be opened.");
            return false;
        }
        for (unsigned i = 0; i < format->nb_streams; ++i) {
            if (int(i) != stream) format->streams[i]->discard = AVDISCARD_ALL;
        }
        // Phones store portrait or upside-down clips with a display matrix.
        const AVPacketSideData* matrix = av_packet_side_data_get(picture->codecpar->coded_side_data, picture->codecpar->nb_coded_side_data,
                                                                 AV_PKT_DATA_DISPLAYMATRIX);
        if (matrix && matrix->size >= 9 * sizeof(int32_t)) {
            const double angle = av_display_rotation_get(reinterpret_cast<const int32_t*>(matrix->data));
            if (std::isfinite(angle)) {
                int clockwise = int(std::lround(-angle / 90.0)) * 90;
                clockwise %= 360;
                if (clockwise < 0) clockwise += 360;
                rotation = clockwise;
            }
        }
        packet = av_packet_alloc();
        frame = av_frame_alloc();
        if (!packet || !frame) {
            error = QStringLiteral("Out of memory.");
            return false;
        }
        return true;
    }

    AVStream* video() const { return format->streams[stream]; }

    // Next decoded frame into `frame`; false at the end or on a hard error.
    bool next() {
        for (;;) {
            const int received = avcodec_receive_frame(decoder, frame);
            if (received >= 0) return true;
            if (received == AVERROR_EOF) return false;
            if (received != AVERROR(EAGAIN)) {
                error = QStringLiteral("The video could not be decoded.");
                return false;
            }
            const int read = av_read_frame(format, packet);
            if (read < 0) {
                avcodec_send_packet(decoder, nullptr);   // drain
                continue;
            }
            if (packet->stream_index == stream) avcodec_send_packet(decoder, packet);
            av_packet_unref(packet);
        }
    }
};

double declaredRate(const AVStream* video) {
    for (const AVRational rate : {video->avg_frame_rate, video->r_frame_rate}) {
        if (rate.num > 0 && rate.den > 0) return av_q2d(rate);
    }
    return 0;
}

QSize shownSize(int width, int height, int rotation) {
    return rotation == 90 || rotation == 270 ? QSize(height, width) : QSize(width, height);
}

// A point of the shown picture (normalized) in coded-picture coordinates (normalized).
QPointF toCodedPoint(QPointF p, int rotation) {
    switch (rotation) {
    case 90: return QPointF(p.y(), 1.0 - p.x());
    case 180: return QPointF(1.0 - p.x(), 1.0 - p.y());
    case 270: return QPointF(1.0 - p.y(), p.x());
    default: return p;
    }
}

// One region: for each grid cell, in shown orientation and row-major order,
// the integer pixel box it averages in the working luma picture.
struct Sampler {
    int cols = 0, rows = 0;
    struct Box { int x0, y0, x1, y1; };
    std::vector<Box> boxes;

    bool build(const QRectF& shownRegion, int rotation, int workWidth, int workHeight) {
        const QRectF region = shownRegion.intersected(QRectF(0, 0, 1, 1));
        if (region.width() <= 0 || region.height() <= 0) return false;
        const QSize shown = shownSize(workWidth, workHeight, rotation);
        const double pxW = region.width() * shown.width();
        const double pxH = region.height() * shown.height();
        if (pxW < 1 || pxH < 1) return false;
        const double longSide = std::max(pxW, pxH);
        const double cellsLong = std::min<double>(kGridCells, std::floor(longSide));
        cols = std::max(1, int(std::lround(cellsLong * pxW / longSide)));
        rows = std::max(1, int(std::lround(cellsLong * pxH / longSide)));
        cols = std::min(cols, int(std::floor(pxW)));
        rows = std::min(rows, int(std::floor(pxH)));
        cols = std::max(cols, 1);
        rows = std::max(rows, 1);
        boxes.clear();
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                const QPointF a(region.left() + region.width() * c / cols, region.top() + region.height() * r / rows);
                const QPointF b(region.left() + region.width() * (c + 1) / cols, region.top() + region.height() * (r + 1) / rows);
                const QRectF coded = QRectF(toCodedPoint(a, rotation), toCodedPoint(b, rotation)).normalized();
                Box box{int(std::floor(coded.left() * workWidth)), int(std::floor(coded.top() * workHeight)),
                        int(std::ceil(coded.right() * workWidth)), int(std::ceil(coded.bottom() * workHeight))};
                box.x0 = std::clamp(box.x0, 0, workWidth - 1);
                box.y0 = std::clamp(box.y0, 0, workHeight - 1);
                box.x1 = std::clamp(box.x1, box.x0 + 1, workWidth);
                box.y1 = std::clamp(box.y1, box.y0 + 1, workHeight);
                boxes.push_back(box);
            }
        }
        return true;
    }

    void sample(const uint8_t* luma, int stride, std::vector<std::uint8_t>& out) const {
        for (const auto& box : boxes) {
            std::uint32_t sum = 0;
            for (int y = box.y0; y < box.y1; ++y) {
                const uint8_t* row = luma + std::ptrdiff_t(y) * stride;
                for (int x = box.x0; x < box.x1; ++x) sum += row[x];
            }
            const auto count = std::uint32_t((box.x1 - box.x0) * (box.y1 - box.y0));
            out.push_back(std::uint8_t((sum + count / 2) / count));
        }
    }
};

QSize workSize(int width, int height) {
    if (width <= 0 || height <= 0) return {};
    const double scale = std::min(1.0, double(kWorkLongSide) / double(std::max(width, height)));
    return QSize(std::max(2, int(std::lround(width * scale)) & ~1), std::max(2, int(std::lround(height * scale)) & ~1));
}

int decoderThreads() { return std::clamp(QThread::idealThreadCount() / 4, 1, 3); }

}  // namespace

Info probe(const QString& path) {
    Info info;
    Media media;
    if (!media.open(path, decoderThreads())) {
        info.error = media.error;
        return info;
    }
    AVStream* video = media.video();
    info.rotation = media.rotation;
    const QSize shown = shownSize(video->codecpar->width, video->codecpar->height, media.rotation);
    info.width = shown.width();
    info.height = shown.height();
    info.declaredFps = declaredRate(video);
    info.codec = QString::fromLatin1(avcodec_get_name(video->codecpar->codec_id));
    if (video->duration > 0) info.durationSeconds = double(video->duration) * av_q2d(video->time_base);
    else if (media.format->duration > 0) info.durationSeconds = double(media.format->duration) / AV_TIME_BASE;
    info.frameEstimate = video->nb_frames > 0 ? video->nb_frames : qint64(std::llround(info.durationSeconds * info.declaredFps));

    // Preview: a frame a third of the way in, where the setup is usually steady.
    if (info.durationSeconds > 1.0) {
        const int64_t target = av_rescale_q(int64_t(info.durationSeconds / 3.0 * AV_TIME_BASE), AVRational{1, AV_TIME_BASE}, video->time_base);
        if (av_seek_frame(media.format, media.stream, target, AVSEEK_FLAG_BACKWARD) >= 0) avcodec_flush_buffers(media.decoder);
    }
    if (!media.next()) {
        info.error = media.error.isEmpty() ? QStringLiteral("The video has no frames.") : media.error;
        return info;
    }
    const AVFrame* frame = media.frame;
    const double scale = std::min(1.0, 1280.0 / double(std::max(frame->width, frame->height)));
    const int w = std::max(2, int(std::lround(frame->width * scale)));
    const int h = std::max(2, int(std::lround(frame->height * scale)));
    SwsContext* sws = sws_getContext(frame->width, frame->height, AVPixelFormat(frame->format), w, h, AV_PIX_FMT_RGB24, SWS_AREA, nullptr, nullptr, nullptr);
    if (!sws) {
        info.error = QStringLiteral("The video's pixel format is not supported.");
        return info;
    }
    QImage image(w, h, QImage::Format_RGB888);
    uint8_t* planes[4] = {image.bits(), nullptr, nullptr, nullptr};
    int strides[4] = {int(image.bytesPerLine()), 0, 0, 0};
    sws_scale(sws, frame->data, frame->linesize, 0, frame->height, planes, strides);
    sws_freeContext(sws);
    info.preview = media.rotation ? image.transformed(QTransform().rotate(media.rotation)) : image;
    info.ok = true;
    return info;
}

Scan scan(const QString& path, const QRectF& input, const QRectF& screen, const std::function<void(double)>& progress,
          const std::atomic_bool& cancel) {
    Scan out;
    Media media;
    if (!media.open(path, decoderThreads())) {
        out.error = media.error;
        return out;
    }
    AVStream* video = media.video();
    const double duration = video->duration > 0 ? double(video->duration) * av_q2d(video->time_base)
                            : media.format->duration > 0 ? double(media.format->duration) / AV_TIME_BASE
                                                         : 0.0;
    const double expected = video->nb_frames > 0 ? double(video->nb_frames) : duration * declaredRate(video);
    Sampler inputSampler, screenSampler;
    QSize work;
    int sourceWidth = 0, sourceHeight = 0, sourceFormat = -1;
    std::vector<uint8_t> luma;
    int lumaStride = 0;
    double firstTime = 0, lastTime = 0;
    bool haveTime = false;
    while (media.next()) {
        if (cancel.load(std::memory_order_relaxed)) {
            out.cancelled = true;
            return out;
        }
        AVFrame* frame = media.frame;
        if (!media.sws || frame->width != sourceWidth || frame->height != sourceHeight || frame->format != sourceFormat) {
            if (out.frames > 0) {
                out.error = QStringLiteral("The picture size changes inside the clip. Use the original camera file.");
                return out;
            }
            sourceWidth = frame->width;
            sourceHeight = frame->height;
            sourceFormat = frame->format;
            work = workSize(sourceWidth, sourceHeight);
            sws_freeContext(media.sws);
            media.sws = sws_getContext(sourceWidth, sourceHeight, AVPixelFormat(sourceFormat), work.width(), work.height(), AV_PIX_FMT_GRAY8,
                                       SWS_AREA, nullptr, nullptr, nullptr);
            if (!media.sws) {
                out.error = QStringLiteral("The video's pixel format is not supported.");
                return out;
            }
            lumaStride = (work.width() + 31) & ~31;
            luma.assign(std::size_t(lumaStride) * std::size_t(work.height()), 0);
            if (!inputSampler.build(input, media.rotation, work.width(), work.height())
                || !screenSampler.build(screen, media.rotation, work.width(), work.height())) {
                out.error = QStringLiteral("Mark both regions on the preview first.");
                return out;
            }
            out.input.cols = inputSampler.cols;
            out.input.rows = inputSampler.rows;
            out.screen.cols = screenSampler.cols;
            out.screen.rows = screenSampler.rows;
            if (expected > 0) {
                const auto frames = std::size_t(std::min<double>(expected * 1.02 + 16, kMaxFrames));
                out.input.cells.reserve(frames * out.input.perFrame());
                out.screen.cells.reserve(frames * out.screen.perFrame());
            }
        }
        uint8_t* planes[4] = {luma.data(), nullptr, nullptr, nullptr};
        int strides[4] = {lumaStride, 0, 0, 0};
        sws_scale(media.sws, frame->data, frame->linesize, 0, frame->height, planes, strides);
        inputSampler.sample(luma.data(), lumaStride, out.input.cells);
        screenSampler.sample(luma.data(), lumaStride, out.screen.cells);
        const int64_t stamp = frame->best_effort_timestamp;
        if (stamp != AV_NOPTS_VALUE) {
            const double t = double(stamp) * av_q2d(video->time_base);
            if (!haveTime) firstTime = t;
            lastTime = t;
            haveTime = true;
        }
        av_frame_unref(frame);
        ++out.frames;
        if (out.frames >= kMaxFrames) {
            out.error = QStringLiteral("The clip is longer than %1 frames. Trim it to the presses (about a minute is enough).").arg(kMaxFrames);
            return out;
        }
        if (progress && expected > 0) progress(std::min(1.0, double(out.frames) / expected));
    }
    if (!media.error.isEmpty() && out.frames == 0) {
        out.error = media.error;
        return out;
    }
    if (out.frames < 3) {
        out.error = QStringLiteral("The video has too few frames.");
        return out;
    }
    if (haveTime && lastTime > firstTime) out.timestampFps = double(out.frames - 1) / (lastTime - firstTime);
    out.ok = true;
    return out;
}

}  // namespace veyra::ui::slowmo_video
