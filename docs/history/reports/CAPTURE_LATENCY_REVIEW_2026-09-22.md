# Capture card delay: How much can it be reduced and where can it be reduced?

Date: 2026-09-22. baseline `codex/fg-independent-repair-20260922` `d9baf27`. Read-only source code verification plus
There is existing real card evidence (VC-007PRO, RTX 5070, 2026-09-18 120 s test each), and no new tests have been run.
This article only talks about the software segment: capture callback entry → presentation `Present` return. HDMI to card, card internal/USB,
Three segments of screen scanning after Present are unmeasured, and this article cannot claim to have reduced these.

## 1. Current delay account (actual measurement, ms, P50)

| part | 4K30 NV12, NR Live 1080, DLSS 4X | 1440p60 Same settings | source |
| --- | ---: | ---: | --- |
| Callback entry → copy completed (memcpy within lock) | 1.01 | ~0.7 | `stages.md` callback_copy_lock |
| Copy completed → owner reads | 0.01 | 0.01 | mailbox_until_read |
| Read → Figure submission completed (CPU) | 2.06 | ~2 | graph_cpu_submission |
| Submit → Original frame GPU ready (color 0.2 + optical flow 1.0 + NR 6.1 + residual 0.2 + 3 FG 5.9) | 7.2 | ~6.6 | real_submit_to_ready |
| **Original frame ready → Original frame Present starts (waiting)** | **29.5** (old strategy 31.9) | **15.9** | real_ready_to_present_begin |
| Present call | 0.22 | 0.20 | real_present_call |
| **Callback → original frame Present returns** | **40.2** | **25.4** | real_callback_to_present_return |
| Callback → 1st generated frame Present | 15.2 | — | subframe_1_callback_to_present |
| Callback when there is no FG → Present returns | About 10.5 (= callback to ready + 0.2) | about 9.5 | Introduced by paceSourcePts=false, see §2.1 |

**Conclusion: When FG is turned on, 29.5 ms out of 40 ms is the software actively waiting, not processing time. **Software delay when turning off FG
About 10 ms, almost all GPU processing.

## 2. The causes and possible reduction space of each section

### 2.1 No FG path (about 10 ms): Close to the lower limit, only about 1–2 ms left

`EngineController.cpp:1292` `paceSourcePts=options.fg||!physicalCapture` → Real card without FG
`deadline()` return `host_` (`PresentationScheduler.h:20`), presented when ready. Remaining cost:

| item | status quo | Can be reduced | practice |
| --- | --- | --- | --- |
| memcpy inside callback lock 4K NV12 12 MB (`CaptureCardSource.cpp:444`) | 1.0 ms and blocked `tryRead` | 0.3–0.5 ms | The callback only exchanges pointers within the lock, and memcpy moves outside the lock (three-frame rotation: driver writes, we copy, owner reads) |
| owner wakeup granularity (`waitLive` `slice(1ms)`, `DeadlineWait.h:16`) | Wait up to 1 ms for overshoot each time | 0.3–0.5 ms | capture callback `wake.notify_one()` Exists, but owner is `waitLive` The timer is used instead of the condition variable; change the waiting to "condition variable or deadline, first come first wake up" |
| Second copy: mailbox AVFrame → upload heap (`EnhanceGraph.cpp:1507`) | Approx. 0.9 ms (optimized P010 value) | 0.5–0.9 ms | The callback directly writes to the three buffers of the upload heap (write-combined, only writes sequentially), skipping the AVFrame transfer |
| NR 6.1 ms | Algorithm cost | 0 | Not moving |
| Optical flow 1.0 ms, color 0.2 ms | Algorithm cost | 0 | Not moving |

The total can be reduced by about 1–2 ms, from about 10 to about 8–9 ms. Low risk, partial changes.

### 2.2 FG path (about 40 ms): 29.5 ms wait composition

`EngineController.cpp:1098–1102`: 

```
pairDelay = LivePairLatency.select(...) // Adaptive, lower limit = P95 + 1 ms of measured max(ready_i − arrival_B + pts_B − pts_i)
legacyPairDelay = liveInterval + processingAllowance // One source period 33.3 + baseCost P95(≤33.3)
```

After the B frame arrives, the presentation time of B is scheduled at `arrival_B + pairDelay`, the three generated frames are evenly arranged according to PTS
B before. At 4X, 3 pictures must be placed before B, so B is delayed by at least 3/4 period = 25 ms, plus the first generated frame
Must be calculated first (ready 13.1 ms after callback). Current adaptation result 29.5 ms = 25 ms phase + approx. 4.5 ms
Margin (P95 + 1 ms wake-up + adaptive 0.25 ms convergence lag per step).

**These 25 ms are the geometric result of "interpolated frame to be displayed between A and B" and are not an optimizable waste. ** To display
For the 3 frames between A→B, B must wait for them to be displayed. The only thing that can be compressed is:

| item | status quo | Can be reduced | practice | risk |
| --- | --- | --- | --- | --- |
| adaptive margin | P95 + 1 ms, starting from 8 batches, each batch can move forward 0.25 ms at most | 1–2 ms | The margin is changed to P95 + 0.3 ms (feasible after waking up to change the condition variable); the convergence step is relaxed to 0.5 ms | Frame expiration is generated when the margin is insufficient, and there is an expiration count that can be monitored. |
| Ready time for the first generated frame 13.1 ms | NR 6.1 + optical flow 1.0 + FG1 2.6 + commit 2 + callback 1 | 1–3 ms | 2.Three items in section 1 + FG1 and NR cannot be parallelized (dependency) | Low |
| P95 tail caused by commit interval jitter | present_interval P95 8.7 vs P50 8.36 | 0.3 ms | Ditto wake-up improvements | Low |

The total FG path decreases by approximately 2–4 ms, from 40 to 36–38 ms. **Not possible to drop to 20 ms level unless changed
Presentation semantics** (see §3).

### 2.3 XeSS path

`legacyPairDelay=0` (`:1101`), Veyra does not add phase; the XeSS provider internally holds the current frame until the next frame
Interpolation is achieved only when it is reached, which is itself a source cycle lag (Intel document "Frame generation delays presentation
of the application frames"). Coupled with Present blocking before today's X1 fix, XeSS capture latency should
Same magnitude as DLSS, but no real-world measurements. The changes in Section 2.1 also apply to the XeSS input side.

## 3. Semantic options that require user decision-making (can significantly reduce but change product behavior)

| Options | Latency changes | cost | determination |
| --- | --- | --- | --- |
| A. "Extrapolation" instead of "interpolation" under FG: use A and B to predict the frame after B, and display it as soon as B arrives | from 40 to about 12–15 ms | DLSSG/XeFG are interpolation APIs and do not support extrapolation; You need to write your own motion compensation extrapolation. The image quality drops significantly under fast motion and conflicts with AGENTS.md "No repetitive/linear mixing to pretend to be DLSSG" | Not recommended |
| B. When B arrives under FG, B will be displayed immediately, and the generated frame will be displayed after B (that is, the interpolation frame "plays back" in the past) | The original frame delay dropped to about 12 ms, but the picture timeline went backwards and the motion jittered back and forth. | Visually unacceptable | Don't do it |
| C. capture default "low latency level": NR off or NR reduced to 720 internal, FG off | ~4–6 ms (NR 6.1 ms is the largest term) | Image quality change delay, users can now manually select | It is already a user selectable option and does not change the default. |
| D. 2X instead of 4X | B phase decrease from 3/4 period to 1/2 period: 40 → approx. 32 ms | User selectable | Already selected |

## 4. Unmeasured but possible segments

| part | status quo | suggestion |
| --- | --- | --- |
| Present Return → Screen | `vsync=0`, allow tearing, flip-discard triple buffering,`SetMaximumFrameLatency(3)` (`PresentSink.cpp:454`, the default is 3 when pacing is off) | The default 3 frame queue depth does not backlog when the GPU is not saturated, but this is not measured. The low queuing mode has been changed to 1 (frame synchronization switch). The real card data shows that the difference between low queuing and off P50 is 0.2 ms, indicating that there is currently no backlog. It is recommended to use the new ones added today `display-stats` Long test confirmation `notDisplayed` distributed |
| Professional mode video sub-window `SetWindowRgn` rounded corners (`AppShell.cpp:358`) | Sub-windows with regions will cause DWM to perform redirection synthesis instead of independent flip | Possibly 1 more frame of synthesis delay (~8–16 ms); this is the most likely to be overlooked of all segments. Verification: Full screen (no region) and professional mode tests `display-stats` with PresentMon `PresentMode`(Composed or Hardware Independent Flip) |
| subtitle/protect overlay for `WS_EX_LAYERED` subwindow(`SubtitleOverlay.cpp:58`) | Layered subwindows overlaid on the video will also prevent independent flips | Only exists when there are subtitles; verify as above |
| Card internal/USB | Not tested | Requires external timer (LED + high-speed camera) or source with timecode; cannot be measured by software |
| Thread priority | None in the database `SetThreadPriority`/MMCSS | The capture callback (DirectShow thread) and owner thread are both normal priority; heavy load UI redrawing or system activity can be preempted. Adding MMCSS "Pro Audio"/"Games" to owner and callback threads is a low-risk, potentially undoable 0.5–2 ms tail change |

## 5. Recommended minimum solution (ordered by benefit/risk)

1. **Verified DWM compositing mode** (0 codes, highest potential revenue): professional mode (rounded corner region) and full screen each run
   30 s, using PresentMon (if permissions allow) or Today `display-stats` look `refreshesWithoutNewFrame`; 
   If the professional mode is Composed, change the rounded corners to be drawn in the blit shader (remove `SetWindowRgn`), can save
   One frame compositing delay.
2. **owner wakes up and changes condition variables** (about 0.5 ms, low risk): capture callback has been `notify_one`,let
   `waitLive` Wait for condition variables and deadline at the same time.
3. **Callback out-of-lock copy + write-through upload heap** (~1–1.5 ms, medium risk): triple-buffered upload heap, callback
   Write, owner read, and GPU copy each occupy one; remove AVFrame transfer. Merge with cleaning protocol C3.
4. **MMCSS thread characteristics** (0.5–2 ms tail, low risk): owner and capture callback thread registration
   `AvSetMmThreadCharacteristics("Pro Audio")`, ignored if failed.
5. **Adaptive margin tightening** (1–2 ms, medium risk):`LivePairLatency.h:29` of `+10000` (1 ms)
   Change to `+3000`, step size `2500` change `5000`;by `generatedExpiredAfterEval` Not rising to the threshold.

Estimated total gain: ~2–3 ms without FG (10 → 7–8), ~3–5 ms with FG 4X (40 → 35–37). If item 1
Confirmed that professional mode is in Composed mode, which reduces the compositing delay by an additional frame.

30 s real card A/B for each item (`test-capture-version-comparison.ps1` existing), judgment indicators:
`real_callback_to_present_return` P50/P95 decreases,`generatedExpiredAfterEval`, 
`mailboxOverwritten`, `slotWaits` Not rising.

## 6. Things not to do

- Do not reduce the FG magnification or turn off NR to "reduce latency"; these are already user options.
- No extrapolation or timeline backwards presentation.
- Present returns are not treated as screen delays; end-to-end HDMI input to screen can only be clocked externally.

## Attached: 2560×1440 60p NV12 software internal delay measurement (2026-09-22, delivered and built)

Equipment MCS 4K--T800,`capture:0:4:-1` (device 0 / format 4, `SetFormat nativeIndex=4
subtype=0x3231564E`, `bytes=5529600` = 2560×1440×1.5, confirmed NV12 1440p).
25 s per gear, 2 rounds, data `b12/capture-2k60/`,log `logs/.../capture-2k60.log`. 

**Measurement caliber**: DirectShow callback to get the capture sample → `Present()` return.
**Not included** capture card's own delay, USB transmission, driver queuing (all occur before callback),
**also does not include** `Present()` Scan output afterwards. So this is this section inside the software, not end-to-end to the eyes.

| Configuration | callback copy | Read age | CPU processing | GPU execution | Present | Waiting for pairing | **Total P95** | worst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Do not enable enhancement | 0.39 / 0.34 | 0.40 / 0.36 | 0.48 / 0.49 | 1.21 / 1.09 | 0.40 / 0.35 | 0.001 | **2.34 / 2.26** | 2.51 / 3.00 |
| only denoising | 0.41 / 0.36 | 0.41 / 0.38 | 1.39 / 1.32 | 7.95 / 7.89 | 0.41 / 0.38 | 0.001 | **9.90 / 9.81** | 10.86 / 10.98 |
| denoising + frame generation 2X | 0.39 / 0.37 | 0.38 / 0.39 | 1.76 / 1.63 | 10.02 / 9.80 | 0.39 / 0.35 | 9.96 | **21.93 / 22.33** | 26.46 / 26.60 |
| denoising + frame generation 4X | 0.41 / 0.35 | 0.48 / 0.51 | 2.22 / 1.86 | 9.88 / 10.03 | 0.37 / 0.32 | 13.52 | **26.03 / 26.08** | 27.44 / 26.70 |

All 8 rounds `callbackFps=59.94`, 0 ERROR; no enhancement, dropped=0, and the rest are 1–2 frames each (startup period).

Three conclusions:

1. **The fixed overhead of the software itself is about 2.3 ms**, including callback copy 0.35–0.41, mailbox reading age 0.36–0.51,
   CPU handles 0.48, Present 0.35–0.40, GPU only does color and blit about 1.1–1.2.
   That is to say, the road of "transportation" is already very thin. Continue to optimize the copy space. `UNIFIED_REPAIR_EXECUTION` §3d
   (The measured upper limit is 0.43 ms).
2. ** denoising adds about 7.5 ms, all GPU time** (`gpuNrP95` 6.6–6.8). This is the model inference cost,
   It's not a scheduling issue.
3. ** frame generation adds "pairing waiting", not processing time**:`schedulingWaitP95Ms` Never enable frame generation
   0.001 jumps to 9.96 for 2X, 13.52 for 4X, while GPU execution only goes from 7.9 to 9.9.
   To frame interpolate between A and B, you must wait for B to actually arrive. The next source interval at 60 fps is 16.67 ms.
   This is an inherent cost of frame generation, not an overhead that can be "optimized away" (see AGENTS.md's provisions for lookahead).

**Trade-offs for users**: If you want the lowest latency, turn off frame generation (2.3 ms); if you want image quality and low latency, just turn on denoising (9.9 ms);
When frame generation is turned on, 2X takes about 22 ms and 4X takes about 26 ms. The extra ten milliseconds are used to insert the intermediate frames.
