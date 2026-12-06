# DLSS / XeSS frame generation unstable: independent review and fix plan

Date: 2026-09-22. Independent from the source code and evidence review of previous Agent conclusions, only the plan is proposed, and the product code and product code are not changed.
New GPU tests not built or run. All numbers come from retained logs and frame-by-frame traces, re-parsed results
write `E:/项目/Veyra/tests/fg-independent-review-20260922/trace-analysis.json`. 

Check Baseline: Working Tree `E:/项目/Veyra/worktrees/playback-nr-20260920`, branch
`codex/bounded-full-chain-20260922`, HEAD `76eaf0d`, uncommitted changes only `docs/WORKLOG.md`
and new `docs/XESS_140_COMPARISON_2026-09-22.md`. Desktop checkout in
`codex/capture-color-144beta-20260920` (`ed00218`), not the current round baseline.

## 0. One sentence conclusion

- **Source frame regression under XeSS heavy load (true super resolution +NR+4X) is a software issue with a clear root cause**: single owner thread
  On the XeSS provider's `Present` blocked for about 19 ms/frame (p50 27 ms), plus XeLL sleep,
  The thread waits for the provider about 90% of the time; the provider in turn uses the present intervals it observes to infer the rhythm
   (`frameRenderTime=0`), forming positive feedback, stabilizing at about 39 source frames/s, and the intra-group interval is 8.5 ms.
  The reason why the GPU is only 72% busy is because of serialization on the CPU side. It is not a lack of computing power or "scheduler error".
- **Flickering during underspeed has a verifiable specific mechanism**: Preview frame skipping is treated as a historical breakpoint and reset at the same time
  NR (`kReset=1`), DLSS FG and XeSS history. 25% of the rendered original frames in the current XeSS heavy load run are
  Reset frame. After reaching the target frame rate, the frame will no longer skip and the reset will disappear, which is consistent with the user description. Not yet visually verified.
- **DLSS 4X/6X + NR is the performance ceiling on RTX 5070, but the failure pattern is software determined**: per pair of source frames
  GPU serial cost is about 19.3 ms (native) / 24 ms (true super resolution), over 16.67 ms; admission mechanism based on "whole group"
  Dropping the "coping" results in a 16.7 ms gap per 4th group (native 6X), which is more noticeable than the slightly lower average frame rate.
- **1.4.0/1.4.3 are not "better scheduling"**: they rely on suppress/resume gates being shut down repeatedly under heavy load
  generated (35 times in 30 seconds), Present is no longer blocked, and the source frame maintains 58/s. Restoring the door is not a restoration.
- **No physical evidence yet**. All three versions have vsync=0, allow tearing, and flip-discard three buffers;
  The monitor refresh rate is not even recorded in the log. User "reading 100–200 FPS but stuttering" is inconsistent with rendering subsets unevenly,
  But it cannot be proven at present.

## 1. List of tried solutions (removal of duplicates to prevent repeated attempts)

source:`FG_EXPERIMENT_INDEX_2026-09-21.md`, `FG_NON_NR_EXPERIMENTS_2026-09-20.md`, 
`POST_1_4_3_REPAIR_LEDGER_2026-09-21.md`, `DLSS_RECOVERY_REPAIR_2026-09-20.md`, 
`FG_STABILITY_PROGRESS_2026-09-21.md`, Git history.

| direction | state | evidence | Conclusion Applicable conditions / Inapplicable conditions |
| --- | --- | --- | --- |
| Same set of GPU cost estimators instead of P95 summation | Deleted | No repeatable benefits | DLSS file path only, native 4K, RTX5070 |
| Remove the display and clear the screen | Rolled back | no profit | Same as above |
| Optical flow history copy/native optical flow size direct transfer DLSSG | Rolled back | no profit | Same as above |
| Increase graphics queue priority | Rolled back | No repeatable improvements | Same as above |
| Global cancellation of DLSS admission/unlimited admission late arrival generation | Deleted | capture 204.10→184.76 submission/s, expiration and source loss increased; file testing also deteriorated | It proves that "cancelling admission" is worse, but it does not prove that the shape of current admission is optimal. |
| XeSS only retains a set of pending source frames | Deleted | Source 52.25→49.48/s | It was only measured for 20 seconds, and the owner was still blocked by Present at that time. |
| NVOF overlaps with Video SR | Deleted | Not accepted | The critical path SR→NR→FG has data dependence and the overlapping part is very small. |
| Fixed 20/35/50 ms waiting, queue expansion | Rolled back | Increasing latency does not improve | — |
| "Simple CPU/presenter split thread and owner" | Not implemented, listed as "No retry without new evidence" | There is no A/B data, it is deleted at the plan level. | **This round provides new evidence (§3.1) and an explicit resource contract (§5 X3)** |
| Using Present interval for XeSS frameRenderTime | Rolled back (dd69e1f) | The interval is mixed into the provider wait, which will amplify the rhythm | Correct fallback; but not equivalent to "0 should be passed" |
| XeSS true source PTS interval for frameRenderTime(`VEYRA_TEST_XESS_SOURCE_TIMING`) | The code is in, and it is off by default. | True super resolution +NR+4X source 39.84→52.25/s, GPU 72.7→94.8%; the whole segment still has 1/4 output interval <1 ms and about 46 ms occasional long interval | The income can be repeated; unfinished pictures correspond to acceptance. **This round it is judged that it is one of the direct antidotes to §3.1 positive feedback** |
| 1.4.0/1.4.3 XeSS suppress/resume gate | dd69e1f delete | 35 switches in 30 s; Present 0.3 ms when closed, 18 ms when open | The gate just changes the blocking problem to "less frame generation", not fixes it |
| When DLSS has no history, the entire group is reset to a single 2X seeding | Reserved | Preheating calls are reduced, and the submission rate is 202.57→204.10/s | Correct, but doesn't solve over budget |
| XeSS fence/deadline read-only diagnostics | reserve | 351 times first frame scheduling entered, all with unfinished fences | It proves that there are real dependencies, but it does not prove that everything is executed by GPU. |
| Bounded fix: HDR state per monitor isolation, capture format identity | Submitted | no rhythm involved | — |

## 2. Evidence table (what can be proven/what cannot be proven)

All "Present" are application submissions or provider SDK returns, not scan output; GPU% is an NVML device-level average.

### 2.1 XeSS 4X, 2560×1440 full-screen swap chain, 4K enhanced output, RTX 5070 (`fg-140-compare-actual-fullscreen-20260922`)

| index | current SR+NR | current native+NR | 1.4.3 SR+NR | 1.4.0 SR+NR |
| --- | ---: | ---: | ---: | ---: |
| Source commits/s (10–29 s) | 39.33 | 59.94 | 58.58 | 59.24 |
| Generate/s | 88.49 | 179.82 | 36.18 | 32.93 |
| suppress/resume event (whole paragraph) | 0 | 0 | 35 | 37 |
| `previewSkipped`(The entire decoding is discarded) | 552 / 1652 | 0 | 75 | 29 |
| Historical epochs (= number of resets) | 270 | 1 | 58 | 28 |
| Continuous frames Present blocking (trace, ms) | mean 18.8 / p50 27.1 / p95 28.6 | mean 12.5 / p50 12.4 | ≈18 when on, 0.3 when off | Same as 1.4.3 |
| Reset frame Present blocking (ms) | mean 8.6 | — | — | — |
| Original frame Present return interval (ms) | mean 25.4 / p95 40.2 / max 41.4 | — | — | — |
| Adjacent rendering of original frame PTS step size | 572 times in 1 cycle, 171 times in 3 cycles, 19 times in 4 cycles | All 1 cycle | — | — |
| Generate frame intervals within the group (xess-pacing) | 8.44–8.54 ms | 4.13–4.22 ms | — | — |
| Provider periodic ring median (starting segment) | 15.8→21.5 ms increment | 15.0→15.7 ms | 13.8→21.3 ms | — |
| gpuReadyP95 / presentP95 (player-timing) | 31.0 / 28.6 ms | 17.5 / 12.9 ms | 25.2 / 18.3 ms | 12.7 / 2.3 ms |
| GPU each segment P95 (SR/NR/Stream/Color/Residual) | 5.9 / 7.4 / 1.4–1.8 / 0.2 / 0.3 ms | 0 / 7.5 / 1.7 / 0.6 / 0.4 | 5.2 / 7.2 / 1.7 | 5.5 / 7.1 / 1.7 |
| GPU mean/range | 72% [70–74] | 93% [91–94] | 81% [72–96] | 81% [72–96] |
| power | 186 W [181–188] | 223 W | 215 W [207–221] | 215 W [207–226] |
| slotWaits | 0 | 0 | 0 | 5 |

It can be proved that: in the current SR scenario, each source frame of the owner thread in XeSS `Present` average blocking time of 18.8 ms,
39 frames/s × 18.8 ms ≈ 73% thread time; plus XeLL sleep (another build trace under the same working condition:
mean 4.7 / p95 15.8 / max 18–25 ms), the thread waits for the provider about 90% of the time. Intra-group interval 8.5 ms Yes
given by the provider's own scheduler (`bypassed=0 fallbackFrames=0`, without taking the migration fallback path).
1.4.3 GPU/power 72–96% swing synchronized with the door switch (about 0.9 s once).

Cannot prove: actual display time of any frame on screen; provider internal GPU cost (XeSS provider work is not
In our GPU timing,`gpuFgBatchP95=0`); the difference in image quality to the naked eye.

### 2.2 DLSS, RTX 5070, revision 3 (`bounded-repair-20260922/matrix-final`)

| index | Native 4K+NR 2X | Native 4K+NR 6X | 1080→4K SR+NR 6X |
| --- | ---: | ---: | ---: |
| Submit /s (trace retention segment) | 120.1 | 287.5 | 148.5 |
| Present return interval p95 / p99 / max (ms) | 8.76 / 8.88 / 9.10 | 14.50 / 16.79 / 16.98 | 16.92 / 17.10 / 17.40 |
| Interval >16.667 ms times | 0 / 1169 | 32 / 1542 | 177 / 1150 |
| Effectively generate frame distribution per group | 1×585 | 5×244, 0×80 | 5×137, 0×329 |
| Zero generates continuous group length | — | All 1 (5,5,5,0 pattern) | 2×68, 3×59, 4×2 |
| Admission Denied / Total Right | 1 / 1573 | 388 / 1624 (24%) | 1167 / 1648 (71%) |
| Number of preheating (seeding) evaluations | 2 | 384 | 1173 |
| Serial cost per pair of GPUs (P95 added) | NR 6.7 + FG 2.9 + flow 1.2 ≈ 11.3 | NR 7.0 + FG 10.2 + Flow 1.4 + Color/Residue 0.7 ≈ 19.3 | SR 5.2 + NR 6.8 + FG 10.6 + flow 1.3 + 0.5 ≈ 24.4 |
| Admission prediction value (log) | 11.5 | 19.2 | 23–24 |
| presentCpuP95 | 0.32 ms | 0.31 ms | 0.36 ms |
| GPU average/power | 61% / 174 W | 90% [76–94] / 231 W | 91% [69–94] / 241 W |

Can prove: Present of DLSS path does not block owner (independent presentation queue is effective); 6X+NR cost per pair of GPUs
When the source period is exceeded, the admission rejection rate is consistent with the excess amount; the gap appears in the form of "the entire group is 0", and under native 6X
Stable once every 4th group; 2X even at commit level.

Can't prove: whether NGX can be faster internally; scaling of other graphics cards; screen rendering.

### 2.3 Other links in the link

| link | evidence | in conclusion |
| --- | --- | --- |
| decoding | All runs decodeP95 ≤ 0.8 ms (hardware decoding) | non-bottleneck |
| command groove ring | slotWaits=0 (16 slots) | non-bottleneck |
| NVOF | `NvOfSession::execute` Only CPU submission is done, and output is done on the queue side. `Wait` (`EnhanceGraph.cpp:1636`) | No CPU wait |
| upload | CPU upload path optimized (P010 0.93 ms) | This round of working conditions is hardware decoding, and there is no CPU upload. |
| Source timeline | XeSS SR scenario `timeline` 0 breakpoints,`scene` Breakpoint 0 times | 270 epochs all come from soft breakpoints of preview frame skipping |
| audio clock | playbackSpeed 0.95–1.07 | media clock normal |
| log | `Log.cpp:119` In-lock fflush, 250 ms/64 KiB/warning trigger | It is not a 15 s timer; the owner thread will hold the lock briefly when writing logs, in the order of milliseconds. |
| HDR query | HDR input only or every 2 s when Video HDR is on | This round of SDR working conditions is not triggered. |

## 3. Root cause analysis

### 3.1 XeSS: owner thread provider Present serialization + zero frameRenderTime positive feedback (confidence: high)

Code facts:

- A single owner thread does this sequentially:`beginSourceInput()`(internal `xellSleep`, `XessPresenter.cpp:210`, 
  `bLowLatencyMode=1` See `:159`) → Read source → `graph.process` → Scheduler `advance` → in
  Adjust directly in step lambda `presenter.present()` (`EngineController.cpp:1358`) → Provider
  `Present` (`PresentSink.cpp` `present()`). `LiveGpuScheduler` The task is in the owner thread
  implement(`LiveGpuScheduler.h`), blocking within Present will not give up the thread.
- Intel Documentation (`xess_fg_developer_guide_english.md` L151–153): On non-Intel GPUs paced by
  The provider's high-priority background thread and internal high-priority direct queue complete. trace shows that
  `Present` Blocks p50 for 27 ms on 4X consecutive frames, vs. "wait for last set of 3 generated frames at 8.5 ms intervals"
  "After sending" (3×8.5≈25.5 ms) is consistent; native scene blocking 12.4 ms = 3×4.17 ms.
- `VideoPresenter.cpp:172–183`:default `frameRenderTime=0`. Intel Documentation L887: Non-Intel
  On GPU this value is used for "sanity-check presentation pacing", a value of 0 is allowed but the field will be deprecated.
  The provider can only estimate the period using its own observed present intervals at time 0. log `xess-pacing` show
  The provider periodic ring median increased from 15.8 ms to 21.5 ms in the SR scenario, while it remained at 15–15.7 ms in the native scenario.
- Positive feedback: owner is blocked within Present → next source frame read is deferred → provider sees longer
  Present interval → Increase the interval within the group → The next Present will be blocked for longer. Native scene cost per pair of GPUs
  ~10 ms, loop converges at 60 Hz; SR scene ~6–7 ms more GPU and queuing (gpuReady 31 ms),
  The loop converged at 39 source frames/s, 8.5 ms intra-group interval.

User feedback corresponds to: #2 is more likely to occur under heavy load; #5 stutters when the GPU is not full (72%); #6 is better under light load (native).

`VEYRA_TEST_XESS_SOURCE_TIMING` The revenue of 39.8→52.3/s is exactly what interrupts this feedback: the provider gets the real
16.The intra-group interval is no longer amplified after the 67 ms period. It doesn't reach 60/s because Present still blocks owner for about 12.5 ms
Add XeLL sleep.

Comparison of Magpie (fixed commit 3841698): effects threads separated from rendering threads; XeSS prefers adjacent ones Accepted
The actual timestamp of the frame `frameRenderTime`. These two points are consistent with the root cause of this section and do not mean that Magpie is more stable overall.
XeLL Documentation (`xell_developer_guide_english.md`) Clarify "It is not recommended to apply the frame limiter and turn on XeLL at the same time";
The media clock wait for Veyra file playback is the application of a frame limiter.

### 3.2 Preview frame skipping → Full history reset (confidence: high mechanism; whether the flickering is what the user sees, medium)

- `EngineController.cpp:1024` Discard decoded candidates when media clock lags by more than one source period
   (`previewCandidateExpired`), `:1055–1058` write it down as `temporalBreak` → `historyReset`. 
- `graph.process(frame,pts,historyReset,...)` receive `reset=true` back:`EnhanceGraph.cpp:1310`
  clear `prevValid_`/scene/brightness-history;`:1704` `++epoch_`; `:1816` NR `kReset=1`; `:1921`
  `presentMotionValid_=false` → `VideoPresenter.cpp:172` XeSS `resetHistory=1`; `:1928`
  DLSS `resetFg=true`(The whole group is only seeded once, and no valid frames are generated).
- Current SR XeSS run: 190/762 rendered original frames are reset frames (25%), all triggered by 2–3 frame skips;
  There are no scene switches or PTS breakpoints. Each reset frame: XeSS without frame interpolation (the user sees 1 original frame and then the next one
  3 generated frames, discontinuous rhythm); NR time domain history is cleared and then reconstructed (texture/noise pattern within two or three frames
  changes); the DLSS path is empty.
- No frame skipping when target frame rate is reached, no resets, flickering gone - exactly in line with user feedback #4.

This is a "hypothesis to be tested" and needs to be confirmed with pixel evidence by the C experiments of §6. where NR reset is brightness/texture flickering
Candidates, XeSS/DLSS resets are candidates for cadence flickering (stuttering), the two should be tested separately.

### 3.3 DLSS 4X/6X + NR: performance upper limit + the entire group is discarded to form periodic gaps (confidence: high)

Serial cost per GPU pair 19.3 ms (native 6X) / 24.4 ms (SR 6X) > 16.67 ms. SR→NR→FG has data
Dependence, cannot be parallelized; the overlapping part of NVOF is <2 ms, which has been experimentally proven to have no benefit. Admission denied as predicted 24%/71%
of pairs, each rejection still does 1 seeding evaluation (384/1173 times, each time about 2 ms, the output is not presented, but for the next group
Necessary to preserve history). The result is a stable "5,5,5,0" mode in 6X native: a 16.7 ms gap every 4 source frames
(~15 Hz stutter), user perception is much worse than "average 240 FPS", while the UI reads 287.

This is not a scheduling error: the predicted value of 19.2 is consistent with the measured value, and the rejected pair is indeed too late. Any that do not reduce the cost per pair or
Scheduling changes that do not change the failure pattern will not improve it, as has been proven by previous rounds of experiments.

### 3.4 Display end (Confidence: Unable to determine, lack of measurement)

All three versions are `vsync=0`, `DXGI_PRESENT_ALLOW_TEARING`, flip-discard triple buffer
 (`PresentSink.cpp`). 240–290 commits/s on 60/144/165 Hz monitor only a subset is scanned out;
Whether the subset is uniform depends on the commit timing. The log does not record the monitor refresh rate (`displayRefreshFps` exist but only
Called during "Follow Monitor" frame limiting). User #1's "high reading but stutter" is compatible with this, but has no proof.

### 3.5 Intermittent stutter and power consumption fluctuation (Confidence: low, not repeated)

No intervals >100 ms were seen in the 30 s run. 1.4.3 Power consumption 207–226 W swing with suppress/resume gate
Synchronous (0.9 s period), current no longer has this swing (181–188 W). The "about 15 s" stated by the user is not a fixed period.
No data for this round; candidates: HDR 2 s query (HDR only), audio endpoint recovery, log flush, DWM/system.
§6 long-running plus circular trace export before and after the exception is required for attribution.

### 3.6 capture path (untested, inferred)

capture + XeSS use the same owner, and the mechanism is the same as §3.1: owner blocking → mailbox coverage (Drop) →
`breaksHistory(Drop)` trigger `temporalBreak` → Same as full reset in §3.2. 5090 Log (4K P010 60,
Native NR, DLSS 2X) shows mailbox drop source and history reset, consistent with this, but no XeSS capture trace.

## 4. Discovery and repair by priority

### F1. XeSS: Provider Present and XeLL sleep serialization owner thread (repairable)

- Evidence and location: §2.1, §3.1;`EngineController.cpp:938,1358`, `XessPresenter.cpp:159,210`, 
  `VideoPresenter.cpp:172–183`, `LiveGpuScheduler.h`. 
- Root cause confidence: high.
- Minimal repair (three steps, step-by-step verification, independent checkpoint at each step):
  - **X1 real source periodic operation `frameRenderTime`**:Bundle `VEYRA_TEST_XESS_SOURCE_TIMING` logic
    Change to default behavior (conditions remain unchanged: history is valid, identity is continuous, PTS is incremented, 0.125–500 ms; otherwise 0 is passed).
    It's not a new direction, it's a candidate for regularization of existing profits.
  - **X2 file playback turns off XeLL low latency waiting**:`bLowLatencyMode=0`(Still called according to the document
    `xellSleep`/markers, change only `xellSetSleepMode`). First use environment variables for comparison. The capture path will be tested separately.
  - **X3 presentation thread decoupling** (structural, only done if still less than 60/s after X1/X2): present-sink backend
    (XeSS/FSR) `presenter.present()` Moved to independent rendering thread. Explicit contract:
    1. After the owner submits the graph, use the shared fence value `F_ready(parity)` handover; the rendering thread is in the same direct
       on queue `Wait(F_ready)`, record blit + tag with your own allocator ring, and then `Present`. 
    2. `Present` Render thread after return `Signal(F_consumed)`;owner reuses the parity front GPU side
       `Wait(F_consumed)`(Reuse existing `presentationFences_` path,`EnhanceGraph.cpp:1329`). 
       `XEFG_SWAPCHAIN_RV_UNTIL_NEXT_PRESENT` The requirement is that there is no writing between tag and Present, which is still satisfied.
    3. At most 1 Present on the fly; scheduler step returns `Pending` Until the rendering thread reports completion.
       No buffering, no queue depth (occupancy is still 2).
    4. XeLL markers: SIMULATION/RENDERSUBMIT in owner, PRESENT_START/END in rendering thread;
       Intel documentation allows for multi-threaded calls (`Multithreading` section), it is necessary to measure the performance of XeLL on cross-thread markers.
       Return value.
    5. resize/seek/backend switch/exit: join the rendering thread first and then drain, reuse the existing backend-switch
       and lifecycle testing.
    Differences from the deprecated "simple unthreading": explicit fence contract, solo flight, no new queues, reuse DLSS verified
    Producer/consumer fence paths, with new quantitative evidence for §2.1.
- Risk: X1 is low (fields are only sanity-checked); X2 is low (capture delay may be slightly increased, only files are enabled);
  In X3 (D3D12 multithreading, provider thread safety, lifecycle).
- Verification: Same as `fg-utilization-matrix.py` The two working conditions are staggered A/B for 30 s each, and 120 s after the return. determination:
  Source commit ≥ 58/s with suppress 0; epoch change ≤ 5/30 s; intra-group interval 4.0–4.5 ms;
  Present blocks p50 < 5 ms (X3);`fgInvalid`, the pixel correspondence check does not regress; the frame age does not increase.
- Stop/Rewind: The source rate of any step decreases,`frameGenResult<0`, D3D12 error, intra-group interval <1 ms, increased proportion,
  If the frame age P95 increases by more than one source period, the step will be withdrawn.

### F2. Preview frame skipping triggers full history reset (repairable; the primary hypothesis to be verified is flickering)

- Evidence and location: §3.2;`EngineController.cpp:1024,1055–1058`, `EnhanceGraph.cpp:1310,
  1704,1816,1921,1928`, `VideoPresenter.cpp:172`. 
- Root cause confidence: high mechanism, medium visual attribution.
- Minimal fix: Differentiate between "hard breakpoints" and "bounded frame skips". When skipping ≤2 source frames and no scene switching/PTS breakpoint/Drop:
  No NR `kReset`, without XeSS `resetHistory`, without DLSS `resetFg`; Optical flow is actually processed
  Calculated between two adjacent frames,`prevPtsMs_` Keep true PTS, generate frame PTS by true A/B interpolation (already done).
  The epoch is still incremented (marker diagnostics), but history clearing is not triggered. More than 2 frames will still be reset as is. Make environment variables first
  Control, and then become positive through C experiment.
- Risks: Larger motion vectors across 2–3 frames, possible increased smearing under fast motion; scene change detection still works.
- Validation: §6 C Experiment (pixel level). Judgment: The brightness standard deviation of the static gray block decreases between reset/non-reset frames;
  The position error of the motion pattern is not degraded; there is no new smear in subjective A/B.
- Stop/Rewind: If position error diagnosis (already has 6X threshold) regresses, or if smear is visible, limit to ≤1 frame or withdraw.

### F3. DLSS 4X/6X + NR exceeds the budget of each pair of GPUs (performance upper limit; failure status is negotiable)

- Evidence and location: §2.2, §3.3;`FgRecoveryBudget.h` `admitFile`, `EnhanceGraph.cpp:1928–1944`. 
- Confidence: High.
- What to do:
  - Carry out scheduling experiments for this working condition (there are multiple rounds of disproof).
  - UI already exists `fgBudgetLimited`; It is recommended to expose the "budget/actual measurement pair" numbers on the diagnostic panel so that users can see
    It's a cap not a bug.
  - **Policy items that need to be decided by the user**: Rejected to currently output 0 generated frames (16.7 ms gap). The alternative is
    The pair is transparently evaluated based on the "tolerable number of subframes" (for example, a 2X group), keeping the history continuous, and the UI explicitly indicating the actual magnification.
    This is not "secretly reducing the magnification", but it does change the execution method of the magnification selected by the user, and requires explicit authorization from the user. Prerequisites:
    use `tools/fg_harness` Verify NGX MFG changes pair-by-pair without resetting `multiFrameCount`
    Whether to produce valid output (AGENTS.md requires no guessing of NGX parameter behavior).
- Risk: Policy items will not be executed without authorization.
- Verification: Harness pair by pair 5/1 alternating, check `outputDisableInterpolation` with images.
- Stop condition: If the harness display needs to be reset, the strategy will be invalidated and only the diagnostic display will be retained.

### F4. The display shows that the subset is not measured (measurement gap)

- Minimal addition: Logging when opening a session `displayRefreshFps`;Record per second `IDXGISwapChain::GetFrameStatistics`
  of `PresentCount`/`PresentRefreshCount`/`SyncRefreshCount` Differential, get "each refresh is displayed
  of commits/dropped commits". No administrator rights required (PresentMon failed with permissions). XeSS Agent
  Whether the swap chain forwards the interface needs to be tested; if it does not forward, it will be recorded as "untestable".
- Judgment: If the discard distribution is uneven under the same working condition (for example, the number displayed in the continuous refresh cycle is 0/2/0/2), it proves that the user
  #1 mechanism; if uniform, exclude the display end.
- Risk: No product behavior changes.

### F5. Intermittent stutter/power consumption fluctuation (suspected, not reproduced)

- Minimum experiment: one 300 s run (single upper limit), one each for SR+NR+XeSS 4X and native+NR+DLSS 6X,
  Telemetry 200 ms sampling, circular trace (8192 lines) exported once when any Present interval >100 ms
  snapshot (utilizing existing `frameTraceSize`/snapshot), does not write to disk frame by frame.
- Decision: Combine long interval with telemetry power/frequency,`engine-stall` Segmentation, audio restoration, HDR query alignment;
  Only do some repairs after alignment.
- No code changes are currently being made.

### F6. capture + XeSS (inferred, not tested)

- After completing the three steps of F1, retest on VC-007PRO 1440p60/4K30; the judgment is the same as F1, and the mailbox coverage count is added.

### Definitely not to do it

- Restore XeSS suppress/resume gates; cancel DLSS admission; increase output buffering or fixed waits;
  Auto/silent downscaling; claims "even rendering" without evidence of F4.

## 5. Implementation sequence and checkpoint

1. After the tag is archived, the F4 measurement supplement (no behavior change) is entered first, so that each subsequent step has display data.
2. F1-X1 (30 s A/B → 120 s). 
3. F1-X2 (same as above, file path).
4. F2 (environment variable control + C experiment) is not coupled with X1/X2 and can prepare test materials in parallel.
5. F1-X3 starts only when the source rate after X1+X2 is still <58/s, branching independently.
6. F3 policy items and other user decisions; the harness experiment can be done first.
7. F5 runs once after X1/X2 for a long time to avoid mixing known blocking.

Each step: a minimum implementation, a maximum of one revision with evidence, and withdrawal if there is no benefit and recorded in the experiment index.

## 6. Minimum discriminability experiment

| serial number | variable | Fixed items | Measurement | determination |
| --- | --- | --- | --- | --- |
| A | X1 on/off | derived1080 + SR3 + NR + XeSS4, full screen 1440, 30 s interlaced ×2 | Source/s, epoch, intra-group interval, Present blocking, frameGenResult | Source ≥52 and epoch drop is considered passed, otherwise withdrawn |
| B | X2 on/off (on A pass configuration) | Same as A | XessSleep cumulative, source/s, frame age | sleep p95 <2 ms and the source does not drop |
| C | F2 on/off; NR on/off | Synthetic material: static gray block + uniform motion bar + artificial underspeed every 3 s (`VEYRA_TEST_VIDEO_WORK_MS` injection) | Frame capture (diagnostic run): Gray block brightness frame by frame σ, motion bar position error, reset frame number | When F2 is on, σ decreases and the position error does not increase; when NR is off, if σ is low, it will flash and return to NR reset. |
| D | Display refresh rate 60 vs highest (same monitor switching mode) | Native+NR+DLSS6 | GetFrameStatistics discards distribution, subjective | If the distribution is uneven, F4 holds |
| E | fg_harness multiFrameCount 5/1 alternate | fixed material | Valid logos, images | Decide if F3 strategy is feasible |

Unexpected: only run the repeated matrix of average FPS and exhaustive combinations without adding variables.

## 7. Response to six pieces of feedback from users

| feedback | correspond |
| --- | --- |
| 1 reading high but stutter | DLSS 6X 16.7 ms gap every 4 groups (§3.3); |
| 2. Heavy load is easier, and low magnification is also available. | §3.1 Threshold behavior; low magnification is also triggered on slower graphics cards §3.2/§3.3, not reproduced on this machine |
| 3 Intermittent stutter and power consumption fluctuations | 1.4.3 The door switch causes a 0.9 s power swing; "15 s" does not recur (F5) |
| 4 Under speed flashes and full speed disappears | §3.2 Frame skipping and full reset (F2, pending pixel verification) |
| 5 It also happens when the GPU is not full. | XeSS: CPU side serialization (F1); DLSS 6X: 90%, upper limit (F3) |
| 6 Light load is better but not uniform. | DLSS 2X submission level p99 8.9 ms uniform; display level not measured (F4) |

## 8. Products of this round

- This document;`E:/项目/Veyra/tests/fg-independent-review-20260922/trace-analysis.json`. 
- Product code, test scripts, portable packages not modified; not built, not committed, not pushed.
