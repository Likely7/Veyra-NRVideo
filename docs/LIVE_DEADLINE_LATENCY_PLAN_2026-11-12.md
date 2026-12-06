# Real-time frame sending timing and capture delay connection

The user requested to continue the troubleshooting along Claude's clue and complete it. baseline `1cd2ff7`, branch `codex/live-deadline-latency-20261112`; Use existing construction trees and builds to unify task products `E:/项目/Veyra/{reports,logs,tests,tmp}/codex-live-deadline-20261112`. Not matching main, not pushing releases, not shutting down, not modifying actual settings, running components or drivers.

Local implementation and verification have been completed; the final scope, actual measurements, failures and limitations can be found in [Continued results](LIVE_DEADLINE_LATENCY_2026-11-12.md). PresentMon permission gaps, duplicate console output interference, and unused version 2 shortcuts are reported as such and not passed as first draft estimates.

## Evidence and items to be verified

Claude's unfinished report is at `reports/claude-low-latency-audit-20261112/FINDINGS.md`. The old 120 fps data shows ~1 ms timing wakeup error, where the DLSS original frame deadline collides with the CPU processing of the next frame. There is no effect in run1 and the callback to Present returns a median of 1.56/1.64 ms. The window/full-screen DXGI estimated display wait is about 4.7/1.9 ms. CompositionMode=-1. The display mode cannot be directly asserted based on the wait value. 4X segment incomplete, initialization paused for ~11.9 seconds before resuming; original logs and dumps retained.

The fixed readiness anchor without frame generation is not a real deadline; the old pacing-sample lateMs increases with the playback time and cannot be used to determine stutter. ready=0 has not been observed yet and cannot participate in GPU-ready duration statistics.

## Construction and Criteria

1. Distinguish between ready frame deadlines and GPU/display capacity polling, only the former uses a cancelable spin tail segment of up to 1 ms. Capture events and fence events can still be woken up immediately, and stop/pause/seek can be canceled; the settings are still applied by the original outer loop. The queue is still at most two batches.
2. Between graph processing sub-steps, the same owner thread only runs renderings of old frames that expire. An independent rendering ring must be used, with no graph reentrancy, timed query collection, rebuilding, or settings modification. XeSS, files, exports and images do not enter this callback path; reset does not give them away.
3. Separately verify the GPU fence handover without frame generation physical capture: Use the presenter's queue Wait and resource lease, and try to save the round trip of CPU fence completion and resubmission. With the old behavior A/B, only real gains and no degradation are retained.
4. Fix ready-driven diagnostic semantics to use PresentMon to verify windowed/fullscreen modes and not fake optical latency by 1% low or DXGI estimates.
5. Build, scheduler/timing/preview contracts, GPU actual playback and windowed/fullscreen switching. Real card T911 4K60, NR, DLSS/VFG, 2X/4X and deduplication; supplemented XeSS/vertical sync/VRR settings and stop, rebuild, pause and resume. Single test ≤300 seconds, build concurrency 2.

## Fight censorship

Accuracy gains must not be traded off by delaying an entire set of deadlines; missing frames/slow GPUs must not be allowed to spin continuously. Callbacks are not allowed to share the command ring being recorded and must not release leases that are still in use. Returning Present earlier after pre-submission does not mean that the screen is earlier. You need to look at the GPU queue and display events at the same time. If the actual card content is unstable, the old numbers cannot be used to claim that the current round passed.

Platform basis: [GPU-side Wait](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12commandqueue-wait), [DXGI flip model](https://learn.microsoft.com/windows/win32/direct3ddxgi/for-best-performance--use-dxgi-flip-model). The final measurement results and failures are recorded in the subsequent execution section and this task FINAL.json.
