// SPDX-License-Identifier: GPL-3.0-only
// Between the decoder and everything that follows: gives a film's pictures out at one pace (RhythmTimes.h). Holds the
// next ten pictures, compares each with the one before it, leaves out repeated ones, makes those that were lost in a pan
// (PictureFill.h) and sets the times. Pictures on the graphics card are compared and made there; nothing waits for them,
// and what is not known in time counts as nothing found. What comes after it, with or without frame generation, sees a
// film whose pictures come evenly.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "veyra/source/IFrameSource.h"

struct AVFrame;

namespace veyra::source {

class PictureRhythm {
public:
    using Read = std::function<SourceReadStatus(pipeline::FramePacket&, const AVFrame**)>;
    // Pictures in here at most, on top of the one the caller has.
    static constexpr int kHeld = 11;

    PictureRhythm();
    ~PictureRhythm();

    // The pictures a second the file states. `live`: they are due at their times, so nothing is waited for; otherwise
    // for pictures in main memory the answer of the thread that compares them is.
    void open(double fps, bool live = false);
    void close();
    // Off: what is in here still comes out, at its own times, then every picture passes unchanged.
    void setEnabled(bool on);
    // After a jump. What lies before `target` only leads there and passes unchanged.
    void restart(const pipeline::Rational& target);
    // Whether the decoder can do without kHeld of its surfaces. Where it has a fixed number and this is false, nothing
    // is held and every picture passes unchanged.
    void setSurfacesReserved(bool reserved);

    // Like IFrameSource::read(). `source` gives the pictures as they are.
    SourceReadStatus read(const Read& source, pipeline::FramePacket& out, const AVFrame** frame);

    // The next picture is here already: the source need not wait for one that has not arrived over the network.
    bool ready() const;
    // Nothing is held any more.
    bool empty() const;
    // The graphics card has done all it was asked: for tests, which do not play in real time.
    bool settled() const;
    // Of the film, a second, while its pictures are given out evenly; otherwise 0.
    double evenFps() const;
    // The comparison failed: until the next jump every picture passes unchanged.
    bool gaveUp() const;
    // Switched on, but these pictures cannot be compared or held.
    bool leftAlone() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace veyra::source
