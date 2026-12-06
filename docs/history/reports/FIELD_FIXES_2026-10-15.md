# field repair 2026-10-15 (Claude): 2.0.7 crashes when opening the capture card + the bar icon disappears after the GPU is stuck

## Authorization and Scope

User (2026-10-15): "1. There is a strange bug now, and it cannot be reproduced on this machine... After it got stuck, the software did not respond. After it responded, I did not close the software and re-capture the capture card. It was fine. It was very smooth. After the unresponsive recovery, the software bar became like Figure 1 2.logs(18).zip is another problem. Users reported that 2.0.7 will crash... I will report it after these two problems are fixed and shut down the computer."

- Archive: Tags `checkpoint/pre-claude-field-20261015`(main 7571919, the product source code of 2.0.7 has been released);`E:/项目/Veyra/archives/claude-field-20261015/{main-7571919.bundle,start.json}`. branch `claude/field-20261015`. 
- product:`E:/项目/Veyra/{build,tests,logs,tmp,downloads}/claude-field-20261015`. Field logs are processed as untrusted data (separate directory, read-only analysis).
- Do not merge/push/Release; do not change the default settings (GPU priority defaults to "real-time", NR default version), runtime library, model, driver, user configuration; do not send child Agents.

## Question 2: "Crash" after opening the capture card panel in 2.0.7 (logs(18).zip)

### evidence
- RTX 3080; capture card 272 capability items,`GetFrameRateList` Each item returns 120/121 frame rates, totaling 15474 formats. The PR34 incorporated in 2.0.7 lists all frame rates by driver (2.0.6 has only one per ability item), so only users of 2.0.7 and only this type of driver will appear.
- Both sessions stopped at `capture-ui formats=15474 selected=false`,No `[crash]` Line and dump: It's not an abnormal exit, but the interface stops responding and then is closed.
- Local reproduction: test switch `VEYRA_TEST_CAPTURE_EXTRA_RATES=160` Let the MCS 4K-T911 overreport each by 1–160 fps for a total of 15558 formats. After opening the panel, the heartbeat of the interface stops.`--exit-after` The timer no longer fires, the process is 372 MB and is forcibly terminated after 105 seconds (`logs/claude-field-20261015/repro-160-010844`). The log also stops in the middle because the stuck process no longer flushes the log buffer, and the user's log is also truncated in this way.
- Main thread call stack (dbghelp sampling,`repro-160-010844/ui-thread-stacks.txt`): `QV4::Sequence::virtualGet → Sequence::virtualMetacall → QmlPlayerBridge::qt_static_metacall → QList<QVariant>::operator=`. List properties in Qt 6 are "sequence references", and the entire property will be re-read every time an element is accessed;`DialogHost.qml` of `veyra.captureFormats.find(...)` Therefore, each element requires C++ to rebuild 15k QVariantMap, a total of about 240 million times, and the interface is stuck.

### repair
- `QmlPlayerBridge`: `captureFormats`, resolution/frame rate/pixel format three option lists are cached according to the "input that generates them" (format list code, device, selected resolution/frame rate, interface language). Caching is unreliable `captureChanged` Cleared because the QML binding received the notification signal before the normal connection.
- new properties `captureFormatLabel`, `captureFormatCostHint`; `DialogHost.qml` No more searching in QML `captureFormats`. 
- `enumerateFormats` Deduplication is changed to hash set (originally O(n²)).
- All frame rates reported by the driver are still listed, and the behavior of PR34 remains unchanged.

### Verification (final procedure)
- 15558 formats: The maximum heartbeat interval between the software interface and the GPU interface is 0.29–0.30 seconds (normal jitter); select 1920×1080 / 60 fps / NV12, 73 / 46 / 14 ms respectively, and the labels and prompts are correct (`final-160-soft-014019`, `final-160-gpu-014038`). Format enumeration 0.03 seconds.
- The original 378 format behaviors of T911 remain unchanged (`fix-0-gpu-011620`). 

## Problem 1: After using the card or GPU for a long time, the bar icon disappears (veyra-qml(56).log)

### Evidence (2.0.6, RTX 4070 SUPER, VC-X7PRO 2560×1440 60, NR SF-v2 + NVOF, GPU priority "real time", D3D12 interface and NVIDIA floating window injection process)
- A total of 9 GPU freezes: The engine cannot wait for 2 seconds for the frame to complete (`GPU-frame-ready-timeout`), system event nvlddmkm 153; wait 5 seconds and the device still reports "alive", so the session ends with "Video queue or rendering failed; GPU did not report device removal"; it takes about 13 seconds before Windows removes the device (0x887A0006 DEVICE_HUNG). So every time `gpu-failure` All `alive=true`, DRED (recording which segment of GPU work is stuck) was never written.
- The UI thread hangs for 14–17 seconds ("unresponsive"). D3D12 has only one device for the same process and the same graphics card. The interface and video are shared. When the GPU is stuck, the interface stops together. Then Qt records "Graphics device lost, cleaning up scenegraph and releasing RHI" and rebuilds the interface on the new device.
- Figure 1: After reconstruction, all icons drawn with the Qt Shape curve renderer are empty (Qt 6.8.3), and the text and pictures are normal. Test switch for this machine `VEYRA_TEST_UI_DEVICE_REMOVE` Recurrence after removing the interface device: Home page cards, bars, and window button icons all disappear (`uidev-gpu-012720/shot-2.png`). 
- The session ends immediately after being stuck and requires manual reconnection. At 20:14, the user reconnected on his own at 20:16:32, and then ran 60 fps and no pause; he restarted the software after 10 seconds (mostly because the bar was broken).
- Regarding "the card has been used for a long time": When first connected, the schedule waits for p95≈0, callback to presentation p95≈10 ms; after running for a period of time, wait for p95 to rise to about 16 ms, callback to presentation about 31 ms, and capture dropped frames (such as 21:03–21:09) appear, about once every minute, about 50 ms of engine pause; after waiting for two times to increase, the GPU occurs Stuck (20:16:04, 21:25:41). Video memory is stable (no leaks). The capture card timestamp drifts 44 ms per minute relative to the computer clock (the card marks the time at 60.00024, which is actually about 59.95). When frame generation is not enabled, the "frame is out" is pressed, and this timestamp is not used for scheduling, so it is not the cause. The 30 fps at 20:17–20:54 is 60→30 set by the user. **This log cannot determine the root cause of long-term lag and GPU freeze**, and it is not written as fixed.

### repair
1. **Icon Rebuild**:`main.cpp` Monitor each window `sceneGraphInvalidated → sceneGraphInitialized`, after the interface scene graph is rebuilt on the new device, the bridged `uiDeviceGeneration` plus one;`VIcon` The path is then reset and Qt regenerates the icon geometry.
2. **Automatically reconnect after GPU freezes**: New engine snapshot added `gpuFailed`. When the capture card session ends due to GPU failure, the prompt will be followed by "The capture card will be automatically reconnected once" without jumping back to the homepage; wait for 3 seconds after the session is completed, and press "Continue last time" to reconnect. If the GPU fails again within ten minutes, it will no longer automatically reconnect (it will be handed over to the user as before). If you open other film sources during this period, it will be cancelled. PS5/PC/Xbox streaming and screen capture unchanged.
3. **Write DRED at the end**: If the device is still "alive" when the GPU fails, check it again at the end (after emptying the queue, wait up to 2 seconds); write a DRED report (stuck command list and operations) after the device has been removed. Next time the log can see whether the card is stuck in NR or optical flow.

### Verification (final program, T911 1920×1080 60 NV12)
- Icons: All icons are restored after removing the interface device, log `ui-device ... generation=1` (`final-uidev-014056/shot-2.png`); the shared device was lost twice in a row (generation 1, 2) and the icons were restored (`gpu-reconnect-013558/shot-3.png`). 
- Reconnect:`VEYRA_TEST_GPU_FAILURE=300:6000`(Simulation frame completion timeout at frame 300, device removed after 6 seconds): Session 1 failed → `automatic=true` → Reconnect after 3 seconds of closing → Session 2 runs normally; Session 2 fails again → `automatic=false` (`final-reconnect-014109`). 
- DRED: Removal detected at the end, logged `live-presentation-failed-at-teardown alive=false removedReason=0x887A0005`. The test RemoveDevice itself does not generate breadcrumbs (the query returns 0x887A0004), the real TDR does.

### Recommendation (the default value should not be changed, it is decided by the user)
- This user first changed to 2.0.7 and this test package: 2.0.7 will automatically switch to the software interface when encountering NVIDIA floating windows (logs(15) stuck repair), and the interface will no longer share the D3D12 device with the video.
- If it is still stuck, you can try changing the NR version to "Original/Lecram" and the GPU priority to "High" to see if the stuck disappears; a DRED report will be included when sending logs again.

## Test switch (only takes effect when environment variables are set)
- `VEYRA_TEST_CAPTURE_EXTRA_RATES=N`: Each ability item is overreported by 1..N fps.
- `VEYRA_TEST_UI_DEVICE_REMOVE=<ms>`: Remove the interface D3D12 device once in the interface rendering thread.
- `VEYRA_TEST_GPU_FAILURE=<frame>:<removal delay ms>`: Live rendering simulates a GPU frame completion timeout, with an optional delay in removing the device (-1 does not remove it).

## Build and return
- Build:`py -3.11 -X utf8 -I E:/项目/Veyra/tmp/claude-field-20261015/build.py`(Reuse `build/test-2.0.7-refresh-20261012` object, only modify the closure), the final log `logs/claude-field-20261015/build-20261015-013917`, `veyra_qml_ui.exe` SHA256 `a79714fbcee0c606c45206a5e4a0d7f329ae9a90b3a0a3f8855521492bbf0bef`, showing version 2.0.7-test-field.
- return(`logs/claude-field-20261015/unit-final-013928`): capture_format_selection 0 failed, repair_contract 259/0, ui_contract PASS, live_timing PASS, present_sink_lifecycle passed=1 debugErrors=0, settings_transaction passed=1 debugErrors=0, qml_quick 68 passed 0 failed.
- Interface script:`tmp/claude-field-20261015/{repro_formats.py,gpu_reconnect.py,run_app_prefs.py,stack_sample.py}`. Verify that there are no other Veyra processes before testing.

## Added (user 2026-10-15): The frame rate menu only lists commonly used frame rates, and adds "Show all available frame rates"

User: "Don't list so many frame rates. It's hard to choose. Add common frame rates, such as 30 50 60 120 144 240. Then be aware that some cards report non-integer numbers. For example, some cards' 60 is 59.94... If some second-rate capture cards have so many frame rates, add a check box to display all available frame rates."

- Commonly used frame rates: 24, 25, 30, 50, 60, 100, 120, 144, 165, 240. If the frame rate reported by the driver does not differ by more than 0.15% from one of them, it is considered commonly used, so non-integer numbers such as 59.94, 29.97, 119.88, 143.86, 239.76 and 60.00024, 240.004 are displayed according to the corresponding commonly used frame rates (the real values of the driver are listed and not overwritten).
- By default, the frame rate menu only lists the commonly used frame rates at this resolution, and the same frame rate is only listed in one row; the currently selected frame rate is always listed; when there is no commonly used frame rate for a certain resolution, all are listed. Both lists are sorted by frame rate from high to low (following signals/devices are first by default, progressive before interlaced at the same frame rate).
- When there is a hidden frame rate, the "Show all available frame rates" switch appears below the frame rate (write the number of hidden ones in the description). After turning it on, all the frame rates reported by the driver are listed; the switch is saved in the interface preference. `captureShowAllFrameRates`, the default is off.
- When changing resolutions, if the original frame rate is not available at the new resolution, select its first commonly used frame rate instead of the first row in the driver list (e.g. it won't fall to 1 fps).
- Code:`CaptureFormatSelection.h` (`captureCommonFrameRate`, `captureVisibleFrameRates`, `captureDefaultFrameRate`),bridging `captureHiddenFrameRates`, `DialogHost.qml` Switch lines, four-language translation.
- Verification: Unit test adds 1–120 fps + 59.94 cards (short list 8 lines 120/100/60/59.94/50/30/25/24, hide 113, show all 121), selected unusual frame rates are retained, the same 60 fps two intervals are only listed in one line, resolutions without common frame rates are listed in full without a switch, and the resolution falls to 24 Instead of 1 fps, all passes. T911 as is: 1080p 7 frame rates (240.004, 120, 60, 59.94, 50, 30, 29.97) are all commonly used, no switch, the behavior remains unchanged (`logs/claude-field-20261015/rates-t911-095201`). Simulating overreports per item 1–160 fps: 1080p shortlist 11 lines (240.004 to 24), 153 with show hidden on, 164 lines with on (`rates-160-sorted-095436`, `rates-menu-095540`); English interface switch line does not overflow (`rates-en-095732`). return:`logs/claude-field-20261015/unit-rates-final-095820` All passed (qml_quick 68/0).

## Added (user 2026-10-15): 5090 users 2.0.7 Overhead becomes larger - original size RTX Video SR only for compressed video

The user submitted veyra-qml(44).log (10-08, 2.0.6) and veyra-qml(57).log (10-14/15, 2.0.7) and reported that "the power consumption and load of the same parameters have become higher", and pointed out: "Previously, 4K super resolution was not enabled when the 4K picture was turned on in 2.0.6, but super resolution was also turned on when the 4K picture was turned on in 2.0.7."

- Evidence (RTX 5090, Magewell 4K59.94 P010, same NR + frame generation): 2.0.6 4K→4K super resolution does not run (graph sr=0); 2.0.7 runs RTX Video SR 4K→4K quality 4, super resolution p95 per frame about 8.7 ms, NR p95 also goes from about 4.5 ms That rises to about 8.5 ms, totaling over the 16.7 ms frame budget.
- Source: 108cbaa (10-10 "native video SR") allows RTX Video SR 1–4 files to also perform "compression artifact repair" at the original size. The repair is "no difference between 4K source selection and 4K super resolution switch"; there is no artifact to repair for uncompressed capture, only increased overhead.
- User selects "Only compressed videos":`StageRequest::uncompressedSource`(screen capture, or the format selected by the capture card is not a compressed format) will not be restored to the original size and will return to 2.0.6; video files, PS5/PC/Xbox streaming, and MJPEG/H.264 capture will remain the same. Upscaling (1080p→4K, etc.), DLSS/FSR rules remain unchanged.`CaptureCardSource::compressedVideo()` Provides whether the selected format is compressed. Professional/node page super resolution description changed to "Fixes compression artifacts in video files and streams at original size, uncompressed capture card format does not work at original size", four-language translation.
- Verification: four new items in effect_chain (compressed 4K still repaired, uncompressed 4K→4K skipped, uncompressed 1080p still enlarged to 4K, DLSS original size still skipped) passed; regression all passed (`logs/claude-field-20261015/unit-nativesr-102817`, qml_quick 68/0). T911 real card 4K60: NV12 turns on super resolution (4K, quality 4) graph sr=0, super resolution takes 0 (`nativesr-nv12-102948`); MJPEG turns on super resolution sr=1, original size restoration remains the same (native 5070 about 30 ms/frame,`nativesr-mjpg-103019`). 

## Test package (based on 2.0.7 r2, only replaces veyra_qml_ui.exe, DialogHost.qml, VIcon.qml, does not contain any user settings)
- Table of contents `E:/项目/Veyra/test-packages/claude-field-20261015/`(DELIVERY.json, packaging script `tmp/claude-field-20261015/package.py`, source code d2239c6).
- Cover patch `Veyra-2.0.7-test-field-patch.zip`(8120432 bytes, SHA256 `fa715aad4a4da09247798ef021c74e6227a4091714b7af3df19ef02def3367c1`): Unzip to the original 2.0.7 folder and overwrite it, the NVIDIA/AMD package is common (the 2.0.7 exe of the two packages is the same), and the original settings are retained.
- complete package `Veyra-2.0.7-test-field-NVIDIA-win64-portable.zip`(714770070 bytes, SHA256 `8762448fd9ba43cc1311c84d53b10adb1fd163c259b65c1a6ea2503216d8d9c8`), `Veyra-2.0.7-test-field-AMD-win64-portable.zip`(355706701 bytes, SHA256 `5573da62692e6a4fcc23dcbd62c0d30c626803e9fe5ea6c3870f77fd507390c8`). 
- Two complete packages passed cold start with independent data directory and log (exit code 0, 0 errors), no files were written to the package directory.
- r2 (including frame rate menu changes, source code 6fb7df2):`E:/项目/Veyra/test-packages/claude-field-20261015-r2/`, covering patch `Veyra-2.0.7-test-field-r2-patch.zip` (SHA256 `cd74c3442d94bd10ab6c4bb501d079cd35a98b774c235ea764b5350c3950fe40`), complete package NVIDIA `09db90a8cbed1a587473b9d7953278374a8d391a506040e131865d9aee885be5`, AMD `fd637493121e8bed603de999dc61cdd144e9e0f7f8dc8530e903e57c94d271d4`, the cold start of the two packages passed, and the package directory was not written. The first set (r1) remains unchanged.
- r3 (plus original size super resolution changes, source code d06ed04):`E:/项目/Veyra/test-packages/claude-field-20261015-r3/`, covering patch `Veyra-2.0.7-test-field-r3-patch.zip` (SHA256 `ec6a00855830a3d75edfe20ef7b25abd8c9cfceaa3b7d4662e6ab509b74bdd6b`, including exe and 4 QML), complete package NVIDIA `a66911f17c90bba1d2a0a84ad60308974e1800851119e8c5ea48097990cb334d`, AMD `2c63b522754e2517526c9ef2314455c78da6e18ad55dc0f613a05d362884f6b5`, the cold start of the two packages passed, and the package directory was not written. r1 and r2 are left unchanged.

## Not verified
- The user's card with 272 capabilities does not have a real machine with the RTX 3080. This machine uses test switches to create the same format.
- Real TDR, 4070 SUPER, VC-X7PRO do not have real machines; automatic reconnection and DRED only use simulated timeout and device removal verification.
- The root cause of long-term lag and GPU freeze is unknown.
