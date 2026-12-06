# Enhanced processing time-consuming panel and application icons

2026-09-12. The user confirms that the main panel displays the algorithm processing time, puts the original additional display delay indicator into the first item of the small triangle details, and uses the provided handle logo. Archive before starting work `7a30b66`, branch `codex/processing-metrics-and-app-icon`. 

## statistical contract

- Main curve, big number: total enhancement processing time, averaged over the last second; the curve is retained for about 30 seconds. For each completed source frame/frame generation batch, a total value is first calculated, and then the average and P95 are calculated.
- Contains the Flow, NR, SR, Residual, and FgBatch GPU timestamp intervals recorded in the same graph; the overlapping intervals are combined to avoid repeated statistics. Exclude interval gaps and do not pretend that the algorithm calculates the time from the earliest start to the latest end.
- FG uses the complete batch, no longer adds Fg1/2/3, and does not divide by the frame generation multiple. The single mean is calculated based on the execution sample; the total is calculated based on the source frame, and the non-execution stage is zero. Therefore, during intermittent frame generation, the sum of the single mean cannot be forced to be strictly equal to the total.
- Excludes input color, final output composition, audio, decoding, CPU wait and render wait. Optical flow timestamps currently encompass cross-queue dependent waits, which are actual measured stage intervals and do not represent only the execution time of the optical flow hardware core. This boundary is stated in the details.
- There is no corresponding timing for the internal FG of XeSS: the main title and footer clearly indicate "excluding XeSS FG", and individual items continue to display unmeasured, not pretending to be a complete enhanced total time.
- Presenter only provides Blit records that cannot be mixed into the average as zero values; full graph records are identified by Color timing. Abnormal/unmeasured intervals are not displayed as zero; old revision/epoch records do not enter the new window; expired samples are displayed as untested.
- Original `EnhancementDelayEstimate` Keep calculations, move only to the first line of details: file shows "Screen Late·Estimated"; capture /PS5 shows "Extra Display Delay·Estimated". The file refers to the audio/media playback clock, and the real-time path refers to the post-decoding resident to reduce the basic overhead; if enhancement is not turned on, the original zero baseline will still be used. It is not the actual measurement of screen scanning, nor is it the total time taken to enhance the GPU.
- No changes to audio synchronization, playback clock, presentation queue or frame skipping strategy.`FILE_OVERLOAD_LATENCY_REPAIR_PLAN_2026-09-12.md` P1/P2 such as mid-prediction frame selection have not yet been implemented, so this display caliber revision cannot be called an overload performance repair.

## icon

User provided `1fb0cbee-feae-49c7-bd1a-2e27ec09f940.png` Scale and convert to `assets/veyra.ico`, including sizes 16/24/32/48/64/128/256, retaining the white background and original composition. ICO is embedded into EXE as an RC resource and has no external image path dependency. The application large/small window icon shares this resource with the brand position on the left side of the professional mode, and resource changes trigger recompilation.

## Modify location

- `EnhancementProcessingTime.h`, `FrameMetrics.h`, `FrameFlowWindow.h`:Associated with GPU interval aggregation.
- `EngineController.cpp`: Log output at the same time `enhancementProcessingMs` and `extraDelayEstimateMs`, two calibers are reserved for investigation.
- `LiveStatusDashboard.h`, `LiveStatusPanel.h`: Main curve, card time-consuming naming, detailed first item and range description.
- `BrandIcon.h`, `AppShell.cpp`, `resource.h`, `version.rc.in`, `CMakeLists.txt`, `assets/veyra.ico`: Program and brand icons.
- `RepairContractTests.cpp`: Verify interval deduplication, batch cost, isolation of irrelevant records, mean/P95, failed samples, etc.

## Verify records

- Build:`cmd /c out\remoteplay\build-extra-delay.cmd`, the first 95 steps build log `logs/processing-metrics-build.log`, the second incremental construction after the brand icon is completed `logs/processing-metrics-final-build.log`, all successful. Compilation retains warnings such as FFmpeg narrowing and no build errors.
- Contract return:`out/remoteplay/product-repair/veyra_repair_contract_tests.exe`, `logs/processing-metrics-contracts.log`: 98 checks / 0 failures (including 8 new items this time).
- 180-second short test of 4K material:`veyra.exe --smoke-seconds 180 --nr --video-sr 2 --fg --smoke-view professional <GTAVI_An_Extended_Look_4K_Native.mp4>`, `logs/processing-metrics-smoke.log`. 5275 frames, 5251 generated frames, failed=false, NR Evaluate count 5275, NVOF5274; real-time NR internal about 1080, 4K input this SR automatically bypasses, does not pretend to be an SR valid test. Background hidden startup, so this group is not validated as visible UI.
- Visible short test of the final build:`veyra.exe --smoke-seconds 100 --nr --video-sr 2 --fg --smoke-view professional logs/ps5-p1-1080p30-long.mp4`, `logs/processing-metrics-visible.log`. 1080 file source → 4K, real-time NR → DLSSG 2X. Feature18 Create and DLSSG Create both result=0x1, seh=0, FG warm-up Evaluate result=0x1. Ended recording 1796 source frames, 1794 generated frames, failed=false; normal EOF after 60 seconds of film length, processedFps=0 at the end of 100 seconds is not running underspeed. Steady-state log example enhancementProcessingMs=11.942, extraDelayEstimateMs=0.343, actual SR P95=2.406ms, the synthetic color bar file test is not called PS5 real machine test.
- Windows Computer Use actually activates Veyra to check: the main panel is about 12.1ms, the four cards are about 1.1/6.1/2.0/2.6ms; the first item "Screen Late·Estimated" after clicking the small triangle is about 0.5ms; the curve continues to update after switching back. The user logo can be seen in the brand position on the upper left. The personal configuration has not been modified (smoke mode).
- Windows Shell ExtractIconExW queries EXE to get a set of icons; ICO contains seven sizes: 16/24/32/48/64/128/256. Resource file 93600 bytes, SHA256 `773E20831B2BD62FBEC80A22C68F24EB6AA49D2DAD16D8A30484142AACE2C026`. 
- Final EXE:`out/remoteplay/product-repair/veyra.exe`, SHA256 `55849CBB28FF3D65AC0BE49FF49617EAD4FDB9B1136E72CE787BB117B57A9B28`. The existing desktop "Veyra PS5 Beta" shortcut points to this path.
- No actual card, PS5 connection, XeSS internal timing or external machine acceptance was performed in this round. There are no new SDK/runtime files added to Git. git diff --check passes (only line end specification prompts).

This round will not be pushed to GitHub, the 0.0.5 version number will not be changed, and Release assets will not be replaced.
