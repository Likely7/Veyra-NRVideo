# Full-link bounded repair execution record

The user has been authorized to implement, accept, archive effective repairs, roll back invalid experiments, and shut down after completion; there is no push or release authorization.
Start of construction archive `7724ea8` / `checkpoint/pre-bounded-repair-20260922`. 
Isolate branch `codex/bounded-full-chain-20260922`, the workspace inherits `playback-nr-20260920`. 
The archive contains HDR query candidates that have not yet been accepted, which does not mean that these changes have been approved.

## execution boundary

- All questions should be answered with [General Ledger](WHOLE_PRODUCT_ISSUE_LEDGER_2026-09-22.md)for the entrance,
  [Full link solution](../plans/FULL_CHAIN_REGRESSION_REPAIR_PLAN_2026-09-22.md)for the technical boundary.
- Maximum of one baseline/candidate comparison and one necessary review per new performance hypothesis; withdraw without benefit.
  Excluded routes do not repeat, do not reduce image quality, do not automatically reduce magnification, and do not increase fixed waiting or queue depth.
- Prioritize fixing provable contract bugs: HDR queries must differentiate between failures and SDR, cache isolation per display;
  The capture format must be restored with stable identity and the negotiation result includes frame rate verification.
- DLSS 2X/6X, XeSS 2X/4X check the entire resource/history/rendering chain; upstream data is only used as a contractual basis,
  Not considered proof of native performance. Only changes are made when new evidence points to specific errors, and rhythm parameters are no longer adjusted without target.
- Clarity, capture, audio, subtitles, UI, export, etc. record the processing results and actual machine boundaries one by one.
  Projects with no logs or missing affected hardware do not write "cured".
- The current round of products is concentrated in `E:/项目/Veyra/tests/bounded-repair-20260922/`, 
  Temporary files are in `E:/项目/Veyra/tmp/bounded-repair-20260922/`;Inherit the isolated build directory.

## schedule

1. The start-up archive and isolated branch have been completed; the clean workspace has been confirmed.
2. HDR target isolation, capture format identity and negotiation checks have been completed, and the product and related test builds have passed.
3. Targeted construction/regression completed; the main performance issues are still open and will be concluded with bounded stopping conditions, and no claims are made that all issues have been cured.

## Reserved product modifications

- HDR queries differentiate between unambiguous SDR and query failures. When the same display fails, the most recent successful result is retained,
  When changing monitors, no target is displayed, and new sessions do not inherit the HDR state of other targets. Query results and HMONITOR
  From the same query, avoid using MonitorFromWindow to get another target again when crossing screens.
  This item eliminates confirmed status errors, not the root cause of all under-speed flickering by the user.
- Capture URI adds a new format key, and recently opened and re-clicked the resolution, frame rate, pixel type, etc. to restore the identity.
  When the key does not exist, an error will be clearly reported and the sequence number with changed meaning will not be returned; the old URI still retains the original sequence number semantics.
  The connection result checks the size, frame rate, and device subtype, and reconnects to check the original color and frame rate contract.
  It cannot be proven that the format string is the reason why the user restarted the blurry time; nor does it change the color or add sharpening.

Modify entry:`CapturePanel.cpp`, `CaptureCardSource.{h,cpp}`, 
`CaptureFormatSelection.h`, `HdrDisplayState.h`, `PresentSink.{h,cpp}`, 
`EngineController.cpp`, supporting unit/integration testing and CMake registration.
There are no modifications to DLSS/XeSS scheduling policies, scaling, queue depth, image quality, NR/SR parameters, or wait times.

## Interpolation position diagnosis: failed to retain, product unchanged

`veyra_fg_presentation_tests` Original resource check PASS: 4X→6X→4X, resize,
The original frame is rendered/generated in the read life cycle early, with consistent rendering pixels and D3D12 errors=0.
Add separate `temporal` / `temporal-exact` Diagnostic mode, 640×360 gray background motion rectangle,
Each source frame is shifted by 12px, 20 source frames and includes an explicit source jump reset; the static gray block also monitors the brightness.
Position tolerance is fixed at 2.5px and is not relaxed for passing.

| magnification | NVOF maximum position error | Analytical motion vector maximum position error | NVOF/parse vector violation frame |
| --- | ---: | ---: | ---: |
| 2X | 0.880074px | 0.883735px | 0 / 0 |
| 4X | 2.25125px | 2.26911px | 0 / 0 |
| 6X | 3.55059px | 3.54614px | 18 / 18 |

The two modes generate 18/54/90 frames respectively, the gray block error is 0, D3D12 errors=0;
Both diagnostic processes exit3, which means the image quality threshold failed, not passed.
Precisely the analytic displacement of the rectangle, it does not mean we have the game's native depth/all engine information.
This phenomenon corresponds to the content-related square/sine position error recorded in 09-17: at that time, it was directly NGX,
Exact/NVOF/inverse vector, matrix, and serial waits are not eliminated, and aperiodic textures pass through again.
So it's not a newly discovered root cause of unified scheduling, not retrying these parameter routes, it's not attributable to runtime internal algorithms.
This time only regression diagnosis is retained, and no product experiments need to be rolled back.
log:`fg-normal.log`, `fg-temporal.log`, `fg-temporal-exact.log`. 

## Upstream contract review

- Intel XeSS Guide Fixed Commitment `de0fb9c1c510661c571164e1418ceca8101dab69`: 
  https://github.com/intel/xess/blob/de0fb9c1c510661c571164e1418ceca8101dab69/doc/xess_fg_developer_guide_english.md
  `UNTIL_NEXT_PRESENT` Need to be kept until paired Present; frameRenderTime=0 allows to indicate unknown,
  COMMON is legal and NON_PIXEL_SHADER_RESOURCE are optimization suggestions. You cannot directly judge errors based on these values.
- Local Magpie `3841698348bfb246623d4acf791984c8b68a577b`: 
  `XeSSFGPresenter.cpp` The copy/commit/tag/Present order and resource lifetime,
  `DLSSFrameGenerator.cpp` The number of generated images, subframe number, and motion/camera parameters are checked separately.
  Different parameter conventions do not mean Veyra errors; existing position experiments do not support blind motionScale.
  No new unvalidated schedulers are copied in, no native proofs are replaced with Magpie project names.

## Acceptance logs and repeatable commands

The following relative log paths are located at `E:/项目/Veyra/tests/bounded-repair-20260922/`. 
The runnable directory is `app/`;It uses native controlled runtime/dependency linking and is R&D staging,
Not a stand-alone carrying case. The SHA256 of the NR original for this verification is
`E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`, 
165840496 bytes, NVIDIA valid signature; does not claim all runtime identities for this re-audit.

- Build: `scripts/build-isolated.ps1 -Root E:/项目/Veyra/worktrees/playback-nr-20260920
  -BuildDirectory E:/项目/Veyra/build/playback-nr-20260920
  -DependencyCache E:/项目/Veyra/build/playback-nr-20260920/CMakeCache.txt
  -TempDirectory E:/项目/Veyra/tmp/bounded-repair-20260922 -Targets...`.
  Product/related goals `build-final.log` exit0; only diagnose the target later `build-temporal.log` exit0. 
- `veyra_hdr_display_state_tests`, `veyra_capture_format_selection_tests`, 
  `veyra_ui_contract_tests`, `veyra_color_grade_tests`, `veyra_subtitle_panel_tests`, 
  `veyra_control_paint_tests` Both exit0, each `*-final.log`. 
- `veyra_repair_preset_tests` The necessary path exit2 is missed for the first time; make up for this round `preset-fixture.txt`
  After exit0, evidence `repair_preset-final2.log`. The first failure is not erased.
- `veyra_capture_tests --rate-test capture:0:2:-1 0` exit0, 
  `capture-key-reconnect.log`. MCS4K--T800 NV12 3840×2160 nominal30, 
  First verify that the non-existent key is rejected, then use the deliberately invalid sequence number 999999 + the correct format key to open and reconnect.
  The two sections are 6 seconds each, and the measured callback in the latter section is 29.972fps, and the PTS is monotonous. PS5 is turned off, this is not a game signal image quality test.
- `veyra_fg_presentation_tests <out> <app/runtime/experimental> [temporal|temporal-exact]`, 
  The three running results are as above. Diagnostic GPU→CPU readback does not enter the product real-time path.

### Return of additional functions

- `veyra_fg_settings_tests <p001.mp4> <output> backend-switch` exit0, 
  XeSS4→DLSS4→XeSS4→XeSS2→XeSS4→DLSS6→XeSS4 actually resumes generation and exits.
  Run exit0 without the last parameter: DLSS 2/6/off/6, pause seek, restore history, exit and pass.
  log `backend-switch.*.log`, `lifecycle.*.log`, each upper limit is 180 seconds, and the actual time is approximately a few seconds.
- The same real card `--rate-test capture:0:<format>:-1 0`: 
  Format 4 NV12 2560×1440 nominal60, callback 58.691/58.664fps;
  Format 22 YUY2 2560×1440 nominal50, callback 50.004/50.004fps;
  Format 38 P010 1920×1080 nominal60, callback 57.159/57.286fps.
  Three open, missing key rejection, old sequence number overwritten by key, reconnection and PTS monotonic checks all passed.
  The original test has a 5% callback tolerance, so exit0 ** is not equal to the actual measured stable full 60 in the two 60 modes**.
  Do not replace the GC573 with a local device, let alone accept the input of an unopened PS5 as an actual game.
  evidence `capture-mode-{4,22,38}-corrected.*.log`. 
  For the first time, mode4 parameters were merged when passing an array through PowerShell CLI, and the test went to the wrong entrance exit3;
  Instead, use the PowerShell script to pass the direct array call, retain the first log, and do not change the product mask.
- `veyra_yuy2_color_tests --4k` exit0, four 601/709 and range combinations,
  The maximum source color error is 1 8-bit code value, and the 1:1 rendering error is 0; alternating single-pixel brightness lines are retained.
  `yuy2-4k.*.log`. This excludes the additional luminance blur of the composition path, which is not measured with PotPlayer input.

### Six sets of actual video returns

The command is `scripts/acceptance/fg-utilization-matrix.py --exe <app/veyra.exe>
--native <User p001.mp4> --derived <nr-fg-followup-20260921/p001-derived1080.mp4>
--output <matrix-final> --temp <This round tmp> --seconds 30 --cases` Add six cases in the table below.
Additional watchdogs of 30 seconds and 45 seconds per process are executed sequentially. All six items are exit0/failed=false.
RTX5070, NR real-time internal 1920×1080, true super resolution using RTX Video SR quality3.
EXE SHA256 `29C0E9A6693EC46A44F6F362999CE8583535E2BE96323608F2957AB3854B8139`. 

| Case | Bounded tracking of last seconds | Submits/source commits per second | Interval P99 ms | NVML average GPU |
| --- | ---: | ---: | ---: | ---: |
| native-nr-dlss2 | 9.742 | 120.001 | 8.883 | 60.97% |
| native-nr-dlss6 | 5.367 | 287.329 | 16.790 | 90.37% |
| native-nr-xess2 | 13.633 | 60.001 Source Commit | 17.439 source interval | 61.75% |
| native-nr-xess4 | 13.634 | 59.998 source commit | 17.566 source interval | 88.34% |
| sr-nr-dlss6 | 7.750 | 148.393 | 17.103 | 91.07% |
| sr-nr-xess4 | 19.031 | 39.988 source submission | 40.501 source interval | 70.60% |

The statistical range must be distinguished: NVML takes 10 to 29 seconds; the final duration after the tracking ring is covered is as shown in the table.
It is not the average of the entire 30 seconds. The XeSS line only tests outer source submissions, and cannot treat 60 as the last 60, nor can
Put source×multiplier directly to claim physical screen FPS; no new grab output/scanout.
Native XeSS2/4 full run counts are generated at 1643/4929 respectively, true super resolution XeSS4 is generated at 2475,
But the cumulative count does not prove that the frames are displayed evenly.

DLSS6 native/real super resolution has 78/328 times >10ms gaps respectively in the last segment, corresponding to the same number of real-only groups;
These groups have both rejection and seeding status, and the two types of labels cannot be added to count as two dropped frames.
There is no discarded record of generated subframes in the last segment, but the cycle count of the entire segment shows 3/13 expired generated frames.
Therefore, "increase in the average number" and "no loss of generation at the end" do not constitute an average 6X acceptance pass.
True super resolution XeSS4 is still about 40 sources/s, with a total of 544 source previews skipped in cycles, and the heavy load problem has clearly not been resolved.
There is no interleaved comparison of old binary systems of the same period in this round, so 287 versus historical 268 and 148 versus historical 138 cannot be used to promote earnings.
The scheduling of these two backends has not been changed, and failed global release/fixed waiting/queue shrinking and other schemes have not been rerun.

## Full software closing and stopping conditions

All numbers in the general ledger have been dealt with; "Untouched" is not written as "Repair this round".
This round will accept C2/H1 contract repair and regression coverage; the previously accepted P010 upload optimization will continue to be retained.
Historical performance/flicker issues with D1/D2/X1–X4/F1 etc. are **not overcome**. The available evidence neither proves
It's all about hardware limitations, and there's no identified specific chokepoint that's untried, removable, and has no side effects.
According to the user's limited trial requirements, the performance experiment will be stopped this round and the test time will not be burned by changing parameters.

GC551/GC573/Elgato, 30/40/5090, and true HDR/cross-screen fast movement have not undergone this round of actual machine acceptance.
No retesting of all compression codecs, full large MKV/audio track, export mix, PS5/windowed capture or 24/30fps full scale matrix.
Shared enhanced images/export/audio have not been changed this round, and existing fixes without new failure evidence will continue to be retained.
This native capture does not have a valid PS5 game signal, and its true clarity or end-to-end display latency cannot be compared.
Independent denoising, XeSS/FSR output frame limiting, and native Reflex+FG are still undelivered boundaries;
Dolby Vision/NR overlay remains on hold and NVIDIA FSR4 remains withdrawn.

There is no new release package, and there is no merge of main/push/release. In the end, only local submission and checkpoint are required;
The git status, commit number and shutdown handover are registered in the work record with CURRENT_STATUS.

## acceptance principle

The test covers the failed branch of this modification, and the existing relevant regressions are run after the build passes;
Performance looks at source coverage, output interval and frame age simultaneously, not just average FPS.
If the new code fails, it will fall back to the corresponding state of the current round of archives, and the failure evidence will be retained.
When the existing functions have not been changed and there are no new counterexamples, no unfounded rewriting will be carried out to claim that it is "completely repaired".
