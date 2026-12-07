// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Settings -> Compare with original -> Slow-motion delay test: reads a phone
// slow-motion video with the FFmpeg libraries the player already links.
//
// probe() returns the frame rate the file declares, its size after the
// phone's rotation tag, and one preview picture. scan() decodes every frame
// once (software decode on the calling thread plus at most three FFmpeg
// threads) and keeps only two small luma grids per frame: the INPUT and SCREEN
// regions the user marked, in the orientation the preview shows. Nothing is
// written to disk and no GPU is used, so it never touches the capture,
// processing or present path.
#include "veyra/diagnostics/SlowMoDelay.h"

#include <QImage>
#include <QRectF>
#include <QString>

#include <atomic>
#include <functional>
#include <vector>

namespace veyra::ui::slowmo_video {

struct Info {
    bool ok = false;
    QString error;
    int width = 0, height = 0;   // as shown, after the rotation tag
    int rotation = 0;            // clockwise degrees applied to the coded picture
    double declaredFps = 0;      // what the container says (phones often say 30 for a 240 fps clip)
    double durationSeconds = 0;
    qint64 frameEstimate = 0;
    QString codec;
    QImage preview;              // at most 1280 px wide, rotated
};

Info probe(const QString& path);

struct Scan {
    bool ok = false;
    bool cancelled = false;
    QString error;
    diagnostics::slowmo::Track input, screen;
    int frames = 0;
    // Frames per second from the decoded timestamps (frame count over span).
    double timestampFps = 0;
};

// Regions are normalized (0..1) in the shown, rotated picture. `progress`
// gets 0..1 and is called at most once per decoded frame.
Scan scan(const QString& path, const QRectF& input, const QRectF& screen, const std::function<void(double)>& progress,
          const std::atomic_bool& cancel);

// The longest side of a region grid. 32 x 32 cells keeps a 240 fps minute
// under 30 MB for both regions and still shows the button and the picture.
inline constexpr int kGridCells = 32;
// A longer clip is refused rather than allowed to grow without bound.
inline constexpr int kMaxFrames = 36000;   // 150 s at 240 fps

}  // namespace veyra::ui::slowmo_video
