# The current repair status continues - the user has resumed execution on 2026-09-08

The latest user clarified: the upper limit of the test is **a single maximum of 300 seconds**, not the historical cumulative upper limit. In the handover below, "39.46 seconds remaining/accumulation shall not exceed 300 seconds/stop waiting for new sessions" have been replaced by this user instruction; the ledger history is retained and is only used for time-consuming reporting.

Three known issues and source frame counting doubts have been fixed. In the end, 18 joint regressions passed, and the independent read-only review passed this limited repair scope. The final state is `docs/REPAIR_V2_DELIVERY_2026-09-08.md` shall prevail; the old Phase field remains unchanged.

---

The following is the historical handover when the user stopped the previous round, not the current to-do:

# Veyra Repair v2 session handover - 2026-09-08

The user requested to stop the current work and continue it in a new session. This time only the handover will be saved, no code will be modified, build or tests will be run. Current status:`needs_review`, R1–R8 have achieved the main functions, R9 has not passed the final review; it cannot be claimed to be fully completed.

## New session entry and constraints

Project: C:\Users\123\Desktop\Veyra DLSS Video Player
Full original request: C:\Users\123\.codex\attachments\e80108b7-70bc-40ff-9259-349ad769d5cb\pasted-text.txt
Completely read the project files and original request required by AGENTS.md before reading this handover. The old Phase and historical gates are not certified this time; do not change the old Phase field or use the old gate to pass.

- Master Agent Only writer; user allowed independent read-only Reviewer.
- It is not allowed to accept capture card, download/modify SDK/runtime, submit/push/upload/package; protect the control surface and existing user changes.
- The cumulative limit for new running tests is **300 seconds**. ledger `logs/repair-v2/runtime-budget.json` Elapsed **260.5401069 seconds**, **39.4598931 seconds** remaining. Budgets should never be reset. Construction time is additional.
- All subsequent run tests pass `scripts/acceptance/repair-v2.ps1` Keep accounts; don’t rerun the whole thing (not enough budget).
- Initial HEAD d8f1964. The initial dirty patch, status, and control plane hashes are in `logs/repair-v2/r0-20260907/`. Among them, delivery.ps1 was originally dirty and was not changed in this round. Deleted validation/fixed_clips/test_h264_1080p.mp4 Do not restore.
- NR root directory and runtime_local/nvidia DLL original verification SHA256 E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E; addon SHA256 837B6A34D41C0EB75CB105AFEB5B985CFC72CB7F3A786C5DBB3F5415C45C978F. The addon is not loaded this round.

## Next step: Start by working on three final reviewer questions

Standalone read-only Reviewer `review_repair_r5_r8` The final conclusion is still needs_review and the following three clear problems were found. Old Reviewer sessions may not be renewed in new sessions and should be re-reviewed read-only from code and evidence.

1. **PTS quantification of legal CFR misjudged VFR**:`src/export/VideoExportJob.cpp`(Use rg to confirm the actual path) Currently, two frames are read in advance, fps is deduced at the first interval, and then verified by origin + count/fps, with a tolerance of max(0.0002, .02/fps). A legal 60fps, 1ms time base Matroska timestamp of 0/17/33/50ms will be pushed to 58.8235fps, and the third frame will be mistakenly rejected. Should be obtained from FFmpeg `r_frame_rate` Get candidate rational framerates (don't just use avg_frame_rate), combined with quantization error frame-by-frame verification of the source time_base, preserving unambiguous rejection of true VFR. Nominal rate and timestamp quantum are exposed in FFmpegDemuxer / MediaFileSource / SourceInfo. Add pure logic quantized CFR/VFR testing and do meaningful short tests with actual quantized containers within the remaining budget. The previous avg_frame_rate scheme and the first interval scheme have failed, do not repeat them.
2. **Fields missed in parameter rollback**: Manually restore the EnhanceGraph::Desc field when EngineController parameter transaction fails, missing `enableNvofStandalone`. It is possible to restore NR on but there is no flow. The complete oldDesc is saved at the beginning of the transaction. If it fails, the entire structure is restored directly to avoid omissions. Check that Desired/Applied is consistent with the diagram status.
3. **B5 diagnosis loses the actual failure code**: NvOfSession's nvOFInit and other actual failure codes, DlssFgBackend Create/Evaluate/SEH currently only writes Info, and DiagnosticHistory only receives Warn/Error. The failed branch must write Error with a real return code; check the SR similar path. Logger resolves NVOF status/st aliases. Don't change all success Info to errors.

Another doubtful point that has not been processed by the main Agent: FrameIdentity.sourceFrameId currently comes from the number of internal processing of the graph; the parameter modification recalculation cache frame will be incremented and looks like a new source frame, and the source frame count may also include recalculation. The need to pass FramePacket.sequence and separate the actual source frame/image processing count should be reviewed; this is a matter to be verified and should not be considered confirmed or fixed.

## Implemented content (still subject to final review)

- R1: ResolutionPlan, EnhancementSettings, FrameBatch, metrics/diagnostic contracts.
- R2/R4: Shared leased FrameBatch real 2/3/4X; generated six texture slots, source/generated frames with fence/lease; NGX MultiFrameCount=N-1, Index1..N-1; shared GPU status per pair, complete warmup, avoid warmup/source ID conflicts. Presenter/NVENC both consume the actual generated frames; the tail Hold explicitly single column. High-precision deadline wait fixes rhythm problems caused by Sleep.
- R3: source-resolution NVOF is shared once; 4K SR base and NR1080 internal processing are separated, area downsampling, guided residual composite; native NR is optional, and video export is native. Added NrDownsample/NrResidualComposite/FlowAdapt shaders.
- R5: Persistent worker thread, single-slot command queue, UI non-blocking open/stop/export; Desired/Applied overall snapshot transaction; parameter modification recalculates the cache frame, does not reopen the media; fails to rebuild the old image and rolls back. CommandSlotRing discardRecording fixes the allocator E_FAIL caused by not closing the command list after injection failure. 7 NR versus 5 residual controls. PresetStore version1 strict whitelist, temporary file Flush/verification/atomic replacement, CRUD/default, bad file retention to prevent overwriting; path runtime_local/user-presets.v1. Export frozen settings.
- R6: The third level of NVOF uses SDK FAST20/MEDIUM10/SLOW5; caps/actual application record, and does not downshift silently if it fails. ContentCadence detects moving content 30/50/60; the manual mode is "identify target" and does not resample; if it does not match, the source PTS is retained and a warning is given, and static cannot be confirmed.
- R7: GPU source/base reference of the same frame, press and hold/switch/split screen comparison; actual source frame identification during comparison to avoid pretending that the original frame is a generated frame. GPU query ring records color/SR/flow/NR/residual/FG real time of each subframe/batch/blit; CPU decode/submit/wait separate. flow is the queue interval containing synchronization. Diagnosis bounded64, deduplication, time/level/size/identity, desensitization, copy after preview.
- R8: Chinese main interface and independent settings/statistics/diagnosis window, DPI scaling, F11/Alt+Enter/double-click/Esc for full screen, hold V for the original image; multi-screen physical DPI has not been tested.

Key file press rg Positioning: EngineController.h/cpp, EnhanceGraph.h/cpp, FrameBatch.h, ResolutionPlan.h, EnhancementSettings.h, VideoPresenter.h/cpp, VideoExportJob.cpp, CommandSlotRin g.h/cpp, NvOfSession.h/cpp, DlssFgBackend.cpp, GpuTimer.h, ContentCadence.h, PresetStore.h/cpp, SettingsWindow/TelemetryWindow/DiagnosticWindow/DpiWindow, apps Main window, Logger/DiagnosticEvent/Redaction, shaders, tests/tools probes, scripts/acceptance/repair-v2.ps1, CMakeLists.txt. CMake adds base PUBLIC /utf-8 to solve the problem of Chinese diagnostic compilation and encoding.

## Recent build and joint testing evidence

latest build `logs/repair-v2/r0-20260907/build-r9-final.log` / `.json` exit0, about 5.2 seconds. After building, only the acceptance script has been modified; the above three problems have not been fixed yet.
Build command:
`powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root (Get-Location).Path -Preset x64-release`

Recent joint inspections:`logs/repair-v2/joint-bb22bfa233ee455ca030ba0eccdf5a86/result.json`, 15 software checks for exit0, but **cannot cover issues discovered by subsequent static reviews**. All paths are logs/repair-v2/<ID>/: 

| Case | Run ID |
|---|---|
| contracts | 82e26684824b43b0a29c52044d584cc9 |
| presets | 7e2f6c8adddb495991cb97fada187f24 |
| shaders | a64e0260509c43abba2fdd022a8e1177 |
| parameters | 3690e4226b074001bbe8f05f79b39c85 |
| fg2nr | fad542280b924d06b8d7de7159dd863e |
| sr4k | bfa154a8d3ac432588bf3c619cf6d63d |
| mfg3 | 8a83b2d3e6ca4b9585dee369c07fd775 |
| mfg4 | af7dabcc9d014b089cc4692665bde42c |
| player3 | 0e517e61610e435f9a8c047f4902c416 |
| settings | 1cfc480ddd1541eea16710b8b702459f |
| uicases | f48ae659f4c54d00be06564bc8a7c48e |
| rollback | 0670bad8af2f4e00be5fdb2d023eeeac |
| exportaudio | 002248981d4b4cc89e64968b94703171 |
| exporthevc | 38d99acd68cb4f56a61da23f74c29e47 |
| cancel | 55c595bbc7224f34b12cdb892a55a44d |

Other useful evidence:
- Native4K NR 67ef0bf4657949acb1407d6abbe17445; 4K realtime bd6002fad6b64601a0a27596f7b322f9. 
- Flow performance fe1b2f140bb641d8b66a724ac347cd0f; quality db08c5f37bc0480dbb7906d7e0361211. 
- Visible UI 4X 6fa48edc0ba74ac5b69c26cd98fcaaab, 600 real +1797 generated /10 seconds of media; the entire 35 seconds of the visible window test has been accounted for. The internal full-screen key combination is asserted; the actual cross-monitor and photon delays are not measured.
- Real 12 source frame content testing: 2X11, 3X22, 4X33 generated, pixel position/hash/nonblend verification. Short export 24 source +69 generated +3 Hold =96, 240fps, 1 AAC reserved for audio track testing.
- Parameter pixel experiment (63d5f8cb4b714989a5d5892b7cf1c2f4, combined with similar parameters): intensity MAE3.2311, tone2.02611, structure1.85625, style3.78421, autoMask0.344721; **skin1.5 and UI1 pixels have no change, and the effect is not confirmed**. Residual total0/1 MAE3.2323. Don't equate API Applied with image quality, which has a proven effect.
- Injecting faults using VEYRA_TEST_REJECT_NR_STYLE2 is artificially rejected before NGX and is not a real GPU fault. Initial d784238819db45bebba98667b1a2f97e failed; discardRecording repaired 577779a82200443fabb708a576b9600b and rolled back style0/intensity1/original location successfully.
- HEVC first time 7ef9e5b105a24a2bbbbde302d1dd6e9c was rejected due to avg60.1 vs actual 60; the first interval solution 7165627cfef64d999548b5fa8aab604d passed, but still had the above quantified CFR defects.
- Initial MFG failures and runner exitCode=null failure records are retained and timed and must not be deleted/hidden.

## The ending is not yet complete

1. Fix three review questions; only do targeted builds and short tests to ensure a total budget of 39.4598931 seconds remaining.
2. The independent read-only Reviewer will re-examine the document and it will not be approved without a true conclusion.
3. Verify that the control plane hash listed in protected-before.json has not changed, the runtime identity, git diff --check; read the final EXE hash.
4. Update docs/WORKLOG.md, DELIVERY_STATUS, USER_GUIDE, loop/EVIDENCE.md/JOURNAL.md, and complete the final delivery report; retain the old Phase history fields. This handover has been filled with the STATE repairV2 field pointing to the current status.
5. Summarize the real command/exit codes, all running times (including failures), build time separately, actual generated/Hold/PTS/size/Applied and parameter effects. The p50/p95 of gpu-timestamp can be counted offline without the need to run new tests.
6. Real card, actual scan output/photon delay, multi-screen DPI, long-term stability, wide scene image quality are not implemented; the license is not resolved, it is only for local experimentation, and it is not completed for public release.

The only next code task at present: fix CFR quantitative verification; then handle the complete Desc rollback and failure code diagnosis. The user's request to stop this time must be explicitly continued by a new session.

