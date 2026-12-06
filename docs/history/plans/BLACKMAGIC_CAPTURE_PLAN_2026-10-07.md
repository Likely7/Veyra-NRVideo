# Blackmagic / DeckLink DirectShow black screen compatible

On 2026-10-07, the user requested two capture entries in the compatibility log and added that the screenshot name is `Blackmagic WDM Capture`, `Decklink Video Capture`;The user cannot confirm the physical card number. The two names are two driver entries. Devices are not merged according to the names, and the two cards are not claimed.

From the verified VFG candidate cc22e88 in `E:/项目/Veyra/worktrees/blackmagic-capture-20261007` Isolate construction, retaining its VFG optimization. Desktop Dirty Workspace and Others 31 The work tree is not changed. Independent and immutable start.json, complete Git bundle, and original log/screenshot copies are stored separately. `E:/项目/Veyra/archives/blackmagic-capture-20261007`, `logs/blackmagic-capture-20261007/input`. Execute this round of blackmagic-control.py first without modifying the old guard/baseline. Build, test, temporary, and candidate packages are unified into the same task directory on the E disk. No Agent, competitive pressure, driver/user configuration modification, merge/push/Release/shutdown authorization.

## Facts and unsubstantiated items

- User logs are from 2.0.4 / RTX5070Ti / driver 576.88, with continuous original frame, enhancement and present records for five connections. ARGB32 720p50, UYVY 720×486/29.97, HDYC1080p30, v2101080p30 were all tried.
- HDYC is recognized as an unknown format and bypasses system RGB32 conversion. The native direct connection only connects the video output to the Veyra sink, without finding/connecting the upstream crossbar for the WDM device according to OBS. There is no driver attribute entry in the UI. The default format only takes the first item sorted by performance, which cannot represent the actual signal format.
- BAD00002/SEH C0000005 occurred in five attempts to connect to the community NR, and the current fallback continues to play; this is an independent fault record, and the capture problem cannot be covered up by replacing the user runtime library.
- Received frame/Present return success does not prove that the pixel is not black. The logs have no pixel statistics and no signal status from the Blackmagic SDK. The actual model, HDMI/SDI, and input format are unknown; the root cause cannot be directly asserted.

## minimum closed loop

1. Ported WDM medium lookup from the already registered obsproject/libdshowcapture fixed commit c13d4b7b0c66979396ba0a9060c9aafc15bb7b22 (LGPL2.1+) with the upstream crossbar connection. The connected pin will not be reconnected; ordinary UVC without crossbar will remain through; an explicit error will be reported if it is found but cannot be connected. Keep the routing set by the hardware and never switch HDMI/SDI at will.
2. HDYC reuses the existing UYVY GPU unpackage and provides BT709 defaults by subtype. Clear metadata and user coverage still take precedence. Preserve size/stride/orientation/color error-proofing and CPU diagnostic fallback. v210 maintains the existing system conversion and does not pretend to be native 10bit support.
3. Provides the system property page entrance of the device/input selector, and the user actively opens it; competition for the same device is prohibited during capture use, and prompts to disconnect first. Ability to query again after closing the page; prioritizes the current format of the display driver (Blackmagic only), retaining remembered user selections. Note that 59.94 and 60, progressive and interlaced must match; do not automatically traverse and open all modes.

Added discovered format identity gap: old VideoInfo2 key without dwInterlaceFlags, p30/i60 and different field sequences could collide. The new key saves the scan flag; the old key is migrated only when there is a unique match, and ambiguities must be reselected. The SetFormat change in the instance of the driver property page must carry the exact key to avoid discarding the user-selected mode after closing the page and releasing the filter. Driver GetFormat only configures defaults and cannot pretend to be full-time signal detection.
4. The Blackmagic input terminal only performs low-frequency bounded grid statistics on the original samples already in the CPU, and cannot add new GPU readbacks. Continuous black sampling only prompts to check the input/format, and does not equate black field content to no signal; the log distinguishes source pixels from subsequent rendering.

## Acceptance and delivery

- Build this round of EXE with existing capture color/format/GPU target; single process test ≤300 seconds, build ≤900 seconds.
- Check HDYC VideoInfo/2, padding, short samples, matrix default and explicit coverage, flipping up and down, native sink delivery; the real GPU color card output is not black and equal to UYVY BT709, you cannot just check exit0.
- Crossbar synthesis interface covers medium matching/direction/existing connection/failure postback and property page missing; native USB card returns if the machine is available, real card and synthetic evidence are recorded separately.
- Check the QML/driver dialogue entry, black sampling prompts and recovery, save format priority, and no additional card opening/format change for ordinary cards. Keep the original bytes of other algorithms/runtime libraries.
- Deliver independent local test candidates, corresponding source code and concise implementation steps. The real Blackmagic card is not native and the mock/USB/RTX not being pushed to the card has been resolved.

## refer to

- https://github.com/obsproject/libdshowcapture/tree/c13d4b7b0c66979396ba0a9060c9aafc15bb7b22/source: device.cpp FindCrossbar/ConnectPins; dshow-base.cpp medium and direct connection helper functions.
- https://sdk-doc.blackmagicdesign.com/decklink-sdk/section1.html: Desktop Video’s DirectShow/WDM two-type filter and device configuration tool.
- https://documents.blackmagicdesign.com/UserManuals/DesktopVideoManual.pdf: Physical input/signal format settings.
- https://learn.microsoft.com/en-us/windows/win32/directshow/displaying-a-filters-property-pages: Standard ISpecifyPropertyPages/OleCreatePropertyFrame.
