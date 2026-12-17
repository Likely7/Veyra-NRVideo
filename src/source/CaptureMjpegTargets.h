// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "veyra/pipeline/CaptureUploadFrame.h"
#include <vector>

namespace veyra::source {
// The reader may have cloned the previous frame for pause/regrade before
// returning it to the pool. A clone pins buf[0] and the associated upload
// metadata, even when the last D3D12 submission has already finished.
// Caller holds the mailbox mutex. Never wait for a GPU fence here.
inline AVFrame* takeMjpegTarget(std::vector<AVFrame*>& pool) {
    size_t selected = pool.size();
    int best = 0;
    for (size_t i = pool.size(); i-- > 0;) {
        auto* frame = pool[i];
        if (!av_frame_is_writable(frame))
            continue;
        auto* upload = pipeline::captureUploadFrame(frame);
        const int rank = !upload ? 2 : upload->gpuBusy() ? 1 : 3;
        if (rank > best) {
            selected = i;
            best = rank;
            if (best == 3)
                break;
        }
    }
    if (!best)
        return nullptr;
    auto* frame = pool[selected];
    pool[selected] = pool.back();
    pool.pop_back();
    return frame;
}
} // namespace veyra::source
