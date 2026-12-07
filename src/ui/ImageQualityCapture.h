// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Picture grab for Settings -> Compare with original -> Picture quality
// (ImageQualityCompare.h). No Qt: plain Win32 + DXGI so it can be read alone.
//
// Method: DXGI Desktop Duplication of the monitor that shows the process's
// largest visible window, cropped to that window's client area. Duplication was
// chosen over Windows Graphics Capture because it reads exclusive fullscreen and
// independent-flip windows alike, hands over an FP16 scRGB image on an HDR
// desktop (DuplicateOutput1), never draws a capture border and leaves the mouse
// pointer out of the picture. It shows what Windows composes for the screen:
// anything covering the window is in the picture, so the grab first checks
// that the window is on top.
//
// Note: while a duplication is open Windows may compose a frame that the
// display hardware would otherwise scale or overlay itself (PresentMon's
// "Hardware Composed: Independent Flip"), so a difference that only exists in
// the display hardware's own scaler does not show up here.
#include <cstdint>
#include <string>
#include <vector>

namespace veyra::ui::image_capture {

struct Frame {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb;  // RGB8, row-major
};

struct Grab {
    std::vector<Frame> frames;
    std::string error;          // empty on success; English, shown as-is
    std::string windowTitle;
    int windowX = 0, windowY = 0;   // client area, desktop pixels
    int monitorWidth = 0, monitorHeight = 0;
    std::string format;         // "BGRA8" | "FP16 scRGB"
    bool hdr = false;           // desktop in HDR (BT.2100 PQ): pictures are stored PQ-coded
    int unchangedFrames = 0;    // grabs that reused the previous desktop image (nothing presented in between)
};

// Process ids whose image path equals `exePath` (case-insensitive), except this
// process. Empty off Windows.
std::vector<std::uint32_t> processesFor(const std::wstring& exePath);

// `count` frames from the window of `pid`, `intervalMs` apart. Blocking, takes
// about count * intervalMs; call it off the UI thread.
Grab grabWindow(std::uint32_t pid, int count, int intervalMs);

}  // namespace veyra::ui::image_capture
