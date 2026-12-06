# Capture format recognition and old version entry repair

Date: 2026-10-17. User authorization: Fix the problems found in the previous OBS comparison, and add an old version format selection entry to the capture page.

Baseline: public main `d68d6be9c37127350698a1d4d47fc01b36b29475`, inheritance window game mode fix `1295d6b`;This task is in the isolation branch `codex/capture-format-fixes-20261017` implementation. The original main, runtime library, model, driver or real user configuration has not been modified, and user installation packages have not been released or generated.

## Changes and results

1. `GetNumberOfCapabilities` When not implemented, the list is empty, or all format blocks cannot be parsed, use the capture pin's `EnumMediaTypes`. Explicit device access errors do not disguise themselves as successes. A partial capability read fails leaving available items and displays a hint that the stage, HRESULT, and list may be incomplete. Unknown frame rate remains unknown, not filled in 59.94/60.
2. read `VIDEO_STREAM_CONFIG_CAPS` upper and lower size limits, step and frame interval range, retaining the original discrete type and `IAMVideoControl` frame rate. Scope derivatives are explicitly marked as "Scope Candidates (Validated at Connect Time)", which is not a claim that these patterns have been verified. Lists common legal sizes/framerates and bounds, additional sizes can be requested with "Custom Resolution → Check and Select"; infinite combinations in the range are not enumerated.
3. The frame rate menu only absorbs 1 100ns rounding error around the standard frame rate. The same set collects all pixel formats, and persistence and actual connections still use their own precise interval, subtype, format type, size, and scan identifiers. 59.94 and 60, progressive and alternate lines are not merged, and the lost items caused by double pressing the displayed value in the old menu are removed.
4. Ability to rediscover during configuration, retrieve native templates with precise keys, construct specific media types, and verify `SetFormat`, `GetFormat` and actual connection. If the size, frame rate, pixel format or scanning method is replaced by the driver, it will fail and explain the reason. If the nearest approximation mode is not used, it will succeed.`SetFormat=E_NOTIMPL` Precise connection attempts are allowed but must be verified by an actual connection.
5. Prioritize clear video capture pins; compatibility is allowed when there is only one unclassified video output; preview pins, input pins, and multiple unclassified outputs will not be blindly selected. The connection follows the selected pin. Preserve VideoInfo/VideoInfo2 and interlaced information.
6. The capture page adds **Legacy format selection → Open legacy format list**, which combines display resolution, frame rate and pixel format in a searchable, virtualized list, including items hidden by common frame rate switches. Both entries share the same exact key, save and restore logic; unsupported layouts still cannot be connected. Close old lists when querying or device switching to avoid selecting stale data.

The range candidate is cloned from the original template held by the corresponding COM thread, and the template returned by the driver is not modified; the sample size, corresponding number of bytes in stride, cropping box and VideoInfo2 aspect ratio are reconstructed. The original template does not traverse the UI thread or store configuration. Failed custom size requests retain the original valid selection. The number of capabilities, format blocks, and total memory are bounded, and reaching the upper limit explicitly marks the list as incomplete.

There is no capture runtime, queuing, buffering, decoding, audio or rendering implementation introduced for OBS. Existing DirectShow low-latency native/compressed path, BMD native backend, callbacks, enhancements, scheduling and UI 33ms/250ms cadence maintenance. The old RGB compatibility path also checks the upstream actual type. There is no measurement of latency performance improvement.

## OBS comparison source

- OBS 32.2.2: `ba2f32bdf791005443988a4955e963663e16b1ed`. 
- Corresponds to libdshowcapture:`8878638324393815512f802640b0d5ce940161f1`; `src/dshow-enum.cpp`, `src/dshow-base.cpp`. 
- Do not copy OBS fallback behavior such as filling in 59.94, silent nearest mode replacement, etc.; maintain Veyra's accurate identity and VideoInfo2 scanning distinction.
- Reappearance of the first comparison: 166667 and 166666 frame intervals are provided for NV12/YUY2 respectively. The old triple default menu can only access one pixel format; now both can be accessed in the same display group, and their precise keys remain unchanged.

## Verification and restrictions

- Native Linux C++20:`CaptureCapabilityTests`, 25 checks; size range/stepping, save key, unknown frame rate, 59.94/60/p/i separation, precise pixel selection, and menu generation for 16,000 records.
- Windows target compiles, links and runs in Wine 10:`DirectShowFormatDiscoveryTests`, 24 checks; unimplemented/null capability fallback, permission failure, partial failure and its diagnostic phase, VideoInfo2 range construction, actual type substitution rejection, capture/preview/uncategorized pin. The driver is a COM test double and does not access the real device.
- Also compile, link and run the existing `CaptureFormatSelectionTests`, 0 failures. 
- Qt Quick Test / Qt 6.8.3 software/offscreen: New `tst_capture_legacy.qml` 4 passes, search, precise selection, close/reopen, disabled layout, and empty results; 16,000 lines with only visible delegates instantiated, and the standalone UI probe sees 17 list children. existing `tst_menu_layout.qml` 9 passed.
- `CaptureCardSource.cpp` and `QmlPlayerBridge.cpp` The Windows x86-64 COFF object compiles through. Use MinGW 14, real Win32/DirectShow, Qt and FFmpeg public header files; NGX public header files are only used to bridge external dependencies for syntax checking. MinGW vs. original MSVC `__declspec(uuid)` Statement has logged warnings; this check does not replace MSVC linking.
- `DialogHost.qml`, `CaptureLegacyPicker.qml` And newly added qmlcachegen bytecode/basic-block check for QML test; trilingual i18n placeholder and missing check;`git diff --check`. 

This machine is Linux and does not have a Windows GPU/real capture card and a complete MSVC/vendor operating environment for the project. Therefore, it has not completed the complete Windows program construction or real card end-to-end verification, and cannot claim that the feedback user's hardware has been restored. The above Wine run is a program logic test. Temporary tools, public SDK header files and Wine are all outside the warehouse and do not enter the product source code or release package. The original receipt is saved in `/workspace/scratch/capture-format-fix-checks/`. 

## Windows subsequent acceptance

Build in the project's original Windows build environment `veyra_qml_ui`, `veyra_capture_format_selection_tests`, `veyra_capture_capability_tests`, `veyra_dshow_format_discovery_tests`, `veyra_qml_quick_tests`, after running the relevant tests, use the feedback capture card to check:

1. Turn off OBS, refresh Veyra, and compare resolution, 59.94/60, pixel format, and interlacing in OBS for the same driver; the old list should reveal the exact mode filtered by the common framerate.
2. Select NV12/YUY2/MJPEG/other actual supported items in the triple menu and old list respectively, and check requested and connected in the log after connection; range candidates that are not accepted by the driver must clearly fail and cannot be changed to another mode.
3. Save/restart/continue last time/disconnect and reconnect, confirm by pressing key to restore; legal custom sizes can be verified, illegal steps retain the original selection.
4. When a device is occupied, part of the enumeration fails, a device is switched during query, or a dialog box is closed, the old list overwrites the new device or the silent empty list does not appear.
5. Normal preview, audio, NR/SR/FG and existing low-latency links are used for directional regression. Format enumeration is only performed when opening/refreshing/configuring, there is no additional enumeration operation per frame.
