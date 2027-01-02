// SPDX-License-Identifier: GPL-3.0-only
// What PictureRhythm.cpp asks about its pictures: how each one differs from the one before it, and to make those that
// were lost between two. RhythmEyeProcessor.cpp answers for pictures in main memory, RhythmEyeCard.cpp for pictures on
// the graphics card: those stay there, only a few numbers come back, and nobody waits for them.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "PictureFill.h"
#include "PictureSlide.h"
#include "veyra/pipeline/FramePacket.h"
#include "veyra/source/RhythmTimes.h"

extern "C" {
#include <libavutil/frame.h>
}

struct AVPixFmtDescriptor;

namespace veyra::source::rhythm {

struct FrameFree { void operator()(AVFrame* frame) const { av_frame_free(&frame); } };
using FramePtr = std::unique_ptr<AVFrame, FrameFree>;

// Where a picture on the graphics card is: D3D12VA has it in the frame, D3D11VA a copy next to it.
struct Surface { Microsoft::WRL::ComPtr<ID3D12Resource> texture; Microsoft::WRL::ComPtr<ID3D12Fence> ready; uint64_t value = 0; UINT slice = 0; };
Surface surfaceOf(const pipeline::FramePacket& packet, const AVFrame& frame);
// To hold a picture. Of a D3D11VA one only the copy counts: the decoder gets its own surface back, and the copy lives
// as long as a clone of the frame, also when the decoder is closed before the graphics card is done with it.
FramePtr keep(const AVFrame& frame, const Surface& surface);
// Like `frame`, but with this surface; `frame` itself is held as long, if `along`.
FramePtr with(const AVFrame& frame, const Surface& surface, bool along);

bool readable(const AVPixFmtDescriptor* format);                    // by the processor

// Two pictures between which some were lost, and those once they are made.
struct Gap {
    FramePtr before, after; Surface beforeAt, afterAt; int lost = 0;
    std::array<int64_t, 4> numbers{};                               // from the one before them to the one after them; 0: none
    std::array<Slide, 3> slides;                                    // between those
    std::vector<std::pair<FramePtr, Surface>> made;                 // none where they would not look right
    uint64_t work = 0;                                              // for RhythmEye::busy()
    bool done = false;
    Shift way(size_t i, int width, int height) const { return { slides[i].y * float(height) / SlidePicture::kHeight, slides[i].x * float(width) / SlidePicture::kWidth }; }
};

class RhythmEye {
public:
    enum class Answer { Yes, NotYet, Failed };
    struct Found { PictureChange change; Slide slide; };
    // Pictures whose brightness is kept: the twelve in hand and those left out between them.
    static constexpr int kKept = 20;

    virtual ~RhythmEye() = default;
    // `number`: one more than the last time. `fresh`: nothing before it to compare with. `work`: for busy().
    virtual bool add(int64_t number, const AVFrame& picture, const Surface& surface, bool fresh, float gain, uint64_t& work) = 0;
    // NotYet: ask again later, or go on without. Of a picture that was left out because too many wait, nothing is known.
    virtual Answer find(int64_t number, Found& out) = 0;
    // To make the pictures lost between two that were both added.
    virtual void fill(const std::shared_ptr<Gap>& gap) = 0;
    virtual Answer finish(Gap& gap) = 0;
    // What another queue has to wait for before it takes over a picture; none once this work is done.
    virtual Surface busy(uint64_t work) = 0;
    virtual bool failed() = 0;
    // The card has done all that was asked.
    virtual bool idle() = 0;
    virtual bool onCard() const = 0;
    // On the graphics card, of a picture. 0: not known.
    virtual double milliseconds() const { return 0; }
};

// `patient`: find() and finish() wait for the thread. For exports, where every picture counts and none is due.
std::unique_ptr<RhythmEye> makeProcessorEye(bool patient);
std::unique_ptr<RhythmEye> makeCardEye();

} // namespace veyra::source::rhythm
