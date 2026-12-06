# Schedule repair implementation and evidence

Date: 2026-09-10. Current status: Built and passed this round of software short testing; FRUC recovery issues and full S3/S4 are still open, and it is not claimed that all performance issues have been resolved.

## Why the old loop blocked, and what the rules are now

old `scripts/loop-gate.ps1 -Gate preflight` still `loop/CONTROL_HASHES.json` The early content within serves as the only baseline. README and AGENTS have been updated with the feature, release policy, so only these two control hashes failed; not a build error, a DLL identity failure, or a missing SDK. AGENTS, README, early Playbook, ACTIVE_DELIVERY_PLAN and gates README have been updated after users explicitly requested that the old system be abandoned: the old Loop, STOP, Phase queue and control hash no longer control the current task. No old hash lists were altered, and no preflight passes were faked.

`delivery.ps1` delete old `loop/STOP` dependencies, and explicitly loads the Utility module that comes with the current PowerShell, and fixes the problem that Windows PowerShell cannot find Get-FileHash after inheriting the module path from PowerShell 7. Playback, graphics, encoding, frames, audio tracks and unchecking are left as is. The product export integrity code has not been modified. Historical test material is still in ignored `loop/local`, path preservation does not mean enabling the old workflow.

## accomplish

1. `FrameFlowWindow` Keep separate ledgers for each session/revision/epoch. Asynchronous tasks hold their own windows, and old completions after setting a switch or Drop cannot be written to the new window. Closed windows still count once, and active windows are aggregated every second.
2. Statistics source frame acceptance/sampling skip, real frame submission, FG candidate/skip before submission/Evaluate/warm up/valid/invalid, real/generated rendering, expiration and cancellation. Each window records the last source sequence, batch and ready/consumer fence. GPU timing and blit filtering for revisions and epochs simultaneously.
3. Efficiently generate FPS and present submission FPS uses the last second event window, pauses display zero, and stop flow will decay. The XeSS SDK generates a single column and does not refer to it as a generated number or screen scan rate that is verified by the application on a frame-by-frame basis.
4. Capture packet.sequence is changed to the sequence number corresponding to the callback, and the read count is still independent; the sequence number gap is visible after the mailbox is overwritten. Capacity is still 1, half-rate's individual statistics are intentionally skipped.
5. Only capture's DLSS FG performs admission before Evaluate. Judgment along the original arrival/PTS timeline; when the last generation timestamp of the entire pair has expired, or the measured prediction in the same window cannot catch up, all FG work for the pair will be skipped. Retains existing 10ms rendering tolerance and does not change SR/NR quality.
6. After skipping, only the internal history of FG will be invalidated. The next execution will be reset/reseed first, and the recovery frame will only output the real picture. NR, SR and motion estimation continue to respect the original historical boundaries; files and exports do not enable admission.
7. `PresentationWorker` The queued cancellation also has a callback count; join before destruction to prevent the local statistics object referenced by the task from being destructed. Obtain the GPU lock before rendering and check the expiration again to avoid submitting when the time expires while waiting for the lock.
8. repair `EnhanceGraph::applySettings` Ratio comparison: A shutdown value of 1 for the interface should correspond to at least 2x the allocated capacity. It turns out that changing the content rhythm after closing FG will be incorrectly rejected. The 60 -> 30 -> 60 regression has been reproduced and fixed.

document:`include/veyra/{diagnostics/FrameMetrics,engine/FrameFlowWindow,engine/LiveFgAdmission,engine/EngineController,engine/PresentationWorker,engine/TimingWindow,engine/VideoPresenter,gfx/CommandSlotRing,pipeline/EnhanceGraph}.h`; `src/{engine/EngineController,gfx/CommandSlotRing,pipeline/EnhanceGraph,source/CaptureCardSource}.cpp`; `apps/veyra/TelemetryWindow.cpp`;corresponds to tests, CMake and `scripts/acceptance/scheduler-short-test.ps1`. 

## homologous overload control

The test actually calls the same product EngineController and real-time PresentationWorker, and uses file playback to simulate real-time scheduling; the physical capture card is not opened, and the playback does not simulate the callback coverage of DirectShow mailbox.

enter:`loop/local/fixed_clips/test_av_1080p.mp4`, SHA256 `7952AD2904C8FED78402BC299EA2A04D1D869663EBCE17BBAC0C297F84FA2A91`. Configuration: 1080p60 -> RTX Video SR quality4 -> Native 3840x2160 NR -> DLSS 4X. The only difference is test-only admission off/on.

| 150 source frame observation points | Old schedule comparison | new admission |
| --- | ---: | ---: |
| FG Evaluate | 450 | 0 |
| Skip before submitting | 0 | 450 |
| Expired after calculation | 444 | 0 |
| Generate frame rendering | 0 | 0 |
| GPU completion rate | 27 fps | 33 fps |
| Real frame Present | 149 | 148 |
| Synthetic playback arrival to Present return P95 | 71.9153 ms | 60.6036 ms |

The last 1--2 batches are canceled by test stop, instead of skipping the real source frames as generated frames. At the end of the old comparison, 1 more source frame was processed, so the closed summary is 151 source frames/453 Evaluate/447 expired; the table fixedly uses the 150 source frame observation points before stopping, and the two sampling moments cannot be mixed.

log:`logs/scheduler-repair-20260910/overload-{baseline,admission}/{engine.log}`, stdout and result JSON are at the same level, recording test EXE hash. The old slot reuse wait after completion is 752 times/4821.273ms, and the new policy is 0 times; this is the observation result of this overload playback, and not all configurations have no CPU wait.

No measured GPU % usage, no external scanout/photon latency measurements, no claim to Magpie equivalent or native 4K NR at 60fps.

## Build and return

All tests are serialized and each session is limited to 290 seconds by a short test script. GPU is native RTX 5070; does not read physical capture card.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release
./scripts/acceptance/scheduler-short-test.ps1 -Name cpu-final -Exe ./out/build/x64-release/veyra_repair_contract_tests.exe
./scripts/acceptance/scheduler-short-test.ps1 -Name worker-final -Exe ./out/build/x64-release/veyra_presentation_worker_tests.exe
./scripts/acceptance/scheduler-short-test.ps1 -Name live-half-final -Exe ./out/build/x64-release/veyra_live_presentation_tests.exe -TestArgs @('loop/local/fixed_clips/test_av_1080p.mp4','logs/scheduler-repair-20260910/live-half-final','--half-rate')
./scripts/acceptance/scheduler-short-test.ps1 -Name live-fruc-verified -Exe ./out/build/x64-release/veyra_live_presentation_tests.exe -TestArgs @('logs/video-sdk-trial-20260909/known-pan15.mp4','logs/scheduler-repair-20260910/live-fruc-verified','--fruc')
./scripts/gates/delivery.ps1 -Root .
```

- Release build exit0, `logs/scheduler-build-20260910-final.log`;The first round of LNK1104 was successful after the application was closed normally because the running EXE was occupied.
- CPU 43 items, worker 12 items PASS; half-rate actual engine 23 items PASS (10.89 seconds), FRUC reserved path 18 items PASS (6.98 seconds).
- `veyra_fg_admission_tests.exe dlss N <1080 clip> <logdir>`, N=2/3/4: Each process 40 real frames, 40 times of NR; skip 8/16/24, Evaluate 32/64/96, recover 2 times, effectively generate 29/58/87, D3D12 debug errors=0; the real output read back is not black, legal PTS. A single time takes about 3-5 seconds. It is not a natural motion quality score.
- `veyra_experimental_backend_tests.exe xess logs/scheduler-repair-20260910/xess-final`: SDK generated=43, debugErrors=0, 2.92 seconds; not AMD real machine or screen scan verification.
- `python scripts/acceptance/ui-window-resize.py out/build/x64-release/veyra.exe loop/local/fixed_clips/test_av_1080p.mp4`: 24 moves, 24 zooms, 4 popup selectors, clean exit, 20.12 seconds;`logs/optimization-goal-20260908/resize-1789042165506228700/result.json`. 
- Combined delivery of 23 PASS items, 47.64 seconds,`logs/delivery/13a7fe7290f643d29c64f6acc8fe8a32/result.json`. Including real NR/NVOF, GBV, native4K, play/pause/seek, PNG/JPEG, NVENC H.264/HEVC, CFR/track/cancel; only capture statistics and XeSS counts will be added in the future, and live and XeSS returns have been rerun respectively.

The actual log of NR CreateFeature is `id=18 result=0x1 (NVSDK_NGX_Result_Success) handle=non-null seh=0`;The above NR Evaluate number comes from actual graph metrics, and the DLSS number comes from actual calls. Fixed NR runtime identity to follow the verified E16BCF15...1FC8E / NVIDIA Valid this time, without replacement files.

## Failure and explicit reservations

### Continuation review and FRUC positioning

After continuing the review in this round, the first batch of command-slot wait statistics in the new window will be completed, as well as the count of output cancellation when file playback is paused/seek/compared. The short test script adds FRUC worker SHA256 and independent running log directory; previously, JSON only recorded the main test EXE, and the EXE hash did not change after the worker was built separately. It cannot be inferred that the worker has not changed.

`--reset-pixels` Failed to reproduce on current baseline. Added translation matching diagnosis for failed output: the first pair of incorrect outputs corresponds to the previous real frame, and the second pair usually corresponds to the previous pair of interpolation results (relative to the current input is -12px, the correct target is -4px). Therefore, there is evidence of reading old output, and it cannot simply be said that the optical flow estimation is inaccurate.

Verified by independent experiments: relative time starting point after FRUC reconstruction, only first frame upload waiting, all input upload waiting, D3D11 Wait/Signal/Flush, CUDA legacy-stream completion signal, official `cuCtxRecordEvent` + GPU semaphore, independently complete fence, persistence parameters, and D3D11 output texture and then copy the shared texture. All the above candidates failed the reset pixel check and have been removed; the Backend/Worker/Protocol was finally the same as before this round.

Diagnostic `cuCtxSynchronize` Added D3D11 completion notification version that passes pixel checks for all 6 reset epochs (`fruc-reset-cuda-sync`, 5.54 seconds). This is a clue to a sync/visibility issue, and the exact missing resource handover cannot yet be determined; this sync version is not in production and does not introduce frame-by-frame CPU GPU waits. The resource mapping, actual completion and cache visibility of CUDA/D3D11 interop should be checked in the future, and the fix cannot be claimed again based on API success or event arrival.

The evidence is located `logs/scheduler-repair-20260910/fruc-reset-*.{stdout.log,result.json}`;Corresponds to the same directory as the build log. The initial output bridge texture Register returns 3. After adding the shared flag, it can be initialized but the pixel still fails. Official API basis:<https://docs.nvidia.com/cuda/cuda-driver-api/group__CUDA__CTX.html>, only refer to the documentation, and do not add or replace SDK/runtime.

final review build `scheduler-reviewed-build.log` exit0; `cpu-reviewed` 43 items,`worker-reviewed` 12 items,`live-half-reviewed` 23 items (8.42 seconds),`live-fruc-reviewed` 18 items (7.02 seconds) passed. joint short test `delivery-reviewed` The 23 function checks passed, but the result was that the Get-FileHash was missing, resulting in the overall exit1 (44.74 seconds, run `52145ee98a0140b799749c8c3792f106`), keep the failure record and rerun completely after loading the corrected module.

After correction `delivery-reviewed-fixed` exit0, all 23 items passed, external timing is 42.78 seconds (gate internal 42.43 seconds);`logs/delivery/ac24ad4a2e1e4169a171fda66e4b7e84/result.json`. Corresponds to the final product EXE SHA256 `429C5600E2A4ABF8D72B83B0F658B3190FE5397FE9A11256946B924CABA560F4`. `git diff --check` Passed; no runtime, SDK, EXE, DLL, LIB, model or test media found in Git tracking/pending scope. The real card has not been implemented yet.

- `live-half` The first two failed due to wrong magnification comparison after turning off FG; after repair `live-half-fixed` / `live-half-final` All passed. The original failure log is retained.
- `admission-fruc4` When using the ordinary test piece, the API/resource call is successful, but valid=0, test exit1; clear movement `known-pan15.mp4` Get valid=87. Duplicate frames are not counted as valid generation.
- `live-fruc-final` After trying to enable product FRUC admission, 73 out of 90 candidates were skipped, 17 were all used for preheating, and no effective generation was produced; the reason was that the worker was restarted each time, causing it to be late again. The product entrance has been removed FRUC admission,`live-fruc-retained` / `live-fruc-verified` All passed.
- FRUC has reset-pixels failure still unresolved. The original worker is ultimately retained, with no claims of pixel quality or lightweight reset passed.
- S3 single-threaded GPU owner state machine, further coalesce of true source frames, full reset time-consuming decomposition, fixed-capacity frame-by-frame diagnostic loop, and S4 extra commit merging have not yet been implemented. Dual-threaded mutex GPU access, capacity 2 render queue, and 6-slot ring retained; no unbounded queue, full-frame CPU readback, or per-pass fence wait added this time around.
- The next task: first use FRUC reset pixels and timestamps to reproduce the positioning recovery chain, and then decide on lightweight reseed and admission; the performance of the actual card is observed by the user, and this playback is prohibited to replace the acceptance of the actual card.

Not pushed, not released, not packaged runtime, no SDK/binary/test media submitted. The current executable file is `out/build/x64-release/veyra.exe`;use `Veyra.cmd` start up.
