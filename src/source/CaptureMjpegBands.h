#pragma once
// Opt-in decoder for 4:2:2 JPEG streams with restart markers at every 16x8 MCU.
// Nothing here changes device configuration or timestamps. Unknown layouts
// return false and the caller decodes the entire original packet as usual.
extern "C" {
#include <libavcodec/avcodec.h>
}
#include "veyra/source/MjpegExtent.h"
#include <numeric>
#include <array>
#include <bit>
#include <emmintrin.h>
#include <cstdint>
#include <cstring>
#include <thread>
#include <condition_variable>
#include <mutex>
#include <memory>

namespace veyra::source {
class CaptureMjpegBands {
  public:
    using WriteRows = bool (*)(const AVFrame&, AVFrame*, int);
    // Two capture workers split the logical processor budget. Each worker
    // participates in its own pool. Only whole MCU rows can be partitioned.
    static int bandCount(unsigned cores, unsigned width, unsigned height) {
        if (!mjpegExtent(width, height))
            return 0;
        for (unsigned n : {15u, 10u, 9u, 6u, 5u, 3u, 2u})
            if (n <= cores / 2 && n <= units(width, height))
                return int(n);
        return 0;
    }
    int count() const { return N; }

  private:
    // Split only where the restart sequence wraps to RST0. This keeps
    // every slice independently decodable without editing entropy data.
    static unsigned rowStep(unsigned width) {
        return 8 / std::gcd((width + 15) / 16, 8u);
    }
    static unsigned units(unsigned width, unsigned height) {
        const unsigned step = rowStep(width) * 8;
        return (height + step - 1) / step;
    }
    static constexpr int MaxBands = 15;
    int N = 0, W = 0, H = 0, Cols = 0, Rows = 0;
    std::array<int, MaxBands + 1> top{};
    AVFrame* packed = nullptr;
    WriteRows writeRows = nullptr;
    struct Slice {
        AVCodecContext* ctx = nullptr;
        AVPacket* packet = nullptr;
        AVFrame* frame = nullptr;
        ~Slice() {
            av_frame_free(&frame);
            av_packet_free(&packet);
            avcodec_free_context(&ctx);
        }
    };
    std::array<Slice, MaxBands> slices{};
    AVFrame* merged = nullptr;
    std::array<size_t, MaxBands + 1> cuts{};
    size_t header = 0, heightOffset = 0;
    const uint8_t* src = nullptr;
    std::mutex guard;
    std::condition_variable work, done;
    unsigned epoch = 0, remaining = 0;
    bool stop = false, failed = false;
    std::array<std::thread, MaxBands - 1> workers;

    static int be(const uint8_t* p) { return p[0] * 256 + p[1]; }
    bool split(const uint8_t* p, size_t bytes) {
        if (!p || bytes < 6 || bytes > 24u * 1024 * 1024 || be(p) != 0xffd8 || be(p + bytes - 2) != 0xffd9)
            return false;
        size_t pos = 2;
        bool sof = false, dri = false, huff = false, quant = false;
        header = 0;
        while (pos + 4 <= bytes - 2 && pos < 4096) {
            const int code = be(p + pos), len = be(p + pos + 2);
            if (len < 2 || pos + 2 + len > bytes - 2)
                return false;
            const auto* a = p + pos + 4;
            if (code == 0xffc0) {
                if (sof || len != 17 || a[0] != 8 || be(a + 1) != H || be(a + 3) != W || a[5] != 3 || a[6] != 1 ||
                    a[7] != 0x21 || a[8] != 0 || a[9] != 2 || a[10] != 0x11 || a[11] != 1 || a[12] != 3 ||
                    a[13] != 0x11 || a[14] != 1)
                    return false;
                heightOffset = pos + 5;
                sof = true;
            } else if (code == 0xffdd) {
                if (dri || len != 4 || be(a) != 1)
                    return false;
                dri = true;
            } else if (code == 0xffc4)
                huff = true;
            else if (code == 0xffdb)
                quant = true;
            else if (code == 0xffda) {
                if (!sof || !dri || !huff || !quant || len != 12 || a[0] != 3 || a[1] != 1 || a[2] != 0 ||
                    a[3] != 2 || a[4] != 17 || a[5] != 3 || a[6] != 17 || a[7] != 0 || a[8] != 63 || a[9] != 0)
                    return false;
                header = pos + len + 2;
                break;
            } else
                return false;
            pos += 2 + len;
        }
        if (!header)
            return false;
        cuts[0] = header;
        const uint8_t *ptr = p + header, *end = p + bytes - 2;
        unsigned count = 0;
        int band = 1;
        auto marker = [&](const uint8_t* q) {
            if (q + 1 >= end)
                return false;
            if (q[1] == 0)
                return true;
            if (q[1] != (0xd0 + (count % 8)) || ++count >= unsigned(Rows * Cols))
                return false;
            if (band < N && count == unsigned(top[band] / 8 * Cols))
                cuts[band++] = size_t(q + 2 - p);
            return true;
        };
        // One pass, including stuffed bytes and restart IDs crossing a vector boundary.
        // Valid marker suffixes never contain another 0xff.
        const auto ff = _mm_set1_epi8(-1);
        for (; end - ptr >= 16; ptr += 16) {
            auto v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(ptr));
            unsigned mask = unsigned(_mm_movemask_epi8(_mm_cmpeq_epi8(v, ff)));
            for (; mask; mask &= mask - 1)
                if (!marker(ptr + std::countr_zero(mask)))
                    return false;
        }
        for (; ptr < end; ++ptr)
            if (*ptr == 255 && !marker(ptr))
                return false;
        cuts[N] = bytes;
        return band == N && count == unsigned(Rows * Cols - 1);
    }
    bool decodeSlice(int i) {
        auto& b = slices[i];
        const int Lines = top[i + 1] - top[i];
        const size_t size = cuts[i + 1] - cuts[i];
        if (size <= 2)
            return false;
        av_packet_unref(b.packet);
        if (av_new_packet(b.packet, int(header + size)) < 0)
            return false;
        auto p = b.packet->data;
        std::memcpy(p, src, header);
        p[heightOffset] = uint8_t(Lines >> 8);
        p[heightOffset + 1] = uint8_t(Lines & 255);
        std::memcpy(p + header, src + cuts[i], size - 2);
        p[header + size - 2] = 255;
        p[header + size - 1] = 217;
        av_frame_unref(b.frame);
        if (avcodec_send_packet(b.ctx, b.packet) < 0 || avcodec_receive_frame(b.ctx, b.frame) < 0)
            return false;
        const AVFrame& f = *b.frame;
        if (f.width != W || f.height != Lines || f.format != AV_PIX_FMT_YUVJ422P || f.decode_error_flags ||
            (f.flags & AV_FRAME_FLAG_CORRUPT))
            return false;
        if (writeRows)
            return writeRows(f, packed, top[i]);
        for (int k = 0; k < 3; k++) {
            const int width = k ? W / 2 : W;
            if (!f.data[k] || f.linesize[k] < width)
                return false;
            auto dst = merged->data[k] + top[i] * merged->linesize[k];
            if (f.linesize[k] == width && merged->linesize[k] == width)
                std::memcpy(dst, f.data[k], size_t(width) * Lines);
            else
                for (int y = 0; y < Lines; y++)
                    std::memcpy(dst + y * merged->linesize[k], f.data[k] + y * f.linesize[k], width);
        }
        return true;
    }
    void run(int i) {
        unsigned last = 0;
        std::unique_lock lock(guard);
        for (;;) {
            work.wait(lock, [&] { return stop || epoch != last; });
            if (stop)
                return;
            last = epoch;
            lock.unlock();
            bool ok = decodeSlice(i);
            lock.lock();
            failed |= !ok;
            if (!--remaining)
                done.notify_one();
        }
    }

  public:
    ~CaptureMjpegBands() {
        {
            std::lock_guard lock(guard);
            stop = true;
        }
        work.notify_all();
        for (auto& worker : workers)
            if (worker.joinable())
                worker.join();
        av_frame_free(&merged);
    }
    static std::unique_ptr<CaptureMjpegBands> create(int count, unsigned width, unsigned height) noexcept {
        if (count < 2 || count > MaxBands || !mjpegExtent(width, height) || unsigned(count) > units(width, height))
            return {};
        try {
            auto self = std::make_unique<CaptureMjpegBands>();
            self->N = count;
            self->W = int(width);
            self->H = int(height);
            self->Cols = int((width + 15) / 16);
            self->Rows = int((height + 7) / 8);
            for (int i = 0; i < count; ++i)
                self->top[i] = int(units(width, height) * i / count * rowStep(width) * 8);
            self->top[count] = int(height);
            const auto codec = avcodec_find_decoder(AV_CODEC_ID_MJPEG);
            if (!codec)
                return {};
            for (int i = 0; i < count; ++i) {
                auto& b = self->slices[i];
                b.ctx = avcodec_alloc_context3(codec);
                b.packet = av_packet_alloc();
                b.frame = av_frame_alloc();
                if (!b.ctx || !b.packet || !b.frame)
                    return {};
                b.ctx->thread_count = 1;
                b.ctx->thread_type = 0;
                const int lines = self->top[i + 1] - self->top[i];
                b.ctx->max_pixels = ((self->W + 63) & ~63) * ((lines + 63) & ~63);
                b.ctx->err_recognition = AV_EF_EXPLODE;
                if (avcodec_open2(b.ctx, codec, nullptr) < 0)
                    return {};
            }
            for (int i = 1; i < count; i++)
                self->workers[i - 1] = std::thread(&CaptureMjpegBands::run, self.get(), i);
            return self;
        } catch (...) {
            return {};
        }
    }
    // Per-decoder state, called serially. The result is valid until the next call.
    AVFrame* decode(const uint8_t* data, size_t bytes, int64_t pts, AVFrame* target = nullptr,
                    WriteRows writer = nullptr) {
        if ((writer == nullptr) != (target == nullptr) || (target && (target->width != W || target->height != H)))
            return nullptr;
        if (!split(data, bytes))
            return nullptr;
        if (!target && !merged) {
            merged = av_frame_alloc();
            if (!merged)
                return nullptr;
            merged->width = W;
            merged->height = H;
            merged->format = AV_PIX_FMT_YUVJ422P;
            if (av_frame_get_buffer(merged, 64) < 0) {
                av_frame_free(&merged);
                return nullptr;
            }
        }
        {
            std::lock_guard lock(guard);
            src = data;
            packed = target;
            writeRows = writer;
            failed = false;
            remaining = N - 1;
            ++epoch;
        }
        work.notify_all();
        bool ok = decodeSlice(0);
        std::unique_lock lock(guard);
        done.wait(lock, [&] { return remaining == 0; });
        src = nullptr;
        packed = nullptr;
        writeRows = nullptr;
        if (!ok || failed) {
            // All workers are idle here. Discard any pending slice after a decode error.
            for (int i = 0; i < N; ++i)
                avcodec_flush_buffers(slices[i].ctx);
            return nullptr;
        }
        const auto& f = *slices[0].frame;
        auto* result = target ? target : merged;
        result->pts = result->best_effort_timestamp = pts;
        // The ordinary MJPEG decoder leaves this unset. Veyra interprets
        // capture timestamps using its stream time base separately.
        result->time_base = f.time_base;
        result->pkt_dts = AV_NOPTS_VALUE;
        result->duration = f.duration;
        result->color_range = f.color_range;
        result->colorspace = f.colorspace;
        result->color_primaries = f.color_primaries;
        result->color_trc = f.color_trc;
        result->flags = f.flags;
        return result;
    }
};
} // namespace veyra::source
