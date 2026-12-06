# 2.0.4-fix2 repair and acceptance record

Started on 2026-10-06, recorded completed on 2026-10-07 (Asia/Taipei). Local candidate, not merged into main, not publicly released. starting point main `578d63c3a0143429b306e26eeb89137473b4d99f`, working tree `E:/项目/Veyra/worktrees/stability-export-priority-20261006`, branch `codex/stability-export-priority-20261006`. Contains PR19/20 and fix1 that have been merged into this starting point.

## Confirmed issues and fixes

- **Frame generation entry error**: The general "Add frame generation" is judged by the currently selected DLSS capability. When the NVIDIA runtime library is missing, FSR/XeSS will be disabled even if it is available. The original AMD package actually reproduces this missing component condition on the native RTX5070: DLSS disabled, FSR/XeSS available, general items disabled, and the addition returns failed; this is not a simulated AMD real card. Release candidate general items are judged by all available backends; AMD/Intel new configurations default FSR. When restoring lists, inactive node modes and presets, old unavailable DLSS/VFG are selected to be migrated first to FSR 2X, followed by XeSS; remain enabled, already available manual XeSS/FSR4/VFG or NVIDIA DLSS are not overwritten and the migration is persisted. The respective hardware limitations of the backends are maintained.
- **FSR export mistakenly replaced DLSS**:`VideoExportJob.cpp` Forcibly change the cross-vendor frame generation to DLSS, and then use NVIDIA-only export check to reject AMD.`git blame` Show replacement statements from `6c70eb2b`(09-16), FSR expanded matching from `4fbc2b02`(10-01), all earlier than 2.0.3. This problem cannot be blamed on the newly released PR19/20. Now FSR 3.1/FSR 4 uses the frame generation texture of the existing shared image to send to the encoder, retaining the backend and magnification, without creating a new player/export loop. Device/provider checks for FSR 4 ML are not bypassed.
- **XeSS Export Boundary**: Currently integrated XeSS manages Present and does not expose encodeable frame generation textures. Both the interface and the worker process clearly prompt to choose FSR, DLSS or VFG, and the number of encoded frames is 0 when rejected; no more silent changes to DLSS. XeSS video frame generation export is not implemented this time.
- **AMD NR's 4K export is invalid**: The old code uses the source size to determine the model budget, and the offline planner forces NR to native. Global/per-layer settings are now frozen, fixed execution plans and work processes are consistent: AMD lmxxf video export uses up to internal 1080p, retaining the original work/output size for residual synthesis and encoding; native model budget checks are still there. NVIDIA NR export continues to be native, and the original size budget contract for image export is not expanded. The interface description differentiates between videos and pictures.
- **Display synchronization**: Both 2.0.3 and Auto released 2.0.4 are running `Present(0,0)`;There is no evidence that this sign difference caused the old and new rip to return. This time, Auto is explicitly changed to synchronous display (`Present(1,0)`), the window is consistent with the borderless full screen; manually allowing tearing still goes `Present(0,ALLOW_TEARING)`. The original strategy of queue depth 1 during synchronization is retained and the queue is not increased. Added actual Present parameter log after swap chain/sync switch. The submission frame rate is limited by the screen refresh rate, and the software submission rate cannot be called the physical display frame rate. The tearing/motion reconstruction artifact of user fields has not been directly reproduced.
- **GPU Priority**: Avoid repeatedly writing to the scheduling API when querying that the requested file has taken effect, and retain the user's default real-time file and manual selection. Only this process is modified, and the driver, global system settings, or other processes are not modified. This item has not been proven to increase speed through actual testing, and optimization benefits are not included.

Synchronization instructions based on [Microsoft Present Interface](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-present) Swap chain recommendations with [NVIDIA](https://developer.nvidia.com/blog/advanced-api-performance-swap-chains/). Swapchain mode, compositor, and driver settings affect the actual display path; this test validates API, pixels, and lifecycle, and does not measure panel scans or end-to-end latency.

## Early performance comparison (history, subsequent targeted fixes have been completed)

Native RTX5070, driver 616.56. Same M2 4K60 video, SHA256 `19482f441ee53f8ed35b2b95da343b18d2fce5764181aefb45bb4c32c46fa943`;Same NVIDIA original NR 310.8.0.0, SHA256 `e16bcf15e16e13f527491cdf7845b2fe6521a738d8f7c9c721866a8496e1fc8e`. Single layer internal 1080p, style 0, model strength 1, total change 1, automatic picture control/anti-flicker/time domain off, SR/FG/HDR/color correction off, hardware decoding automatic, window 1280×800, sound mute. The user did not give all the image quality switches for the old test, the above are explicit control conditions.

Normal playback of 35–40 seconds per round, serial, no contention/stress load. The milliseconds in the table are the **median one second average GPU reading**, not frame-by-frame P95, not screen latency. Priority values come from D3DKMT queries. Qt active is an interface record; the external foregroundOwned query is inconsistent with Qt state and cannot be promoted as evidence of a fully controlled Windows foreground. Graphics card clock and other system activity are not locked, logs detect NVIDIA Overlay injection, user overlay is not modified/turned off.

| Measurement records | Request GPU gear | NR ms | Qt active/observation | Submit Median FPS |
|---|---|---:|---:|---:|
| released203-normal | ordinary | 5.976 | 33/33 | 60 |
| released204-normal | ordinary | 6.826 | 5/31 | 60 |
| released203-normal-explicit | Normal, set explicitly once in diagnosis | 6.475 | 27/27 | 60 |
| released204-normal-focused | ordinary | 6.417 | 25/25 | 60 |
| released203-normal-focused | ordinary | 6.294 | 25/25 | 60 |
| candidate-normal-first | Normal, intermediate build that has not been changed to Auto | 6.730 | 25/26 | 60 |
| released204-high-focused | high | 6.422 | 13/26 | 60 |
| fix2-normal-final | Normal, Auto sync | 6.932 | 26/26 | 60 |
| released203-bracket-final | ordinary | 6.472 | 27/27 | 60 |
| fix2-tearing-control | Normal, tearing allowed | 6.803 | 26/26 | 60 |

The difference between the first pair of foreground states is significant and the algorithm fallback cannot be asserted by its ~14% difference. The difference in the same early comparison of Qt active is about 2%; the final round old version 6.472 vs the candidate 6.932 is a difference of **7.12%**. The two rounds of candidate synchronization/allowed tearing differ by about **1.90%**, so synchronization behavior cannot explain the entire difference. Single rounds and system state fluctuations aren't enough to determine cause and effect, but they also don't eliminate about 7% of suspicion or treat higher priority as a fix. At this stage, the normal file is about 6.9ms, 60FPS, and there are about 7% performance doubts in the closed loop. The user subsequently requested to repair it first and then seal the package. The following retains the current evidence and does not serve as a final performance conclusion.

Original release package EXE: 2.0.3 `998d42617e0455523b6f39741ec82206c4685f043794a5235c2853f8c5a98154`; 2.0.4 `d01329aa6d9fbd6ac2d1eee294782f4cb9d233490595ed2e3e1a9ea12c16b2d6`. Candidate EXE at this stage `21e8e89c37d36f2cc43e7c619382185459ba36f76edefd602666050d6a20285b`, has been archived; in the end, AMD chose to build by default as `65fc23e33598d7efd77ea50ba8062a89beaacb29eb14369ffc78d03563312626`,QML then fixes the statistics animation separately. Intermediate builds and all failed/invalid controls are retained and the best round is not picked to pass off as fixed income.

## 2.0.3 Default Priority and Final Closure of User GTA VI Materials

Check the original version first, then test: v2.0.3 `385a341b` The source code does not have a GPU scheduling priority setter, and the D3D12 queue is explicitly NORMAL. Original release EXE only reads with D3DKMTGetProcessSchedulingPriorityClass:`released203-normal`, `released203-normal-focused`, `released203-bracket-final` A total of 135 times, the returns are all `0x0`, class **2 = Normal**. There is no enforced priority for legacy versions. Enumeration based on [Microsoft D3DKMT priority class](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dkmthk/ne-d3dkmt_schedulingpriorityclass). Therefore, the gap cannot be explained by "2.0.3 is inherently high-end".

User specified `E:/Ai/Knowledge/Xiao Qijie/GTAVI_An_Extended_Look_4K_Native.mp4`: 3840×2160, **30fps**, H.264/BT.709 SDR, SHA256 `93db61292353f19aaf6bfa2fbd3a094d1140300785ab2d93b0c06aa7881f8b3f`. Keep the above original NR, internal 1080p single layer, total change 1/style 0, picture control/time domain off and other control conditions; in the end still use GPU D3D12 interface, DIRECT map queue, Auto synchronization and **actual ordinary class 2**. No software interface cut, no increased priority, no reduced NR work.

Checking sequence and counter-evidence: 5.94ms of the initial old version vs 6.87ms of the new version; still about 7.02ms when display synchronization is turned off; still about 6.97ms when the current engine is replaced with the complete old QML layout; only about 5.97ms when using the normal OBS software interface. The independent COMPUTE queue is about 6.47ms, the D3D11 UI is about 6.81ms, and the basic render loop is about 6.38ms. These are not final solutions. When reduced motion is actually enabled, the NR is about 6.10ms and the UI is about 33 times/second. This locks the gap into GPU competition for continuous animation of the interface; it cannot be said that the NR model itself is more computational.

Fixed the interpolation of continuous statistics: performance rings, list GPU bars and node statistics bars use bounded 33ms updates to maintain real values and interactive effects; bar widths are updated in pixels and rings are updated with visible precision to avoid constant redrawing of invisible tiny jitters. Keep the original page/bar entrance animation, and stop continuous interpolation when hiding, pausing or reduced motion. Advance internal trajectories when new targets arrive but don't draw them immediately, neither commit to screen 320Hz nor starve animations from fast readouts. Qt's default animation follows the display refresh rate mechanism, see [Qt 6.8 scene graph](https://doc.qt.io/qt-6.8/qtquick-visualcanvas-scenegraph.html). This is a fix for UI update policy that does not change capture/playback/export framerates.

| final/reverse verification | NR ms (median averaged over one second) | Median UI submissions/second | Video submission FPS |
|---|---:|---:|---:|
| gta-meter-final-c3 (final QML) | 6.274 | 37 | 30 |
| gta-ui-reversal-d1 (same as EXE, only restores uncorrected statistics animation) | 6.964 | 320 | 30 |
| gta-meter-final-c4 (final QML) | 6.559 | 35 | 30 |
| gta-old-bracket-a5 (original 2.0.3) | 6.559 | 20 | 30 |
| m2-meter-final-e1 (original 4K60 control material, final QML) | 6.590 | 61 | 60 |
| m2-old-final-e2 (original 2.0.3, same as 4K60) | 6.633 | 19 | 60 |

GTA's adjacent old/new difference of **+0.009%** and M2's difference of **−0.638%** are no longer around 7% apart; this is not a claim that all settings perform exactly the same. GTA and EXE reversely restore the old statistics animation and then degrade, repairing the NR interval reduction of adjacent comparisons by **5.80%** and the UI submission reduction by **89.06%**. These numbers are native/material/setting specific, UI submission reduction does not equate to screen latency reduction.

All tabulated steady-state API queries are `0x0/class 2`, GTA d1/c4/a5 are all Qt active samples, external foregroundOwned steady state 0; the two rounds of M2 are also recorded separately. The early window status is different from the subsequent system load. The earliest old version of 5.94ms cannot be directly compared with the subsequent 6.56ms to declare degradation or to select the best round to calculate profits. Clocks, overlays, and other applications are not locked, and original fluctuations/failures are all retained; causal judgment relies on the same EXE's UI reverse switching to match the old and new adjacently. Check receipt:`logs/.../performance-final-comparison.json`, each round `result/samples/meters/raw-timing/player.log`. 

Final QML: ProPage SHA `0bac8660a1925740073d6736d7f48a3d72a7e629fe3eac9d30cdc4fe5be46404`, NodePage `03dfc117b57231178ecc86610a6c6fbcdfb917aa5fbd033686470e0ebef10228`, VTelemetryValue `deae7c8c0902e64441b6d69407eb1099d95d9928a3db6fdc7232c13fe006bec2`. In the end, the software UI/COMPUTE/D3D11/basic mandatory parameters in diagnosis were not retained, and the HDR/NR picture control/capability caching function was not rolled back.

## Build and real-life verification

Log root directory `E:/项目/Veyra/logs/stability-export-priority-20261006`, the test root directory has the same name `tests`, built on `build/.../standard`. The actual running command is subject to the script parameters and the corresponding JSON/console receipt; Python is `C:/Users/123/AppData/Local/Programs/Python/Python311/python.exe -B`. 

| command/record | Verify content | result |
|---|---|---|
| stability-export-priority-build.py build-final-product ... | The engine is repaired and built in the previous stage, and the existing patched FFmpeg, Qt/libass, and streaming dependencies are | Passed, archived EXE 21e8e89c...; subsequent engine remains unchanged |
| build-fg-final / build-export-test-final | New test end goal | Passed; testing changes only |
| build-amd-default-final / build-telemetry-tests | AMD default selections and real Qt component test targets | Passed; final EXE 65fc23e3... |
| gui-amd-default-old-second / gui-amd-default-migrate / gui-amd-xess-keep / gui-nvidia-dlss-keep | Original invalid DLSS recovery issue, list/inactive node migration, manual XeSS restart retention, NVIDIA DLSS 6X retention | Passed; missing component actual test, not fake AMD identity |
| telemetry-second | High frequency readings still advance and draw is bounded, reverse target convergence, hide/turn off animation/zero duration stop | 6 passed |
| gui-telemetry-lifecycle | true NR play, pause/resume, window/full screen/return, seek, node NR wire execution, list resume, reduced motion, stop/full NGX release | Passed, RTX5070/normal priority |
| gui-fsr-final NVIDIA export | Final EXE/QML, 4K60 FSR2X windowed/fullscreen/back and actual H.264 export | Pass, 60 source + 59 spawn + 1 hold = 120; 1280×720/60fps |
| gui-fsr-final-timestamps.json | Final GUI export with full ffmpeg -xerror decoding and frame-by-frame PTS | Pass, 120 frames, 0–1.983333 seconds, strictly 60fps |
| stability-export-priority-tests.py units-final units / units-amd-default units | Effect chain 264, repair contract 246→258, preset 482, ability 56, presentation timing 78, i18n | 0 failed |
| gui-amd-before AMD before / gui-amd-after-fixed AMD catalog | Release package real entry error and repair selection, Chain+FG+Flow list preset | Old bug reappears; fix passed |
| gui-fsr-export-second NVIDIA export | 4K60 input FSR2X window/full screen/back window, real UI export | 120 submitted FPS; 60 source frames of 720p30 encoded to 120 frames |
| gui-fsr-restore NVIDIA restore | Restart restores FSR, Override, Enabled Status, List Presets and Flow | Pass |
| fsr-no-sr-final fsr-export | True FSR without NR/SR→D3D12 NVENC H.264 | 60 source +59 generate +1 hold=120 encode, 1280×720 |
| fsr-sr-nr-first fsr-sr-nr | FSR SR→NVIDIA original native NR→FSR FG→H.264 | 120 encoding, 2560×1440 |
| fsr-hevc-final fsr-sr-nr-hevc | Same chain HEVC | 120 encoding, 2560×1440 |
| nr-native-stack-final field-stack-hevc | Separate two layers of original NR, frozen chain with different preview size/old summary fields | 60 encoding, native 1280×720; parameters/chain are consistent |
| export-timestamps.json | All frame decoding and PTS checking of four real export files | 120 frames, 0–1.983333 seconds, strictly 60fps, file duration 2 seconds |
| xess-reject-final reject-xess | Unexposed texture backend rejected | Clear XeSS reasons, 0 encoding, no final output, no backend replacement |
| amd-4k-final graph | True shared GPU graph, identity provider; 1/2/4 layers, time domain/reset, plus 4K output/internal 1080p | 10 cases, 0 failures; 4K 1/2 layer RGB maximum error 0, actual evaluate 3/6 times |
| display-third display-sync | Window/borderless full screen×low latency switch×Auto/Vsync/Tearing | 12 examples, actual sync/flags/pixels are correct, D3D12 is wrong 0 |
| fg-pixels-second presentation | Actual DLSS 4X/6X/4X, resize/reset, independent rendering queue, skip original frame waiting when generating frames, double buffer multiplexing | 114/190/114 generated frames, max RGB error 0, D3D12 error 0 |
| stability-export-priority-cold.py cold-loader-paths | AMD/NVIDIA two packages of new profiles, Windows-only PATH, actual loader module path | All passed; 26 Qt/FFmpeg modules each came from this package |

This round does not run and only supports old Win32 `scripts/gates/delivery.ps1`, using the actual QML entry and targeted validation above. ≤300 seconds per test process, ≤900 seconds for build. This table does not count historical acceptance as passing this round. The PR19 HDR field/curve and OBS fix1 source code have not been changed; it does not claim that the physical HDR, capture device or AMD encoding has been accepted based on this.

## Failure logging and adversarial checks

- telemetry-final: A quick reading test revealed that the interpolation target may stall when arriving at the same time as the tick; the fix was to update the internal trajectory and only publish the value at the tick, telemetry-second 6/6 passed. Testing was not relaxed to cover up real defects.
- perf-ui-software-new: only forces Qt backend without taking the product OBS option, and the transparent window reports UpdateLayeredWindowIndirect; this round of FAIL does not count for speed improvement. Then using the real OBS option, gta-new-software-b4 passed. gta-new-reduced-b7 only writes the preference fields that have not been consumed by the facade, and does not actually turn off the dynamic effect; fill in the actual setters and configuration logs, and gta-new-reduced-b9 correctly verifies.
- gui-amd-default-old: Turn off FG's public magnification getter to return 1, and the fixture mistakenly requires a memory magnification of 6; correct only this expectation, and replace old-second, retaining the old failure.
- build-second: The new AMD 4K test block is mistakenly placed before the reference variable declaration, C2065; build-third passes after adjusting the test block order.
- display-first: Tests releasing the presenter when the native shared queue is not drained, resulting in deleted resources and DEVICE_HUNG. The corresponding path of the official engine has been drained; the correction test is executed according to the official life cycle. display-second mistakenly regards the cumulative number of submissions as a single instance count; it changes it to the difference between before and after. Final 12-case and production GPU standalone rendering tests were error-free. The original error is not considered the root cause of user failure.
- gui-amd-after / gui-fsr-export: The fixture first selects only Chain but asserts that FG/Flow is restored, and repeatedly adds the existing singleton FG; it passes after being corrected according to the real selection range 21 (Chain+FG+Flow) and the existing list.
- fg-pixels-final: The fixture passes the old runtime_local/nvidia configuration path that does not exist in the package, and the NGX configuration is missing; use the actual runtime/experimental instead, keep the error log, and finally the real FG passes.
- The first fsr-export fixture uses the substring sr to match fsr, which actually contains SR; this round is retained as QHD export evidence, and is revised to -sr. After matching, a new success check without SR is added, which does not pretend to be a previous test.
- cold-stage: The psutil mapped section path records the previous hard link alias, causing NVIDIA source misjudgment. Use the loader path of the same self-owned process EnumProcessModulesEx/GetModuleFileNameExW to review, and the two packages come from its own directory. Packages/DLLs have not been modified to cater for testing.
- Added instance upper limit check before freezing to prevent normalization from covering up bad transactions; NVIDIA native, AMD model budget, each layer strength/style, backend/magnification, old persistent version, production non-readback pixels and bounded queues were reviewed separately.

## Delivery and unverified items

Complete AMD/NVIDIA portable package and corresponding application source code:`E:/项目/Veyra/test-packages/stability-export-priority-20261006`,file name `Veyra-2.0.4-fix2-{AMD,NVIDIA}-win64-portable.zip` and `Veyra-2.0.4-fix2-source.zip`. packet receipt `DELIVERY.json` Record the final source code submission, EXE/ZIP SHA and file-by-file verification; only if the receipt exists and passes, the compression package is completed.

All use fix1 approved running components, AMD/NVIDIA 694/215 item-by-file identity preservation respectively. The corresponding dependency sources of patched FFmpeg and libass/Qt continue to use the fixed SHA of released 2.0.4 `4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9`, do not submit runtime/SDK/model to source code, do not modify any proprietary DLL. The 25 work trees and 14 release files that have been sealed since the start of construction will continue to be verified by this round of control, and main/tag/Release remains unchanged.

**Still unverified/unfinished**: High-resolution offline inference of real AMD HIP with AMD Media Foundation encoding, FSR4 ML real-card export, actual tearing/VRR/overlays on user monitors, stability across all sources/settings, and performance and long-term stability across all settings/multi-application loads. About 7% of the above doubts have been closed by GTA/M2 matching and the same EXE reverse UI comparison. The user's previous RX9000 NR available feedback is retained and cannot be extended to the point where this export has passed. Please unzip and test in the new directory, and do not mix and install old runtime libraries; there are still clear restrictions on AMD image over budget and XeSS FG export. Local candidates are used for retesting, and do not claim that all hardware/field feedback has been cured, nor do they replace the public Release.

### Final local packet receipt

The product source code is submitted as **4c917aa00419d321a3379fb064b72022ac0e11b2**, and the final EXE is consistent with the above.`evidence.py freeze` Freeze 477 product inputs and 83 receipts, distinguishing archive engine testing from final AMD setup/QML testing.`package.py refresh/finalize` Two packages of 2051/1602 files, 694/215 raw run component bytes, all ZIP CRCs and payload-by-load SHA passed; no native configuration, test media, SDK or development binaries were mixed into the source/user package.

| final document | byte | SHA256 |
|---|---:|---|
| Veyra-2.0.4-fix2-AMD-win64-portable.zip | 355210175 | 7be76af01f022dd79039d4db04a5e45911cf884312df83d531dc7319e3d521e2 |
| Veyra-2.0.4-fix2-NVIDIA-win64-portable.zip | 714233409 | 8b6539870073d06705605b5d429c42776921f9f35b7ff0b7ee3a7b8ec694f506 |
| Veyra-2.0.4-fix2-source.zip | 70093518 | 8619f8285661223ad18e14d5fa0d4f9d5f396727b1e5040a3fcda6d56944ab99 |

`cold.py cold-final-zip --zip` Newly decompress the two final ZIPs, and check the manifest, Windows-only PATH, and isolation profile startup file by file: AMD 7.062 seconds/NVIDIA 6.766 seconds exit0, each of 26 actual loader Qt/FFmpeg modules comes from their respective decompression directories, and there is no QML/ERROR exception. This is a basic boot verification of the two portable packages on the RTX5070, not AMD inference/coding acceptance.

`evidence.py close` Then check the final EXE, 477 source inputs, 83 receipts, all QML in the package, all product inputs in the source ZIP and the incremental Git bundle to pass.`repair-final.bundle` verified, source submission 4c917aa, premise 578d63c. The final document is then submitted separately without changing the archived product source code/ZIP; the local working branch is retained and is not merged into main, pushed or released. The actual receipt is located in this round `DELIVERY.json`, `logs/cold-final-zip.json`, `logs/final-check.json`. 

Before cleaning up 48 self-owned repeated test apps, the actual test QML/worker logs/manifest and different EXEs are archived, and the original logs/pixels/export/profile/identity fixture are retained; receipts`cleanup.json`. Added runtime/cold start decompression copy cleanup to be automatically approved for`blocked by policy`Rejected, not executed, these copies are temporarily retained, and the complete package and verification are not affected; details`cleanup-extra-blocked.json`. 
