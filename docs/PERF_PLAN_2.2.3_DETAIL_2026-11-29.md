# Veyra 2.2.3 Performance and Stability Improvement Plan (PLAN-fable)

- Date: 2026-11-29. Read-only review, no source code changed, no programs built, no programs run, or GPU tests.
- Code baseline:`worktrees/claude-223-stabilize-20261129`(HEAD a99d7c2f). Line numbers refer to the tree. For comparing versions `git show v2.1.9|v2.2.1|v2.2.2:<file>` Read.
- Annotation convention: **[Verified]**= I read it line by line in the code; **[Inferred]**= It is derived from the code path and has not been tested; **[To be tested]**= It needs to be measured before deciding. Figures without sources cited are estimates.
- One-sentence conclusion: In this pipeline, the bulk of the GPU time is the VFG model itself (each generated frame at high-end is about 16–17 ms, 1080p to 4K basically does not change with the resolution, see BRIEF §4), and you cannot save much by rearranging the shader. **The improvement that users can really feel in this version comes from three things: removing self-made frame drops and "slow recovery", retracting the delay quietly added in 2.2.2/2.2.3 for smoothness, and eliminating wasted work (60 pairs/second of still images, full frame copy of repeated samples). ** Sorted below by (User Impact × Grasp) / Effort.

---

## 0. Do these first (about 8 items)

| # | do what | expected return | grasp | workload |
|---|---|---|---|---|
| 1 | **Observation first**: merge PR #415; write "reason code" for each pair of frame generation decisions; add 4 segments of playback material (4-slot stutter, static segment, small area 60-frame superposition, 59.94). See M1–M3 | Only each subsequent item has a decidable passing line; the current synthesis fragment does not cover the problem situation (see Section 1) | high | S |
| 2 | **Still holding and stutter window recovery for automatic deduplication 2.1.9 Rules** (A1) | When map/pause/no signal, the frame generation logarithm is 60→30 pairs/second (GPU at VFG high level is about 100%→about 50%); the 4-slot stutter no longer becomes "keep frame + 16.7 ms short pair" and loses a set of generated frames; returning from a still picture no longer triggers the trial ladder | The code path is high and the amplitude is to be tested | S |
| 3 | **Recovery ladder convergence** (B1–B3): Trial backoff upper limit 32 s → 8 s (2.2.2 value), "cooling wake-up" changed to relative threshold, rejected protection recovery no longer counts 8 pairs in vain | The worst-case "only 30 frames left" duration is reduced from 32 s to ≤8 s, and common cases are ≤2–4 s | high | S |
| 4 | **Recall Delay** (C1–C3):`contentLagReserve` The balance gear is changed to half slot/5 s,`LiveDeadlineMargin` The upper limit of reloading is 3 ms → 1 ms, and VBlank nudge is only left for the "smooth" file | 30-frame game with automatic deduplication + frame generation: capture to on-screen is about −8~−17 ms (mid-range/DLSS frame generation gets all, VFG high-end part); the other −≤2 ms, −≤2.2 ms | The code path is high and the amplitude is yet to be tested; **Change the default and a decision is required** | S |
| 5 | **GPU priority press flip mode instead of pressing "full screen" ** + guards use reliable input instead (D1, D2, corresponding to #437, #435) | #437 Actual measurement: rendering is completed in real-time mode to on-screen P95 in 28.1 ms, and in high-end mode 12.1 ms; after correction, it takes about −16 ms to synthesize flipped full-screen users and eliminate viewing angle twitching | Middle to high | M |
| 6 | **Non-beat small change samples are not paired** (A2) + output upper limit multiple rounding (B7) + 3X↔2X without frame drop (B4) + phase amount hysteresis (B5) | Remove the 16.7 ms frame generation pairs caused by HUD skips/notifications/noise (each is a set of rejected or expired generated frames); 59.94 capture + output upper limit no longer runs one more multiple (VFG high-end saves about 16 ms per pair) | 中 | S–M |
| 7 | **HDR output can also be presented mid-process** (E1 first step), and then evaluate the independent present thread | HDR user 90–120 frames output 1% low about +5~15 frames (estimate: present jitter reduced from "processing CPU P95 1.2–2.2 ms" to ≤0.3 ms) | 中 | M |
| 8 | **Minor fixes incorporated easily**: PR #414 (drag the window no longer empties the GPU size by size), #412/#413, #436 (the old D3DCOMPILER included in the package causes AMD NR first frame to fail), the capture path provides "seed" evaluation for DLSS/FSR/ANR (B6) | Each eliminates a specific category of stalls or functional failures | high | S |

Things that require your decision are grouped together in Section 4.

---

## 1. Special topic: When the game drops frames, will deduplication/60→30 cause frame generation rhythm changes, model switching, history reset, trial loops or expiration?

Conclusion: **Yes, and there are four paths that overlap each other**. The composite clips (40/30/20, 30→26→22) are not reproduced because they do not contain the 4-slot frame of 1.1, the still segment of 1.2, and the small area superposition of 1.3 below.

### 1.1 The 4-slot frame is treated as a "still hold", followed by a 16.7 ms short pair [code verified, effect to be tested]
- `ContentDedup.h:87–104`: The repeated sample is in the "non-half-speed beat" branch, ≥ from the previous retained frame `max(transport*23/8, 41.7 ms)` = 47.9 ms just keep (keep, reason=hold), and then `holding_?0` Each sample is retained. only `preserveCaptureCadence && nearHalfCadence()` (`:117–119`, it is required that the actual measurement period is within 2 slots ±2.08 ms) before the 4-slot window is used and maintained once every 2 slots.
- When the game drops to 26–28 frames, the measured period is 36–38 ms, which is **not satisfied** `nearHalfCadence`, so the window only has 3 slots: a picture lasting 4 slots (66.7 ms) is maintained once in the 3rd slot, and the new picture in the 4th slot arrives only 16.7 ms away from the hold frame.
- The result: a pair of "two identical pictures" frame generation (white calculation) + a pair of frame generation that spans 16.7 ms but contains 66.7 ms of motion. VFG high-end 16–19 ms per pair (BRIEF §4), this pair will inevitably be rejected or expired; rejection of DLSS/FSR/ANR/AMF will also clear the history (`EnhanceGraph.cpp:5264` `fgHistorySkipped_`), the next pair only performs seed evaluation and does not generate frames, which is equivalent to losing two groups in a row.
- The rule for 2.1.9 is `max(cadence*5/2, transport*3)`(83 ms = 5 slots under 30 frame beat) before it is judged as still, and then **according to the content beat** remains (`git show v2.1.9:include/veyra/engine/ContentDedup.h` lines 83–95). "60→30 Compatible" is still 5 slots today (`CaptureHalfRate.h:33`). Automatic deduplication becomes sample-by-sample hold starting from 2.2.0/2.2.1 (2.2.1 lines 87–92 `d.holdInterval=transport`). 

### 1.2 Feed the frame generation at 60 pairs/second for still images, and trigger the recovery ladder after returning [code verified, effect to be tested]
- Same branch: map, pause, read disk, capture card "No signal" graph (#272: GPU 99% after PS5 standby) holds each sample once at non-half-speed beats,`holdInterval=transport`;The engine treats held frames as normal frame generation pairs (`EngineController.cpp:3763–3771`; `EnhanceGraph.cpp:3664–3668` Definitely no more shortcuts on the same footage).
- VFG high-end cannot fit in the 16.7 ms interval → alternately admitted/rejected, GPU is fully loaded. As long as it appears for 1 consecutive second, all are rejected:`LiveFgRejectionHold` (`LivePairLatency.h:132–157`) to enter hold, recovery requires 8 consecutive pairs of admissions, and the generated frames of these 8 pairs will be lost after counting;`FgCostSettling` (`FgRecoveryBudget.h:215–248`) After "no evaluation for more than 1 second", treat the next 2+3 groups as trials. During this period, if any group is skipped, the entire frame generation will stop for 2 s, and then fail for 4, 8, 16, and 32 s (2.2.3 Change the upper limit from 8 s to 32 s, see B1).
- This is exactly the form of "returning from the map/pause, first like 30 frames, and then resume after a while". GTA players open maps very frequently, and when they open maps, they are mostly in heavy scenes (26–28 frames, which just doesn’t meet the half-speed beat).

### 1.3 Small area changes in repeated samples become 16.7 ms new screen [code and history verified, popularity unknown]
- The weight rule is "the weight exceeding Level 3 shall not exceed approximately 5 parts per million" (4K NV12 is 63,`PictureCompare.h:20–32`). If it exceeds, it will be a new screen. HUD clock jumps, blinking cursors, PS5 notifications, interface layers drawn at 60 frames, RGB24/MJPEG noise all make repeated samples appear "new". The file comment itself says: "Each became a 16.7 ms frame generation pair that VFG High could not fit... up to 18 extra samples a second (2026-11-02 field)". #241, #135 are similar reports.
- The consequences of triggering these short pairs are the same as in 1.2 (rejected → hold/test ladder).

### 1.4 Frame drops make the "nominal period" longer, and the 3X/4X downshift judgment fluctuates [code verified, effect to be tested]
- `nominalPhaseInterval` automatic deduplication `contentDedup.nominalPeriod()`, is the 0.85/0.15 moving average of the fitting period (`ContentDedup.h:211–213`). It goes up to about 38 ms when the game drops to 26 fps.
- It is used to judge the overall sustainability of 3X/4X (`EngineController.cpp:3937` → `FgRecoveryBudget.h:104–110`). VFG High 3X Each pair is about 33 ms: over budget at 30 frames (reduced to 2X), "sustainable" at 26 frames → full trial; frame rate returns to 30 and then fails → cooling 8→16→32→64 s, stopping trial when exceeding 2%. The output frame rate switches between 2X/3X as the game drops frames.
- There is still a rounding problem (B7) when "Output upper limit (custom)" is turned on:`ceil(cap/sourceFps-1e-6)` (`:3727`), the content frame rate of 59.94 capture is 29.97, and when the upper limit is 60, it is calculated as 3X.

### 1.5 Confirm that there are no problematic parts (do not check again)
- Real dropped frames (2/3 slot mix) per se: phase temporarily rises for about 8 ms on elongated pairs before falling back again, 25+25 ms distribution restored (BRIEF §4). This is the optimal allocation under the premise of "not increasing the delay" and cannot make up for a more even rhythm (see Section 5 "Filling holes with dropped frames").
- VFG model fast and slow switching (Fast/FastForBudget) only occurs when "Automatic Regulation" is turned on, and is off by default.
- VFG skipped ambiguity history (`EnhanceGraph.cpp:5257–5264` Only record B).
- capture loses samples and the interval is ≤250 ms and does not reset the history (`EngineController.cpp:3651–3663`). 

### 1.6 Reproduction method
4 newly created playback materials (playback `tests/<task>/media`, generate the script into the task directory):
1. `hitch4_30in60.mp4`: 30 frame base, insert a frame lasting 4 slots every 1.5 s, and another frame of 5 slots every 5 s; one copy each of 60.00 and 59.94.
2. `dip27_static_resume.mp4`: 27 frames of motion for 10 s → completely still for 5 s → 27 frames of motion for 10 s, cycle.
3. `overlay60_on30.mp4`: Three 60-frame elements are superimposed on the 30-frame game screen: a) 64×32 pixel jump text; b) 600×150 slide-in notification, lasting 4 s every 20 s; c) full-screen ±1 level noise (simulated RGB24).
4. `nosignal_slate.mp4`: Static "no signal" plot.

Used in each paragraph `frz_bench`(content=automatic deduplication / 60→30 compatible with each run; VFG high 2X and high 3X; 1440p and 4K; GPU priority "high") Run for 60 s, three program versions alternate: 2.1.9, 2.2.2, current branch. read:
- log `content-dedup-frame`(Frame-by-frame log needs to be turned on) `reason=hold` The interval, the number of times that the interval between adjacent reserved frames is 1 slot;
- `live-fg-admission` of admitted/rejectedPairs,`live-fg-hold`, `fg-probe retryInMs=`, `fullTierProbe=` Number of occurrences;
- `fg-drops` (deadline/capacity); `trace_pacing.py` Each present interval P50/P99 and "stutter before and after 2 seconds" window;
- Material 2: Frames per second processed during static segment, GPU usage (nvidia-smi sampling), and time to "output back to target frame rate" after resuming motion.

---

## 2. All proposals (by field)

### M. Observation and materials (do it first)

**M1 merged PR #415 (GPU timing/capture delay/scheduling wait changed to 2 seconds window, increased maximum and over-budget frames)**
- Questions and evidence:`TimingWindow` Default is no time limit, up to 1200 samples (`include/veyra/engine/TimingWindow.h`), a disturbance handles `callbackToPresentReturnP95Ms` Nail height approximately 20 s. PR readme "Diagnostics only, no scheduled reads", I checked `livePresentGpu` (`EngineController.cpp:1643`, 1 s window, admission in read) is not within the scope of the change.
- Modified method: press PR to close as it is; `gpuNrMaxMs / gpuReadyOverFrame` Access `veyra_frame_analyzer`. 
- Benefit: Follow-up A/B can see a 2-second spike. Risk: low. Verification: LivePresentationTests, a 60 s playback to view log fields. Workload S.

**M2 Write reason code for each pair of frame generation decisions**
- Problem: Now there is only admitted=0/1(`logAdmission`, `:3677–3684`, limit 1 per second), it is difficult to distinguish between "short pair", "queuing", "tentative hold", "rejected protection" and "full cooldown".
- Change the law: in `admitFg` (`:3892–4016`) before returning, calculate an enumeration {Admitted, RejectLate, RejectQueued, RejectShortPair (span <0.75×nominal), HeldSettling, FullTierCooling, Reduced, ReducedFast, FastForBudget}, and advance cumulatively by seconds `live-fg-admission`, the frame-by-frame recorder adds a column. Do not change any judgment.
- Benefit: Section 1 Each path can be directly counted. Workload S.

**M3 New Playback Material** (see 1.6). Workload S.

### A. Duplication removal and rhythm matching

**A1 Static Hold and Stutter Window Restoration 2.1.9 Rules** (Do #2 first)
- Questions and Evidence: 1.1, 1.2.
- Change the law (`ContentDedup::observe` of `repeated` branch):
  - beat reference `cadenceRef` = `nominalPeriod_`(If not `measuredPeriod()`, no more `hintPeriod`, no more `transport`), rounded to the whole slot;
  - stutter window = `max(cadenceRef*5/2, transport*3) - transport/4`; 
  - After entering the hold every `cadenceRef` Keep it once,`holdInterval=cadenceRef`; 
  - The new picture will be retained immediately no matter which slot it falls on (the status quo remains unchanged);
  - Half-speed beat judgment is changed to use the existing one `smoothHalfCadence()` (`:126–130`). 
  - Keep `VEYRA_TEST_DEDUP_HOLD_PER_SAMPLE=1` Restore status quo and do A/B.
- Expected benefits: See line 2 of "Do this first." The reduction in power consumption for still images is a by-product (the GPU load is approximately halved, and the overall power consumption reduction is estimated to be 30–40%, to be tested).
- Risk: The first re-flash after going into standstill is pushed from 48 ms to 83 ms (the picture is the same, you can’t tell).`LivePresentationTimingTests` The retention use case added in 90ab9246 should change the expectation. and `contentLagReserve.hold()` (`:3824–3828`) remains unchanged. **There is no visible difference in the screen, but it is a change in default behavior, please confirm. **
- Verification: Material 1, 2, 4; pass line: static segment processing frames per second = nominal content frame rate ±1; 1 slot short pair near stutter = 0; material 2 returns to the target output frame rate within 0.3 s after recovery and `live-fg-hold`/`fg-probe` is 0 times;`compare_dedup.py` Second-by-second consistent with 2.1.9.
- Workload S.

**A2 non-beat small change samples are not paired**
- Questions and Evidence: 1.3. Determine that field already has two ready-made quantities:`picture.over`(It is an accurate count when it is not saturated,`PictureCompare.h:69–73`, the engine is `EngineController.cpp:3465–3467` available) and the 64×36 brightness proxy per frame (`CaptureUploadFrame.h:50–64`, has been calculated in the capture callback).
- The reform of the law is divided into two levels:
  - (i) S: `over` Not saturated (<4096) and ≤1.25 slots from the last reserved frame and `cadenceRef ≥ 1.5 slots` And frame generation is on → treated as repeated. Only small elements are covered (clock, cursor, sporadic noise).
  - (ii) M: Maintain the sliding mean of the proxy frame difference separately according to "in-beat/out-of-beat"; the out-of-beat frame difference lasts < 15% of within the beat → out-of-beat samples are overlay updates and are not paired. Overlay notifications, 60fps interface layer. Continuous suppression does not exceed `cadenceRef/transport - 1` samples.
- Expected benefits: During the affected period, N sets of rejected/expired generated frames will be eliminated per second (the field recorded 18 excess samples per second). Grasp: The mechanism is determined, but the coverage is unknown.
- Risk: Small elements that actually update at 60fps are displayed at the game framerate (consistent with "60→30"). Only takes effect when frame generation is turned on, leaving environment variables. **Change the default behavior, please confirm. **
- Validation: a, b of footage 3; passing lines: 1 slot short pair = 0, generated frames expired = 0, 1% low ≥ 95% of output frame rate.
- Workload S(i)/M(ii).

**A3 noise adaptive weight judgment (RGB24, MJPEG, noisy cards)**
- Problem: Fixed level 3 bandwidth is not valid for RGB24 (BRIEF §4: new every frame). MJPEG is compared from the engine side and is also affected by compression noise (#85, #260).
- Changed law: in 30/60 the relationship has been `learnHalfRate` (`ContentDedup.h:138–145`) on the premise of confirmation, use the double peak of the proxy frame difference (duplicate cluster/new picture cluster) to set the threshold instead of the fixed bandwidth. Enabled only if the distance between the two peaks is sufficient (ratio ≥4).
- Benefits: This type of users changes from "invalid" to "available" after deduplication. The grasp is medium and low, and real card materials are required. Workload M. It is recommended to rank after A1 and A2.

### B. frame generation admission and recovery

**B1 trial backoff cap is returned to 8 s, and only failures for "cost reasons" are counted**
- Questions and evidence:`FgRecoveryBudget.h:224` `kMaxDoublings=4`(2→4→8→16→32 s); v2.2.1 and v2.2.2 are 2 (upper limit 8 s). The failure condition is "any group is skipped" during the trial period (`:228–231`), regardless of the reason, short pairs in group A also count.
- Change the law:`kMaxDoublings=2`; `observe()` Add parameters `costRelated`, only those rejected due to cost/queuing are considered trial failures (the reason code of M2 is directly available).
- Benefit: The worst-case frame generation time is 32 s → 8 s. Risk: Machine trials at the edge of the budget become frequent, with about 3 groups per trial; 2.2.2 is this frequency. verify:`VEYRA_TEST_VIDEO_WORK_MS` Inject the overload and remove it after 10 seconds, and measure the "recovery time"; LiveGpuSchedulerTests supplementary use case. Workload S.

**B2 "Cooling wake-up" changes relative threshold**
- Questions and evidence:`baseCooled()` Requires the base cost sliding mean to be 1.5 ms lower** than when downshifting (`FgRecoveryBudget.h:98–100`). The basic cost for users who only turn on frame generation is only 1–2 ms. This condition will never be true, and the maintenance/cooling can only wait for the time to expire (`EngineController.cpp:1904–1918`). 
- Modification: Threshold = `max(0.3 ms, 15% of snapshot)`;Add another note: During the hold period, if the GPU is ready for the last 0.5 s and P95 < 0.6×interval, the hold will also be cleared.
- Benefit: Users without NR recover within a few hundred milliseconds after the overload ends, instead of waiting for the full 2–8 s. Risks: Retry too early; have B1 upper limit. Workload S.

**B3 Restoration of denied protection is no longer in vain 8 pairs**
- Questions and evidence:`LiveFgRejectionHold` (`LivePairLatency.h:139–149`) To keep the access during the normal running model, the generated frames expire because the phase is not enabled; as long as one pair is rejected in the middle, the count will be cleared and restarted.
- Modified method: During the maintenance period, first use the budget to make "empty run judgment" (`canAdmit`, do not submit the model), after 3 consecutive pairs are determined to be feasible, the phase is restored from the next pair and truly evaluated; because the short pair enters the hold (M2 reason code), it exits immediately after the span is restored.
- Benefit: Recover about 0.2 s less 30 frames each time, and save this GPU time. Risk: The cost of the first pair after recovery is high (cold),`FgCostSettling` The two sets of preheats are covered. Workload S–M.

**The sustainability of B4 3X/4X is judged by the "fastest pace in the near future"**
- Questions and Evidence: 1.4.
- Change the law:`sustainableForInterval` Used with full test conditions `min(nominalPhaseInterval, minimum nominal period in the past 60 s)`;30 frame level content is 33.3 ms.
- Benefits: The multiplier no longer switches with frame drops in the game; the user sees a stable 2X plus a prompt. verify:`varfps_40_30_20_60hz.mp4` + VFG high 3X, counting the number of multiple switching times per minute, passing line 0. Workload S.

**B5 frame generation phase amount plus hysteresis**
- Questions and evidence:`phaseAllowance()` (`FgRecoveryBudget.h:142–150`) changes directly from "frame generation time consumption" to 0 when "Basic + frame generation P95" crosses an interval. Cost-effective configurations with edge jitter (e.g. 4K NR+VFG 2X higher on a slower graphics card) have phase caps that jump in groups. [infer]
- Modified method: Return to zero only when it exceeds 1.00×, return to below 0.95× and maintain it for 2 s before recovering. Workload S. verify:`VEYRA_TEST_VFG_DELAY_MS` (`VfgBackend.cpp:160,521`, 0–40 ms, simulating slower graphics cards) Adjust the completion time of each pair to 98–102% of the interval and run for 120 s to see if the phase and rejection oscillate in groups.

**B6 capture path adds "seed" evaluation to DLSS/FSR/ANR/AMF**
- Questions and evidence: capture access is only Evaluate/Skip (`EngineController.cpp:3942`); Seed(will be tried when the file path is rejected`:4148`). Non-VFG, non-RIFE backend After one Skip, the next pair is reseed, no frames generated (`EnhanceGraph.cpp:5226`, `:5247–5264`), two groups were rejected at one time.
- Modified method: capture path is rejected and `fgBudget.canAdmit(..., warmingHistory=true)` Returns Seed when true (above backend only).
- Benefit: These backends lose one less set of generated frames per rejection. Risk: One more evaluation at the moment of overload, which has been restricted by canAdmit. Verification: FgSustainedTests + DLSS 2X replay injection occasionally overloads. Workload S–M.

**B7 Multiples of the output upper limit are rounded**
- Questions and evidence:`:3727` `ceil(cap/sourceFps-1e-6)`. 29.97×2=59.94<60 → 3X; rounding the fitting period to 100 ns can also exceed 1e-6.
- Change the law:`ceil(cap/sourceFps - 0.03)`. Benefit: One less generated frame per pair in this setting (~16 ms for VFG High). Workload S. Single test supplementary scores are 59.94/60 and 119.88/120.

**B8 Trade-off for Lately Generated Frames**
- Questions and Evidence: New in 2.2.3 `effectiveExpiry = max(expiry+grace, next frame deadline-2.5 ms)` (`:4521–4533`; v2.2.2 None). Late generated frames are sent 2.5 ms before the next frame. Under fixed refresh, two frames may fall into the same refresh period, while under VRR, one is short and the other is long. [To be tested]
- Modification: measure first. Fixed refresh: If it cannot catch up with its own refresh cycle, it will be lost (`presenter->refreshGrid()` Existing); VRR: The remaining time is ≥ 40% of the output interval.
- verify:`trace_pacing.py` Add the count of "adjacent presents separated by <3 ms". Workload S–M.

**B9 (2.2.4) merges five sets of recovery state machines into one**:`FgRecoveryBudget.limited_`, `FgCostSettling`, full cooling,`LiveFgRejectionHold`, `GpuOverloadGuard` Feed each other input (e.g. each pair becomes more expensive after the guard drops to "high", the frame generation remains downshifted, and the guard does not release because it is "still downshifting"). This version only does the convergence of B1–B5 and does not rewrite it.

### C. Delay

**C1 `contentLagReserve` Default behavior** (do #4 first)
- Questions and evidence [Verified code, amplitude to be tested]: New in 2.2.2 (90ab9246; v2.2.1 does not have this file). Automatic deduplication + frame generation in the picture + 60 Hz card defaults to this (`captureCadenceRepair`, `EngineController.cpp:3428–3431`). 
  - A picture that "arrives after 3 slots, but the fitting rhythm thinks it is only 2 slots away" is recorded as one slot late (`ContentDedup.h:250–257`). **This is what happens when the game itself drops a frame**.
  - late, make progress `LiveContentLagReserve`: Equilibrium file 30 1-second buckets to get the peak value, upper limit 1.1 slots (`LiveContentLagReserve.h:14,46`); Bucket clock pause during hold/low frame rate (`:22–30`). 
  - This reservation not only relaxes the upper limit of the phase (`:3837`), and directly added to the phase learning sample (`:4448`, `:1980`), so the phase is raised as a whole until it is no longer late within 30 seconds. The upper limit is given by `schedulerSafeCap` (`:3841–3844`) intercept.
  - The content clock itself will slow down the stuck phase in about 1.3 seconds (`easeStuckPhase`, `ContentDedup.h:149–168`). 
  - Corollary: In games that drop frames at least once in 30 seconds (this is basically the case with GTA VI), the long-term gain from capture to on-screen is at most one slot (16.7 ms). This is "trading delay for smoothness" and conflicts with BRIEF §3 Article 1.
- Modified method: the upper limit of the balanced file is half a slot, the window is 5 s (press the wall clock, no pause); the "smooth" file retains the status quo; the "speed" file is 0 or 1/4 slot, 3 s.`LatencyProfile` The third gear already exists (new in 2.2.3).
- Expected benefits: See line 4 of "Do this first." Cost: Isolated one-slot stutters are no longer hidden and will appear as if the host is directly connected to the TV.
- Verification: first read with existing program `live-anchor` Logical `contentLagReserveMs`, `phaseMs` (`gtavi_unstable30_5994hz.mp4`, automatic deduplication + VFG medium 2X and high 2X), confirm that the reservation is indeed long-term at 16–18 ms; then A/B (`VEYRA_TEST_LEGACY_AUTO_CAPTURE_TIMING=1` Can be used as 2.2.1 behavioral reference). index:`callbackToPresentReturnP95Ms` Median and range, dropped frame segment 1% low, generated frame expiration number.
- Workload S. **Decision required. **

**C2 `LiveDeadlineMargin` Reload limit returned to 1 ms**
- Evidence:`LivePairLatency.h:82,109–114`, when the load ratio is >0.72, the upper limit is set to 3 ms (new in 2.2.3; v2.2.1/v2.2.2 is 1 ms, corresponding to your 11-13 decision).
- Modification method: 1 ms for balanced/high-speed gear; 3 ms for smooth gear. Gain: −≤2 ms on heavy load. Workload S. **Decision required (reinstatement of original decision). **

**C3 VBlank nudge (up to +2.2 ms) reserved for smooth files only**
- Evidence:`EngineController.cpp:4393–4408`, new in 2.2.3 (not available in v2.2.2), under explicit vertical synchronization + fixed refresh, each pair can move the real frame back by up to 2.2 ms. No corresponding actual measurement records were seen. [To be tested]
- Modification method: first measure how many "topped" frames it reduces; if there is no obvious benefit, limit it to smooth mode. Workload S.

**C4 capture driver buffer** (exploration)
- Evidence: Driving timestamps to callbacks 48–67 ms (common cards) / ~220 ms (ITE, 10 buffers), BRIEF §4. There are buffer negotiations and logs when connecting (`CaptureCardSource.cpp:1578–1598`). 
- Modification: Expand "one-click adaptation" to the number of buffers: read after connection `[capture-driver-age]`, the driver tries 2–3 buffers when accepting, and returns dropped frames as they increase. The gain varies from driver to driver and may be 0 to tens of milliseconds. Make a list on T900/T911/HWS first and then decide. Workload M.

### D. GPU Scheduling and Priority

**D1 "Auto" priority is judged by flip mode** (do #5 first)
- Questions and evidence: #437 (5090, 4K60 capture, 60→30, VFG high 3X, 240 Hz, all three segments are DXGI Composed Flip): same session high→realtime→high, rendering completed to on-screen P95 12.08 / **28.10** / 11.59 ms. The GPU is not overloaded at this point;`GpuOverloadGuard` three conditions (ready P95, downshift, occupied ≥92%,`GpuOverloadGuard.h:52–55`) are not triggered. The current rule "Full screen with real time" will reproduce this issue when full screen or composite flip.
- Change the law:
  - "auto" only uses realtime when **confirm independent flip**: use existing present to on-screen statistics (`PresentSink.cpp:398` `trackScanout`), P50 < 2 ms and lasts 2 s; otherwise, use high.
  - Guard plus fourth input: present to on-screen P95 > 1.5 refresh cycles for 1 s → drop to high.
- Expected benefits: See line 5 of "Do this first." Risk: Always press "High" when statistics are unavailable (such as the driver returning 0x80004001). **This is a refinement of Rule 11-29, please confirm. **
- verify:`run_freeze.py` A real program uses a small top window to force synthesis in full screen mode, comparing the on-screen interval (PresentMon or display-latency log) under priority 4/5; the longest interval between heartbeat windows is ≤100 ms.
- Workload M.

**D2 Guard’s GPU usage input replaced with a reliable source**
- Questions and evidence:`Status.cpp:445–461` Bundle `GPU Engine` The counter is summed across processes and engine nodes according to **engtype name** and then the maximum is taken. Multiple nodes with the same name (such as multiple copies) will be added together. #435: 4090, all effects off, meter 95–100%, actual about 29%. This value is fed directly to the guard (`:461`). 
- Change method: press `eng_N` The nodes are summed and maximized (consistent with the task manager); the guard is mainly based on the engine's own busy ratio (sum of the GPU stage times per second/wall clock), and PDH is supplemented.
- Benefits: The instrument is trustworthy; manual "real-time" users are not accidentally demoted. Workload S. Verification: Compared with nvidia-smi synchronous sampling, the error is ≤10 percentage points.

**D3 The true cost of "high" quantitative resolution versus "real-time"**
- Question: 21.8 ms (high) vs. 16.4 ms (real time) measured while running in a 320 frame heartbeat window (REPORT table). The heartbeat window itself is grabbing the GPU.
- Method: Close the heartbeat window and run 3 times in the same scene. If the gap disappears, it means that "high" has almost no cost in real use; if it is still there, then see if it is worth doing actions other than D1. Measuring only,S.

**D4 Explicitly exit system throttling**
- How to do it: At startup `SetProcessInformation(ProcessPowerThrottling)` Turn off EXECUTION_SPEED and IGNORE_TIMER_RESOLUTION throttling. For situations where the window is blocked/on the secondary screen and the focus is elsewhere. [Hypothesis, no direct evidence] Workload S. Verification: Veyra runs other programs in full screen on the secondary screen and in the foreground on the main screen, compare `engine-stall` Interval with present P99.

**D5 graphics card clock rollback causes "stopping for a while and then running again is 1.2–1.7 times more expensive"**
- Evidence:`FgRecoveryBudget.h:204–214` field record (5060 Ti: 23 ms continuous running, 28.5–39.6 ms after 2 s stop).
- Method: Only prompt and provide buttons (follow the G-SYNC button's "write before user clicks, backup first" driver configuration writing), and set the power management mode of this program to "Highest performance first". **A decision is needed; the notebook’s power consumption increases. **

### E. present

**E1 HDR output allows processing of mid-process present; then evaluates the independent present thread** (do #7 first)
- Questions and evidence:`presentDuringProcess` (`EngineController.cpp:2114–2119`)exist `graph->hdrOutput()` Return directly. The engine thread records a frame for about 1.2–2.2 ms ("Processing CPU P95" in the status bar of multiple issues), and frames that expire during this period can only wait. #267 (4K HDR10, 60→30, NR, VFG 3X, 120 Hz VRR) falls into this category. The conclusion of 11-13 is also "the remaining gap requires independent present threads".
- Change the law:
  - The first step (M): Snapshot the HDR metadata, curves, and recording status along with the frame lease, and use your own share of the lease when presenting; then release the HDR present midway. Dolby Vision P7 remains ruled out.
  - Second step (L, 2.2.4 candidate): present thread exclusive `presentationQueue_`/`presentationRing_`(Already an independent queue and HIGH priority,`VideoPresenter.cpp:120–126`), the engine thread only delivers (lease, term). XeSS, recording, screenshot, and comparison modes remain in the original thread or locked.
- Expected gain: see "Do this first" line 7; SDR is already checkpointed, gain is small (~+1–3 frames).
- Risk: HDR metadata frame error (flash); use it in the first step `analyze_color.py` Verify that metadata is consistent with pixels frame by frame.
- Verification: 4K HDR10 playback + VFG high + medium 3X, NR one layer;`trace_pacing.py` Present interval P99; HDR color consistent frame by frame.

**E2 merge PR #414 (really defer ResizeBuffers when dragging/zooming windows)**
- Evidence:`VideoPresenter.cpp:270,294` read `Veyra.InteractiveMove`/`Veyra.ResizeDeferUntil`, the whole source code is not set anywhere (I grep it, only read it). So when dragging, each intermediate size is `drainQueue`+`ResizeBuffers` (`:406–413`), PR measured to 45–90 ms each time.
- Workload S. Verification: PreviewGeometryTests; drag the real program for 8 s to see the present frame rate.

**E3 present zoom**: switch already exists (`highQualityScaling`, `VideoPresenter.cpp:484,929`). Just add a tip: it is recommended to turn it off when the load ratio is >0.9 and the output is ≥180 frames. Not automatically changed. S.

### F. GPU/CPU Cost and Energy Consumption

**F1 duplicate samples no longer copy the entire frame**
- Question and evidence: The capture callback first compares and then copies (`CaptureCardSource.cpp:504–519`), but the copy will be skipped only if "there is an unread first copy"; usually the engine has already read it, and repeated samples will still write 12-25 MB into the upload memory before publishing and waking up the engine (`:1006–1022,1043`), the engine reads it and then discards it. Source code comments: One 4K NV12 copy 1–3 ms (`:551–553`). 
- Change the method: when it is judged as a duplicate, only the "time stamp beat" (pts, arrival time, screen number) is released, no copying, no frame change; the engine's hold frame reuses the frame in hand.
- Expected benefits: A 30-frame game on 4K60 saves 30 full frame copies per second, saves about 30–90 ms/s (3–9% of one core) on the capture thread, and reduces memory bandwidth accordingly. Pure CPU/power consumption term, does not change GPU frame time.
- Risk: Invariant for three-frame rotation; pixels required to maintain frames (multiplexing `cachedFrame`). Verification: capture_startup, LivePresentationTests,`capture-callback` of `entryToCopiedMs`. Workload M.

**F2 interface redraw frequency reduction** (known items):`VTelemetryValue` 30 Hz ease down to 10 Hz, audio meter only refreshes when visible. CPU saves about 2–4% of one core (estimate). S.

**F3 frame edge patching enabled by motion**: Composite is skipped for pairs with in-edge band motion less than threshold (~0.5 ms per generated frame at 4K, BRIEF §4). The default switch is still up to you (same batch as U2). M.

**F4 NVOF parallel to the main queue**: After the optical flow is submitted, the main queue waits on the GPU side (`EnhanceGraph.cpp:4353–4369`), during which channels that do not rely on optical flow can be recorded first. In the NR→SR sequence, only the encoding channel can be advanced, with a gain of about 0.1–0.3 ms; in the SR→NR sequence, it can reach 1–2 ms. [To be tested] Low priority.

**F5 DRED Overhead**: Normally open by your default; only does one A/B measurement, gives the number. S.

**Whether the default value of F6 "Automatic Reasoning Multiplexing" is changed to "Automatic when overloaded"**: The function already exists (actual measurement of 4 layers on 11-07: 15.2→11.6 ms), and the default is off. **Decision required. **

### G. Stability

**G1 only rebuilds the last time when changing settings continuously**: Now each switch will start again when the previous rebuild is not completed (the longest continuous pause is 10–14 s, vs. 8 s in 2.2.2). Change to "Latest wins": Rebuild entrance check `desired_.revision`, it will be canceled at the checkpoint when it expires (`graph->initialize(gd,&stop_)` Cancel pointer already exists); release the interface slider and apply again. Pass line:`run_freeze.py` The longest continuous stop of the hot-switching script is ≤ 2.2.2. M.

**Do not clear the frame generation cost model when G2 capture is discontinuous**:`EngineController.cpp:3685` exist `hardFrameReset`(Including capture clock breakpoint, driver discontinuity flag) `fgBudget`, `pairLatency`, `deadlineMargin`, the cooling status is all cleared. The cost model has nothing to do with breakpoints and should be retained; only the time anchor is reset. First add the count log of the reason to confirm the field frequency. S–M.

**G3 picks 4 places from PR #331 (with tests for each)**:`setNrEnabled` Change the staging heap and empty it first (it points out that the current situation is to directly write the visible descriptor heap during real-time parameter adjustment, which belongs to `GpuPassUtils.h` Documented RTX 50 driver problem path);`path::string()` An exception is thrown in a non-ANSI directory (the project's own path contains Chinese characters);`FsrSrBackend` Restore DLL directory;`LiveRecorder::discardPending` Restore resource status. Not full package merge (not compiled, 65 files). M.

**G4 #436 Packaged D3DCOMPILER_47.dll (6.3.9600)**: AMD NR first frame `X3506 cs_5_1` Failed; using System32 works fine. Package and remove the old DLL or load the system version by absolute path. S.

**G5 long run**: 30 minutes, GPU ≥85%, plus a set of 8 GB video memory models (#387: 4060 Laptop, the whole machine freezes in 40 minutes to 2 hours). After the priority is repaired, please retest and take the `vram-watch` Dump with watchdog. Test only,S.

### H. Optical flow and effect pairing

**H1 FlowRefine Candidates and Smoothing**: 3×3 neighborhood candidates plus zero motion/slow layer candidates and weighted median (direction of 11-27 troubleshooting); seen together with user analysis of #391 (XeSS 8×8 steps and aliasing on A card with feasible fixes). Affects DLSS/FSR/ANR/XeSS, does not affect VFG. Quality terms, ranked after A–E. M.

**H2 #232 and Wave 1’s two optical flow size rules** (only NR uses optical flow and NR first layer; frame generation / super resolution uses source size when using optical flow) in `EffectChainTests` Leave an assertion in each to prevent further changes. S.

---

## 3. PRs and issues that should be merged

### Close now (low risk, clear returns)
| PR | reason | Remark |
|---|---|---|
| #415 | See M1 | As is |
| #414 | See E2 | As is |
| #412 | FSR 4 ML frame generation regression in 2.2.2 (#404, #434): The package FidelityFX 2.3.0 rejects the version descriptor of the 2.4.0 header, and retry with only provider override when encountering ERROR_PARAMETER | First confirm whether Wave 1 (6760ca1d mentioned #404) contains the same fix to avoid duplication |
| #413 | Identify RDNA4 by PCI device number, first default value by engine actual graphics card | #417–#420 prefix |
| #416 | Dark part time domain anti-flicker and output stabilizer (24 lines) | Image quality item, go through the dark field material with the naked eye |

### Assembly after rework / assembly after disassembly
| PR | deal with |
|---|---|
| #420 (AMD NR failed frame recovery) | High stability value (after one frame fails all subsequent frames are rejected until rebuilt). It is stacked on #417–#419; first ask the author if he can separate the two commits that are restored separately, otherwise wait for the whole chain |
| #419 (Keep AMD NR session on rebuild, black screen 2.2 s → 0.4–0.6 s) | Directly corresponds to "it takes a long time to change settings". We don’t have an A card independent graphics card, so we can only use the core graphics path to run AMD composite graphics 128/0 and lmxxf ABI 66/0, plus the author’s actual measurements; it is recommended to make changes to the NVIDIA side before they are stable. |
| #418 (AMD NR changes to NR→SR by default for the first time) | **Change the default, a decision is required** |
| #417 (lmxxf Fast History + Host Movement) | image quality item, evaluated with #419 |
| #331 | Only pick 4 places of G3 |
| #382 (target frame rate scheduler + RIFE at any time) | The header file is already in the tree (`AdaptiveTargetFpsScheduler.h`), the default path is not connected. Don't plug in 2.2.3: it solves "uneven output when dropping frames", and that can't be done without delay (section 5). Left as an optional experiment for 2.2.4 |

### This version doesn't fit
#365 (raise the upper limit of AMD NR to 1440p, contrary to U4), #366 (RDNA3 native worker, RFC, requires external weight), #360 (Intel path contains RTTI virtual table hook), #296 (XCAP self-developed card, 3100 lines, GPL-3.0 Third-party library), #384/#375 (interface rework), #289/#274/#262/#277/#322/#343/#370/#376/#410/#423/#431 (function item, irrelevant to this round). #348 is already in the code (timer is already 4 ms).

### issue: This version directly corresponds to
- **#437** → D1. Note: There is a ** non-author comment under this issue, with an attached file hosted on Discord CDN with the actual file name `patch_win.zip` "PresentTraceProbe.zip" and prompt people to run**. The origin is unknown and I did not download it. It is recommended that you hide or report this comment and remind users not to run it.
- **#435** → D2. 
- **#272** (no signal GPU 99%), **#241** (near-still frame freeze), **#135** → A1, A2.
- **#401** → Already `schedulerSafeCap` Repair; use the 59.94 version of material 1 + 4X to return, and check that the phase no longer climbs to the upper limit after C1 is modified.
- **#429** (3070, 1080p30, VFG high 2X: frame generation takes 4.3→25.3 ms, occupies 46→82%): The cause cannot be determined by reading the code. 4.3 ms is like the time taken by a mid-range model, 2.2.1 may actually be running the faster model; it is even slower after the user changes the priority to "high". You need to run 2.2.1/2.2.2 on the 30 series once each for comparison. `vfg-fast` and `[vfg]` The model actually used in the log. [To be tested]
- **#267** → E1. **#389** → The driver beat watchdog has been added to the branch (`CaptureCardSource.cpp:2300–2302`), please ask the reporter to retest. **#387/#407/#328** → After the priority is repaired, retest and ask for logs (G5). **#436** → G4. **#404/#434** → #412.
- **#391**, #232, #250/#218/#367 (A card optical flow artifact) → H1/H2.

---

## 4. Things you need to decide

1. A1: Still image repainted according to content beat (restored to 2.1.9; no visible difference in the image).
2. A2: When frame generation is turned on, non-beat small area updates are not paired separately (small elements are displayed according to the game frame rate).
3. C1: `contentLagReserve` The balanced gear is changed to half slot/5 s; the full slot/30 s is reserved for the "smooth" gear. The cost is that an isolated slot stutter will be displayed.
4. C2/C3: Deadline margin on reload returns to ≤1 ms; VBlank nudge is left only for "smooth" files.
5. D1: The "automatic" priority is changed to "use real-time only after confirming independent flipping".
6. D5: Whether to provide a "highest performance priority" one-click button.
7. F6: Whether the default value of "Automatic reasoning reuse" should be changed to "Automatic when overloaded".
8. #418: AMD NR default order changed to NR→SR for the first time.
9. Old items that are still undecided: U2 (1:1 RTX video super resolution), edge patching default.

---

## 5. Don’ts and pitfalls

- **Don't do "stationary or zero calculations"** (your decision). Add a technical reason: stopping frame generation when stationary will cause "no evaluation for more than 1 second", which will be triggered when resuming motion. `FgCostSettling` of temptation. A1 just changes the refresh beat from per sample back to content beat, and frame generation runs as usual.
- **Do not drop frames to patch holes**. Calculation: When B arrives one slot late, the output must be supplemented into an even frame per slot. The first supplementary frame must be sent 16.7 ms before B arrives, which is equivalent to one more slot delay in the whole process. Same goes for PR #382’s scheduler.
- **Do not lengthen the retreat or hold in order to hide temptation** (this is how the 32 s in 2.2.3 came about); do not press the "ready moment" to relax the deadline.
- **Do not use 2X back to determine the sustainability of the entire frame** (it will affect the entire frame generation); do not let go of the threshold for early frame acquisition (BRIEF §4 two actual measurements).
- **Do not globally relax the weight judgment bandwidth**. 63 components are adjusted up by T911, and the smallest real new picture in the same recording has only 156 components (`PictureCompare.h:27–30`). A2/A3 are distinguished by beat and amplitude, not bandwidth.
- **Don’t expect to reduce the frame generation resolution to speed up VFG high-end**: According to BRIEF §4, high-end 1080p, 1440p, and 4K are all about 16–17 ms each, like a large model with fixed internal dimensions. [Inference] To save money, you can only shift gears or mix gears. Want to confirm it can be opened `VEYRA_TEST_VFG_GPU_PROFILE`(CUDA event timing,`VfgBackend.cpp:181`) It takes time to read the model once at each of the three resolutions.
- CUDA stream priority is not valid for D3D12 (`VfgBackend.cpp:585–589` noted); the present queue is already HIGH. Stop looking for profit in these two places.
- Until D2 is fixed, don't make any automated decisions about GPU usage in the interface.
- Not compatible with #331; not compatible with #360 with virtual table hook.
- Do not copy or port the code of SAOG0721/Magpie.
- Don't use `gh issue view --comments` Do anything with an executable or script given by someone else (#437).
- Measurement trap: 21.8 vs. 16.4 ms. This set of numbers comes with a heartbeat window of 320 frames and cannot be regarded as an inherent cost of a "high" grade (D3); the test machine's GPU is nailed to P0 and D5. Clock-related effects such as D5 cannot be measured on this machine. You need to find a machine that can downclock.

---

## 6. Measurement procedures (short version)

- **Contrast discipline**: Same GPU priority; QML disk cache is turned on and warmed up; warm-up; two versions are alternated ≥3 times each, and the median and range are reported; CPU takes a slope of 15–75 s; stability conclusion requires ≥30 minutes, GPU ≥85%; "Whether other programs are starved to death" uses a 320-frame heartbeat window, and the longest interval is ≤100 ms. Cost figures **also** are measured again when the window is not happy.
- **tool**:`frz_bench`(capture playback) + `run_freeze.py`(real program, heartbeat, nvidia-smi); frame-by-frame recording `VEYRA_PRIVATE_FRAME_TRACE_FILE/_MS` + `veyra_frame_analyzer.exe`; `trace_pacing.py`(Need to add: 2 s window after stutter, adjacent interval <3 ms count);`compare_dedup.py`; `analyze_color.py`. 
- **Materials**: 3 existing segments + 4 new segments from Section 1.6. Each proposal must include at least the "problem section" and `gtavi_unstable30_5994hz.mp4` Run each of them once to prevent them from being effective only for composite fragments.
- **Indicators that must be reported every time**:
  1. present interval P50/P99 with 1% low (by segment);
  2. Generate frames: admission/rejection (press M2 reason code), expiration (deadline/capacity), hold and trial times;
  3. capture to on-screen:`callbackToPresentReturnP95Ms` median and range,`live-anchor` of `phaseMs`, `contentLagReserveMs`, `deadlineExtraMs`; 
  4. GPU: Maximum value of P95 and 2-second window in each stage (#415), occupation (nvidia-smi), power consumption (nvidia-smi power.draw, single column in static segment);
  5. CPU: Process CPU slope, capture callback `entryToCopiedMs`; 
  6. stability:`engine-stall`, watchdog, and front and rear quarter comparison of video memory.
- **Pass Line (Recommendation)**: No single change shall make `gtavi_unstable30` The capture to on-screen P95 becomes larger than 0.5 ms; the generated frame expiration number of any one material shall not be increased; the dedicated pass-through lines for A1/A2 are shown separately.
- **Real Hardware**: After the synthesized material is passed, run for at least 10 minutes on a real capture card (T900/T911/HWS) with a real host screen, including repeatedly switching the map on and off; this step covers arrival jitter and comparison noise that cannot be simulated in playback.
- **Things not tested in this project**: Total expected revenue; behavior on A-card, 30/40 series, notebook, real VRR panels; actual size of C1 reservations in real sessions.
