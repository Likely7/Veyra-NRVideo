# 2.2.3 Performance and stability improvement plan (2026-11-29)

- Source: Fable 5.2 read-only review (full version `PLAN-fable.md`, about 40 proposals, with file line numbers) + my review of key conclusions (code and today’s actual measurement log).
- Scope: Branch `claude/auto-config-20261129`(Including all fixes for 2.2.3 stabilization). This file is just a plan, not a single line of code has been changed.
- Core judgment: The bulk of the graphics card time is the VFG model itself (each generated frame at high-end is about 16–17 ms, almost unchanged from 1080p to 4K), and rearranging the shaders cannot save much. The improvement that users really feel comes from three things:
  1. Get rid of the frame drops and "first change 30 frames, and then slowly recover" caused by the program;
  2. Retract 2.2.2/2.2.3 Delay quietly added for smoothness;
  3. Less wasted work: 60 pairs of frame generation per second for still images, repeating the entire frame copy of the image.

## 1. Key conclusions I reviewed

| in conclusion | Review method | result |
|---|---|---|
| Automatic deduplication: When the game drops to 26-28 frames, a picture lasting 4 frames (66.7 ms) will be "held" in the 3rd frame, and the new picture will arrive 16.7 ms later, forming a frame generation pair with only 16.7 ms but 67 ms of motion; the still picture is maintained for each frame, 60 frames generation pairs per second | read `ContentDedup.h:87–104`: When the beat is not half-speed, it is held starting from 47.9 ms, and then every grid is maintained; the 4-grid window is only used when the measured period ≈ 33 ms. | **true**. The same goes for 2.2.2 (introduced by 2.2.0/2.2.1, 2.1.9 is maintained by content beat). There are no 4-frame frames and still segments in our composite clip, so they are not reproduced. |
| Delay increases after frame drops | Read today’s replay log `live-anchor`: Automatic deduplication + VFG high 2X after game frame drops `contentLagReserveMs=16.6`(one full grid), the present phase rises from about 28 ms to 44–61 ms, and remains unchanged after the frame drop period. | **True**, about 16–33 ms longer. 2.2.2 Same thing |
| Trial backoff upper limit 2.2.2 was 8 s, now 32 s | contrast `FgRecoveryBudget.h` Two editions:`kMaxDoublings` 2→4 | **true**. I left it as "more conservative" during morning stabilization, and the reviewer pointed out that it would pull the "only 30 frames left" period to 32 seconds, which I agree with |
| When dragging the window, drain the GPU at each intermediate size and then change the swap chain. | `Veyra.InteractiveMove` / `Veyra.ResizeDeferUntil` only in `VideoPresenter.cpp:270/294` Read, the whole source code has no place to set | **True**, PR #414 Just fix this |
| 59.94 capture + When the output upper limit is 60, one more multiple will be run. | `EngineController.cpp:3727` `ceil(cap/sourceFps-1e-6)`, 29.97×2<60 → 3X | **true** |
| The interface GPU usage will be overreported (#435: it shows 95–100% when all effects are off, the actual is about 29%), and this value will feed the overload protection | `Status.cpp:445–461` Add all engine nodes of the same type together and take the maximum | **True** (multiple nodes of the same type will be superimposed) |
| Repeated images are still copied into the upload memory as the entire frame. | `CaptureCardSource.cpp:504–519`: Skip copying only if "there is another unread image of the same image" | **True**, 4K 12–25 MB each |
| #437: Under real-time priority, the waiting time from rendering completion to on-screen is P95 28.1 ms, high priority 12.1 ms | Read the original text of the issue (WPR/PresentMon data, the three sections are all DXGI composite flips) | The data is complete and trustworthy. Consistent with my 11-13 conclusion: window/composition flipping in real time will slow down DWM; full screen independent flipping is no problem |

I haven’t reviewed them one by one but the code path is clear: 3X/4X switches back and forth between 2X/3X with game frame drops (B4), non-VFG backends are rejected and lose two sets at a time (B6), the reload deadline margin added in 2.2.3 is 3 ms (C2), and VBlank nudges 2.2 ms (C3). HDR present (E1) happened to be turned off according to 2.2.2 on P0-4 in the morning. The reviewer gave a correct way to turn it on, which needs to be fully verified.

## 2. Execution sequence (arranged according to quota, after each batch is completed, compare the real program and the playback 2.2.2 before entering the next batch)

### Batch 0: First to see (about half a day)
1. Combined with PR #415 (change the GPU timing of each stage to a 2-second window and increase the maximum value).
2. Each frame generation pair records the reason code of "why it was rejected/held/tried" and summarizes it into the log and frame-by-frame recorder by seconds.
3. Create 4 new playback materials: 4-frame stutter (one copy each of 60 and 59.94), 27 frames ↔ still ↔ 27 frames, 30 frames superimposed on 60 frames of small elements (jumping words, notifications, noise), and "no signal" static image.

Without these three things, it is impossible to determine whether each of the following items has an effect; today's synthesis clip just misses the problem situation.

### Batch 1: Remove self-made frame drops, slow recovery, and recovery delays (small changes, big benefits)
| item | Change the law | expected |
|---|---|---|
| A1 | The static hold of automatic deduplication has been changed back to the 2.1.9 rule: it will be judged as still after about 5 frames, and then held according to the content beat. The 4-frame stutter will no longer split the 16.7 ms short pair. | When map/pause/no signal, frame generation logarithm 60 → 30 pairs/second (VFG high-end graphics card is about half); returning from the map no longer "first 30 frames and then resume" |
| B1–B3 | The upper limit of the trial backoff is returned to 8 s and the failure is only calculated based on "cost reasons"; the relative threshold of "cooling and waking up" is changed (users who only turn on the frame generation will never be able to wait); the rejected protection recovery period is no longer in vain 8 pairs | Worst "only 30 frames left" dropped from 32 s to ≤8 s, common 2–4 s |
| C1–C3 | Reserve for late content: the equalization file is changed to half a grid and 5 seconds (a whole grid/30 seconds is reserved for the "smooth" file); the reload period margin is returned to 1 ms; VBlank nudge is only given to the "smooth" file | Automatic deduplication + frame generation of 30-frame game capture to on-screen is about −8~−17 ms (to be tested); when reloading, it takes −≤2 ms |
| D2 | GPU occupancy is calculated based on a single engine node; overload protection is based on the engine's own busy ratio. | The instrument is trustworthy, and the manual "real-time" operation will not be accidentally dropped. |
| Minor repairs | PR #414 (drag window no longer drains the GPU size by size, 45–90 ms each time), #412/#413, B7 (59.94 rounding), #436 (packaging old D3DCOMPILER causes AMD NR first frame to fail) | Eliminate one specific category of pauses or failures each |

### Batch 2: Finer cadence and power saving
- A2: When frame generation is turned on, small area updates (HUD jumps, notifications) that are not on the beat are not paired alone (the field has recorded more than 18 such samples per second).
- B4–B6: The sustainable judgment of 3X/4X is based on the "fastest beat in the recent period" and does not switch back and forth with dropped frames; hysteresis is added to the phase amount; the capture path supplements the "seed" evaluation for DLSS/FSR/ANR.
- D1: "auto" priority only flips independently on **confirmation** (present to on-screen P50 <2 ms for 2 seconds), use real-time, otherwise use high; add "on-screen waiting" for overload protection >1.5 refresh cycles".
- E1 first step: HDR output can also be present in the middle of processing (with frame snapshot HDR metadata), HDR user 1% low is expected to be +5~15 frames.
- F1: Repeated images no longer copy the entire frame (capture thread saves 30–90 ms CPU per second).
- G1: Continuously change the settings and only rebuild the last time (the longest hot switch pause is now 10–14 s, 2.2.2 is 8 s).
- G3: Select only 4 tested fixes from PR #331 (real-time adjustment of NR, direct writing of visible descriptor heap, Chinese path exception, etc.).

### Batch 3 (after 2.2.3)
Optical flow FlowRefine plus zero motion/slow layer candidates and smoothing (head flickering, blobs for DLSS/FSR/ANR/XeSS), edge patching enabled by motion amount, NVOF parallel to main queue, independent present thread, merged five sets of recovery state machines, AMD NR series PR (#417–#420).

## 3. Things that require your decision (before the start of the first batch)

| # | matter | my suggestion |
|---|---|---|
| 1 | A1 still picture is repainted according to the content beat (restored to 2.1.9, no visible difference in the picture) | Do |
| 2 | The default reservation for late arrival of C1 content is changed to half a frame/5 seconds; the cost: the occasional one-frame stutter will no longer be hidden and will be displayed as if the host is directly connected to the TV. | Do, the "smooth" file retains the status quo |
| 3 | C2/C3 reload deadline margin returns to ≤1 ms (you set it on 11-13); VBlank nudge only gives "smooth" files | Do |
| 4 | D1 full-screen "auto" only uses real-time when confirming independent flipping (refine the "full-screen real-time" you just decided; #437 proves that real-time will wait about 16 ms longer under synthetic flipping) | Do |
| 5 | When A2 frame generation is turned on, small area 60 frame updates that are not on the beat are not paired separately (small elements are displayed according to the game frame rate, consistent with 60→30) | The 2nd batch will be re-decided |
| 6 | "Automatic inference reuse" default changed to "Automatic on overload"; D5 "Highest performance first" power button; #418 AMD NR default order; U2; Edge patching default value | The 2nd batch will be re-decided |

## 4. Things not to do
- No "still zero calculations" (your decision); A1 just changes the refresh beat back to the content beat and the frame generation runs as usual.
- Do not do "dropped frames to fill holes": fill the output to one frame per grid, which is equivalent to one more grid delay in the whole process; the scheduler of PR #382 is the same, and is left as an optional experiment in the future.
- Don’t lengthen the backoff in order to hide temptations (this is how 32 s comes about); don’t use the entire sustainable judgment back to 2X; don’t let go of the threshold for early frame acquisition.
- Do not relax the weight tolerance globally (63 components are adjusted up by T911, and the minimum real new picture is only 156).
- Don’t expect to lower the frame generation resolution to speed up the VFG high-end (the time consumption of each resolution is almost the same, use it first `VEYRA_TEST_VFG_GPU_PROFILE` confirmed).
- PR #331 is not integrated (not compiled, 65 files); #360 is inconsistent with vtable hooks; #365 (AMD NR upper limit 1440p) is inconsistent with U4.
- **There is a non-author comment under #437, which attaches an executable compressed package hosted on Discord and urges people to run it. The origin is unknown** (the reviewer did not download it, and neither did I). It is recommended that you hide or report it on GitHub and remind users not to run it.

## 5. Measurement procedures (report according to this for each batch)
The same GPU priority; QML cache is enabled and warmed up; the two versions alternate ≥3 times to report the median and range; CPU uses 15–75 s slope; stability requires 30 minutes GPU ≥85%; "Whether it slows down other programs" uses a 320-frame heartbeat window (the longest interval is ≤100 ms); the cost number is measured again when the heartbeat window is not used. Must be reported every time: segment present interval P50/P99 and 1% low, frame generation admission/rejection (according to reason code)/expiration, capture to on-screen delay and phase, GPU and power consumption at each stage, CPU slope, stutter and watchdog. After the synthesized material is passed, run it on a real capture card with a real console screen for at least 10 minutes (including repeatedly switching the map on and off).
