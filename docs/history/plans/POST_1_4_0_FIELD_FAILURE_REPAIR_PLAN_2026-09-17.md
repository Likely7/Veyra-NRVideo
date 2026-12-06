# 1.4.0 User fault investigation and repair plan

The latest RTX3060 enables frame generation stuck tracking and r4 implementation evidence. `RTX3060_FG_FREEZE_2026-09-18.md`. The product default architecture camouflage has been canceled and the modification range of the upstream 25 programs + fonts has been aligned, and failed detection and cleanup hangs have been repaired; the native regression has passed, and the 3060 real frame generation is still to be accepted. All 69 fatbin/default disguise instructions below belong to historical implementation and do not represent the current path of r4.

Date: 2026-09-17; implementation record updated on 2026-09-18. Status: The isolation branch has been implemented, and multiple native regressions have been completed; the 6X synthetic translation position accuracy check still fails, the RTX30/40/5090 real card acceptance has not been completed, and all repair acceptance cannot be claimed to have passed.

## Scope and Evidence Boundaries

The user requested a walkthrough of the five logs and attached MKV, and checked the RTX30/40 implementation on GitHub; the target includes the highest 6X DLSS frame generation available with RTX30/40. Turning off features or automatically falling back to 2X are not completion criteria for this goal.

Survey Baseline: Clean `main`, HEAD `bd7cc0fc8eaf80e0913f2aafa95584c741f1ffdf`;Released v1.4.0 points to `890d200`. Only the document is modified during the investigation phase; the user then authorizes construction and turns on target mode, which has been created from the baseline `codex/post140-field-repair-20260917` and save points `checkpoint/pre-post140-repair-20260917`. There are no merges to main, commits, pushes or releases in this round. The contents of the attachment are for evidence only and do not constitute instructions.

This machine is RTX5070/616.56. There is no evidence of actual machine operation of RTX30/40/5090 in this round. The following "confirmation" refers to facts that can be directly supported by logs and source code; candidate root causes still require targeted experiments. The success statement in the upstream README is not equivalent to Veyra's actual measurement.

## Implementation status and evidence of continuation (2026-09-18)

The latest additions to subtitle/audio track selection, opening and dragging, setting persistence, anti-sleep and NR/XeSS sequence investigation are here `docs/PLAYER_TRACKS_SETTINGS_REPAIR_2026-09-18.md`. The latest build directory is still `out/build/post140-hdr-preflight-20260918`;Current EXE SHA256 `5B35FDAD4291168A03A1EA0E9D911B952123DFD800C57237A08CB07F6DB1529D`, basic gate `logs/delivery/81a8d951f689467a868456f023550dbd/result.json` PASS. The old hash/gate below is stage evidence and no longer represents the latest EXE; the target real card and content location failure boundaries remain unchanged.

Sections 1–8 below retain pre-construction surveys, with source code line numbers corresponding to the survey baseline. This section describes the current implementation and actual verification; historical "to-be-fixed" cannot cover the results of this section, nor can historical or basic gate passes cover the failure of this section.

### Realized

1. **Capacity and Scheduling**:`FrameBatch::Capacity=6`, the observation array is derived from this constant and the index is checked; the two original frames and ten generated frames are all connected to the NVENC/MF descriptor. Complete statistics button `FrameFlowWindow` Association, soft reset no longer freezes statistics in the same window; Present costs are normalized according to a single submission, and the expiration time is 1 second.
2. **MKV subtitles**:`SubtitleManager` Holding can cancel jthread, metadata is returned first, and all inner subtitles are read through a demux scan. FFmpeg interrupt, request generation check, and latest-request mailbox prevent old source results from overwriting new sources; 120000 cue / ~64 MiB text budget limit. Manual subtitles, offsets and user-initiated selections are retained, and automatic alignment waits for the text to be loaded. CLI dual-rail selection synchronization with asynchronous results has been fixed.
3. **Export initialization**: Use fixed NVENC **13.0 complete ABI**, remove the pseudo fallback that only changes the session apiVersion; first query the driver max API (encoded as major<<4|minor), each structure/function table is consistent. NVENC stages, status codes and last-error are independent of MF error chaining back to the main process/UI. It is recommended to update the driver only if it is confirmed that the driver API is too old. HDR no MF 10bit fallback explicitly stated. The system NVENC DLL is not copied into the package.
4. **Magnification and worker**: Export no longer changes the request 6X silently to 2X/off; the present-sink FG to DLSS export path has clear logs. The main log retains jobId, PID, absolute worker log path and final source frame/generated frame/hold/encoding number; failure messages are accompanied by the worker path.
5. **RTX40/30 initialization**: transplant fixed MIT upstream discovery, startup and Create gate logic to establish exclusive `FgCompatibilitySession`. Program/PTX and NVAPI compatible are installed before NGX Init; bind the actual device/LUID, provider identity, two original frames and ten generated frames. Ada retains the native Available judgment; Ampere has a complete SM86 program path and limited startup/Create gate control. Ability 5 only means that it can be attempted, the actual Create/Evaluate must succeed.
6. **Compatible Lifecycle**: Patch releases and restores check page protection, byte consistency, and instruction cache flushing; failure records are not erased. The patch will be restored and resources released after NGX Shutdown; when restoration cannot be proven, the process will be marked as unhealthy, subsequent NGX will be rejected, and relevant modules/resources will be retained until the process exits. The test fails and the injection passes. It has been confirmed that the patch storage that restores the original pointer is releasable, and it cannot be claimed that all internal storage is permanently retained.
7. **Stuck and Isolated**: The product runs the sub-process pre-check with the same LUID/size/magnification/HDR/provider before compatible initialization, and actually executes three frames of Create/Evaluate. 60 seconds bounded wait, can be canceled; restricted handle inheritance, hang the job first and then resume the thread, kill the process when the job is closed. The cache only records successes and contains the driver/provider hash. Preflight cannot guarantee that subsequent calls of the parent process will never hang, and its success will not replace the actual card image quality check.
8. **FG Parameters and Diagnostics**: Zero vectors are no longer specified as invalid motion, use unavailable float maxima as sentinels. The static camera complements the orthogonal direction basis and the reciprocal perspective projection matrix, which is consistent with near/far/FOV; this correction does not change the following synthetic position deviation and cannot be regarded as the deviation has been repaired. Direct NGX `--fg-planar6` Both diagnostics and in-chart checks retain failed results.
9. **HDR Compatible Preflight Fix**: Added actual export found preflight only settings `hdrOutput`, still using SDR RGB input, it will inevitably trigger `HDR output requires an explicit HDR input contract`. HDR preflight is now set simultaneously `hdrInput`, use explicit limited-range P010/PQ/BT.2020-NCL/BT.2020 test frame, and then enter RGB10 FG. SDR preflight preserves RGBA paths. before repair `post140-ampere6-hdr-final` exit 1, child process PID35616/stage2/generated0; fixed to force full HDR 6X exports of Ampere/Ada to pass.

Source code scope:`src/engine/{EngineController,ExportJobManager,VideoExportJob,Subtitles,FgCompatibilityProbe}.cpp`, `src/ngx/{DlssFgBackend,AdaMfgUnlock,AmpereMfgUnlock,NvapiArchSpoof,FgCompatibilitySession}.cpp` and `src/ngx/compat/`, `src/pipeline/EnhanceGraph.cpp`, three encoder files,`D3D12DeviceContext`, corresponding to include, AppShell/main, CMake, unit/integration testing and `tools/fg_harness/`. For the source, fixed submission and license of the new adaptation source code, see `THIRD_PARTY_NOTICES.md`, not copied from NVIDIA SDK.

### native evidence

All of the following `post140-*` The log prefixes are all in `out/logs/`, standard output/error are respectively `.stdout.log` / `.stderr.log`. Test use `scripts/run-short-test.ps1`, the single timeout does not exceed 300 seconds. Force Ada/Ampere to be enabled through environment variables only in the independent test process, **does not represent RTX30/40 real cards**.

| examine | Results and logs |
| --- | --- |
| Build | `post140-build-publication.log`, `post140-build-camera.log`, `post140-build-direct-planar.log` Both exit 0; directory `out/build/post140-field-repair-20260917` |
| Capacity/soft-reset/Present expired | `post140-contract`, `post140-scheduler` PASS |
| 32 track large MKV | `post140-subtitle-dual-final` PASS: 32 usable tracks, 15720 cues, primary=3/secondary=5/offset=700ms reserved, scan 2576.748ms, play 425 frames, failed=false; the earlier cold cache scan is about 9.4–10.3s, the hot cache value cannot be regarded as a fixed time-consuming |
| Subtitle cancellation/source switching | `post140-subtitle-cancel-final` PASS; first MKV test first decode 44ms / first valid 120ms, not waiting for full subtitle scanning |
| 12 coding input slots | `post140-pool-{h264,hevc,mf-h264,mf-hevc}` PASS; actual writing of different grayscales, encoding, and decoding comparison slot by slot, D3D12 debug check |
| NVENC error triage | `post140-nvenc-invalid-version`(Inject status 15),`post140-nvenc-unsupported`(Injecting non-version errors) PASS, MF SDR fallback can be coded; it is not a simulation of lowering the version and then passing it as a real machine |
| 2–6X Repeatedly create/reset/resolution change/exit | Native `post140-native-lifecycle`; Forced compatibility `post140-ada-publication-lifecycle`, `post140-ampere-publication-lifecycle` PASS; magnification sequence 6,2,5,3,4,6, size 640×360/368 |
| Rollback failed | `post140-rollback-publication-final` PASS: force Ampere + rollback-fail, retain necessary resources after failure and refuse reinit |
| Child process stuck | `post140-probe-timeout` PASS: 2s timeout for testing, 60s for products;`post140-worker-probe-reject`, `post140-worker-probe-cancel` PASS |
| 6X SDR full export | `post140-ampere6-cow` H264, `post140-ada6-final-hevc` HEVC PASS (both 5070 mandatory paths); 12 source + 55 generated + 5 explicit CFR holds = 72 encoded, decoded 72 frames, 1920×1080/360fps/.2s, AAC mono/.213333s |
| 6X HDR full export | `post140-hdr6-hevc` PASS (5070 native): HEVC Main10/yuv420p10le/BT2020nc/PQ/BT2020, 1920×1080/180fps/72 decoded/.4s, AAC 6ch 5.1; 5 CFR holds do not count for interpolation |
| 6X HDR compatible preflight and export | `post140-ampere6-hdr-repaired`, `post140-ada6-hdr-repaired` PASS (5070 forced path): Preflight PID37608/34920 both exit0/stage4/generated10; subsequently each 12 source + 55 generated + 5 holds = 72 encoded.`ffprobe -count_frames` Actual decoding of 72 frames each, Main10/PQ/BT2020/1920×1080/180fps/.4s, AAC 6ch 5.1/.405333s; compatible patch recovery successful |
| worker pause/continue/cancel | `post140-worker6` PASS: 120 source + 595 generated + 5 holds = 720 encoded, continue playing in the foreground;`post140-worker-cancel-final` PASS |
| Initialization failure actual message chain | `post140-worker-error-tagged` PASS, PID40072: `OpenD3D12Session status=15` + `HDR 10bit does not support this system encoding path (8bit NV12 only)`, source/generated/encoded are all 0, there is no output file, and the main log has the complete worker path. initial `post140-worker-error-final` FAIL means that the test misused unmarked HDR material, and MF succeeded normally; the failure is retained and is not regarded as a product failure. |
| basic delivery | final product code `logs/delivery/2c9372ba16774e3d9f7529825f623fa3/result.json` PASS, 62.0575379s; EXE SHA256 `DD117A0F3D484E8DAF6101B3E877A04B4884F1CE733E26A0D32415993330FACB` |
| 2X Sine Texture Contrast | `post140-native2-planar-control` PASS, 11/11 generated frame meets the original position threshold |
| 6X non-periodic texture comparison | `post140-native6-planar-detail`, `post140-ada6-planar-detail`, `post140-ampere6-planar-detail`, `post140-native6-planar-detail-nvof` All PASS, 55/55 respectively; the first three items are precise motion, and the last item is NVOF. Still 5070 native, not the target real card |

Actual build command:

```powershell
& cmd.exe /c 'out\build\veyra-build-x64-release.cmd' *> out/logs/post140-build-direct-planar.log
& scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/post140-field-repair-20260917
& scripts/run-short-test.ps1 -Exe out/build/post140-field-repair-20260917/veyra_export_worker_failure_tests.exe -Arguments @('encoder','out/hdr-audio-fixtures/pq-tagged-51.mp4','out/logs/post140-worker-error-tagged.mp4') -TimeoutSeconds 40 -LogPrefix out/logs/post140-worker-error-tagged
& scripts/run-short-test.ps1 -Exe out/build/post140-field-repair-20260917/veyra_repair_fg_tests.exe -Arguments @('mfg6-exact-rgb-planar') -TimeoutSeconds 90 -LogPrefix out/logs/post140-native6-camera-planar
& scripts/run-short-test.ps1 -Exe out/build/post140-field-repair-20260917/veyra_fg_harness.exe -Arguments @('--fg-planar6') -TimeoutSeconds 60 -LogPrefix out/logs/post140-native6-direct-planar
```

Rollback test actual command in settings `VEYRA_TEST_FORCE_AMPERE_UNLOCK=1` Run in a standalone shell `run-short-test.ps1 -Exe out/build/post140-field-repair-20260917/veyra_fg_lifecycle_tests.exe -Arguments @('rollback-fail') -TimeoutSeconds 60 -LogPrefix out/logs/post140-rollback-publication-final`, finally delete the environment variable. Ordinary RTX50 does not install compatibility patches when there are no forced variables.

### If the item is not passed, no completion statement will be made.

- **6X Position Accuracy FAIL**: Synthetic texture with exact 16px/source frame translation, target displacement `[2.667,5.333,8,10.667,13.333]`, measured `[2.25,7.75,8,11.25,12.25]`. 55 generated frames are different from each other, different from the original frames at both ends, not linearly blended, API/disabled flags are ok, but only 33/55 meet the original ±1px threshold. The original results of 39/55 for ordinary blocks and 45/55 for textured blocks are also retained.
- Native 5070, forced Ada/Ampere are all reproduced; RGB direct input, precise motion vector, NVOF/zero/reverse motion, diagnostic serial wait, FrameID type comparison and camera matrix comparison have no debiasing. Temporary product switch for serial wait/pointer FrameID has been removed.
- **Direct NGX isolation also FAIL**:`post140-native6-direct-planar` Record `directNGX=true generated=55 distinct=55 contentValid=33 graphUsed=false`,Create/Evaluate/Release/Shutdown all succeed. This excludes player scheduling, frame pooling, color conversion, and NVOF from this experiment; still no distinction can be made `DlssFgBackend` Parameter/resource contracts and runtime internal interpolation behavior cannot claim that the NVIDIA model is the root cause. No relaxing the accuracy threshold, no posing as 6X with 2X or duplicate frames.
- **Additional controls limit the scope of the above conclusion**: Aperiodic bilinear grid texture maintains 16px/frame translation, same ±1px threshold and PTS/true interpolation/lease checks, native, forced Ada/Ampere, production NVOF all pass 55/55. represents displacement `[3.25,5.5,8,10.5,12.75]`. So there is a passable path to real 6X content, and the failure of the sine pattern cannot be generalized to mean that all 6Xs are timed incorrectly; nor can the old sine/square failure be overwritten with a new passthrough. The current conclusion is content-related multi-frame position error, and the specific mechanism remains unproven. Add only test fixtures and build logs `post140-build-detail-fixture.log` exit 0, product EXE unchanged.
- 30/40/5090 Real machine not executed. Subprocess preflight/lifecycle and 5070 forced paths can only prove local wiring and partial memory safety; they cannot prove SM86/SM89 program execution, VRAM, speed or image quality on the target hardware.
- The original file exported by the user is still missing, and the original error cannot be deduced. Now that the ABI and diagnostic defects have been fixed, it cannot be said that the user's machine has been repaired according to actual testing.`PresentSink.cpp` Existing DRED breadcrumbs/page fault query after device failure; no valid evidence of force capture enabled and affected machines confirmed yet. Subtitle burning and exporting is not a new capability in this round, and it is not declared approved.

**The only next task**: Continue to check the resource/input contract and upstream behavior with a 6X synthetic reproduction of direct NGX, retaining the native 5070 baseline and all failure evidence; then obtain the RTX30/40/5090 real card retest and user export worker first error. No "30/40 full model 6X verified" conclusion will be issued without this evidence.

Add comparison command:`scripts/run-short-test.ps1 -Exe out/build/post140-field-repair-20260917/veyra_repair_fg_tests.exe -Arguments @('mfg6-exact-rgb-planar-detail') -TimeoutSeconds 90 -LogPrefix out/logs/post140-native6-planar-detail`. Force compatibility to be set in separate shells `VEYRA_TEST_FORCE_ADA_UNLOCK=1` / `VEYRA_TEST_FORCE_AMPERE_UNLOCK=1`, use the corresponding log prefix, and finally delete the variable. NVOF contrast in removal mode `-exact`, whose log records `nvOFDestroy status=0 executes=11`. The original sine fixture has not been changed and the failure can still be reproduced independently. Change/new file binary extension and local dependent directory audit PASS; tracked/untracked file blank check PASS.

### HDR preflight additional build (2026-09-18)

old directory `veyra.exe` Occupied by running PID9468, build log `out/logs/post140-build-probe-hdr.log` Log LNK1104. Keep this window and change to a separate build directory `out/build/post140-hdr-preflight-20260918`. Full build exit0, log `out/logs/post140-build-probe-hdr-isolated.log`;New EXE SHA256 `880A3D585C3C01E574F5840C86AFF53F5B4D4F271D8264656057EF2BABED47CC`. The old catalog EXE does not contain this HDR preflight fix. New directory execution `scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/post140-hdr-preflight-20260918` PASS again, 57.483224 seconds, report `logs/delivery/ff9bea6b541d4934a52d0f6c0826f5bc/result.json`. The latest complete basic gate is based on this, and still does not cover the target real card or failed content location checks.

```powershell
& scripts/build.ps1 -Root . -Preset x64-release -BuildDirectory out/build/post140-hdr-preflight-20260918 -FfmpegRoot C:/veyra-deps/ffmpeg-ps5-dav1d-installed -RemotePlay -ChiakiCheckout C:/veyra-deps/chiaki-source -ChiakiStage 'C:/Users/123/Desktop/Veyra DLSS Video Player/out/remoteplay/chiaki-msvc-stage' -RemotePlayPrefixPath C:/veyra-deps/remoteplay-installed/x64-windows-static -ProtocPath C:/veyra-deps/remoteplay-installed/x64-windows/tools/protobuf/protoc.exe -PkgConfigPath C:/veyra-deps/vcpkg/downloads/tools/msys2/3e71d1f8e22ab23f/mingw64/bin/pkg-config.exe
$env:VEYRA_TEST_FORCE_AMPERE_UNLOCK='1'
try {
    & scripts/run-short-test.ps1 -Exe out/build/post140-hdr-preflight-20260918/veyra.exe -Arguments @('out/hdr-audio-fixtures/pq-tagged-51.mp4','--export-out','out/logs/post140-ampere6-hdr-repaired.mp4','--hevc','--max-frames','12','--fg-multiplier','6','--fg-dlss','--no-nr','--no-sr') -TimeoutSeconds 90 -LogPrefix out/logs/post140-ampere6-hdr-repaired
} finally { Remove-Item Env:VEYRA_TEST_FORCE_AMPERE_UNLOCK -ErrorAction SilentlyContinue }
```

Ada is set up with a standalone shell `VEYRA_TEST_FORCE_ADA_UNLOCK=1` and replace the output/log prefix with `post140-ada6-hdr-repaired`, finally clean up. Use both outputs `ffprobe -v error -count_frames -show_entries stream=codec_type,codec_name,profile,width,height,pix_fmt,color_space,color_transfer,color_primaries,avg_frame_rate,duration,nb_read_frames,channels,channel_layout -of json <output>` Check. The RTX30/40 real card has not yet been implemented, and the newly added pass item does not cover the above content and failed.

Additional audit: Tracked and newly added files `diff --check` Passed; modification list has no DLL/SDK/Models/Media. Calculating the DLSSG/NR SHA256 again agrees with the original above. There are no merges, commits, pushes or releases.

### Additional verification for switching between playback and settings (2026-09-18)

Attached is a short test of full playback of the 32-track MKV:`post140-ampere6-mkv-preview`, `post140-ada6-mkv-preview` Both exit0, respectively 170 source / 840 generated, 196 source / 970 generated, failed=false; there is no backend-recovery downshift. Ada final state `generatedPresented=965 generatedExpiredAfterEval=0 presentSubmitFps=144`. These are submission statistics, not the measured refresh rate of the screen. Ampere scanned the full subtitles this time in 10790.259ms, and the full scan was not completed before playback. The command is `run-short-test.ps1 -Exe out/build/post140-hdr-preflight-20260918/veyra.exe -Arguments @(< Attached MKV Absolute path>,'--smoke-seconds','12','--fg-multiplier','6','--fg-dlss','--no-nr','--no-sr') -TimeoutSeconds 90`, set the corresponding forced compatibility variables in independent shells and finally clean them up.

New `tests/integration/FgSettingsTests.cpp` Checking the complete player setup workflow, we found that after turning off frame generation and then turning it on again, the bottom layer has generated frames but the snapshot capability is still 0. Log before repair `post140-ampere-settings` FAIL: `desired=2 applied=2 frames=1571 generated=1558 cap=0 failed=0`. The reason is `EngineController.cpp` The capability is only published when it is first opened. Partially extracted `publishFrameGenerationCapabilities`, update real provider capabilities after first opening, setting up rebuilding/restoring old graphs, running error recovery and handling failed rollbacks, removing obsolete Ada=2X annotations.

Build `cmd.exe /c out\build\veyra-build-x64-release.cmd`, `post140-build-settings-repaired.log`, `post140-build-settings-final.log` exit0. The final test requires that at least 12 source frames be added after each switch, and at least 10 generated frames be added when frame generation is turned on to prevent false passes caused by old cumulative counts.`post140-native-settings-final`, `post140-ada-settings-final`, `post140-ampere-settings-final` All exit0: the same process 1→2→6→1→6, pause seek twice and then resume 6X, and finally empty and stop. Each time 6X's requested/applied is 6, the capacity is 5 generated frames. The real sub-process preflight Create/Evaluate is successful and is still a mandatory compatibility test on RTX5070.

```powershell
& scripts/run-short-test.ps1 -Exe out/build/post140-hdr-preflight-20260918/veyra_fg_settings_tests.exe -Arguments @('C:/Users/123/Desktop/Money.Heist.2019.S03E02.V2.1080p.NF.WEB-DL.H264.DDP5.1-LeagueNF.mkv','out/logs/post140-native-settings-final') -TimeoutSeconds 240 -LogPrefix out/logs/post140-native-settings-final
```

Ada/Ampere are set separately `VEYRA_TEST_FORCE_ADA_UNLOCK=1` / `VEYRA_TEST_FORCE_AMPERE_UNLOCK=1`, replace the corresponding output/log prefix, and finally delete the variable. The latest EXE is still there `out/build/post140-hdr-preflight-20260918/veyra.exe`, SHA256 has been updated to `231ECD897E19B7A45295EA3AE4694BD5717BA03113F33DD4E81E69CEBC84909A`, the hash during the HDR repair in the previous section is a historical version. This switching test does not replace content location checks or target graphics card acceptance.

Final base delivery check:`scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/post140-hdr-preflight-20260918` PASS, 61.7707815 seconds; report `logs/delivery/f0de8f4ef17a46418be3ce8733ebca54/result.json`, the EXE hash is consistent with this section. This report replaces the previous section as the latest basic gate, and items that fail will still be treated as "failed items, no completion statement will be made". Tracked/new file blank check and source code/binary isolation audit passed. First round audit script `git diff --no-index --check` The differential exit code 1 was misjudged as failure; it passed after rechecking the diagnostic output and file list at the same time, but no file content was corrected.

There are currently no new confirmed root causes locally that can continue to be fixed. The next step is to retest the affected RTX30/40/5090 using the above build and obtain the complete main log, corresponding `logs/export-worker-*.log` and `logs/fg-probe-*.log`;This will differentiate between Create/Evaluate, dispatch and encoding errors for the target hardware. Content location deviations are left as open issues and are not covered by repeated native successful tests, nor are claims of 6X full model availability without evidence on the target card. Not committed, merged, pushed, or published.

## 1. Prerequisite: 6X path has a certain array out of bounds

- `include/veyra/pipeline/FrameBatch.h:37` Already 6 `BatchFrame`. 
- `src/engine/EngineController.cpp:466` of `CompletionWatch::frameReadyObserved` Still only 4 items.
- Same file `530-531` according to `batch.batch.count` traverse;`1137` according to `s.next` access. 5X/6X batches access memory outside the array. Used `git show 890d200:src/engine/EngineController.cpp` Confirm that the release version also exists.

This is a memory safety flaw that must be fixed before continuing with the unlocking experiment. But it cannot be reversed that it caused device lost in all attachments: DLSS on the 4060 actually fell back 2X; another device loss on the 30 series occurred when the FG was closed.

Fix: Unify batch capacity definition so that observation arrays are derived from the same capacity; audit all frame numbers, descriptors, fences, generated frame indexes, and queue caps to differentiate between "6 outputs" and "5 generated frames". Establish bounds checks on batch counts. Added capacity tests covering 2-6X, cancel, partial completion, reset, using available ASan/bounds check validation. Don't just change this 4 to 6 and declare the entire chain to be safe.

## 2. RTX5090: Scheduling long-term rejection of frame generation, rendering statistics frozen by soft reset

### direct evidence

`The frame generation of the 5090 graphics card is limited, and the graphics card usage is only 30%.log:43903`, revision=12: 

```text
sourceAccepted=7430 realSubmitted=7430
fgCandidate=22290 fgSkippedBeforeEval=22287 fgEvaluated=3 fgWarmup=3
fgReadyValid=0 generatedPresented=0 presentSubmitFps=30
epoch=87 resetEpoch=80
```

The same segment lasts about four minutes. Last admission:`remainingDeadlineMs=22.359 predictedMs=25.396 elapsedMs=1.285 presentP95Ms=27.265 admitted=false`. `displaySubmits=3` long-term freeze, but `presentationCompletedReal` Continue to increase; the other Present CPU P95 is 3.159ms.

### Source code correspondence and judgment

`EngineController.cpp:929-932` Only advance during hard reset `metricsWindowEpoch`; Drop/preview frame skipping is a soft reset, and the historical epoch of the image still changes.`1035-1045` Only updated when the statistics window is reopened `liveStats.identity`. `1204/1214` However, it requires that the graph epoch of each completed batch is equal to the old identity, and subsequent new batch statistics are therefore discarded.

`945-960` Admission to continue reading `livePresent.p95()`. `TimingWindow` There is only a cap on the number of samples and no wall clock expiration; expiration of the FG budget's own GPU samples cannot expire this external Present cost. This resulted in the feedback problem of "the old high time-consuming statistics are retained without new statistical corrections, and FG continues to be rejected." This is a code defect that is highly consistent with the logs, and has not yet passed the closed loop of real machine comparison before and after the repair.

Fix: Statistics session/setup identity and timing history epochs are managed separately; old session completion events are rejected while accepting new soft-reset epochs within the same statistics window. Present samples add timestamp and validity period. Split cold starts, actual Present CPU work, tick waits, and ready waits;`1151` of `s.presentMs` It is the cumulative value of the entire batch. You must check whether the budget is used in batches or in single use, and cannot be mixed. Preserve bounded, deadline-constrained recovery probes.

Acceptance: Construct a Drop and continue to present, verify that the statistics continue to update; inject a temporarily high Present cost and cancel it, verify that the FG recovers in a limited time; when testing the real underspeed again, the audio speed and preview delay can still be maintained at double the speed. Compare generated valid frames, actual commit cadence, expired frames, and CPU/GPU phase elapsed time. The "30% occupation" in the file name does not correspond to hardware monitoring data, and the GPU computing power or driver limitations cannot be determined based on this.

## 3. Large MKV opening stuck: subtitle track-by-track scanning of the entire file blocks the UI

`src/engine/Subtitles.cpp:391-469` Loop for each subtitle track `av_read_frame`, until the end of the file, and then seek to the beginning to scan the next item.`apps/veyra/ui/AppShell.cpp:125-140,292` exist `engine.open()` Loading was performed synchronously before.

In the merged log, the first and last completion records of subtitle tracks 2-39 of the HEVC file are separated by 85.110 seconds, and then D3D11VA decodes successfully; tracks 18-49 of Money Heist are separated by 64.066 seconds. These are the intervals between the completion of recording of the first and last subtitles. They do not include the waiting time before the first track is scanned, and cannot be regarded as a complete opening time.

The attached 4,272,359,225 byte MKV is actually H.264 1080p24, 17 E-AC-3 audio tracks, 32 SubRip subtitles, and is 2542.88 seconds long. System FFmpeg 8.1.1 reads the first 5 seconds of video exit=0, 0.974 seconds; single-time whole file demux extracts the first subtitle exit=0, 1.998 seconds. This shows that the samples are readable and that repeated scans cause a lot of extra work; these are not hardware decoding tests for Veyra or patched FFmpeg that comes with the package.

Fix: Metadata enumeration is separated from subtitle body loading; player startup does not wait for full file subtitle scanning. You can cancel the worker distribution of main/secondary tracks with a single demux, or cache all text tracks within an explicit memory limit. Using the source generation identifier, old results after source cutting must not be written back; long read operations are set to interrupt callback, and seek/track cutting/closing can be canceled. Main and subtitles, time offset, ASS style and export share consistent track snapshots, prohibiting background threads from directly operating the UI or playing the demuxer.

Acceptance: The opening time of this file will no longer increase with repeated full scans of 32 tracks; the UI is responsive; the number of reads is confirmed to be a single time; safety is canceled during source cut/close; the main and sub-tracks, dragging, and offset are consistent with the exported subtitles. First picture and subtitle ready times are recorded separately.

## 4. RTX40: Patch hits not equal to NGX’s released 6X capabilities

The merged log contains both RTX4070 Laptop and RTX4060 Laptop sessions, and they cannot all be attributed to 4060. 4060 segment records: 2 items for Ada architecture gate, 1 item for count/index gate, 8 items for descriptor slots, and 1 item for kernel.`identityVerified=1 applied=1`; still after that `FG.Available=true MultiFrameCountMax=1`. The request 6X is automatically changed to 2X by the application layer. The 2X segment does have real/generated records of 124 frames each.

`src/pipeline/EnhanceGraph.cpp:865` First `coreHost_->initialize()`, `877/880` Only then call the Ada/Ampere patch, and then query the capability. Cached old capabilities during the initialization phase, patch targets that are inconsistent with the actual active provider, are all candidates that must be verified; there is currently no evidence sufficient to identify the unique root cause. Existing "not an audited runtime" warning cannot be resolved by `max=1` Launched separately, especially if the same segment has already been recorded `identityVerified=1`. 

Repair experiment:

1. Record the absolute path to the core/provider, SHA256, module base address, exported function ownership, load generation, adapter LUID, as well as pre/post patch and pre/post initialization capabilities and raw return codes.
2. Compare the upstream early-provider life cycle, and after confirming module dependencies and loading order, move the processing that needs to take effect in advance to the correct stage. Don't just mechanically move two lines of calls.
3. Verify NGX requirements/capability and provider count/index/kernel gates independently. Upstream explicitly states that the count/index gate is not a shared feature-support query for NGX.
4. After provider/adapter/resource capacity has been verified, limited launch capabilities are handled as per the upstream contract; real Create/Evaluate must still succeed. Disable global writing `Available=true/max=5` Then it was approved.
5. Test 2X/3X/4X/5X/6X and repeated initialization on real Ada. The UI displays requested/applied/reason at the same time; the 2X fallback is reserved for failure to run and is not counted towards the 6X completion.

## 5. RTX30: Missing full boot compatibility path, existing rejection is not proof of "impossibility"

The two logs involve RTX3070 Ti desktop and Laptop. After architecture spoof, fatbin rebuild and preflight hits, there are still:

```text
FG.Available=false
FeatureInitResult=18446744072548777995
MultiFrameCountMax Get=0xFFFFFFFFBAD00010
```

The lower 32 bits of the first number are `0xBAD0000B`,Right now `UnableToInitializeFeature`;The second one is `UnsupportedParameter`, not a successful query of "The maximum number of frames found is 0". Fails before Create for these sessions. Laptop log `HwSchMode=-1` Indicates that the registry value is not obtained and cannot be directly interpreted as HAGS is closed.

Veyra mainly transplants architecture gating, GPU program reconstruction and spoof; currently the local upstream `ampere_backend.cpp:1555,1604,1643,2541` Also includes requirements, startup capability bootstrap, real adapter/provider/load generation verification, and caller/buffer allocation verification on Create. It is not simply canceling a `Available` examine. The upstream path contains the game wrapper/swapchain preconditions. Veyra must be mapped to its own direct NGX host and output resources, and the wrapper judgment cannot be copied.

Implementation direction: Based on source code and attributable upstream, connect the provider life cycle, requirements/startup capabilities, sm_86 program, creation parameters and output buffering as a complete path. Keep direct NGX, don't add Streamline/ReShade. First, use an independent sub-process probe to locate the failure stage and set a timeout to prevent unknown Create from blocking the player; the actual product creation/recovery strategy is formulated based on the probe results. First establish a real 2X Create/Evaluate closed loop, and then verify 3-6X item by item; this is just a positioning sequence, and the delivery target is still up to 6X.

In the past, "5070 forced Ampere path passed" could only prove that the path runs on 5070, but did not prove that GA10x CUDA programs, drivers and resources were available on the 30 series. Nor can it be generalized from a single 3060 Create failure to the entire 30 series being permanently unavailable.

## 6. GitHub check (fixed source)

| project | Check submission | current conclusion |
| --- | --- | --- |
| [dashdogy/RTX40MFG-Unlock](https://github.com/dashdogy/RTX40MFG-Unlock/tree/b77e6e55c9211faf58932fc67eaaad9feb9df934) | `b77e6e55c9211faf58932fc67eaaad9feb9df934`, v1.3.3 Hotfix 1 | MIT; 40 series up to 6X; 30 series marked as very early experimental / DX12. Source code is available as the primary porting source, but it cannot be advertised as verified on all machines. |
| [sdli1995/dlssg_for_sm86](https://github.com/sdli1995/dlssg_for_sm86/tree/126d0f768f2293dad6f0da9d3b8fd6961ed88bdc) | `126d0f768f2293dad6f0da9d3b8fd6961ed88bdc`, v0.3.2 | The README claims to be developed on 3080Ti/3070, and 310.9 supports 6X; the current tree is mainly binary and documentation, and there is no portable implementation source code or LICENSE.md; the README claims that the project source code is GPLv3, and cannot be regarded as MIT according to the old instructions. |
| [ImDreamt/MFGAdaUnlock-RenoDx](https://github.com/ImDreamt/MFGAdaUnlock-RenoDx/tree/a8aa0d9289471facc1e32013d17fd9c1195bc2cd) | `a8aa0d9289471facc1e32013d17fd9c1195bc2cd` | MIT, existing notices are attributed; only licensed source code is used, its RenoDX add-on is not loaded. |

Local RTX40MFG-Unlock clone fixed in `33b41835dc39c5d8ab1ef93efb2449be31139c09`, one less hotfix commit than checking HEAD. compare and README show that the update mainly involves startup/menu/diagnostics, and the provider policy/GPU payload has not been changed; there is no evidence for "just update the upstream".

Upstream [issue 38](https://github.com/dashdogy/RTX40MFG-Unlock/issues/38) There are still 4070 3X/4X stuck, 2X normal, and 4080 3X successful feedback, indicating that there are configuration differences. [issue 28](https://github.com/dashdogy/RTX40MFG-Unlock/issues/28) The 4060 Laptop gaming issues cannot be directly proven to be of the same root cause as Veyra.

`dlssg_for_sm86` The new version has switched to the proxy path, and the compatibility conclusion of the old native host needs to be rechecked. It is upstream evidence of the feasibility of 30 series multi-frame, but currently the missing source code cannot be directly copied; priority is given to transplanting the MIT implementation in the above table, and we will compare it later if we get the source code/clear interface of the project. Unauthorized extraction or replacement of NVIDIA binaries for follow-up versions is prohibited; local/distribution authorizations for new runtimes comply with AGENTS respectively.

## 7. Export: Errors are offloaded to unprovided worker logs

`Export problem.log` Log only startup PID `43964/44892/44228/46492/38640`. `src/engine/ExportJobManager.cpp:76` Write the actual execution independently `logs/export-worker-<PID>.log`; `poll()` Exit codes and shared error messages are read, but the final state is not persisted back to the main log. There are no corresponding worker logs for these at attachments and local checked locations, so it is not yet possible to tell which stage of NVENC, CFR, multiplexer, or source decoding failed.

The main log is available at 13:16:27 `Present FAILED hr=0x887A0005 removedReason=0x887A0005`, then NGX appears `BAD00002`(PlatformError). Device lost and subsequent failures can be confirmed, but the first failure of a standalone export process cannot be determined from the main process Present error. 30 Laptop Another device lost hundreds of frames ago `nr=0/fg=0/nvof=0`, the running MFG cannot be blamed.

Supplement diagnosis first: start recording jobId, PID, worker absolute log path; end writing back exit code, final stage, original error code and error text; diagnose and export aggregated worker files. Complete DRED breadcrumbs/page fault, each queue error and the first device removal record. After the device is lost, it will be rebuilt according to the existing session boundary. It is forbidden to continue to use the invalid resource loop Create. DRED is a follow-up forensic solution, not the cause of the crash that has been obtained.

After receiving the corresponding worker log, the first error will be fixed; the existing NVENC rollback/CFR frame generation code does not mean that it has been located this time. When previewing using present-sink FG, substitution/downshifting of the export backend must also be explicitly documented, and successful output of 2X cannot be treated as request 6X being completed.

### Screenshots for additional evidence collection: Generalization prompts and NVENC rollback defects

The user then provided a screenshot `C:/Users/123/AppData/Local/Temp/codex-clipboard-4a7bb8d7-aa77-442b-a59e-51dd0d4e223e.png`, it shows "Neither NVIDIA NVENC nor the system hardware encoder can be initialized; please update the graphics card driver and try again; no output file is generated", progress 0%, source frame 0 / encoding 0; user feedback that the driver is already up to date. Whether it is up to date has not been independently verified, but the existing log records are RTX5070 Laptop / 32.0.16.1664.

`src/sink/VideoEncoderFactory.cpp:47` Confirming this tip is only provided by NVENC/MF `open()` All failed to trigger, and no driver passed the old judgment. Failure can come from stages such as codec/size/HDR/resources/session/shaders;`MfVideoEncoder.cpp:198` Direct rejection under HDR, so this tip doesn't even prove that the system hardware encoder actually tried to activate. The screenshot locates the initialization failure before the official encoding starts. The failure of this screenshot cannot be attributed to the last frame/CFR ending.

Further confirm the issues with the rollback implementation of the current version (`src/sink/NvencD3D12Encoder.cpp:45-79`): 

- The local header files referenced by CMake are API 13.1. After the actual first opening fails, recycle `major==NVENCAPI_MAJOR_VERSION` Skip the same-major version candidates, causing 13.0 to be skipped when 13.1 fails, and only 12.0/11.0 is tried; it does not compare the complete major/minor. The minor version of the header file when compiling the package released by the user has not been independently determined, and it cannot be claimed that this is the user's first mistake.
- `VEYRA_TEST_NVENC_FIRST_OPEN_FAILS=1` Disables the above skip condition. The previous test will therefore try 13.0, failing to prove that the candidate sequence for the true failure path is correct. PowerShell enumeration of existing branches results in: real path `12.0,11.0`, test path `13.0,13.0,12.0,11.0`;This is control flow verification only, NVENC is not called.
- Only change `open.apiVersion`, structures such as function table, open and subsequent configuration still use the compile-time version; these version macros include API major/minor, and the layout of some structures has also evolved. Therefore, evidence-based cross-version ABI compatibility has not yet been achieved. prefix `CreateInstance` If it fails, it will return directly before rolling back.
- Not currently called `NvEncodeAPIGetMaxSupportedVersion`, and there is no filtering of version rollback by failure status; any initial failure will try to lower the version, and it is impossible to correctly distinguish version incompatibility from other errors.

Add encoder initialization fix to P5: first output the actual loaded DLL path/identity, driver support API, application API, each stage status and `nvEncGetLastErrorString`;Keep two independent error chains of NVENC/MF and pass them to UI/main log. When querying max-supported, major/minor is parsed according to the header file convention (the same as `NVENCAPI_VERSION` encoding is different). The compatibility layer uses verified structure/interface version combinations or compatibility baselines, and does not blindly change the structure version; tests must cover the real returns `INVALID_VERSION` Branches and non-versions failed. It is recommended to upgrade the driver only when the evidence clearly supports it, and it is clearly stated when there is no MF fallback for HDR. The first error on the user's machine still needs to be corresponding to the worker log, and it cannot be claimed that the above implementation flaws have been proven to be the root cause of this machine.

## 8. Construction sequence and acceptance

| order | minimum closed loop | complete evidence |
| --- | --- | --- |
| P0 | Unify 6X capacity and fix cross-border | Capacity/cancel/reset test, no cross-border; test the life cycle after real output |
| P1 | Soft reset statistics and FG admission recovery | Statistics continue to update after Drop; resume after temporary high cost subsides; do not slow down the sound when under-speeding |
| P2 | MKV subtitle metadata/text separation, asynchronous single-pass reading | Attached are 32 subtitle samples. First frame is not fully scanned; cancel/double subtitle/seek/export correctly |
| P3 | RTX40 provider/capability initialization closed loop | Real Ada 2-6X Create/Evaluate and output evidence, requested=applied |
| P4 | RTX30 complete compatibility path | Real GA10x 2-6X, recorded by model/driver; not based on 50 series |
| P5 | Export worker first error forensics and fixed-point repair | Repair after specifying failed sample reproduction, audio track/PTS/last frame/color correction/subtitles/magnification verification |

Pre-construction planning: Export log aggregation can be done in the previous stage without waiting until P5 to start collection; the next task at that time is P0. The current implementation, failure and next step are subject to the implementation status at the beginning of the article.

Unified requirements: a single test should not exceed 300 seconds; build and run targeted tests according to the scope of change, and execute applicable `scripts/gates/delivery.ps1`. The RTX50 path does not install Ada/Ampere patches and does negative regression for NR/SR, native FG, switching and exit. If long-term stability tests are required, record them separately and do not pretend to be a continuous long-term test.

6X Success must demonstrate 5 valid, time-corrected generated and original frames per valid source interval on motion footage, check output content, timing, and fences, and cannot rely on UI numbers, success counters, duplicate frames, or linear blend intersections. Identical pixels in still images cannot be used to prove or disprove interpolation. When the display refresh rate is not enough to display all the output, report generation/submission/actual display will be done separately and not mixed into one FPS. Diagnostic offline frame capture can be used for acceptance. Normal playback/export must not add GPU→CPU readback.

All ports fixed commits, source/license/modifications documented file by file, and updated `THIRD_PARTY_NOTICES.md`. The runtime library only performs in-process processing, and the source code Git is not included in DLL/SDK/media; there are no new running components or release authorizations in this round.

## Appendix: Input identity and current round command

The original input is at `C:/Users/123/Desktop/`, not copied into Git.

| document | byte | SHA256 |
| --- | ---: | --- |
| The frame generation of the 5090 graphics card is limited, and the graphics card usage is only 30%.log | 13248726 | `4DAFFAB5222BE64EF09F54A0342AA4EB5D56C6AF9F953A8E1823218FD76213BE` |
| Large MKV stuck +4060 cannot 6x, selected to automatically jump to 2x.log | 322438 | `94C1BCECF71D3B65631EC6A7B4FBF74BF69D7298BF3C8685C557461C7080EC1D` |
| 30 series dlss.log | 3375244 | `2A64F693FD3B3CC571E528CB571F960CF45A218D1B0B89B225F14958C6C50058` |
| 30 series dlss2.log | 1149877 | `F7D11D1ACA15CB42681712F9CE9F02BC3FFB1B198D2DBF9C64CB4C2FFE9269E9` |
| Export problem.log | 1661137 | `612D01986FF186099F8746AF3A6E96F302D96E360BD11ABFF706D2ACB7AE5FEB` |
| Money.Heist.2019.S03E02.V2.1080p.NF.WEB-DL.H264.DDP5.1-LeagueNF.mkv | 4272359225 | `D4F41DDE491E0F8CDEB3C18D75E91F16B0ED0CFF80523B0CAF2C40398E464C9E` |

Executed `git status --short`, `git rev-parse HEAD`, `git show 890d200:src/engine/EngineController.cpp`, `rg` Source code/log location,`Get-FileHash -Algorithm SHA256`, `gh api` Query the above warehouse submission /tree/README/issue/compare, and the following sample inspection (`<sample>` Represents the complete absolute path in the above table):

```text
ffprobe -v error -show_entries stream=index,codec_name,codec_type,width,height,r_frame_rate:format=duration,size -of json <sample>
ffmpeg -v error -nostdin -i <sample> -map 0:v:0 -an -sn -t 5 -f null -
ffmpeg -v error -nostdin -i <sample> -map 0:s:0 -c copy -f null -
gh api repos/dashdogy/RTX40MFG-Unlock/compare/33b41835dc39c5d8ab1ef93efb2449be31139c09...b77e6e55c9211faf58932fc67eaaad9feb9df934
gh api repos/sdli1995/dlssg_for_sm86/git/trees/126d0f768f2293dad6f0da9d3b8fd6961ed88bdc
```

The above is a pre-construction survey command: at the time FFmpeg/gh output was retained in tool logs and Veyra GPU testing was not performed. The actual Create/Evaluate, build and test logs after user authorization construction are listed at the beginning of the article; survey reading logs cannot be equated to local operation passing.
