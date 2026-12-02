#pragma once
// Fetch a display's raw EDID bytes by its HMONITOR.
//
// Path: HMONITOR -> DXGI output DeviceName (\\.\DISPLAY1)
//                 -> SetupAPI to resolve the monitor device instance
//                 -> read the EDID value under that instance's Device Parameters
//
// This only obtains the bytes; parsing lives in EdidPeak.h so it stays testable
// offline.
#include <windows.h>
#include <cstdint>
#include <vector>

namespace veyra::gfx {

// Return the EDID for the display behind `monitor`, or an empty vector on failure.
// Note: while HDR is on, DXGI's MaxLuminance is a full-scale fill value, so this
// is the only reliable source of the panel's real capability.
std::vector<uint8_t> readMonitorEdid(HMONITOR monitor);

} // namespace veyra::gfx
