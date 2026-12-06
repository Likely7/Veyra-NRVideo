# 2d: Idle warm-up actual measurement and retention

Archived before `034c2d8` / `checkpoint/perf-nr-2d-before-20261004`. Reserved for final R0; do not regard the first opening profit as steady-state NR acceleration. The device, command ring, Core, and complete Graph are held by a PreviewGpuSession, and all creation, takeover, and release are executed serially in the original Engine dispatcher. The homepage will be pre-built after 2 seconds of idle time. The user will open the video and enter the original task queue to wait. The second device/snippet/IAT owner will not be created. Preheating only creates Feature/Texture, and the Evaluate count must be 0; after taking over, the first frame is completely reset.

Scope: NVIDIA, normal video files, single NR and/or existing DLSS/RTX Video SR, no FG/TrueHDR/color extra nodes/custom node order; AMD, multi-NR, pictures, capture and streaming are not reused. Strict key contains complete settings, actual source/internal/output size and color format, runtime path/DLL identity metadata; revision zeroing allows the source to be opened to generate a new revision. If the configuration does not match, release the pre-built Feature and create it normally after reusing the healthy Core. Use the saved ordinary video source size, use 1920×1080 without records; the upper and lower size limits are 64 and 3840×2160. WDDM will retain it only if it is measured that it is occupied and the budget is met. It will be released when the device fails/settings are turned off/cancel/exit. No enhanced devices or features are created when preheating is turned off; the GPU usage of the Qt interface itself is not included in this conclusion.

## Actual interface A/B/B-off

RTX5070/616.56, same as M1, Lecram F95 runtime library, 1280×800, silent, no other test GPU load. The new process waits for 8 seconds each, and the wall clock time of the public open request reaches the first success.`[submit]`Software Present log; this is a successful call rather than a screen scan/end-to-end display. 3 times per group, median (range) in the table, ms:

| Setting | Original archive A | BPreheating | Same as EXE B-off | Relative B-off |
|---|---:|---:|---:|---:|
| Single NR | 1963 (1918–1990) | 100 (98–110) | 1942 (1926–2085) | -94.85% |
| NR+SR to 4K | 2000 (1998–2029) | 107 (104–107) | 2053 (2049–2066) | -94.79% |
| SR to 4K | 1698 (1696–1698) | 92 (88–92) | 1733 (1727–1740) | -94.69% |

Passed on 27/27, ready/adopt/CoreInit of each preheating group is 1; A/off has no preheating, normal CoreInit1. The pre-construction work still takes about 2-3 seconds and is only moved to the home page when it is idle. It does not claim to eliminate the cost of model initialization.

## Complete pixels and life cycle

Native use of the actual product PreviewGpuSession, the first three natural frames of M1, 3 off/on times per group, 54 complete RGBA8 outputs; fresh A-A noise 0, preheat difference 0, single NR and NR+SR third frames both match the corresponding three complete outputs of the previously archived B2a-v2. The pre-built NR/SR Evaluate count is 0, and there should be Evaluate after playing 3 times each. There is no D3D12 debug error/device removal, and the Core is shut down normally. Only the graph takes over the three rounds of CPU time. The medians are NR0.0596ms, NR+SR0.0988ms, and SR0.0652ms; the first frame GPU completes 18.7769/26.4205/19.8392ms, which does not include Present and cannot be mixed with the above table.

5 independent real Qt life cycle checks passed: opening during preheating (1162ms, single Core), exiting in progress (released after join), turning off the switch in progress (normal cold build after discard, 1647ms), changing the internal size of NR720 (key miss, re-creating with the same Core, 608ms), and turning off all effects (ready/adopt/CoreInit0). There is no guarantee of 100ms when opening for the first time; configuration mismatch and insufficient video memory will fall back to the normal path.

Build-prewarm-v1 failed in step 475 because it mistakenly regarded activeRuntime's EffectChain as a chain package and corrected the actual type; v2 step 13 exit0. build-prewarm-native-v1 2 steps exit0. UI v1 uses the baseline attribute to hit the Qt Item FINAL anchor, the source is not opened, and failed samples are retained without being counted; v2 is valid after changing referenceBuild. Newly added performance settings/capability gray state/preference persistence, 1947 extract checks in four languages have no missing/occupied space issues. Export and full product R0 are still pending, and other hardware will not be inferred to pass.

The original evidence is unified in`E:/项目/Veyra/logs/perf-nr-20261004/`: `A2d-ui-v1-*`, `B2d-ui-v2-*`, `B2d-ui-off-v1-*`, `B2d-ui-lifecycle-v1-*`And each summary;`B2d-native-v1-*`/summary contains complete raw pixels, SHA, CSV, commands, EXE/runtime/source identities and GPU environments; failed build/loader logs are retained as is. All processes have upper limits and do not operate the user desktop, driver or original configuration.
