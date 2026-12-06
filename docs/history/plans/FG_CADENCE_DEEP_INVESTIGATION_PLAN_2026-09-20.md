# Fixed 6X frame generation for uniform presentation: in-depth investigation and attack plan

Date: 2026-09-20  
The latest execution constraints: The user requires skipping NR optimization, maintaining the original image quality and selected magnification, and not adding new waits or automatic downshifts.
The NR policy, additional lookahead, and fallback below only retain historical research background and are not current construction authorizations.
`7a3dfae` Automatic magnification selection has been removed;`55e0bdd` Unsafe shared state readback withdrawn.
The BackbufferFrameID of the MFG within the group maintains the same real input identity, and the following "monotonic" cannot be interpreted as adding one to each subframe.
Continue the experiment and see the results `FG_NON_NR_EXPERIMENTS_2026-09-20.md`. 

Branch:`codex/fg-cadence-audit-20260920`  
Target media:`E:/项目/Likely7 Personal Account/Deepseek Grok/p001.mp4`  
Current targets: 4K60 H.264 files, NR on, DLSS fixed 6X, 4K output. The media is already
3840×2160, so SR should be bypassed under the 4K target; the 4K option in the UI cannot be regarded as actually executing super resolution.

## 1. What should be solved in this round?

"Request 6X" is not the same acceptance criterion as "Software statistics submitted a lot of frames". Fixed 6X must also satisfy:

1. Both the requested multiplier and the actual scheduling multiplier remain at 6, and the automatic 4X result cannot be used instead of the fixed 6X;
2. The generated frames are presented in order according to the real PTS between adjacent source frames, and no periodic 15–17ms holes can occur;
3. Already calculated subframes will not expire due to waiting for the last one in the batch; uncalculated subframes cannot be pretended to be valid frames;
4. Audio still plays continuously at 1x speed, source PTS, reset, seek, resize and resource ownership are not destroyed;
5. Queues, memory, and in-flight jobs remain bounded and stutter cannot be delayed until several seconds later by infinite stacking.

6X preliminary software acceptance threshold (used in the troubleshooting stage, without first changing to product promotion caliber): the submission rate within the stable window is at least
360×0.95=342/s; a submission interval exceeding one source frame period of 16.667ms shall not occur; P95/P99 interval and
Whole group rejections, subframe expirations, and warmup numbers must be recorded separately. Real monitor scanning and human eye delay are measured separately and cannot be used.
In-process commit rate posing as scan-out.

## 2. Known facts and current boundaries

The current branch has completed partial restoration and gatekeeping fixes, but fixing 6X still hasn't passed:

| Configuration | Keep window results | in conclusion |
| --- | ---: | --- |
| NR1080 + fixed 6X | About 265.445/s, P95 15.428ms, maximum 17.169ms, 19 intervals over 16.667ms | Still failed; there was a whole set of rejects and warmup |
| NR1080 + request 6X automatically reduced to 4X | About 240.007/s, P95 4.514ms | Just rollback evidence, not 6X fix |
| NR Off + Fixed 6X | About 360.004/s, P95 3.198ms | Demonstrate that 6X renderers can submit evenly when there is margin |
| NR720 + Fixed 6X | About 353.874/s; limited pursuit experiment is close to 360/s | It only shows that it is effective in reducing workload and cannot replace the original image quality acceptance. |

The current GPU observations of NR, optical flow, and FG are about 6.8ms, 1.2ms, 9.8–10ms, and the total is close to or exceeding
16.667ms budget for 60Hz source frame. This is evidence of "the current serial implementation takes too long to service", not "the graphics card never
"It's impossible to do". The previous QPC audio clock extrapolation had no real benefits; simply split it into independent FG queues and
Multiple Evaluates are roughly combined into a command list, which only increases the command ring. It also fails and cannot be redone as it is.

## 3. First principles: separate the four types of losses first

Each source frame pair is denoted as `A→B`, each pair has up to NR/optical flow, 5 times of DLSS MFG Evaluate, resource status transition,
fence completed and 6 presentation opportunities. Four time points are recorded for each subframe:

`GPU start/end`, `CPU observation ready`, `media deadline`, `Present begin/end`. 

This is how the evidence is classified:

| Phenomenon | Determine direction | Conclusion cannot be drawn directly |
| --- | --- | --- |
| The total span of the GPU stage is stable at more than 16.667ms, and the CPU has no slot/fence waiting. | Computing service time exceeds budget | Therefore, we cannot give up the repeated work of checking resources and overlapping queues. |
| GPU finished before deadline but admission=false or continuous warmup | Access control/recovery model false rejection | You cannot just relax the prediction threshold, you must check the actual ready |
| The subframe is ready, but there is still a hole in the Present interval. | Render queue or head-of-line blocking | The software submission rate cannot be regarded as the screen refresh rate |
| `CommandSlotRing` There is waiting or resource fence waiting dominates the time | Resource life cycle/allocator back pressure | It cannot be solved by adding infinite buffer |
| FG1–FG5 are linearly occupied and each Evaluate has a fixed cost. | provider/call contract cost | Cannot modify DLL or forge runtime identity |

## 4. Phase A: Complete attributable measurements first

Do not change the scheduling strategy first. The extension already has bounded trace and GPU timestamp, according to `sourceFrameId, batchId,
subframe, settingsRevision, epoch, fence` association:

- Enter the GPU begin/end, command list, submit fence, and complete fence of each FG1–FG5;
- Input GPU intervals for NR, Flow, Residual, Color and Present blit, as well as between command lists
  blank interval;
- Record each subframe `readyObserved, deadline, expired, suppressed, invalid, presented`, 
  Clarify the two calibers of "GPU not yet completed" and "CPU observation late";
- Record the base/FG/present/queued predicted value and actual final result used by admission, marked as
  `first-deadline`, `last-deadline` Or warmup;
- Record `LiveGpuScheduler` The blocking time of the head of the queue, whether the second job already has a ready subframe, the reason for waiting, and
  `CommandSlotRing` CPU wait times/duration;
- separate `Present` Call returns, swap chain synchronization/tearing mode and display actual refresh events. No PresentMon,
  When using high-speed camera or display timestamps, only in-process boundaries are reported.

The newly added log must maintain the default low overhead; the detailed frame-by-frame trace is only opened by the test environment variable, and cannot be written to disk to block the real-time path.

## 5. Stage B: "Calculated but not displayed" caused by pre-repair scheduling

### B1. Troubleshoot and correct head-of-line blocking

at present `LiveGpuScheduler` Executed in two full batch job FIFOs; the first subframe of the previous batch is in
`Pending` , the latter batch cannot be checked even if there are available subframes. The transformation direction is "subframes ordered by PTS
Ready Queue" but retaining strict chronological order:

1. You can wait when the previous subframe has not passed the deadline;
2. When the previous subframe has expired or is clearly invalid, the reason is immediately recorded and advanced;
3. Only after all earlier subframes have been presented or explicitly discarded can subsequent ready subframes be submitted;
4. Do not wait for the last fence in the batch, do not change lease/consumer fence ownership;
5. The number of jobs is still bounded, with a maximum of two source frame pairs by default. Hidden deep queues cannot be created by this.

The control experiment must run the old FIFO, subframe queue and "only change wake-up without changing the order" versions at the same time to avoid accidentally changing the
Timer jitter mistaken for algorithmic gain.

### B2. Recheck deadline and catch-up

The current limited catch-up relaxes the minimum interval of the file MFG from 90% period to 80%, and the 720p control has shown expired subframes
Significant reduction, but not yet proven with the original NR1080+6X. Continue to verify:

- `cadence.submitted()` Only updated after the real Present is submitted;
- The catch-up must not move the media deadline forward, nor create a burst of sub-ms;
- The default interval contracts of Even/LowQueue/Capture/XeSS/FSR do not pollute each other;
- If ready is discarded by pacing before the deadline, the reason must be directly visible from the trace.

## 6. Stage C: Cultivate admission/recovery instead of blindly leaving the door open

### C1. Establish evidence of "false rejection"

put every time `admitFile` The prediction is paired with the final fact:

- After rejection, if base/FG is actually completed before the deadline, it means that the prediction is too conservative and queued/progress should be corrected.
  calculation or sample window;
- If the deadline is indeed exceeded after rejection, it means that the access control is correct, and the work should be optimized or a clear fallback should be used to avoid hard sending expired frames;
- `presentP95` It must be separated from the GPU cost, and DXGI blocking cannot be repeatedly added to the GPU prediction;
- Both first-deadline and last-deadline must pass, you cannot just look at the last generated frame.

### C2. Reduce timeline breaks during recovery

Confirm whether the admission-only skip really has to reset the next pair. If the NGX contract requires reset, keep it once
There is a cost for seed/warmup and include it in the budget; if not required, the entire history cannot be invalidated just because of one access control rejection.
All changes must be regressed via validity, PTS, reset, seek, resize, stop, and device loss. "Average FPS" cannot be used.
Get High" masks historical pollution.

### C3. Only limited lookahead evaluation for file playback

Files without capture card real-time input can process up to two source frame pairs in advance within the range allowed by the audio master clock, absorbing short
GPU jitter. This solution only buffers short-term jitter and cannot solve the fundamental problem of continuous service time greater than 16.667ms; buffering
Caps, additional software latency, and audio alignment must go into reporting. capture, PS5 and export cannot be applied directly.

## 7. Phase D: Reduce real service time with measurement

Perform single-factor experiments in order of return and risk, and each experiment can be rolled back independently:

1. **State transition and status query**: put the same pair `videoFrame/depth/motion` Only convert before and after FG batches
   Once, remove the duplicate COMMON round trip for each MFG index; retain the required state of UAV barrier and provider.
   This is resource contract optimization, not simply deleting barriers.
2. **Status Output Readback**: Verification `outputDisableInterpolation` Does every subframe have to be copied to
   readback; if the provider contract allows it, change to a batch status collection and maintain frame-by-frame invalid/disabled diagnosis.
3. **NR fixed pass**: Use GPU timestamp to find out downsample, encode, NR, decode, residual
   A truly repeated pass in Only merge if the input/output and reset contracts are exactly the same, not to save one time
   dispatch changes image quality or history.
4. **MFG command list form**: Comparing GPU execution/holes for 5 independent lists, grouped lists, and single lists,
   There is no default "one list must be faster". Previously, the single list was about 72fps, and I had to explain the reasons before making a decision.
5. **Queue overlap feasibility**: First use a small copy/compute without NGX to calibrate the direct/compute of RTX5070
   overlap; after confirming whether NGX allows the target queue, establish an independent fence, resource ownership,
   queue wait and drain. Disables sharing of existing monotonic fences and disallows reuse of A/B/outputs that are still being read by another queue.
   Any conclusion that independent queues are faster must be supported by both GPU timestamps and correct fence lifetime evidence.

Only if the above is insufficient, evaluate algorithm-side workload choices (such as NR policy or Flow size); these can only
As a clearly marked performance profile, it cannot be renamed to "Fixed 6X Fixed".

## 8. Phase E: provider compatible with 30/40 series

- Keep `multiFrameCount=5, multiFrameIndex=1..5, frameId` Monotonic, record the NGX return value and
  SEH; does not modify NVIDIA DLL, does not expand the runtime identity;
- First verify the 6X calling contract on RTX5070, and then use the same trace to compare RTX40/30 user feedback to distinguish the unlocking path.
  Failures, provider costs, and Veyra scheduling;
- 2X/4X/6X uses the same media, the same NR, and the same output size to compare whether the cost of each FG index increases linearly;
- XeSS only uses the provider's own pacing and does not apply DLSS's admission or cadence rules; the same applies to FSR.

## 9. Regression matrix and acceptance order

Each GPU experiment is executed sequentially, no more than 300 seconds at a time, and the output is only written `E:/项目/Veyra/{tests,logs,tmp}/`
Directory of this task:

1. CPU: `UiContractTests, LiveGpuSchedulerTests, FgAdmissionTests, PresentationWorkerTests`; 
2. Content: fixed 6X/4X/2X, NR1080 main setting; NR900/720 only for diagnostic control; NR closed for upper limit control;
3. Life cycle: open, pause/resume, seek, resize, setting switching, stop, device-loss recovery;
4. Steady state: at least 30 seconds, and another 120 seconds of long measurement, statistics of the final retention window and full accumulation;
5. Non-DLSS: XeSS 2X/4X, capture path, export path, confirm that there is no cross-talk in scheduling changes;
6. Quality: non-constant duplication of generated frames, monotonic PTS, presence of adjacent output differences, no D3D12 bugs;
7. Display: If a high-brush monitor is available, use PresentMon/external device to check scan-out; otherwise, clearly write "untested".

## 10. Release/rollback rules for each experiment

- Save the current submission that can be rolled back first; the single-factor experiment is submitted independently and rolled back immediately if it fails, so multiple guesses are not mixed into one submission;
- If any experiment occurs device removed, resource out of bounds, historical frame pollution, audio pauses, settings switching crash or export
  Regression, immediately undone, even with increased FPS;
- Do not close the main issue by "auto downshift" "turn off NR" "change to lower resolution". They are only visible as diagnostics and users
  fallback, and retain requested/effective multiplier evidence;
- Until the cadence acceptance of the original image quality fixed at 6X is completed, no packaging, no release, no shutdown.

The final report must include: evidence of each bottleneck, retained and rolled back commits, fixed 6X interval/dropped/ready data,
Actual modified files, test commands, and log paths, as well as unmeasured display physical latency bounds. If after all legal optimizations the
It is impossible to achieve 6X under the hardware and original image quality. You must provide evidence of "the current service time exceeds the budget" and the most stable fallback.
Written clearly on its own, cannot be wrapped into 6X solved.
