# Settings switching, numeric input, super resolution and multi-language layout fixes

2026-10-10. This cycle is in `codex/settings-sr-ui-20261010` Implementation, base point `af2edf4052857c7db99d7c33f92827f02ab34319`. Code, build, and native directed regression completed; no test packages, no version updates, no main merges, no pushes or releases. See closing credentials `E:/项目/Veyra/reports/settings-sr-ui-20261010/final.json`. 

## 1. After changing the settings, software errors occur and can only be recovered by restarting.

Log 46 is a direct failure in rendering initialization, not NR parameter validation failure. 2026-10-09 15:12:34.051 UTC When NR is turned off, HDR10 output and DLSS 2X are still enabled; the old implementation is destroyed and rebuilt along with the native swap chain.`CreateSwapChainForHwnd` return `0x80070005 / E_ACCESSDENIED`, still failed after 8 bounded retries, then restored the old settings and encountered the same error again, eventually stopping playback.

DXGI has life cycle constraints on the flip-model swap chain of the same HWND, and re-creation may fail when the old object is still held externally. Microsoft's [D3D12 Swap Chain Instructions](https://learn.microsoft.com/en-us/windows/win32/direct3d12/swap-chains) and [flip-model suggestions](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/for-best-performance--use-dxgi-flip-model) support this mechanism. The log also has GamePP `GPP64.dll` and NVIDIA overlay, but it cannot be used to determine which hook or driver retains the object; the original reference number also includes the program's own interface reference, which cannot be used as proof of leakage.

The fix is to keep the native swap chain and render queue under the same window, device, output format, and OBS compatibility contract, and only rebuild the rendering and its descriptors after draining. Initialization downgrades, setup rebuilds, restoration of old setups, input size changes, and runtime backend recovery share this boundary. XeSS's own rendering still correctly turns off rebuilding when windows, devices, HDR/SDR formats, and compatibility modes actually change.

The native render queue now has a stable lifetime; turning off frame generation does not require swapping out chains of the same HWND. Drainage is only performed at switch boundaries, without adding frame-by-frame CPU waits, pixel readbacks, or new unbounded queues. Old synthetic textures that are compatible with copying are released during rebinding to avoid leaving a useless texture after turning off compatibility. HDR metadata sent state is retained so that old tips on the swap chain are cleared when the new settings are turned off.

In addition, the rollback diagnosis has been fixed: the first frame warm-up after restoring the old image once overwrote "Returned" to "Successful"; now the failure setting revision and actual rollback time are retained, and subsequent explicit seek/resize and other new resets are still recorded normally.

This machine uses RTX 5070 12GB, driver 616.56 (Windows 32.0.16.1656). The person reporting the log is an RTX 5070 Ti 16GB, which cannot be confused with the same machine. The test actively retains external COM references: 8 times of SDR map replacement, 8 times of P010/PQ HDR10 + original NR switch + DLSS 2X replacement all passed, and HDR also turned on/off compatible copy alternately. Comparing the actual rendering center pixel with the current image output, the maximum error of HDR RGB three channels is 1/1023, and the D3D12 error is 0. User GTA6 4K video, 1080p original NR, 8 consecutive NR/SR/frame generation switches and zoom windows continue to appear without restarting.

This proves that the native life cycle and recovery path have been passed. Feedback has not yet been obtained from the overlay environment retest, and it does not claim that all probabilistic errors have been confirmed and cured by the field.

## 2. The shortcut keys become invalid after manually entering numbers.

`VSliderValue` Hides the input box when submitting or canceling, but does not clear its focus. Shortcut filtering will still be hidden `QQuickTextInput` It is considered to be input, so the reset button takes away the focus and then resumes. Dragging the slider will not trigger.

Submit, Esc, and out-of-focus close now clear editor focus. Returns focus to the window content only if it still holds active focus; the user does not steal focus from the new input box when the user clicks on another input box. The real keyboard test covers the Return/Esc back direction shortcut keys, click outside, continue editing the next item, numerical limiter/percentage/invalid input, and 13 Qt test records passed.

## 3. Super resolution performs path repair (actual image quality optimization has not been completed)

2026-10-10 User correction: The original requirement is that the image quality of the three super resolution backends is not improved significantly, not because the algorithm is not running. The evidence in this section only covers the execution path and output changes, and cannot be used as a conclusion that the image quality requirements have been completed; see the actual image quality work continued `SR_VISUAL_QUALITY_PLAN_2026-10-10.md`. 

Two paths that did not actually execute the model have been identified and fixed:

- RTX Video SR 1–4: When the original size reaches the target, it will be skipped by the "no need to enlarge" judgment. If you select 4K as a 4K film source, there will be no difference between the switch and the switch. Now the video also performs RTX Video SR's compression artifact repair at the original size; DLSS SR, FSR and still images still retain the rule of not enlarging the original size.
- FSR: Frames for the first time or where optical flow is not yet available fall directly to normal scaling. FSR is now performed with explicit zero motion input; accumulation is reset when optical flow is requested but missing, avoiding the use of old motion history. Estimated motion is not claimed as engine-native data.

UI has explained the difference between RTX Video SR's full-size restoration and DLSS/FSR upscaling. Video export prompt also reads actual shared graph `enableSr`, there will be no error message "Export turned off super resolution" when the original size VSR is being executed. 12 sets of previews/exports/images, three backend contract checks cover this difference.

Comparing with the old judgment: the number of executions of the original size VSR is 0, and the switch output difference is 0; after repair, it is executed 3 times in 3 frames. The actual decoded picture of GTA6 at the 12th second has 16,268,204 RGB channel value changes under the native 3840×2160 output, with an 8-bit average absolute difference of 1.1377; the synthetic texture sample changes by 9,220,022 channels, with an average difference of 1.89597. FSR's 3-frame test went from executing 0 times for the first time and 2 times total to executing 1 time for the first time and 3 times total. Quality 1/4 stop, DLSS/FSR upscaling and color correction input check passed, PNG control retained.

These numbers demonstrate execution and output changes, not image quality improvement percentages. Normal grading was already in effect; the assumption in the troubleshooting that it was bypassed by SR was refuted by actual pixel comparison, and the normal link was not modified or packaged as a fix. Nor does it add fake sharpening, replace models, or claim that high-quality 4K sources necessarily improve significantly. 1:1 VSR that was previously skipped now does work and therefore increases GPU workload; it is still possible to turn off SR or reduce the original quality level. There is no controlled throughput/screen latency comparison in this round, nor are all encoders and export packages re-accepted.

## 4. Multi-language and Chinese long option cropping

The sharing menu measures width by text, icons, and labels and is limited to the window; long titles, text, and descriptions wrap, long lists scroll bounded, and are repositioned when the window or anchor point is moved. The capture format does not need to be hard-cropped with a fixed width of 220px. When the selected value is truncated, you can hover to see the full text. Parameter lines are arranged up and down according to the width of controls and labels, and the line height increases with the text; buttons are arranged according to the actual available width and full-text prompts are provided.

Screenshot review also found that the node page statistics were crowded by buttons and the English operation prompt was out of bounds: the narrow window placed the statistics in a separate second row, the statistics can be viewed by horizontal scrolling/hovering, and the canvas prompts to wrap according to the width. The right-click menu also remains intact in the lower right corner and restricted to the window.

Real production interface verification uses native KUHAIMI 27P's real format enumeration, real node editing API, and real professional pages, rather than copying a set of styles. Simplified Chinese/English 1280×900, Traditional Chinese/Japanese 900×800, English 900×800+150% scaling, a total of 5 groups passed; the complete text of the menu, window border, node operation bar and professional page parameter row were verified item by item. Screenshots were saved and manually reviewed after the page animation was completed. Another 8 menu/layout and 22 existing component Qt test records passed.

The 5 new source keys added this time are all in Traditional Chinese/English/Japanese, and the placeholder error is 0. The baseline's 29 historical missing translations remain at 29, with no new missing translations; this is not a statement that the entire project translation is complete.

## Verify records and output

All orders are from `E:/项目/Veyra/worktrees/settings-sr-ui-20261010` Execute; the following directory prefix is `E:/项目/Veyra/logs/settings-sr-ui-20261010/`: 

| examine | Order/Receipt | result |
|---|---|---|
| Current product, test and dependency closure builds | `py -3.11 -B scripts/acceptance/settings-sr-ui-build.py`; `build-20261010-015445/receipt.json` | Success; old object/SDK original hash unchanged |
| CMake native/no-SDK configuration and actual object compilation | Same script `cmake-check`; `build-20261010-015524/receipt.json` | Both driver objects and the new integration test object succeeded |
| directed complete regression | `settings-sr-ui-test.py sr presenter slider menu components lifecycle video rollback`; `tests-20261010-014713/receipt.json` | 8 sets of success; rollback/pause/resume/stop/4X/source freshness coverage |
| Final presentation and actual video | Same script `presenter video`; `tests-20261010-015303/receipt.json` | Successful, compatible with copy on/off, HDR/SDR center pixel and 8x real video switching |
| GTA6 actual screen super resolution | Same batch of scripts `sr-gta video rollback` in `sr-gta`; `tests-20261010-013544/receipt.json` | The SR sub-use case passed; the overall result of this batch failed, and passed at 014713 after the rollback problem was fixed. |
| Return of old HDR/capture color/format | Same script `hdr color formats`; `tests-20261010-014401/receipt.json` | All exit 0, no color/format failed |
| True multilingual interface | `settings-sr-ui-gui-test.py`; `gui-20261010-014928/receipt.json` | 5 groups passed without QML errors |
| Final SR contract and output | Same script `sr`; `tests-20261010-015539/receipt.json` | 12 combinations and actual GPU output via |
| Scope/original preservation | `settings-sr-ui-control.py final-audit`; `E:/项目/Veyra/reports/settings-sr-ui-20261010/final-audit.json` | 43 old working tree, 495 dirty files and main check |

The build uses MSVC 14.44, Windows SDK 10.0.26100, and Qt 6.8.3. The affected source code and header dependency closures are recompiled, and the old objects that have been hashed are reused; it is not claimed that the entire project and all third-party libraries have been recompiled. CMake additional verification can configure the new target normally. Use a private hard link directory when running, atomically swap files when replacing EXE/QML, and verify the 1614 files in the original portable package before and after. Preserved FFmpeg with PS5 slices256 patch; no third-party DLLs, drivers, models, or real user configuration modified.

Logs are kept for the first failure in troubleshooting: PNG export lacks COM initialization, FSR private directory misses existing loader, Popup attribute name conflicts with Qt FINAL attribute, menu positioning after size change, UI screenshot falls in transition animation, and a test script is missing `hdr` branch. Re-inspect after correction; old failures are not counted as product passes. Failure injection testing also found and drove fixes for fallback diagnostic coverage.

All new builds, private apps, PNGs, logs, caches and incremental source archives are in `E:/项目/Veyra/{build,tests,logs,tmp,reports,archives}/settings-sr-ui-20261010`. Keep a single copy of the current build/private running directory, necessary evidence and incremental bundles; new disk usage and source code commit/checkpoint are recorded in `final.json`. Tests take less than 300 seconds per process and builds take less than 900 seconds. This machine does not respond to the AMD 9070/5070Ti environment and does not pass the generic QML or RTX5070 regression fields to impersonate those devices. Arrange non-forced shutdown according to user requirements after saving the source code and report, and store the shutdown action receipt separately from the final audit.

Temporary cache cleanup not performed: absolute targets checked `E:/项目/Veyra/tmp/settings-sr-ui-20261010` The subsequent PowerShell deletion request was rejected by automatic approval, and the returned information was only `blocked by policy`. There is no tool change to bypass; 2773 temporary files and 284748097 logical bytes (about 271.6MiB) are retained, and no disk space is claimed to be released. For preservation records, please see the reports directory with the same name. `cleanup.json`. 
