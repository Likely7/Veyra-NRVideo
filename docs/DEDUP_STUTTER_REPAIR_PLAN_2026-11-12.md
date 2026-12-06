# Automatic deduplication, 60→30 and intermittent stutter repair

Users requested that the automatic recognition of only stable frame rates be effective, the 60→30 abnormality, and the intermittent stutter of the front wheel attachment be fixed together to complete the adaptation and verification. baseline `57c75cd`(Including the last round of read-only diagnostics), checkpoint `checkpoint/pre-dedup-stutter-repair-20261112`, isolate branch `codex/dedup-stutter-repair-20261112`. Single Agent, using active construction tree and shared build; product placement `E:/项目/Veyra/{reports,logs,tmp,tests}/codex-dedup-stutter-20261112`. 

## Scope and Evidence

1. The screen determination of content deduplication is separated from the cycle fitting: when the content changes frame rate, it still reports/follows the actual observation, does not force the lock to 30/40/60, and does not treat failure of fitting as no new screen. Does not expand noise tolerance and does not introduce GPU pixel readback.
2. 60→30 maintains half-speed sampling meaning, checks first/second copy, static recovery, 59.94/60, mailbox coverage, PTS breakpoint and hot switch. Canceled pre-reading/budget expansion experiments are not allowed to be restored secretly, and VFG control is not automatically enabled.
3. Capture breakpoints are separated from late software processing: GPU history is still reset at the real breakpoint; sampling/content clocks are not restarted infinitely due to software dropped frames. The rendering phase must not cause longer and longer waits and dropped frames feedback due to missed frames.
4. Synchronized logging is a suspected rather than proven cause of 348ms field stalls; eliminates the play/capture thread's direct dependence on slow output, and verifies bounded queues, ordering, overflow diagnostics, and explicit flush/shutdown with artificial blocking log sinks. You can't just turn off logging to mask the problem.

## verify

- Start by adding targeted use cases that can cause the old implementation to fail and retain evidence of failure. Covers 24/25/29.97/30/40/45/50/59.94/60, true variable frame rate and inter-segment changes, stillness, noise/small motion, callback jitter/missing reads and breakpoints. Check the retained real picture, repeated picture, monotonic PTS, actual adjacent interval and bounded delay, not just the counter.
- Build the application and related timing/scheduler/preview/contract/log targets; related settings/presets/QML regression keep existing ID0/1/5 and old migrations, single-process test ≤300 seconds, build concurrency 2 and ≤900 seconds.
- Playback material with real values through the real production engine, covering the adaptation boundaries of no FG, DLSS/VFG and provider FG. Reuse a single running directory, private data-dir/TEMP; existing user configuration, driver and running components remain unchanged.
- The real card can only be used when the device is idle and authorized; user processes cannot be stopped/preempted. Prioritize the playback/synthesis verification that does not rely on the actual card, and then verify the current PS5 screen according to the available conditions. Software submission timing does not pretend to be optical delay; other field graphics card untested items are reported truthfully.
- Final confrontation review: whether the variable frame rate is disguised as a fixed frame rate; whether the software skips the pollution source interval; whether 60 → 30 is infinitely more or less due to heavy anchors; whether the breakpoints retain old generation parameters; whether the asynchronous log introduces unbounded queues, silent log loss, deadlock or exit loss.

## deliver

Locally reviewable source code, launchable test build, verification report and failure/limitation, WORKLOG and final receipt. Unauthorized merge main, push, release, driver change, message sending or shutdown. There is no absolute fault-free guarantee, and the results are defined by true coverage and unverified items.
