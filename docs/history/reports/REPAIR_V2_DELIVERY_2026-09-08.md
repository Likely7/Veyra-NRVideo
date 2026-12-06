# Veyra Repair v2 - 2026-09-08 Native Repair Delivery

The three defects and source frame counting doubts confirmed this time have been fixed, and 18 independent and joint software inspections were finally passed; the new context read-only Reviewer approved the scope of this repair. Maintain overall project status `needs_review`, the old Phase field remains unchanged, and does not declare that the actual card/public launch/complete performance acceptance has been completed.

program:`out/build/x64-release/veyra.exe`, or double-click `Veyra.cmd`. 
SHA256: `1DFE9A6A6963A73350B7677392516DFB23E6C208FABF4514388457183DDDA266`. 

## The result of this repair

1. CFR export: No longer directly infer the exact frame rate from the previous two frames, nor blindly believe in avg/r_frame_rate. Only PTS metadata is saved for up to 120 frames to verify candidates with quantized phase intersection; the integer tick frame rate strictly checks grid points. Priority is given to consistent standard nominal rates, followed by consistent standard candidates, and then verification of non-standard nominal rates. After metadata pre-checking, the file is opened from the beginning, the negative starting PTS is retained, and frame-by-frame verification is continued in the output. Short quantization clips cannot prove the only original exact frame rate, candidate selection is clearly documented in the log.
2. Setting failure: Save the complete previousDesc before the transaction, and restore all fields on failure, including enableNvofStandalone. NR switch failure injection proves that NR and NVOF continue to work after rollback. The injection occurs at the application layer and does not pretend to trigger a real driver failure.
3. B5 diagnosis: NVOF initialization/caps/release, DLSSG/SR Create/Evaluate/release and other failures record Error and original return code; success is still Info. Logger supports NVOF status/st and NGX/SEH. The error code is synthesized from the single test verification report content, and no hardware failure is actively caused.
4. Source frame identity: Parameter recalculation retains cachedPacket.sequence and does not increase sourceFrames; the number of graph processing times is increased separately. The actual log has source=31/totalRead=31/graphProcessed=32/cached=true/nvofStandalone=true.
5. The upper limit of the test is changed to **Maximum 300 seconds per call** according to the latest clarification by the user, and the joint entrance pair check passes the remaining time; the historical cumulative time is only reported, not cleared, and is no longer regarded as a stop threshold.

## Build and test

Actual final build:
```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release
```
exit0, 3.9694163 seconds, evidence `logs/repair-v2/r0-20260907/build-review-final.log` / `.json`. Other builds repaired this time are saved in the log/json of build-review-fixes, build-cfr-candidate, and build-cfr-rounding respectively, and the build time is recorded independently.

Actual final union:
```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/repair-v2.ps1 -Root . -MaxRuntimeSeconds 300 -Case all
```
exit0. evidence `logs/repair-v2/joint-a077b89fd39348e4a49f4195c9d4e416/result.json`. This joint test process took **71.0278864 seconds**; the total number of new test processes in this recovery session was **85.8584581 seconds**; the total repair history totaled **346.3985650 seconds** (including failures, not the current upper limit). Each result.json contains the exact command, application/tool hash, real exit code, and stdout/stderr path.

| Case | Entry exit code | Process takes seconds | run-id under logs/repair-v2 |
|---|---:|---:|---|
| contracts | 0 | 0.055 | `d834f505bd2347bb94500b7dedfaa94f` |
| presets | 0 | 0.071 | `04659cc35aa843b380ac0ae46e304f08` |
| shaders | 0 | 0.291 | `593b8038e0114098a6baa9e53c4e8da7` |
| parameters | 0 | 2.390 | `fd39d80d44d64b99be5793cc36a58ced` |
| fg2nr | 0 | 2.848 | `24402784eaa24b0c85e4e39b52fe9996` |
| sr4k | 0 | 5.035 | `9011917db686414eba3e3db4d0b27892` |
| mfg3 | 0 | 3.463 | `5dc7b0521fd14c42a80040f3402a44fd` |
| mfg4 | 0 | 4.117 | `11f8b464b7184cacbde7fc6257bc0ebf` |
| player3 | 0 | 6.756 | `afc9905627fe487792aef79d6b2f4469` |
| settings | 0 | 8.785 | `ec2c8902c9e54d519a09898449a31f26` |
| uicases | 0 | 8.781 | `1c3b0630795e4cba9bcc584c50c470be` |
| rollback | 0 | 8.785 | `d6391221195d4cbaa4d000daa5b2798d` |
| rollbackflow | 0 | 8.785 | `daa66f6c43ec472bb99bf33deace0295` |
| exportaudio | 0 | 2.751 | `c5432f50e744466f8ac171805b6d5b1d` |
| exporthevc | 0 | 2.675 | `5f87a5e8439b482d98eb48d3a144053d` |
| exportmkv | 0 | 2.761 | `bcf6947898c94f3dadb8614cb27cc4e4` |
| exportvfr | 0 | 0.443 | `f872813a9eaf4dffbfb77f485cc67b32` |
| cancel | 0 | 2.237 | `eb33b950acec4454949700aef85cb066` |

The VFR subroutine expects exit1 and refuses to pass the check; the cancel subroutine expects exit3 and the entry verifies that it is a normal cancellation; the non-zero exit code is not disguised as program success.

Intermediate failure retention: 38654a0a8a184b57815d2ba75ff7d58c's MKV export program exit0, but the error output 119960/499 was caught by the packet timestamp check; the decimal frame rate quantization boundary single test of 017154fb30b443a28cd7c222577ef776 failed. Subsequent fixes are made for actual errors; all old failure logs are retained. See REPAIR_PROGRESS for previous test records and historical boundaries.

## Real output and functional boundaries

- 2X: 12 source frames, 11 valid intermediate frames; 3X: 12 source frames, 22 valid intermediate frames; 4X: 12 source frames, 33 valid intermediate frames. Synthetic texture content/position/non-linear mixing check passed; NGX real Create/Evaluate success code 0x1, SEH0, NVOF status 0 (original stdout log of each run). Only the pixel verification probe allows reading back the composite image.
- SR4K: 1920×1080 source/flow, 3840×2160 base/FG/output, 1920×1080 NR. 12 source frames, 11 effectively generated. The 4K input real-time file and native NR additional evidence follow this repair's previous 67ef0bf4657949acb1407d6abbe17445, bd6002fad6b64601a0a27596f7b322f9, not the old Phase gate.
- The final H264+ audio track, HEVC, and quantized MKV exports are all 24 source frames + 69 generated + 3 Hold = 96 encoded frames; 240/1fps, including PTS to check i/240 one by one, and H264 audio case retains 1 AAC. The output sample is 1080p; after the three defects were repaired this time, the 4K video export was not re-run, and it was not recorded in this new actual measurement.
- Final 3X playback with pause/seek control test: 204 source frames, 400 effective generation, lateness P95 1.66ms. The final 4X UI test includes comparison mode suppression generated frame submission: 385 source frames, 1152 generated, processing statistics of about 60.05fps. The actual submission log contains PTS/host/fence, and the physical scanning/photon delay has not been measured. The generated number cannot be regarded as the screen display number.
- **Performance is still limited**: The setting test switched to SR4K during playback and retained 4X. The final statistics were 39.75 source fps and lateness of about 2170ms. This case verifies that the transaction and source are not reopened, and it has not been proven that the combination is 4K60 real-time. NR1080 backfill solves the native NR4K load coupling and will not eliminate 4K SR/FG and resource reconstruction costs; the functional PASS cannot be said to be all combined real-time performance PASS.

GPU query actual measurement, the following is median/p95 milliseconds, non-CPU: 1080 NR+4X color0.043/0.049, NVOF queue interval 1.006/1.118, NR5.958/6.367, residual0.066/0.067, FG subframe 1=1.229/1.421, subframe 2=0.570/0.748, subframe 3=0.566/0.737, FG batch2.414/2.705, blit0.010/0.050. SR4K+NR1080+FG2 synthetic short test: SR2.735/2.826, NR5.909/6.034, FG2.561/2.701. Different stages may include/overlap, and these statistics cannot be simply added up to call end-to-end delay.

## Parameters and B1–B5

| project | Results and limitations |
|---|---|
| B1 Same frame comparison | GPU source/base references are bound to source ID/epoch/revision; internal UI checks for hold, switch, split screen and reference modes pass. The generated frame does not pretend to be the original image at the same time. |
| B2 performance | GPU query is separated from the CPU stage; the latest value, number of submissions/frequency, and unknown items are clear. Physical scanning and photon delays are not measured. |
| B3 default | version1, whitelist, atomic write/bad file protection/CRUD/default check passed; Desired/Applied, complete set of transactions and frozen export settings have been accepted into the product. |
| B4 optical flow | SDK FAST20/MEDIUM10/SLOW5, actual application log; the performance/quality file was previously tested by repair-v2, and the balance file is currently used in combination. 30/50/60 is the content recognition target, not resampling. |
| B5 Diagnosis | bounded64, deduplication, error codes, desensitized preview/copy; the failure level is completed this time; no real GPU removal failure is actively created. |

The parameter experiment item by item Applied revision1–9 and the original setter log can be found in fd39d80d44d64b99be5793cc36a58ced. Pixel changes were observed in synthetic sample intensity, light and shade, structure, style, automatic masking, and total change intensity; although the skin texture/UI correction settings were submitted, the pixels remained unchanged, and the **effect was not confirmed**. Model keys and typed setters continue to use the existing local experimental interface, and there are no new official defaults. The residual darken/brighten/color/luminance is Veyra independent GPU post-processing without modifying the DLL.

## Modify files

This three issue/count fix involves:
- include/veyra/engine/CfrTimeline.h; include/veyra/media/FFmpegDemuxer.h, src/media/FFmpegDemuxer.cpp; include/veyra/source/IFrameSource.h, src/source/MediaFileSource.cpp; src/engine/VideoExportJob.cpp. 
- src/engine/EngineController.cpp; include/veyra/pipeline/EnhanceGraph.h, src/pipeline/EnhanceGraph.cpp; apps/veyra/main.cpp. 
- src/ngx/NvOfSession.cpp, DlssFgBackend.cpp, DlssSrBackend.cpp; src/base/Log.cpp. 
- tests/unit/RepairContractTests.cpp; CMakeLists.txt; scripts/acceptance/repair-v2.ps1. 
- this report, DELIVERY_STATUS, USER_GUIDE, WORKLOG, REPAIR_PROGRESS, loop/STATE/EVIDENCE/JOURNAL.

For the complete implementation modules and changes of R1–R8, see REPAIR_PROGRESS.`logs/repair-v2/final-worktree-status.txt`Save the entire uncommitted working tree list, including changes made by users. The entire list cannot be attributed to this fix.`r0-20260907/before.patch`Preserve initial dirty assets.

## Independent review and next steps

New context Reviewer `review_known_fixes`A read-only review of the final code, 18 joint pieces of evidence, and the applied EXE hash concluded: "This limited fix passed with no remaining blocking findings." It did not modify files, build, run tests, or access the capture card. The read-only Reviewer has previously reviewed other R1–R8 work, and this conclusion will not be extended to the complete original specifications or the old Phase for re-release.

The seven protected-before control plane hashes have not changed (final-protected-check.json); the NR root/staged and addon identities match the fixed values, and the addon is not loaded. git diff --check exit0. Not submitted, pushed, published, uploaded or packaged.

Known not implemented: Real card acceptance of this repair version, actual scan/photon delay, multi-monitor physical DPI, long-term stability, extensive image quality comparison. Proprietary runtime distribution still blocks. The only next step is for the user to use the current EXE for actual card and actual experience acceptance; if SR4K+4X is required to reach 60 source fps, the performance bottleneck of the specific combination must be used as the task acceptance, and the short test of this transaction function should not be pretended to be a performance standard.
