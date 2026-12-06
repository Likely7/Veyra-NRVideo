# DLSS / XeSS frame generation independent repair execution record

Date: 2026-09-22. Isolate branch `codex/fg-independent-repair-20260922`, working tree
`E:/项目/Veyra/worktrees/fg-independent-repair-20260922`, start archive
`checkpoint/pre-fg-independent-repair-20260922` (`c3f1ec8`). See the plan
[Independent review and repair plan](FG_INDEPENDENT_REVIEW_2026-09-22.md). This record only contains this machine
RTX 5070 / driver 32.0.16.1656 / 30 seconds short test on 100 Hz monitor; 120+ seconds long test,
Other graphics cards, capture cards and naked eye image quality are subject to user acceptance and this article does not claim that these have been passed.

Product root directory:`E:/项目/Veyra/tests/fg-independent-repair-20260922/` (`app/` for research and development
staging, the runtime/shader is junction to an existing controlled directory, not a portable package); build
`E:/项目/Veyra/build/fg-independent-repair-20260922/`;log
`E:/项目/Veyra/logs/fg-independent-repair-20260922/`;temporary
`E:/项目/Veyra/tmp/fg-independent-repair-20260922/`. 

## 1. Retained product changes

| serial number | change | Location | Control switch (diagnostic only) |
| --- | --- | --- | --- |
| X1 | XeSS `frameRenderTime` Default fax real adjacent source PTS interval (history valid, identity increment, PTS increment, 0.125–500 ms), reset/repeat still transmits 0; identity can span 2–3 frames after bounded frame skipping | `VideoPresenter.cpp` XeSS tag segment | `VEYRA_DISABLE_XESS_SOURCE_TIMING=1` Resume transmission 0 |
| F2 | The NR/XeSS/DLSS history is no longer cleared when the preview skips ≤2 frames and there is no source breakpoint (epoch is not incremented, A is still the real PTS of the last processed frame); >2 frames or any breakpoint flag is still completely reset | `EngineController.cpp` `boundedSkip` | `VEYRA_TEST_PREVIEW_SKIP_RESET=1` Restore unconditional reset |
| F3 | DLSS file path: Evaluate 2X set and keep history when whole set is over budget but "ground work + one first frame interpolation" can catch up to midpoint (`FgDecision::Reduced`), UI `previewFgMultiplier=2`; Otherwise, seed/skip will be used | `FgRecoveryBudget::canAdmitReduced`, `EnhanceGraph::process`, file access lambda | `VEYRA_TEST_FG_NO_REDUCED=1` Recover entire group discard |
| F4 | Record monitor refresh rate when swap chain is created; per second `GetFrameStatistics` Differential records presents / displayed / refreshes / notDisplayed | `PresentSink::sampleFrameStatistics`,log `display-stats` | `VEYRA_TEST_NO_DISPLAY_STATS=1` |
| diagnosis | `fg_harness --fg-planar-alt`: multiFrameCount 5/1/5 alternates without resetting | `tools/fg_harness` | — |
| diagnosis | `scripts/acceptance/fg-independent-ab.py`: Call existing matrix scripts serially according to environment variable variants and summarize them | script | — |

## 2. Try and then withdraw

| serial number | try | result | deal with |
| --- | --- | --- | --- |
| X2 | File play XeLL `bLowLatencyMode=0` | `xefgSwapChainSetEnabled` Returns -15 (LATENCY_REDUCTION_UNSUPPORTED), the provider refuses to generate; Intel guidance clearly states "XeLL is not enabled, turn off frame generation" | Default remains at 1; reserved `VEYRA_TEST_XESS_LOW_LATENCY=0` diagnostic switch |
| X3 | Provider `Present` Move to the auxiliary thread (solo flight, fence contract remains unchanged, owner gives up when pending) | True super resolution +NR+4X: Source 51.0→23.8/s, GPU 94.9%→43.9%,`gpuReadyP95` 20→66 ms, interval within group 4.3→9.9 ms; trace display provider `Present` The inner blocking becomes p50 44 ms, and its periodic loop median climbs from 15.9 ms to 26 ms. | All code is removed, leaving no switches. See §4.3 for the reason |

## 3. Threshold test (native)

| test | result | evidence |
| --- | --- | --- |
| Build veyra + 4 FG tests + harness + scheduler single test | exit 0 | `logs/.../build7.log` |
| `veyra_presentation_worker_tests`(Including 6 new reduced budget assertions) | 127 PASS / 0 FAIL | `tests/.../unit-scheduler.log` |
| `veyra_fg_presentation_tests`(4X→6X→4X, resize, fence multiplexing) | exit 0, D3D12 errors=0 | `fg-presentation2.log` |
| `veyra_fg_settings_tests backend-switch` (XeSS4→DLSS4→XeSS4→XeSS2→XeSS4→DLSS6→XeSS4) | 16 PASS / 0 FAIL | `settings2-backend-switch.log` |
| `fg_harness --fg-planar6` | 55/55 independent output, position passed 33/55 (sub2/sub5 systematic deviation, consistent with the existing 6X position error record, not introduced in this round) | `harness/planar6.log` |
| `fg_harness --fg-planar-alt` | 35/35 independent output, group=1 midpoint 5/5 precise 8.0 px, group=5 each sub is consistent with the fixed mode item by item; none disabled | `harness/planar-alt.log` |

harness conclusion: NGX MFG switches pair by pair without reset `multiFrameCount` 5↔1, the output is valid and
The location is correct. This is a prerequisite for F3.

## 4. Short test results (30 seconds, full screen 2560×1440, statistics 10–29 seconds)

### 4.1 XeSS 4X, 1080p→4K Video SR + Live NR (heavy load)

`ab-xess4-sr/`(Same build, only environment variables are different, run serially):

| Variants | source/s | Generate/s | epoch | Present the epoch changes between original frames | Interval within group | Present blocking p50/p95 | Original frame interval p95 | GPU |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| baseline (pass 0, skip frame reset) | 53.6 | 141.2 | 177 | 90 | 4.96 ms | 17.2 / 17.9 | 29.1 | 95.5% |
| x1 (real period, frame skip reset) | 53.5 | 141.0 | 182 | 92 | 4.27 ms | 15.0 / 17.0 | 26.8 | 95.1% |
| full (x1 + F2) | 50.8 | 152.3 | 1 | 0 | 4.33 ms | 13.5 / 15.9 | 22.2 | 94.9% |

Old build from the same morning (`bounded-repair` exe) rerun in the same session: source 41.9/s, build 94.3/s,
Intra-group 8.16 ms, Present blocking p50 20.8 ms, GPU 70.2%. Morning raw control was 39.3/s, 72%.

Interpretation:
- The source rates of the three variants in this round are all 50–54/s, which is higher than the old build’s 39–42/s, and their differences from the old build are not only
  X1/F2 (build, F4 sampling, harness aggregation are also different). **X1 itself does not change the source rate** in baseline→x1,
  What changed were the intra-group interval (4.96→4.27 ms) and Present blocking (17.2→15.0 ms). Old build in same session
  The rerun is still within the 42/s, 8.2 ms group, so the difference is not environmental drift.
- F2 reduces the number of resets from 177 to 1; the original frame interval p95 is reduced from 26.8 to 22.2 ms. The price is source rate
  53.5→50.8/s (frame skipping increased from 178 to 250): without reset, complete 4X generation is done for each frame (generation/s increases instead),
  GPU time is consumed by generation. This is a trade-off of "more generation, slightly less original frames", and the picture correspondence has not yet been accepted by the naked eye.
- F4: displayed≈101 per second on a 100 Hz monitor, notDisplayed=0. All Presents on the application side are scanned out.
  Frames generated within the group are presented internally by the provider and are not counted here. The display does not discard application submissions natively.

### 4.1b XeSS Repeatability (`ab4-xess-final/`, the same build, rerun serially later)

| Variants/Conditions | source/s | Generate/s | epoch | Interval within group | Present blocking p50/p95 | Original frame interval p95 | GPU |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| baseline / SR+NR 4X | 38.0 | 85.5 | 263 | 8.76 ms | 11.5 / 29.4 | 41.6 | 72.8% |
| full / SR+NR 4X | 45.4 | 136.1 | 1 | 4.77 ms | 12.8 / 16.4 | 26.5 | 95.5% |
| baseline / native 4K+NR 4X | 59.2 | 175.1 | 20 | 4.25 ms | 11.9 / 14.4 | 17.8 | 94.4% |
| full / native 4K+NR 4X | 58.5 | 175.4 | 1 | 4.17 ms | 11.5 / 12.3 | 17.8 | 94.6% |
| baseline / SR+NR 2X | 59.9 | 59.9 | 1 | — | 10.4 / 11.0 | 17.4 | 95.0% |
| full / SR+NR 2X | 60.0 | 60.0 | 1 | — | 10.2 / 10.7 | 17.4 | 95.1% |

The two variants of light load (native 4X, SR 2X) are consistent, and the full version has no regression; the 20 resets of the native 4X also return to zero.

The two results for the baseline variant of the same build were very different (53.6 vs 38.0 sources/s; within group 4.96 vs 8.76 ms).
This, together with the two old builds in the morning (39.3, 41.9), illustrates that there are two steady states for the old path of passing 0, depending on
Does the provider lock the period estimate within a few seconds of startup at about 16 ms or about 21–25 ms (`xess-pacing` first few lines
ring median are 14.3→20.7 ms and 0→16.8→25.6 ms respectively). After locking in high value the GPU is only 72%,
8.7 ms in the group, 38/s in the source, which is the "GPU is not full but stutter" state reported by users; it is close to full speed when locked at a low value.
The two full results of X1 are 51.0 and 45.4 source/s, both within the group are 4.3–4.8 ms, GPU 95%, and there is no entry
High value steady state. This is the main value of the
The short test of 30 seconds is not enough to give an accurate mean, the longer test is performed by the user.

### 4.2 DLSS (F3 reduced group)

`ab3-dlss/`, the same build,`noreduced` = `VEYRA_TEST_FG_NO_REDUCED=1` Contrast:

| Working conditions | Variants | Submit/s | Interval >16.667 ms | Interval p95 / p99 / max (ms) | Each pair effectively generates a distribution | refuse to | seeding assessment | reduced right | Expired generation |
| --- | --- | ---: | ---: | --- | --- | ---: | ---: | ---: | ---: |
| Native 4K+NR 6X | noreduced | 238.4 | 73 / 1460 | 16.67 / 17.01 / 17.73 | 5×219, 0×149 | 654 | 657 | 0 | 12 |
| Native 4K+NR 6X | full | 237.1 | **3** / 1481 | **8.53** / 8.81 / 16.94 | 5×185, 1×185, 0×6 | 838 | 25 | 790 | 6 |
| 1080→4K SR+NR 6X | noreduced | 121.2 | 194 / 1041 | 16.94 / 17.08 / 17.32 | 5×105, 0×411 | 1302 | 1314 | 0 | 7 |
| 1080→4K SR+NR 6X | full | 115.7 | 155 / 1043 | 16.92 / 17.07 / 17.95 | 5×84, 1×84, 0×374 | 1213 | 956 | 269 | 8 |
| Native 4K+NR 2X | noreduced | 120.0 | 0 | 8.79 / 9.26 / 9.91 | 1×585 | 0 | 1 | 0 | 1 |
| Native 4K+NR 2X | full | 120.0 | 0 | 8.78 / 9.04 / 9.69 | 1×585 | 0 | 1 | 0 | 2 |

Interpretation:
- The "5,5,5,0" periodic slots of the native 6X are replaced by the 2X group: the commit rate remains unchanged, and slots longer than one source period are reduced from 73
  Dropped to 3, p95 dropped from 16.7 ms to 8.5 ms. The seeding estimate dropped from 657 to 25, indicating that 24% of the previous
  As a warm-up to "evaluate without rendering", now the same evaluation produces a renderable midpoint frame.`fgInvalid` is 0.
  The user will see alternating 6X/2X groups and the UI has been `previewFgMultiplier=2` Prompt the current pair.
- True super resolution 6X about 24 ms per pair, base work is over the midpoint of 8.3 ms, most rejection pairs can't even catch up with 2X
  (0×374), only 269 pairs can use reduced. The gap from 194 to 155 is a limited improvement; this part is still the upper limit of performance.
- 2X is not affected (the same path does not trigger reduced).
- F4: Native 6X 241 submitted, 100 presented, 141 not presented per second, consistent with a 100 Hz monitor;
  Distribution p50 140 / p95 151 not shown, same as noreduced's 140 / 151.

### 4.3 Why X3 failed

trace (`async-trace/sr-nr-xess4/`, 20 s, `VEYRA_TEST_TRACE_XESS=1`): owner's
`Present` Blocking drops to p50 0.27 ms (target reached), but within provider `XessPresent` becomes p50 44 ms,
`ProviderDeadline` From 4 ms to 11 ms, the periodic ring median is 15.9→26.3 ms. Provided by non-Intel
The GPU uses its own high-priority thread cadence and estimates the period at the observed present arrival interval; the owner is no longer
Read the next source frame immediately after being blocked. The processing cost between sources (SR+NR+streaming is about 12 ms) plus XeLL sleep makes the provider
Seeing a longer and more irregular arrival interval, the estimated period is enlarged, the intra-group interval is pulled from 4.3 to 9.9 ms, and the owner is again
`gpuReady`Wait 65 ms for GPU ready. Conclusion: "owner is blocked by Present" on this provider
It just plays the role of locking the source submission rhythm to the provider's output rhythm; to remove blocking, you need to replace the provider's cycle estimate at the same time.
(Magpie rewrites the timestamp approach), separately decoupling threads is a negative optimization. Removed from code.

## 5. Judgment and stopping conditions

- X1: Reserved. Within-group intervals returned to 4.2–4.3 ms without decreasing source rate.
- F2: Reserved, but the user needs to confirm through long-term measurement and with the naked eye that there is no new smear; if visible smear appears in fast motion scenes,
  Lower the cap from 2 frames to 1 frame (`previewSkippedSinceSubmit<=1`) or withdraw.
- F3: Reserved. Native 6X long gap 73→3 and none `fgInvalid`; True super resolution 6X is only slightly improved, and the rest is the upper limit.
- F4: Reserved (read-only diagnostics).
- X2, X3: withdrawn, recorded in the experimental index, and will not be retried in the same form.

## 6. Undoing and Boundaries

- Did not do long-term testing of more than 120 seconds, capture card, PS5, RTX 30/40/5090, multi-monitor, HDR.
- Without conducting pixel-level C experiments (brightness pulses of synthetic materials), the "flicker disappearance" of F2 is only true at the epoch count level.
- XeSS heavy load 4X is still less than 60 source frames/s natively (50–54), the remaining gap is ~12 ms plus SR+NR+streaming
  Present blocks the serial cost of about 14 ms, which is the upper limit under the current architecture; it further needs to rewrite the provider timestamp.
  or reduce GPU work per frame, not authorized for this round.
- Not packaged, not merged into main, not pushed, not released.
