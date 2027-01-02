// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/source/PictureRhythm.h"

#include <algorithm>
#include <deque>
#include <format>
#include <limits>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "RhythmEye.h"
#include "veyra/Log.h"
#include "veyra/source/RhythmTimes.h"

extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d12va.h>
#include <libavutil/pixdesc.h>
}

namespace veyra::source {
namespace rhythm {

Surface surfaceOf(const pipeline::FramePacket& packet, const AVFrame& frame)
{
    if (frame.format == AV_PIX_FMT_D3D11) return { packet.hardwareSurface.texture, packet.hardwareSurface.waitFence, packet.hardwareSurface.waitValue, packet.hardwareSurface.subresourceIndex };
    const auto* d = frame.format == AV_PIX_FMT_D3D12 ? reinterpret_cast<const AVD3D12VAFrame*>(frame.data[0]) : nullptr;
    return d ? Surface{ d->texture, d->sync_ctx.fence, d->sync_ctx.fence_value, UINT(d->subresource_index) } : Surface{};
}

FramePtr keep(const AVFrame& frame, const Surface& surface)
{
    FramePtr r(av_frame_clone(&frame));
    if (!r || frame.format != AV_PIX_FMT_D3D11) return r;
    auto own = std::make_unique<Surface>(surface);
    AVBufferRef* copy = av_buffer_create(reinterpret_cast<uint8_t*>(own.get()), sizeof(Surface), [](void*, uint8_t* data) { delete reinterpret_cast<Surface*>(data); }, nullptr, 0);
    if (!copy) return {};
    own.release();
    for (auto& buffer : r->buf) av_buffer_unref(&buffer);
    r->buf[0] = copy; r->data[0] = copy->data; r->data[1] = nullptr;
    return r;
}

FramePtr with(const AVFrame& frame, const Surface& surface, bool along)
{
    if (frame.format == AV_PIX_FMT_D3D11) return keep(frame, surface);
    struct Own { AVD3D12VAFrame frame{}; Surface surface; FramePtr original; };
    FramePtr r(av_frame_clone(&frame)); auto picture = std::make_unique<Own>();
    picture->surface = surface; picture->frame.texture = surface.texture.Get(); picture->frame.subresource_index = int(surface.slice);
    picture->frame.sync_ctx.fence = surface.ready.Get(); picture->frame.sync_ctx.fence_value = surface.value;
    if (along) picture->original.reset(av_frame_clone(&frame));
    AVBufferRef* buffer = r && (!along || picture->original) ? av_buffer_create(reinterpret_cast<uint8_t*>(&picture->frame), sizeof(AVD3D12VAFrame), [](void* p, uint8_t*) { delete static_cast<Own*>(p); }, picture.get(), 0) : nullptr;
    if (!buffer) return {};
    picture.release();
    for (auto& b : r->buf) av_buffer_unref(&b);
    r->buf[0] = buffer; r->data[0] = buffer->data;
    return r;
}

} // namespace rhythm
using namespace rhythm;

struct PictureRhythm::Impl {
    struct Picture {
        pipeline::FramePacket packet; FramePtr frame; Surface surface;
        int64_t number = 0, shown = 0; uint64_t work = 0;           // of the eye
        uint64_t missing = 0;                                       // left out before it, since the file was opened
        EvenTimes::Picture time;
    };
    static constexpr size_t kAhead = EvenTimes::kNear, kUndecided = 2;      // ones after the next one; ones not compared yet
    static_assert(1 + kAhead + kUndecided == size_t(kHeld));

    double fps = 0; bool on = false, reserved = false, live = false;
    std::unique_ptr<RhythmEye> eye; int64_t numbers = 0; bool failed = false, unfit = false;
    RepeatedPictures repeats; EvenTimes times;
    std::deque<Picture> arriving, waiting; std::optional<Picture> held;     // of the next stretch
    std::optional<SourceReadStatus> ended;                          // Frame: with `held`, a new stretch begins
    bool running = false, draining = false, timed = false, even = false;
    EvenTimes::Picture last; int64_t lastShown = 0, newest = 0, newestRaw = 0, leftOut = -1, target = std::numeric_limits<int64_t>::min();
    size_t ahead = 0; uint64_t missing = 0, changedTimes = 0, given = 0;
    std::vector<std::pair<int64_t, std::shared_ptr<Gap>>> ordered;  // with the number of the picture before them
    std::deque<Picture> made;         // lost ones before the next picture; to be given out before it
    int64_t lastNumber = 0; uint64_t added = 0, filled = 0, late = 0;       // added since the file was opened
    Picture lent;

    bool measurable(const Picture& p) const
    {
        const AVFrame& frame = *p.frame;
        if (frame.width < 16 || frame.height < 16) return false;
        if (frame.format != AV_PIX_FMT_D3D12 && frame.format != AV_PIX_FMT_D3D11) return readable(av_pix_fmt_desc_get(AVPixelFormat(frame.format)));
        if (!p.surface.texture) return false;
        const auto format = p.surface.texture->GetDesc().Format;
        const bool room = reserved || (frame.format == AV_PIX_FMT_D3D12 && frame.hw_frames_ctx &&
            reinterpret_cast<const AVHWFramesContext*>(frame.hw_frames_ctx->data)->initial_pool_size == 0);
        return room && (format == DXGI_FORMAT_NV12 || format == DXGI_FORMAT_P010);
    }

    bool measure(Picture& p, bool fresh)
    {
        // Of a PQ picture the part up to 200 nits, or so, on the scale of an ordinary one.
        const float gain = p.packet.colorInfo.transfer == pipeline::TransferFunction::PQ ? 1.7f : 1.f;
        if (!eye) eye = p.surface.texture ? makeCardEye() : makeProcessorEye(!live);
        if (eye->add(p.number, *p.frame, p.surface, fresh, gain, p.work)) return true;
        fail(); return false;
    }

    void fail()
    {
        if (!failed) log::error("source-rhythm", "the pictures cannot be compared; up to the next jump they keep their own times");
        failed = true;
    }

    void begin(Picture& p)
    {
        if (eye && (eye->failed() || eye->onCard() != bool(p.surface.texture))) { eye.reset(); numbers = 0; }     // with a picture from before a jump: another try
        last = {}; last.pts = lastShown = newest = newestRaw = p.packet.pts.to100ns(); p.number = lastNumber = ++numbers;
        repeats.reset(fps); times.reset(last.pts); leftOut = -1; ahead = 0; timed = draining = false;
        running = measure(p, true);
    }

    // Whether the oldest one that arrived only repeats the one before it. False: what the eye found is not here yet; with
    // `now` the picture goes on without it.
    bool decide(bool now)
    {
        RhythmEye::Found found, next; bool repeat = false;
        if (!failed && !draining) {
            using enum RhythmEye::Answer; const bool more = arriving.size() > 1;
            const auto one = eye->find(arriving[0].number, found), two = one == Yes && more ? eye->find(arriving[1].number, next) : one;
            if (one == Failed || two == Failed) fail();
            else if (two == NotYet) { if (!now) return false; ++late; (one == NotYet ? found : next).change.known = false; }
            if (!failed) repeat = more && repeats.surplus(found.change, next.change);
        }
        auto p = std::move(arriving.front()); arriving.pop_front();
        if (repeat) { leftOut = p.time.pts; ++missing; return true; }
        p.time.slid = found.slide.known; p.time.y = found.slide.y; p.time.x = found.slide.x;
        p.time.spare = leftOut < 0 ? 0 : p.time.pts - leftOut; leftOut = -1;
        p.missing = missing; waiting.push_back(std::move(p));
        return true;
    }

    // Two more pictures than the last time, until there are enough: a start does not wait for ten of them.
    SourceReadStatus fill(const Read& source)
    {
        draining = draining || !on || failed;
        ahead = std::min(ahead + 2, kAhead);
        for (;;) {
            while (!draining && arriving.size() > (ended ? 0 : kUndecided) && decide(false)) {}
            draining = draining || failed;
            // The eye may be late: then the next one goes on without its answer.
            if (ended || draining || waiting.size() >= 1 + ahead || waiting.size() + arriving.size() >= 1 + ahead + kUndecided) break;
            Picture p; const AVFrame* frame = nullptr;
            const auto status = source(p.packet, &frame);
            // Nothing new over the network: what is here goes on. Later it fills up again step by step.
            if (status == SourceReadStatus::Waiting) {
                while (waiting.empty() && arriving.size() > 1) decide(true);
                if (waiting.empty()) { ahead = 0; return status; }
                ahead = waiting.size() - 1; break;
            }
            if (status != SourceReadStatus::Frame || !frame) { ended = status == SourceReadStatus::Frame ? SourceReadStatus::Error : status; continue; }
            p.surface = surfaceOf(p.packet, *frame); p.frame = keep(*frame, p.surface);
            if (!p.frame) { ended = SourceReadStatus::Error; continue; }
            const bool known = !p.packet.pts.isUnknown();
            p.time.pts = p.shown = known ? p.packet.pts.to100ns() : 0;
            if (!known || p.time.pts < newestRaw || pipeline::breaksHistory(p.packet.flags) || !measurable(p) || bool(p.surface.texture) != eye->onCard()) { held = std::move(p); ended = SourceReadStatus::Frame; continue; }
            newestRaw = p.time.pts;                                 // two at the same time: the second one is a little later
            newest = p.time.pts = p.shown = std::max(p.time.pts, newest + 10000); p.number = ++numbers;
            draining = !measure(p, false);
            arriving.push_back(std::move(p));
        }
        while (draining && !arriving.empty()) decide(true);
        while (waiting.empty() && !arriving.empty()) decide(true);
        return SourceReadStatus::Frame;
    }

    // The time of the next picture, once the one before it goes out.
    void timeNext()
    {
        auto& next = waiting.front();
        if (draining) { next.shown = std::max(next.time.pts, lastShown + 10000); even = false; }
        else {
            std::vector<EvenTimes::Picture> after; for (const auto& p : waiting) after.push_back(p.time);
            next.shown = times.next(last, after);
            if (times.even() != even) {
                even = times.even();
                log::info("source-rhythm", std::format("from {:.2f} s on {}", double(next.time.pts) / 1e7,
                    even ? std::format("uneven or repeated pictures, shown evenly at {:.3f} a second", times.fps()) : "the pictures' own times"));
            }
        }
        timed = true;
    }

    // The pictures lost between `p`, which is about to go out, and the next one.
    void complete(const Picture& p, uint64_t sequence, Gap& gap)
    {
        if (failed || draining) return;
        const auto& next = waiting.front(); const int count = int(gap.made.size());
        for (int i = 1; i <= count; ++i) {
            const auto at = [&](int k) { return p.shown + (next.shown - p.shown) * k / (count + 1); };
            Picture q; q.packet = 2 * i > count + 1 ? next.packet : p.packet; q.shown = at(i);
            std::tie(q.frame, q.surface) = std::move(gap.made[size_t(i - 1)]);
            q.packet.flags = 0; q.packet.sequence = sequence + uint64_t(i); q.packet.pts = { q.shown, 10000000 }; q.packet.duration = { at(i + 1) - q.shown, 10000000 };
            if (q.packet.hardwareSurface.present()) {
                const auto desc = q.surface.texture->GetDesc();
                q.packet.hardwareSurface = { q.surface.texture.Get(), 0, q.surface.ready.Get(), q.surface.value, uint32_t(desc.Width), desc.Height };
            }
            made.push_back(std::move(q));
        }
        added += uint64_t(count); filled += uint64_t(count);
    }

    // Some pictures early: those around the lost ones are still in here, and there is time to make them.
    void order()
    {
        for (size_t i = 1; eye && !draining && i <= EvenTimes::kEarly && i < waiting.size(); ++i) if (const int lost = times.lost(i)) order(i, lost);
    }

    void order(size_t i, int lost)
    {
        auto &a = waiting[i - 1], &b = waiting[i];
        if (std::any_of(ordered.begin(), ordered.end(), [&](const auto& o) { return o.first == a.number && o.second->lost == lost; })) return;
        const auto slid = [](const Picture& p) { return Slide{ p.time.slid, p.time.y, p.time.x }; };
        auto gap = std::make_shared<Gap>(); gap->lost = lost;
        gap->before.reset(av_frame_clone(a.frame.get())); gap->after.reset(av_frame_clone(b.frame.get())); gap->beforeAt = a.surface; gap->afterAt = b.surface;
        const bool more = waiting.size() > i + 1;
        gap->numbers = { !a.time.slid ? 0 : i > 1 ? waiting[i - 2].number : lastNumber, a.number, b.number, more && waiting[i + 1].time.slid ? waiting[i + 1].number : 0 };
        gap->slides = { slid(a), slid(b), more ? slid(waiting[i + 1]) : Slide{} };
        if (!gap->before || !gap->after) return;
        eye->fill(gap); a.work = std::max(a.work, gap->work); b.work = std::max(b.work, gap->work);
        ordered.emplace_back(a.number, std::move(gap));
    }

    // For what comes next: if the card still reads the picture, its queue waits for that as well.
    void passOn(Picture& p, pipeline::FramePacket& out)
    {
        const Surface wait = eye ? eye->busy(p.work) : Surface{};
        if (!wait.ready) return;
        Surface s = p.surface; s.ready = wait.ready; s.value = wait.value;
        auto frame = with(*p.frame, s, true);
        if (!frame) { fail(); return; }
        if (out.hardwareSurface.present()) { out.hardwareSurface.waitFence = s.ready.Get(); out.hardwareSurface.waitValue = s.value; }
        p.frame = std::move(frame); p.surface = std::move(s);
    }

    void stop() { running = draining = even = false; ordered.clear(); }

    SourceReadStatus read(const Read& source, pipeline::FramePacket& out, const AVFrame** frame)
    {
        const AVFrame* unused = nullptr; if (!frame) frame = &unused;
        *frame = nullptr; lent = {};
        if (!made.empty()) {
            lent = std::move(made.front()); made.pop_front(); out = lent.packet; *frame = lent.frame.get(); ++given;
            return SourceReadStatus::Frame;
        }
        if (running) {
            if (const auto status = fill(source); status != SourceReadStatus::Frame) return status;
            if (!waiting.empty()) {
                if (!timed) timeNext();
                auto p = std::move(waiting.front()); waiting.pop_front();
                last = p.time; lastShown = p.shown; lastNumber = p.number; timed = false;
                out = p.packet; out.sequence += added - p.missing;
                std::vector<std::shared_ptr<Gap>> gaps;             // more than one when the number of lost ones changed
                for (auto& [number, gap] : ordered) if (number <= p.number) {
                    const auto done = eye->finish(*gap);
                    if (done == RhythmEye::Answer::Failed) fail(); else if (done == RhythmEye::Answer::NotYet) ++late; else gaps.push_back(std::move(gap));
                    gap.reset();
                }
                std::erase_if(ordered, [](const auto& o) { return !o.second; });
                if (p.shown != p.time.pts) { out.pts = { p.shown, 10000000 }; ++changedTimes; }
                if (!waiting.empty()) {
                    timeNext();
                    const auto& next = waiting.front();              // spare: one between them was left out
                    if (p.shown != p.time.pts || next.shown != next.time.pts || next.time.spare > 0) out.duration = { next.shown - p.shown, 10000000 };
                    for (const auto& gap : gaps) if (gap->lost == times.lost()) { complete(p, out.sequence, *gap); break; }
                    if (!made.empty()) out.duration = { made.front().shown - p.shown, 10000000 };
                    order();
                } else if (even) out.duration = { std::llround(1e7 / times.fps()), 10000000 };    // the next one is not here yet
                passOn(p, out);
                lent = std::move(p); *frame = lent.frame.get(); ++given;
                return SourceReadStatus::Frame;
            }
            stop();
            if (ended && *ended != SourceReadStatus::Frame) return *std::exchange(ended, std::nullopt);
            ended.reset();
        }
        if ((!on || failed) && eye && eye->idle()) { report(); eye.reset(); numbers = 0; }       // gives its memory back
        if (held) { lent = std::move(*held); held.reset(); out = lent.packet; *frame = lent.frame.get(); }
        else if (const auto status = source(out, frame); status != SourceReadStatus::Frame) return status;
        out.sequence += added - missing;
        if (*frame && !out.pts.isUnknown() && out.pts.to100ns() + 1000 >= target) target = std::numeric_limits<int64_t>::min();   // the place of a jump is reached
        // The first picture goes out at once.
        if (on && !failed && *frame && !out.pts.isUnknown() && target == std::numeric_limits<int64_t>::min()) {
            Picture p; p.packet = out; p.surface = surfaceOf(out, **frame); p.frame = keep(**frame, p.surface);
            unfit = !p.frame || !measurable(p);
            if (!unfit) { begin(p); passOn(p, out); lent = std::move(p); *frame = lent.frame.get(); }
        }
        return SourceReadStatus::Frame;
    }

    void report()
    {
        if (given) log::info("source-rhythm", std::format("{} pictures given out, {} of them at another time, {} of them made for lost ones; {} left out so far; {} times the eye was late; {:.3f} ms of the graphics card each",
            given, changedTimes, filled, missing, late, eye ? eye->milliseconds() : 0));
        given = changedTimes = filled = late = 0;
    }

    void restart()
    {
        stop(); arriving.clear(); waiting.clear(); made.clear(); held.reset(); ended.reset(); lent = {}; lastNumber = 0;
        report();
        if (failed) { eye.reset(); numbers = 0; failed = false; }                // another try
    }
};

PictureRhythm::PictureRhythm() : impl_(std::make_unique<Impl>()) {}
PictureRhythm::~PictureRhythm() = default;

void PictureRhythm::open(double fps, bool live) { close(); impl_->fps = fps; impl_->live = live; }
void PictureRhythm::close() { impl_->restart(); impl_ = std::make_unique<Impl>(); }
void PictureRhythm::setEnabled(bool on) { impl_->on = on; }
void PictureRhythm::setSurfacesReserved(bool reserved) { impl_->reserved = reserved; }
void PictureRhythm::restart(const pipeline::Rational& target)
{
    impl_->restart();
    impl_->target = target.isUnknown() ? std::numeric_limits<int64_t>::min() : target.to100ns();
}
SourceReadStatus PictureRhythm::read(const Read& source, pipeline::FramePacket& out, const AVFrame** frame) { return impl_->read(source, out, frame); }
double PictureRhythm::evenFps() const { return impl_->running && impl_->even ? impl_->times.fps() : 0; }
bool PictureRhythm::ready() const { return !impl_->waiting.empty(); }
bool PictureRhythm::empty() const { return !impl_->running && impl_->made.empty() && !impl_->held; }
bool PictureRhythm::settled() const { return !impl_->eye || !impl_->eye->onCard() || impl_->eye->idle(); }
bool PictureRhythm::gaveUp() const { return impl_->failed; }
bool PictureRhythm::leftAlone() const { return impl_->on && (impl_->failed || impl_->unfit); }

} // namespace veyra::source
