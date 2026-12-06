# Magpie frame generation source code review

2026-09-21, synchronize the upstream and check the actual link according to user requirements. Only source code investigation, no changes to Veyra product code, no new Magpie performance tests performed.

## Source and sync

- Repository: https://github.com/SAOG0721/Magpie, experimental branch, GPLv3.
- local:`E:/项目/Veyra/downloads/magpie-six-issue-audit-20260920`. 
- Executed `git fetch origin --prune`, `git ls-remote --symref origin HEAD`. 
- Both upstream HEAD and local `3841698348bfb246623d4acf791984c8b68a577b`, no source code newer than the previous fixed version was found; the workspace is clean.
- The following locations are all submitted relative to this fixed `src/Magpie.Core/`. Source code capabilities do not prove that users install binaries corresponding to this submission.

## DLSS actual link

`Renderer.cpp:493,2794` Create an independent background thread to handle capture and effects, and the front end is responsible for display.
`Renderer.cpp:3539` nearby `_CompleteBackendFrame` After the effect is submitted, DLSS is executed, the generated frames are published one by one, and the original frames are finally published.

`DLSSFrameGenerator.cpp:850-892` Each build submits D3D12 command, Signal, schedules D3D11 Wait,
Then also on the CPU `WaitForFence(outputReady)`. This one is published after reading the validity flag of the SDK.
Reuse of the same generated texture/allocator is protected by wait. This is a frame-by-frame serial wait, not five frame generation free concurrency.
`DLSSFrameGenerator.cpp:523` Clamp the maximum number of generations to 3, so this version of DLSS is up to 4X and does not provide 6X proof.

`Renderer.cpp:3680-3715` Waiting for the shared texture slot to become available on the synchronous release path. If the front-end is not consumed, it will back-pressure the back-end.
Not unlimited cache.`Renderer.cpp:1438` Return to Retry when a future rendering deadline is encountered nearby, allowing the front end to continue processing the message.
Do not sleep until the deadline in the FIFO job.

`FramePresentationTiming.h` The CaptureFrameCadence deducts the separately accumulated downstream slot waits and smoothes
Estimate the input period and divide it by the magnification; FramePresentationClock re-anchors after a long pause to avoid infinite catching up.
This controls the output cadence of the capture enhancer. Veyra file playback also has real PTS and audio clocks, which cannot be directly
Use processing speed instead of media clock, which may introduce slow playback, audio/video skew, or more latency.

## XeSS actual link

`XeSSFGPresenter.cpp:477-487` Create a separate D3D12 device/direct queue; the effects side is D3D11.
`:857-862` Handle input through Signal/Flush/queue Wait of shared fence;`:1043-1044`
Then use Signal/D3D11 Wait to constrain the reuse after consumption. Independent queues still have real data dependencies.

`XeSSFGTiming.h:14` Submit: Prioritize the real timestamp of the adjacent accepted capture frame; when no timestamp is available,
Subtract the recorded extra wait from the commit interval, using the 9-sample window median (the shorter of the first two samples to start).
Sequence/resource generation/frame number and time exceptions trigger resets. Accepted capture frame interval is not equal to the interval between frames produced by the game.
`:948-951` Pass estimates to both SDK frameRenderTime and patch sourcePeriodNs.

`XeSSFGPacing.h:362` The TsDetour **modifies** SDK timestamps, not just observations: preserves native anchors,
Determine the step size of the same group of subframes based on the estimated input period/magnification, and correct the step size caused by the original minimum value clamping.
The expired slots will not be postponed one by one to the present. Each group will retake the anchor point, and this group will still be allowed to catch up with bursts in a limited way.
`:250-269` The ScheduleFrame still calls the native scheduler; it cannot be assumed that the scheduler only sleeps,
Veyra has confirmed this round that there is an unfinished fence waiting there.

Veyra's current candidate only faxes the true source interval, which is turned off by default; the timestamp hook is a read-only diagnostic and does not copy the above modifications.
There is another detail that needs to be checked carefully: Magpie extraWaitNs accumulates the wall clock time of the entire scheduler call.
It may include resource waiting and cannot always be interpreted as pure rhythm waiting and then deduction. If it has a valid capture timestamp, the timestamp will be used first.

## Available values and boundaries for Veyra

1. **Priority value: Clear enhancement and presentation of ownership handover. ** Magpie two threads and bounded slots reduce CPU
   Possibility of mutual blocking; effects of enhanced queuing on provider waits have been observed with the Veyra XeSS shared graphics queue.
   The next candidate must first prove the retirement fence after the provider is consumed, and how to resize/seek/exit
   Cancel and release; simply opening a new queue will cause textures to be reused early. A failed dequeue solution cannot be retried as it is.
2. **XeSS timestamp rewriting can be studied, but is not a guaranteed success. ** First determine the resource waiting and the remaining long interval
   The proportion of waiting time will determine whether transplantation is necessary. No fence bypassing or artificial fixed delays are allowed.
3. **Front-end non-blocking period processing can be used as a contract reference. ** Veyra already has scheduler and DLSS independent rendering queue,
   Specific blocking points should be checked, and renaming of similar architectures should not be regarded as new optimizations.
4. **Does not copy CPU fence waits one by one. ** This may limit commits and reduce parallelism; Magpie's reuse contract
   It is required that Veyra should retain its own multi-slot/fence protection and cannot remove safe waits nor add waits out of thin air.
5. **There is no evidence that Magpie is more stable for the same load. ** Native 4K and true super resolution, capture frame rate and media frame rate,
   DLSS4X and 6X, software submission and screen display all need to be distinguished. The source code does not provide a full rate guarantee for heavy loads.

Check before retry [Experiment Index](FG_EXPERIMENT_INDEX_2026-09-21.md). There is no code migration in this round, so no new additions will be made.
Third-party derived source code; future ports must record this fixed commit, GPLv3, specific files, and changes to THIRD_PARTY_NOTICES.

## Continue to review: CPU blocking and resource return contracts

2026-09-21 Continued read-only verification of current Veyra, no new performance tests were run, no product behavior was changed.

- `include/veyra/engine/LiveGpuScheduler.h` The task is executed directly on the graph owner thread.
  `EngineController.cpp:1275,1349` The task callback directly calls presenter; Future deadline
  You can return to Pending, but blocking after entering provider Present will not give up this worker thread.
  Therefore XeSS's SDK wait prevents the same thread from submitting the next frame of enhancement. This is the source code fact, not yet
  Proven Eligible GPU Idle: Existing GPU commands may still be executing.
- `VideoPresenter.cpp:28` Create independent render queues only for DLSS. The discrete GPU queue is not equal to
  Independent CPU submission thread; Veyra's existing queue cannot be repeatedly packaged into Magpie-style dual-thread optimization.
- `VideoPresenter.cpp` exist `ring.submitAndSignal` Post registration
  `graph.presentationSubmitted`, and then call `sink_.present`. This fence covers
  Applying blit does not overwrite commands that XeSS appends later in Present. Currently XeSS does not have this independent
  Queue branching, same-thread commit, and same-GPU queue ordering are part of the existing protections; no discovery is made based on this
  Determine that there is currently evidence of early reuse.
- `XessPresenter.cpp:262` Use UNTIL_NEXT_PRESENT to enter a validity period.
  Magpie `XeSSFGPresenter.cpp:1043` After Present returns Signal, let D3D11
  Wait for this value. If you transplant this architecture, you must find out the contract for input consumption/internal queue handover of the SDK used.
  You cannot treat the pre-blit fence as a provider retirement fence, nor can you just rely on the CPU return to judge the GPU completion.
- `EnhanceGraph.h:186` Also check the output lease and consumer fence;
  `EnhanceGraph.cpp:1330` Schedule GPU Wait before reuse. But depth, mapped motion textures,
  The presenter's backbuffer, descriptor and XeLL cycle must also have clear ownership, and the colors must be protected separately.
  The output is not sufficient to allow two CPU threads to access the existing object concurrently.

### Admission criteria for next candidate

Bounded is considered only if there is independent work that can be submitted early while the timeline shows Present blocking
Producer/presenter handover; does not deepen the queue, does not change the magnification, and does not increase the fixed wait.
First establish an immutable frame description and a complete input resource lease, specify producer-ready and provider-consumed
Fence on both ends, serialize Tag/Present/XeLL, define seek/resize/exit cancellation and retirement sequence.
Record the actual work that can be overlapped under the current queue depth, and then make a bounded comparison; if the GPU continues to fill up the key
Execution resources, then splitting threads may only have risks and no throughput benefits.

The other way is Magpie's XeSS timestamp strategy, but resource waiting and deadline waiting must be separated first. Can't rely on
Shorten the deadline, squeeze five images together, and increase the FPS number to pretend to be a smooth improvement. DLSS does not use this XeSS
Patch; its budget rejection/historical warmup is still attributed separately as P2.
