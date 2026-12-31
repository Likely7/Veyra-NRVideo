// SPDX-License-Identifier: GPL-3.0-only
// RhythmEye.h for pictures in main memory: from a software decoder, so in every export.
#include "RhythmEye.h"

#include <emmintrin.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "veyra/Log.h"

extern "C" {
#include <libavutil/pixdesc.h>
}

namespace veyra::source::rhythm {

bool readable(const AVPixFmtDescriptor* d)
{
    constexpr uint64_t no = AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_BITSTREAM | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_FLOAT | AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_BAYER;
    return d && !(d->flags & no) && d->nb_components >= 1 && d->comp[0].depth >= 8 && d->comp[0].depth <= 16;
}

namespace {

constexpr int kWidth = PictureFill::kWidth, kHeight = PictureFill::kHeight;
using Luma = PictureFill::Luma;                                     // kWidth x kHeight

// The brightness of a picture in main memory, exact area averages like in PictureRhythmFind.hlsl.
template <typename Sample>
void shrink(const uint8_t* plane, ptrdiff_t pitch, int step, int width, int height, float scale, Luma& out)
{
    const auto parts = [](int from, int to) {                       // of `from` points, for each of the `to` points
        struct Part { int first, last; float before, after; };      // weights of the first and the last one
        std::vector<Part> r;
        for (int i = 0; i < to; ++i) {
            const double a = double(i) * from / to, b = double(i + 1) * from / to;
            const int first = int(a), last = std::min(from - 1, std::max(first, int(std::ceil(b - 1e-4)) - 1));
            r.push_back({ first, last, float(std::min(b, first + 1.) - a), float(b - std::max(a, double(last))) });
        }
        return r;
    };
    const auto across = parts(width, kWidth), down = parts(height, kHeight);
    const float all = scale / (float(width) / kWidth * float(height) / kHeight);
    std::vector<float> row(static_cast<size_t>(width));
    out.resize(size_t(kWidth * kHeight));
    for (int y = 0; y < kHeight; ++y) {
        const auto& d = down[size_t(y)];
        std::fill(row.begin(), row.end(), 0.f);
        for (int line = d.first; line <= d.last; ++line) {
            const float weight = line == d.first ? d.before : line == d.last ? d.after : 1.f;
            const auto* in = reinterpret_cast<const Sample*>(plane + line * pitch);
            if (step == 1) for (int x = 0; x < width; ++x) row[size_t(x)] += weight * float(in[x]);
            else for (int x = 0; x < width; ++x) row[size_t(x)] += weight * float(in[x * step]);
        }
        for (int x = 0; x < kWidth; ++x) {
            const auto& a = across[size_t(x)];
            float sum = row[size_t(a.first)] * a.before;
            for (int i = a.first + 1; i < a.last; ++i) sum += row[size_t(i)];
            if (a.last > a.first) sum += row[size_t(a.last)] * a.after;
            out[size_t(y * kWidth + x)] = uint8_t(std::clamp(sum * all + .5f, 0.f, 255.f));
        }
    }
}

bool shrink(const AVFrame& frame, float gain, Luma& out)
{
    const auto* d = av_pix_fmt_desc_get(AVPixelFormat(frame.format));
    if (!readable(d)) return false;
    const auto& c = d->comp[(d->flags & AV_PIX_FMT_FLAG_RGB) && d->nb_components >= 3 ? 1 : 0];     // green, or the brightness itself
    const uint8_t* plane = frame.data[c.plane] ? frame.data[c.plane] + c.offset : nullptr;
    if (!plane) return false;
    if (c.depth == 8) shrink<uint8_t>(plane, frame.linesize[c.plane], c.step, frame.width, frame.height, gain, out);
    else shrink<uint16_t>(plane, frame.linesize[c.plane], c.step / 2, frame.width, frame.height, gain * 255 / float(((1 << c.depth) - 1) << c.shift), out);
    return true;
}

// The same for a picture between two, all components of it.
FramePtr between(const AVFrame& before, const AVFrame& after, const PictureFill& fill, const Shift& way, float share)
{
    const auto* d = av_pix_fmt_desc_get(AVPixelFormat(before.format)); const AVFrame& like = share > .5f ? after : before;
    FramePtr r(av_frame_alloc());
    if (!r || !readable(d) || after.format != before.format || after.width != before.width || after.height != before.height) return {};
    r->format = like.format; r->width = like.width; r->height = like.height;
    if (av_frame_get_buffer(r.get(), 0) < 0 || av_frame_copy_props(r.get(), &like) < 0) return {};
    for (int i = 0; i < d->nb_components; ++i) {
        const auto& c = d->comp[i]; const bool chroma = !(d->flags & AV_PIX_FMT_FLAG_RGB) && (i == 1 || i == 2); const int bytes = c.depth > 8 ? 2 : 1;
        if (!before.data[c.plane] || !after.data[c.plane] || (c.depth > 8) != (d->comp[0].depth > 8)) return {};
        const int across = chroma ? 1 << d->log2_chroma_w : 1, down = chroma ? 1 << d->log2_chroma_h : 1;
        const PictureFill::Part part{ before.data[c.plane] + c.offset, before.linesize[c.plane], after.data[c.plane] + c.offset, after.linesize[c.plane], r->data[c.plane] + c.offset, r->linesize[c.plane],
            c.step / bytes, (r->width + across - 1) / across, (r->height + down - 1) / down, c.depth, c.shift };
        const Shift by{ way.y / float(down), way.x / float(across) };
        if (bytes == 1) fill.move<uint8_t>(part, by, share); else fill.move<uint16_t>(part, by, share);
    }
    return r;
}

// How much every 16x16 points changed, and whether there is something in them at all.
PictureChange compare(const Luma& before, const Luma& now)
{
    constexpr int kPart = 16, kAcross = kWidth / kPart, kDown = kHeight / kPart;
    PictureChange r{ 0, 0, 0 }; int drawn = 0, changed = 0;
    for (int y = 0; y < kDown; ++y) for (int x = 0; x < kAcross; ++x) {
        const __m128i zero = _mm_setzero_si128(), full = _mm_set1_epi8(-1);
        __m128i sum = zero, low[2] = { full, full }, high[2] = { zero, zero };
        for (int line = 0; line < kPart; ++line) {
            const size_t at = size_t((y * kPart + line) * kWidth + x * kPart);
            const __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(&before[at])), b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(&now[at]));
            sum = _mm_add_epi64(sum, _mm_sad_epu8(a, b));
            low[0] = _mm_min_epu8(low[0], a); high[0] = _mm_max_epu8(high[0], a);
            low[1] = _mm_min_epu8(low[1], b); high[1] = _mm_max_epu8(high[1], b);
        }
        const float by = float(_mm_cvtsi128_si32(sum) + _mm_cvtsi128_si32(_mm_srli_si128(sum, 8))) / (kPart * kPart);
        const auto contrast = [&](int i) {
            std::array<uint8_t, 16> l{}, h{};
            _mm_storeu_si128(reinterpret_cast<__m128i*>(l.data()), low[i]); _mm_storeu_si128(reinterpret_cast<__m128i*>(h.data()), high[i]);
            return *std::max_element(h.begin(), h.end()) - *std::min_element(l.begin(), l.end());
        };
        r.most = std::max(r.most, by); r.mean += by / (kAcross * kDown);
        if (std::min(contrast(0), contrast(1)) > 16) { ++drawn; changed += by > 1; }
    }
    if (drawn) r.share = float(changed) / float(drawn);
    return r;
}

std::vector<float> halved(const Luma& luma)                         // 480x270, black 0 and white 255
{
    std::vector<float> r(size_t(SlidePicture::kWidth * SlidePicture::kHeight));
    for (int y = 0; y < SlidePicture::kHeight; ++y) for (int x = 0; x < SlidePicture::kWidth; ++x) {
        const uint8_t* p = luma.data() + 2 * y * kWidth + 2 * x;
        r[size_t(y * SlidePicture::kWidth + x)] = std::clamp((.25f * float(p[0] + p[1] + p[kWidth] + p[kWidth + 1]) - 16) * (255 / 219.f), 0.f, 255.f);
    }
    return r;
}

// Compares on a thread of its own; the caller goes on meanwhile.
class ProcessorEye final : public RhythmEye {
public:
    explicit ProcessorEye(bool patient) : patient_(patient) {}
    ~ProcessorEye() override
    {
        { std::lock_guard lock(mutex_); stop_ = true; }
        wake_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

    bool add(int64_t number, const AVFrame& picture, const Surface&, bool fresh, float gain, uint64_t&) override
    {
        std::lock_guard lock(mutex_);
        if (failed_) return false;
        if (fresh) jobs_.clear();                                   // nobody asks for those any more
        Job job{ number, fresh, gain, {}, {} };
        if (!behind() && !(job.frame = FramePtr(av_frame_clone(&picture)))) return false;
        jobs_.push_back(std::move(job));                            // without the picture: it is not compared
        if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
        wake_.notify_one();
        return true;
    }

    Answer find(int64_t number, Found& out) override
    {
        std::unique_lock lock(mutex_);
        const Answer r = answer(lock, [&] { return done_ >= number; });
        if (r == Answer::Yes) out = found_[size_t(number % kKept)];
        return r;
    }

    void fill(const std::shared_ptr<Gap>& gap) override
    {
        {
            std::lock_guard lock(mutex_);
            if (behind()) { gap->before.reset(); gap->after.reset(); gap->done = true; return; }
            Job job; job.gap = gap; jobs_.push_back(std::move(job));
        }
        wake_.notify_one();
    }
    Answer finish(Gap& gap) override { std::unique_lock lock(mutex_); return answer(lock, [&] { return gap.done; }); }

    Surface busy(uint64_t) override { return {}; }
    bool failed() override { std::lock_guard lock(mutex_); return failed_; }
    bool idle() override { std::lock_guard lock(mutex_); return jobs_.empty() && !working_; }
    bool onCard() const override { return false; }

private:
    struct Job { int64_t number = 0; bool fresh = false; float gain = 1; FramePtr frame; std::shared_ptr<Gap> gap; };

    bool behind() const { return !patient_ && jobs_.size() >= 12; }

    template <typename Ready> Answer answer(std::unique_lock<std::mutex>& lock, Ready ready)
    {
        if (patient_) changed_.wait_for(lock, std::chrono::seconds(5), [&] { return failed_ || ready(); });
        return failed_ || (patient_ && !ready()) ? Answer::Failed : ready() ? Answer::Yes : Answer::NotYet;
    }

    void run()
    {
        struct Kept { int64_t number = 0; Luma luma; }; std::array<Kept, size_t(kKept)> kept; SlidePicture slideBefore; PictureFill standing;
        const auto at = [&](int64_t number) { const auto& k = kept[size_t(number % kKept)]; return number > 0 && k.number == number ? &k.luma : nullptr; };
        for (;;) {
            Job job;
            {
                std::unique_lock lock(mutex_);
                working_ = false;
                wake_.wait(lock, [&] { return stop_ || !jobs_.empty(); });
                if (stop_) return;
                job = std::move(jobs_.front()); jobs_.pop_front(); working_ = true;
            }
            if (job.gap) {
                Gap& gap = *job.gap; const int w = gap.before->width, h = gap.before->height; decltype(gap.made) made;
                try {
                    if (at(gap.numbers[1]) && at(gap.numbers[2]) && standing.judge({ at(gap.numbers[0]), at(gap.numbers[1]), at(gap.numbers[2]), at(gap.numbers[3]) },
                            { gap.way(0, kWidth, kHeight), gap.way(1, kWidth, kHeight), gap.way(2, kWidth, kHeight) }, gap.lost, w, h))
                        for (int i = 1; i <= gap.lost; ++i) if (auto one = between(*gap.before, *gap.after, standing, gap.way(1, w, h), float(i) / float(gap.lost + 1))) made.emplace_back(std::move(one), Surface{});
                } catch (...) { made.clear(); }
                if (int(made.size()) != gap.lost) made.clear();
                { std::lock_guard lock(mutex_); gap.made = std::move(made); gap.before.reset(); gap.after.reset(); gap.done = true; }
                changed_.notify_all();
                continue;
            }
            bool ok = false; Found found; found.change.known = job.fresh;
            if (!job.frame) ok = true;
            else try {
                auto& now = kept[size_t(job.number % kKept)]; now.number = 0;
                ok = shrink(*job.frame, job.gain, now.luma);
                job.frame.reset();
                if (ok) {
                    now.number = job.number;
                    SlidePicture slideNow(halved(now.luma));
                    if (const auto* before = at(job.number - 1); before && !job.fresh) { found.change = compare(*before, now.luma); found.slide = slide(slideBefore, slideNow); }
                    slideBefore = std::move(slideNow);
                }
            } catch (...) { ok = false; }
            if (!ok) log::error("source-rhythm", "comparing two pictures failed");
            { std::lock_guard lock(mutex_); found_[size_t(job.number % kKept)] = found; done_ = job.number; failed_ = failed_ || !ok; }
            changed_.notify_all();
        }
    }

    const bool patient_;
    std::mutex mutex_; std::condition_variable wake_, changed_;
    std::deque<Job> jobs_; std::array<Found, size_t(kKept)> found_{};
    int64_t done_ = 0; bool stop_ = false, failed_ = false, working_ = false;
    std::thread thread_;
};

} // namespace

std::unique_ptr<RhythmEye> makeProcessorEye(bool patient) { return std::make_unique<ProcessorEye>(patient); }

} // namespace veyra::source::rhythm
