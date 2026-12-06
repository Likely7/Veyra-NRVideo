# NVIDIA low-latency enhancement file removal and full-screen troubleshooting

The user requested to remove "On + Enhance" (dictating "High + Enhance") and investigate the 1% low drop in DLSS/VFG after full screen; and then explicitly requested local testing to cover the previous suspension of application construction restrictions. The user has canceled the shutdown and does not shut down the computer.

branch `codex/remove-reflex-boost-fullscreen-20261111`, baseline `0fd8a68`, retain previously unreleased software modifications. working tree `E:/项目/Veyra/worktrees/screen-recording-fix-20261022`. The product is in `E:/项目/Veyra/{reports,logs,tests,tmp}/codex-reflex-fullscreen-20261111`. 

## Implementation scope

- NVIDIA Low Latency only retains the off/on, list and node shared controls. Remove enhanced warning and status copy.
- The old persistent value 2 is moved to normal on (1) to maintain the user's intention to open; invalid values fall back to off. The original preference key and field number remain unchanged. Old UI request 2 is also only interpreted as on.
- Removed in-program Boost enumeration and driver enablement parameters; NVAPI ABI's boost field remains and is fixed to zero. Lifecycle, failed undo and frame generation out-of-band mark retention.
- Full-screen problems are checked based on logs and real hardware tests. No additional changes to frame generation scheduling, frame rate statistics or driver configuration are made. No push/merge to main/release is made.

## User log confirmed fact

Original ZIP SHA256 `c75fe89aaf5b33a1bfeb4c25878d0cc563314abdfe4c2c953f2eea9aac558691`, expand the log to 54,257,419 bytes and 166,658 lines. RTX4070 Ti SUPER, 2.1.5, display about 160Hz.

The original log time is in UTC. 07:06:28.517 (2026-11-12) Before entering the abnormal segment, the average Reflex Sleep value is 0.006ms; when canceling 07:06:52.168, the average value of the previous 716 Sleeps is reported to be 25.964ms and the maximum value is 27.497ms. 07:06:33–51 In the full-screen window, the capture callback was stable at 59.94fps, with an actual commit median of 31fps (30–61), a median VFG GPU batch P95 reading of 1.440ms, and a median Present CPU P95 reading of 0.645ms. Line 156006 of the original log shows that the remaining frame generation period is negative and is not admitted; line 156012 actually commits 30fps. Therefore, it is not just the 1% low display error, and there is no evidence pointing to unstable capture input or GPU frame generation inference running unsatisfactory during this period.

07:07:20.434 When exiting the abnormal full screen, the average Sleep value is 25.802ms, and it returns to about 0.005ms after re-enabling it. There is also a period in the log that lasts for normal full screen and enhanced is turned on. It cannot be deduced that enhanced will definitely cause it and normal turning will not be affected. Why the driver waits for a long time in a specific combination of full screen still needs to be distinguished. original evidence in report `user-evidence.json`(including line number and original text),`segments.json`. 

## Actual measurement records of this machine

The build 6 target passed in 131.9 seconds, and the supplementary translation target passed in 3.2 seconds. The original first round of T911 only showed no signal, and NR was not enabled after being created, and it was clearly not accepted as a real picture or NR combination; the user subsequently connected the signal, explicitly turned on NR when retesting, and checked the true activity status of NR/FG sample by sample.


RTX5070, 320Hz monitor, Windows HDR turned on; automatic display synchronization, Veyra variable refresh turned off, output upper limit turned off. MCS4K-T911 real 4K60 NV12, the measured callback is about 60.000fps; the actual enabled 1080p NR on one layer, DLSS/VFG are both 2X, VFG quality 1 (medium). Other effects and deduplication are turned off; the source game's own framerate is not independently measured. This condition is different from the reporter's RTX4070Ti SUPER, 160Hz, 59.94fps, and cannot replace its field re-inspection.

Use the Patreon beta version of the original EXE for comparison with the old program. `ea6aabbe34e6321a45c093e9cb9d4cd2eddf23c76823264662a6bd2752d88684`;Current EXE `787cf3e8391442322580d026d23988bf08493208fd58fa79058cb12102322464`(2.1.5-reflex-test). The old program was not built with the same submission except for the Boost switch, so the small numerical difference between the two programs is not classified as a gain from this removal; the purpose is to check whether it can be reproduced and whether the off/on switch returns in the new version. Rely on shared read-only files, replace each changed file with a new file, configure independently, no real configuration/driver/runtime library rewriting.

For each combination, press Window → Full Screen → Window, wait 4 seconds each and then sample 12 seconds; UI 1% low means rolling for 10 seconds. The table also calculates the 99th percentile according to the entire Present return interval of the sampling segment, excluding the switch itself. 18 segments, 6 full-screen entries, checking NR/FG activity sample by sample; Computer Use directly sees the real game screen and full-screen screen. Both original and generated frames are included in the submission count, not the physical panel FPS or photon latency measurement.

| combination | Low latency stored value | Full screen submission fps | Interval P99 ms | Converted to 1% low fps |
|---|---:|---:|---:|---:|
| baseline-vfg-signal | 2 | 119.996 | 9.2363 | 108.268 |
| baseline-dlss-signal | 2 | 120.003 | 9.4752 | 105.539 |
| fixed-vfg-signal | 0 | 120.005 | 9.2056 | 108.630 |
| fixed-vfg-signal | 1 | 120.003 | 9.2029 | 108.661 |
| fixed-dlss-signal | 0 | 120.010 | 9.4503 | 105.817 |
| fixed-dlss-signal | 1 | 120.007 | 9.4653 | 105.649 |

This machine has not reproduced the full screen drop to 30. The old boost file can also work normally, but it cannot be guaranteed based on the local results that deleting Boost will cure the reporter's problem; field has determined that the blocking point is Reflex Sleep, but it has not been proven why the driver chooses to wait long in its specific full-screen scenario. No changes to full-screen pacing or statistical algorithms.

## Return and recovery

- MSVC syntax unit 7 passed; complete software QtQuick 199 passed, 0 failed/skipped; contract 301, timing 172, preset 629 passed. Retest after correcting the current directory/runtime library search path, and do not treat the first round of missing DLLs or old temporary tests as evidence of product failure or passing.
- The new driver enablement logs all show boost=false; the injected driver single test covers all startup, stop, and failure recovery calls with boost=0.
- The real application reads the old presentation.nvidiaLowLatency=2 and changes it to 1 and writes it back. The actual list only has off/on; requesting 2 from the bridge layer still only gets 1. Close and restart the same independent configuration and pass again; the two levels and synchronization of the same node control are covered by QtQuick. In the first round, the FG node was not created but the node editor failed to be found. Instead, the actual list was checked, the original failure evidence was retained, and the failure to create an editor was not called a product defect.
- i18n2793 entries, 0 Traditional/English/Japanese missing, 0 placeholder errors; 0 actual translation tests failed. There are no enhancement options left in the product visible code/lexicon, and historical release notes retain the facts at that time.
- The first round of independent qmltestrunner lacked the test-specific type import/Windows file URL, and later used the product Quick test registration and the current temporary source code to be completely executed; the report auxiliary script lacked __main__ protection for the first time, and the relative path error for the first time in the supplementary build has been corrected, without product modification.

Complete segment-by-segment data `reports/codex-reflex-fullscreen-20261111/LIVE.json`, each case has its own JSON, driver start and stop original text and original log; local entrance `E:/项目/Veyra/tests/codex-reflex-fullscreen-20261111/Start Low Latency Removal Test.cmd`. Do not create a new official package, do not main/push/publish, and do not shut down.

Log space sorting: save the original bytes of user ZIP to `E:/项目/Veyra/logs/codex-reflex-fullscreen-20261111/user-input.zip`; The 54MB expansion copy and 10 larger test logs are archived by SHA256 verification first, and then the original expansion file exclusive to this task is deleted. Test the original text in the adjacent`.log.gz`, see mapping`log-archives.json`, the log directory logical bytes decreased by 207.4MiB (unmeasured volume net idle increase). The user's original ZIP, configuration, existing test packages or dependencies have not been deleted. Keep a single bootable test directory. The current EXE and Main.qml/editor/lexicon check the build/source code byte by byte. Main has no diagnostic Loader.
