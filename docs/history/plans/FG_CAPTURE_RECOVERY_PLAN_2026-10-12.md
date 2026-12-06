# Log 50: capture frame generation error reset repair

2026-10-12. Current user authorization "try repair", starting point main a167831, isolation branch codex/fg-capture-recovery-20261012. Main/The existing tree will not be modified, and no release package will be pushed or produced.

## evidence and boundaries

Original log SHA256 cf2ea29a124385e62bf65858c89ff6b449303aebe4f17d01087988dfca706e55; diagnostics and minimal production code are reproduced in E:/项目/Veyra/reports/log50-fg-diagnosis-20261012. Elgato4KPro negotiates 60Hz, callback is about 59.94, common sample PTS/duration is 20.833ms, and short increments of 1ms appear periodically. SceneCadenceAnalyzer uses this single frame increment as the baseline for the next frame, and the next normal interval is misjudged as a breakpoint. 726 out of 733 scene boundaries have cadenceBreak=true. This is a confirmed software defect; the external conditions that cause the drive clock to change are undetermined.

The logs also show negative frame generation deadlines and Present CPU blocking, as well as CreateSwapChainForHwnd/ResizeBuffers failures after switching. Currently main already contains 108cbaa swap chain reuse, failed resize retains the old buffer; do real object/pixel regression first, do not blame an overlay based on the module name, and do not repeatedly introduce unverified window replacement.

## implement

1. Archive the status of 64 old working trees/515 uncommitted files and SHA, main incremental Git bundle, and establish an independent working tree. The original logs and all existing packages/runtime libraries remain intact.
2. Change the single previous interval baseline to a robust baseline with a fixed small window. Short anomalies cannot contaminate the next frame; do not change the source PTS/sample duration, do not delete the real picture, and do not hard lock 60Hz. Retain sourceStep frame skipping normalization, real large intervals, repeated frames, lens cutting, and explicit reset semantics. First confirm the new regression failure on the old code and then fix it.
3. The same production library is used for continuous timing playback and actual GPU frame generation verification; the real regression of DLSS/VFG switching to hold external COM references and continue drawing after resize failure is added. If a new root cause is discovered, only the smallest contact with evidence is added without increasing the priority, relaxing the frame generation deadline, or increasing the queuing mask problem.
4. Build current dependency closures and applications, run scene/capture timing/presentation regression and user GTA video directional regression; verify the original, write REPORT/WORKLOG, and archive the verified source code. field Elgato/5070Ti/120Hz still needs to be retested by the user, and we cannot promise to restore the fixed 120fps.

## Output and verification

Product unified E:/项目/Veyra/{archives,build,tests,logs,tmp,reports}/fg-capture-recovery-20261012. Build a reusable immutable cache and clearly record the actual reprogrammed objects. You cannot pretend to be clean. Test each process ≤300 seconds, build ≤900 seconds; the GUI does not increase the timer and does not change the 33ms statistics/250ms status rhythm. No proprietary runtime/SDK/model is entered into Git, and the real configuration is not modified. Failure receipts will be retained, and the income will only be reported based on the actual comparison of this round.
