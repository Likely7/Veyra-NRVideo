# HDR frame generation flash black troubleshooting and fallback candidates

> Subsequent user requirements: Change the compatibility path to "Settings → Compatibility → HDR frame generation flash black compatibility", close it by default and save the selection. The following "auto range" description is the history of the first version of ce50d18; the current behavior is subject to docs/HDR_FG_COMPAT_TOGGLE_PLAN_2026-10-09.md and the corresponding switch acceptance. The field root cause/5090 result is still unconfirmed.

Delivery status: Built, directed regression-passed NVIDIA HDR rendering compatibility candidate. **The field flash black has not been reproduced on this machine's RTX5070, and no feedback has been obtained on this candidate on the user's RTX5090/capture card; the root cause has not been confirmed and cannot be written as "cured". ** Code remains in `codex/fg-flash-fix-20261009`, not merged with main, not pushed or published.

## evidence

Enter ZIP SHA256 `06854d0447ea60cb0208cf211aa4c0c100c2ef028ab81f31b3725587504bbb90`;log 44 SHA256 `6f92bc96793405b6e5cf9004f70a04413f959d674ed4911b2e8df2529d6395f1`. Diagnostic EXE `4c38d320585ff545dac231910fe7f64b71a2930af5e164f6c40fb32fce9804a1` Consistent with deliverables. The input is only used as evidence data, and the contents are not executed.

Main settings aligned for both end runs: RTX5090/617.42, 4K PQ HDR59.94, DLSS2X, AMD optical flow, NR4K+1440p, preserve source timestamps, VSync queue 1. The original version used 3 layers of native NR and 60 → 30, but the configuration after the final switch has been aligned with the diagnostic version, and the previous setting differences cannot be passed off as the final explanation.

The actual video sampling for diagnosis takes about 28.6 seconds (the process runs for about 92 seconds, most of the time is used for operation/opening); 1658 original frames + 1620 generated frames, 3278 Presents were all successful, and the source texture and swap chain were not completely black at 9 points each. 9-point sampling does not cover every pixel, nor is it panel scan evidence. The adjacent last section of the original version is about 65 seconds, and the two windows are not of equal length.

Diagnosis and original are not univariate experiments:

1. Each rendering adds a total of 18 single-pixel GPU copies of the source texture and swap chain and additional resource barriers. Even if the CPU data is read only after exiting, the cache/layout and GPU execution timing will be changed.
2. EXE by`veyra_qml_ui.exe`renamed`veyra-flash-diagnostic.exe`, may avoid NVIDIA App, RTSS and other program configurations; the user's driver configuration does not come with the log capture, so it cannot be concluded that Smooth Motion/external HDR is turned on or that they are the cause.
3. private config vs.`QML_DISABLE_DISK_CACHE=1`The operating environment has been changed. The latest log looks like the main effect is the same, which doesn't amount to itemizing all config/cache differences.

These differences are enough to explain why "diagnosis does not flash" does not mean "has been located". This time, we checked the shared output lease, producer/consumer GPU fence, generated frame validity, and original frame waiting for the final FG list contract. No confirmed early multiplexing was found yet. There are no NGX bugs, capture source black frames or thread races.

## Candidate changes

only`VideoPresenter`Added GPU final synthesis texture: the original frame/generated frame first completes the existing drawing, comparison and HDR curve, and then completes`CopyResource`to the swap chain, and finally back to PRESENT. The automatic range is NVIDIA + HDR10 + application-side FG independent rendering queue; SDR, non-NVIDIA, no frame generation and XeSS retain direct rendering. No changes to source timestamps, magnifications, dropped frames/expiration rules, optical flow/NR/FG algorithms or VSync.

The goal is to avoid the "directly draw HDR swap chain → Present" path, retain the clue that diagnostics change the final GPU access method, and replace the probe with an actual image copy. **This is still a well-founded compatibility candidate, and it cannot be correctly inferred from the specification that 5090 flash black will inevitably disappear. ** Related Barriers and Replication Contract Basis [Microsoft Resource Barrier Description](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12) with [CopyResource](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12graphicscommandlist-copyresource). 

A single DEFAULT synthetic texture is fixedly reused; it will be rebuilt/released only after the queue is emptied. 4K actually allocates 33,423,360 bytes, which is 31.875MiB; not accumulated per frame. Allocation failure records HRESULT and falls back to the original path; no memory pressure or real OOM test is performed. Normal links have no pixel readback, extra CPU fence waits or sleeps.

Independent recompile due to class layout changes`VideoPresenter.cpp`, `EngineController.cpp`, `EngineControllerImage.cpp`, the remaining libraries reuse the verified 71723e0 build and check the SHA. The cache is built unchanged from the original 1,614-item donation carry bag. GUI EXE SHA256 `3576fce737fd989396c42be15432e82957f8ef6d21e009854f35baf67dd199fa`. 

## native regression

RTX5070/616.56, single-process serial normal load, no competition/pressure. Each GPU test takes less than 300 seconds; builds take around 25 seconds.

| scene | result |
| --- | --- |
| HDR DLSS automatic/direct comparison, 1X/2X/4X/2X, window/full screen, resize/reset, two destruction orders | Each group has 512 original frames and 620 generated frames; 67 times of 640×360 lossless 10-bit comparison, the maximum RGB code value error is 0; D3D12 error is 0 |
| 3840×2160 HDR swap chain, DLSS automatic/direct comparison | Rendering/copying/resize/rebuilding passed; same window pixel check error 0, D3D12 error 0. This is a 4K buffer test, 640×360 P010 test input, not pretending to be 4K NR throughput or 4K physical display acceptance |
| HDR VFG asynchronous CUDA→D3D12, 4K swap chain, 2X/4X/2X | 512 original frames, 620 generated frames, 67 window non-destructive inspection errors 0, D3D12 errors 0 |
| SDR original path and forced copy path, DLSS4X/6X/4X | Each 114/190/114 frame is generated; the original frame is rendered in advance and waits, resize and double buffer multiplexing pass; RGB error 0, D3D12 error 0 |
| GTA6 4K file, 1080 original NR, DLSS2X, original program name, cache enabled, copy/direct startup window of 40 seconds each | Normal exit, jump source 0, opening expired generated frame 1 each, median playback rate 1.000; the observation window is longer than the actual media running time, the startup time is not regarded as throughput |
| GTA6 sets the VFG2X automatic path, 30 seconds startup window | 643 generated frame presentation, jump source 0, opening expiration 1, normal exit, no ERROR/FATAL |
| Actual PowerShell launcher, original program name/path, private configuration, 25 seconds | exit0, forcedStop=false, source configuration SHA maintained; log ZIP does not contain private configuration/credentials or pixel probes |

GTA6 file 14,115,273,308 bytes, SHA256 `93db61292353f19aaf6bfa2fbd3a094d1140300785ab2d93b0c06aa7881f8b3f`, no media is copied. Image readback in native testing is only used for testing and does not enter the delivery playback link.

Median P95 readings for 25/26 stable 1 second windows of GTA window 1280×720: synthetic GPU 0.039/0.034ms (copy/direct), NR6.599/6.736ms, process memory 2641/2637MiB. The NR difference cannot be regarded as optimization benefit. The synthetic GPU medians for the 4K standalone native test are about 0.125–0.128ms (copied) and 0.130–0.136ms (direct), which are tiny readings for different execution windows; there is no guarantee of 5090 overhead, nor is there any claim that copying makes the algorithm faster.

Failure/fix retention: The first native use case lacks the test directory shaders and does not actually exit the frame; it passes after completing the read-only shader hard link. I forgot to dereference the optional when timing the extended test, resulting in a compilation failure. After the correction, I recompiled the test and the GUI remained unchanged. I forgot to enable sample collection for the first time, and valid data was obtained after re-running. The Windows PowerShell inheritance module path lacks Get-FileHash; the launcher passed the test after switching to.NET SHA and ZIP API. These are not root causes of user failure.

## Delivery and next field validation

Local coverage test package:`E:/项目/Veyra/test-packages/fg-flash-fix-20261009/Veyra-2.0.6-HDR-flash-fix-test.zip`;The corresponding complete source code is in the same directory. Only EXE, launcher, description/hash/license, no DLL/model replacement. Back up the original first`veyra_qml_ui.exe`Overwrite again and keep the original name and path. After saving the same configuration in the original version, test it with Compatible and Direct launchers respectively; both launchers copy the same original configuration and are manually closed by default, retaining the cache switch and not changing the driver configuration.

If Compatible is stable but Direct flashes, the "final rendering path" hypothesis is supported; if it is stable as long as the EXE is renamed, check the program-level driver/overlay configuration first; if both are stable, you need to extend the field observation and check the cache/configuration, and you cannot directly declare a cure. The new package control does not contain any pixel probes.

field analysis:`E:/项目/Veyra/reports/fg-flash-fix-20261009/field-analysis.json`. Build/test receipts and success and failure logs:`E:/项目/Veyra/logs/fg-flash-fix-20261009`. The original log and diagnostic ZIP has been archived losslessly to 11,571,275 bytes.`field-inputs.zip`, CRC and item-by-item SHA are passed, and the user's original file is maintained. The independent control baseline protects 37 original working trees and 495 dirty files. The default directory QML/JS cache generated by the test accurately identifies and cleans 49 items, 1,695,772 bytes, according to the source URL of this task, and the remaining 2207 items are kept; the cache for subsequent tests remains open and the E drive is redirected, see [Qt cache configuration](https://doc.qt.io/qt-6.8/qmldiskcache.html). 

The original log copy has a read-only attribute, and the first cleanup stops here; the two duplicate E disk files in the subsequent cleaning round were automatically approved and rejected, and the tool only returned`blocked by policy`, no more specific reason was provided. Bypass without changing the command; retain 135,317,279 bytes of log copy and 19,798,016 bytes of old named EXE, without affecting candidate packages. All independent products and cleanup receipts are retained on the E drive.

The user explicitly requested a final shutdown. Arrange a shutdown after saving the source code, test package, and receipt, and do not force the termination of other unsaved applications; the system cannot claim to have physically shut down when intercepting.
