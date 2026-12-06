# Codex frame sending/deduplication repair review and 1% low, capture delay correction (2026-11-13, Claude)

- **Branch**:`claude/live-latency-review-20261113`,based on `6e3747a`(Codex deduplication / 60→30 / asynchronous log).
- **Status**: Not submitted, not merged into main, not pushed or published.
- **Build**: Tags `2.1.5-latency-review-test`. 
- **Complete Evidence**:`E:/项目/Veyra/reports/claude-low-latency-audit-20261112/FINDINGS.md` with the same directory `FINAL.json`. 

## Review conclusion

Codex `5ab263b`, `6e3747a` No errors were found in the two rounds of implementation, and the verified path was:

- **Checkpoint sending frame**: Use independent rendering queue, no re-entry into the graph. called during `resolveFrame` Read-only fences and status bits, the lease is not released during processing.
- **No frame generation GPU handover**: Wait for the previous frame to complete before reading the next frame.
- **Deduplication / 60→30**: rolling frame rate, adjacent evidence, fetching frames by serial number, Drop without reset.
- **Asynchronous log**: Bounded queue, flush can be completed.

Only a very small window when the log is closed has been added. Another behavior change is recorded: hard breakpoints will reset the frame generation budget and phase, which has a small impact and has not been changed.

## Changes in this round

1. **The expiration frame is sent before the completion poll**
   - `advanceLive` Send expired frames first, and then do completion polling (collect GPU timing, frame generation budget).
   - Two new checkpoints are added: one before graph processing starts, and one after each VFG generation commit.
   - Checkpoints do not wait for unexpired frames (see "Withdrawn Attempts" for the reason).
2. **1% low Press Present to call to start timing**
   - `VideoPresenter::lastPresentCallHost100ns` Get the moment before calling DXGI Present and pass it to `FramePaceWindow`, consistent with RTSS/PresentMon.
   - Submission frame rates are still counted as completed and the formula remains unchanged.
   - The same log is 1–3 fps higher by call start than by return because the original aperture includes 0.2–0.6 ms of jitter from the call itself.
3. **Remove duplicates / 60→30 capture callback** (`PictureCompare.h`, `CaptureCardSource.cpp`)
   - Comparisons stop when new frames exceed 4096 components; counting of duplicate frames and small changes remains accurate.
   - The reference frame copy of the new picture is changed after the picture is handed over to the engine and the driver buffer is still valid; if the submission is missed, the next frame is processed as a new picture.
   - Microbenchmark 4K NV12: Comparison before new frame is handed over ~0.5 ms → 0.001 ms, ~0.5 ms copy moved out of critical path.
4. **NVIDIA Low Latency Sleep Anomaly Protection** (`ReflexSession.h`)
   - If 10 of the last 16 Sleeps of the real-time source exceed max (6 ms, 0.6 × source frame interval), the NVIDIA low latency of this playback will be turned off, and new status text will be displayed (translation has been added).
   - Corresponding to the situation of about 26 ms Sleep per frame when field 4070 Ti SUPER is in full screen, this machine cannot reproduce it.
5. **Log**: When closed, synchronization and asynchronous switching are performed in the same lock.

## Attempt to withdraw

### Checkpoint exact wait (up to 0.3 ms)

- Real frames became on time, with P99 lateness falling from 0.2–0.39 ms to 0.01–0.07 ms.
- But it delays the GPU work for the next frame, resulting in larger phase learning and an additional 0.3–0.4 ms of delay during the crash period. 1% low unchanged, withdrawn.

### The frame generation phase is changed to 256 pairs of P99

- There is no decrease in the late generation rate of frames.
- Occasional spikes raise the phase for a few seconds, 60→30 + 4X real frame P95 from 34.9 ms to 38.4 ms, back off.

## Actual measurement (T911 4K60 + 1080p NR, window, 10 s interface at the end of the segment 1% low)

| scene | Baseline e0e8d66a | final version |
|---|---:|---:|
| DLSS 2X (two segments) | 115.0 / 113.8 | 117.1 / 116.1 |
| 60→30 + DLSS 4X | 115.2 | 116.6 |
| VFG 2X | 114.5 | 115.5 |
| NR only | 57.5 | 58.2 |

- The improvement mainly comes from statistical caliber, and the actual rhythm improvement is small.
- Once per condition, with run-to-run fluctuations of ±1–2 fps.
- The game screen with automatic deduplication is still pixel by pixel. The path of the new screen only has micro benchmarks and no actual card evidence.

## Unresolved: User choice is required

- **The main reason for the remaining 1% low**: The generated frame period is set according to the ready time P95, and about 5–8% of the generated frames will be 0.1–0.4 ms late.
- **Estimation**: Using actual measured data playback, when the overall period is moved back by 0.25 ms, the 1% low is about 119–119.8 (VFG 116.6–119.6); the cost is that the frame generation of each frame is 0.25 ms later.
- **Status quo**: Not implemented yet, waiting for user decision.

## Verification and delivery

- **Single test**: Log 12, timing 238, scheduling 156, real-time preview 57, contract 308 all passed;`scripts/i18n/extract.py --check` Missing 0.
- **Real Machine**: Final Logic `3b6a458c…` Measured 0 ERROR. Then only change one line of comments and reorganize it as `4a1ba8d9…`. 
- **Manual Entry**:`E:/项目/Veyra/tests/claude-low-latency-audit-20261112/Start frame sending accuracy and delay review test.cmd`, independent configuration.
- **Shared Build**: Still `build/claude-screen-recording-20261022`. 

## Continued: frame generation deadline moved back by 0.25 ms (user choice)

- **Reformation**:`LiveArrivalSmoother::kLead100ns` Changed from 0.5 ms to 0.25 ms.
  - The original advance offsets the 0.5 ms margin for phase learning, resulting in frame deadlines that fall right into GPU-ready P95.
  - Only affects the frame generation anchored by capture callback, including 60→30. The deduplicated content anchors retain their full margin and remain unchanged.
- **Actual measurement (ab-shift)**:
  - Generated frames are late from 5–8% to about 1%, and P99 is 0.07 ms late.
  - Interface 1% low: DLSS 2X 117.2/117.5, 4X 116.3, VFG 115.0; real frame capture to on-screen P50 17.4 ms.
- **Not reaching estimated ~119**: After the deadline is moved back, 7–12% of renderings fall into the next frame of graph processing, which can only be sent out at the checkpoint, 0.1–0.3 ms late.
- **Checkpoint wait and try again (ab-hold, withdraw)**: Waiting time is not included in phase learning.
  - 4X to 119.2, VFG to 118.1.
  - But the first segment of DLSS was only 113.1, and the real frame P95 rose to 18.6 ms, with results swinging between runs.
- **Conclusion**: The remaining gap requires sending frames to a separate thread. A single processing thread cannot process and send frames on time. Not implemented.
- **Final Procedure**:`9d077495…`, and the measured `a911f3f1…` The logic is the same, only the comments are missing.

## Continued: The margin is changed to automatic control (user request, within 1 ms)

- **Anchor Point Advance Restored to 0.5 ms**: Screen captures, etc., no longer take an extra 0.25 ms to take a fixed phase path.
- **New `LiveDeadlineMargin`**: Only used for capture card frame generation (excluding XeSS), including 60→30 and deduplication.
  - Goal: 99% of generated frames ready by deadline.
  - Margin range 0–1 ms, starting point 0.25 ms.
  - Adjustment speed: add up to 0.1 ms or subtract 0.04 ms every 0.25 s.
  - There is no learning in the first 2 s after reset.
  - Only two types of frames are counted: those seen as ready before the deadline, or those seen as unfinished during inspection; frames seen late because the thread is busy are not counted.
- **Actual measurement (ab-auto3)**:
  - Generate frames approximately 0.3–1.5% late.
  - Margin falls at 0.1–0.5 ms with load and drops to 0 in deduplication mode.
  - Interface 1% low: DLSS 2X 115.6–117.5, VFG 115.9–116.7, 4X 116.1–116.2, equivalent to fixed 0.25 ms.
- **The estimated ~119 is not reached**: the further the deadline goes, the more real frames fall into the processing of the next frame, which is 0.1–0.3 ms behind the checkpoint.
- **Remaining Gap**: The frame sending thread needs to be sent independently, and the user decides not to do it yet.
- **Final Procedure**:`d1a3d1f9…`. 

## Continued: Real-machine 30-frame game retest (user request, only VFG tested, no code changes)

- **Conditions**: Final Program `d1a3d1f9…`, native windowed mode, T911 4K60, one layer of 1080p NR, user-actual game running at 30fps (with the screen moving).
- **Range**: VFG medium/high 2X, 3X each, automatic recognition and 60→30.
- **Meeting Standards**:
  - 1% low is 98–99% of the output frame rate: Medium 2X 59.2, Medium 3X 88.1–88.3, High 2X·Auto 59.0.
  - Generate frames 0.2–0.7% late with 0–0.3 ms margin.
  - Automatically identify all pairs frame by frame; 60→30 will lock to the first copy about 3 frames after each start.
  - Handing over the new picture in the callback takes 0.57 ms, the same as passthrough (early stopping first verification on the dynamic picture).
- **Not up to standard**:
  - 60→30 + high 2X: phase capped by legacyDelay (one interval + base processing), 55% generated frames late, 1% low 56.2.
  - High 3X is 98% rejected by the budget, with only 30 frames left, and the real frame is still sent 38–46 ms late.
- **other**:
  - Changing the VFG multiplier/gear will freeze the screen for 3–4 s. The NGX core cache key includes multipliers.
  - The engine CPU took 0.5 ms longer during deduplication and was not positioned.
- **Details**:`E:/项目/Veyra/reports/claude-game30-live-20261113/FINDINGS.md`;The repair direction is not implemented.

## Continued: Two fixes (the user requested "fix these two fixes", but it was not submitted)

- **Phase upper limit of heavy frame generation**:
  - New `FgRecoveryBudget::phaseAllowance`: When basic + frame generation (P95) can be completed within a source interval, returning frame generation takes P95, otherwise 0 is returned.
  - 60→30 and pass-through capture frame generation pair, the phase upper limit is added to this item. Deduplication (automatic identification) keeps the original transport/2 unchanged.
  - Actual measurement at 60→30: 1% low of high + low 4X rose from 97.5 to 111–114, GPU latency dropped from 300 frames per segment to 2–9 frames; high 2X rose from 56 to 57–59. True frame lag 0.3–2.2 ms.
- ** frame generation continues to be rejected** (new `LiveFgRejectionHold`): 
  - After being continuously rejected for 1 second, the real frame will be sent as soon as it is calculated, and the admission judgment will still be based on the frame generation phase.
  - For probe pairs accepted during the retention period, the generated frames automatically expire and are not displayed.
  - The frame generation phase is restored only after 8 consecutive pairs are accepted.
  - Measured real frame latency at 3X dropped from 38–46 ms to 6.5 ms. The trade-off is that budget probing causes a small frame interval of about 37.5 ms, with the 1% low dropping from 29.8 to 26.5–29.4.
- **verify**:
  - Single test: Scheduling 179 (15 new items), frame sending timing 238, real-time preview 57, repair contract 308, log 12, all passed.
  - Actual machine: same time period and `d1a3d1f9` contrast. Actual measurement procedure `afea9bef…`, only change the comments and re-edit it as `2a93ed2c…`, has been put into the manual test entrance.
- **Details**:`E:/项目/Veyra/reports/claude-game30-live-20261113/FINDINGS.md` In the "Continued: Two Repairs" section.
