# Veyra Unified Repair Plan (2026-09-22)

This plan combines three same-day reviews:
[FG independent repair execution record](../reports/FG_INDEPENDENT_REPAIR_EXECUTION_2026-09-22.md)(implemented and short tested),
[Full software cleaning](../reports/WHOLE_SOFTWARE_SWEEP_2026-09-22.md)(45 new findings),
[ capture delayed review](../reports/CAPTURE_LATENCY_REVIEW_2026-09-22.md)(5 items can be reduced).
Baseline: Branch `codex/fg-independent-repair-20260922`, HEAD `d2dc95b`, archive
`checkpoint/pre-fg-independent-repair-20260922`. old ledger
[WHOLE_PRODUCT_ISSUE_LEDGER](../reports/WHOLE_PRODUCT_ISSUE_LEDGER_2026-09-22.md) The winning bid is
"Performance capping/suspension/withdrawal" items are not included in this plan.

> 2026-09-22 Implementation results: Batch 1-6 have been implemented, please see the item-by-item status, withdrawal and reasons for not being implemented
> [Execution record](../reports/UNIFIED_REPAIR_EXECUTION_2026-09-22.md). Below is the original text of the pre-construction plan.

## 0. General

- Tag each batch before starting work `checkpoint/plan-b<N>-pre-<date>`, constructed sequentially on the same isolated branch;
  A batch that has not passed the threshold will not enter the next batch.
- Each change is "minimally implemented once and revised with new evidence at most", otherwise withdrawn and written
  [Experiment Index](../reports/FG_EXPERIMENT_INDEX_2026-09-21.md). 
- Products are written uniformly `E:/项目/Veyra/{build,tests,logs,tmp}/plan-b<N>-<date>/`;Build and use today
  How to import vcvars within a session (`build-isolated.ps1` The subprocess path encounters D8050 on this machine,
  See execution record), the product exe is copied to `tests/.../app/`(The runtime library is junction).
- Agent only does 30 s short test and unit/contract test; more than 120 s, real card, multiple monitors, HDR screen, naked eye
  image quality is subject to user acceptance.
- Do not merge main, do not push, do not publish; update WORKLOG and the status column of this document at the end of each batch.

## 1. Completed (0th batch, waiting for long-term testing by users)

| serial number | change | control switch | Short test results | What do users look for in the long test? |
| --- | --- | --- | --- | --- |
| X1 | XeSS `frameRenderTime` Fax source cycle | `VEYRA_DISABLE_XESS_SOURCE_TIMING=1` | Eliminate provider bistability (old path 38 vs 54 sources/s), 4.3 ms within group | True super resolution +NR+4X 120 s is stable ≥45 sources/s, no longer falling to 38 |
| F2 | ≤2 frame preview skip frame preservation NR/XeSS/DLSS history | `VEYRA_TEST_PREVIEW_SKIP_RESET=1` | Reset 177→1, original frame interval p95 29→22 ms | Whether to add smear in fast motion; if yes, change it `<=1` or withdraw |
| F3 | DLSS over-budget modification can present 2X groups | `VEYRA_TEST_FG_NO_REDUCED=1` | Native 6X long gap 73→3, p95 16.7→8.5 ms | Whether the 6X/2X group alternation is detectable; the UI has prompted the current pair of 2X |
| F4 | Record refresh rate and DXGI frame statistics difference | `VEYRA_TEST_NO_DISPLAY_STATS=1` | All application submissions on this machine at 100 Hz are scanned out | `display-stats` OK `notDisplayed` Is it even? |

Withdrawn and documented: X2 (XeLL off low latency, provider -15), X3 (Present worker thread, source 51→24/s).

## 2. Batch 1: UI correctness (estimated 1 day, low risk)

Goal: User-visible error feedback and overlays. All are local changes, no engine impact.

| serial number | Location | change | acceptance |
| --- | --- | --- | --- |
| D1 | `AppShell.cpp:399,773,790` | Delete forever hidden `statusBar`;Subtitle shortcut keys/auto-alignment/open failed text changed to 2 s toast (reuse `ColourStatus` or subtitle overlay top row);`EmptyHint` exist `currentFile.empty()\|\|s.failed` The actual reason for failure is displayed when | Manual: press Z/X/T/Y/B to get feedback; open the damaged file to see the specific reason |
| D3 | `AppShell.cpp:378,384` | `ColourStatus` non-empty time `MediaTitle` Width minus state width plus 8 px; the two no longer overlap | `ui-layout-dpi.py`; 720/960/1080/1280 four-wide screenshot |
| D4 | `AppShell.cpp:363,365` | `InspectorDrawer.x = max(w-384, g.left+244+76+8)` | Same as above,`w=720` No overlap |
| D5 | `AppShell.cpp:649` | `Master` branch check `requestSettings` Return value, restored when false `uiState.enhanced` and prompt (with `:636` consistent) | `ui-fg-backends.py`;Manual: XeSS 6X button status when request is rejected |
| D7 | `AppShell.cpp` `windowTimer` beginning | `if(veyra::ui::popupSelectorOpen())return 0;` | `veyra_popup_selector_tests`;Manual: Do not automatically close when opening the drop-down |
| D11 | `AppShell.cpp:592`, `SettingsWindow.cpp:1815` | status sink change `setText`; `message()` Remember that the previous text is not repeated `SetWindowText` | Manual: The bottom bar does not flash during XeSS downgrade |
| D15a | `AppShell.cpp:648` | `WindowMax` change `ShowWindow(SW_MAXIMIZE/SW_RESTORE)`; `:1308` 'V' excludes Ctrl | manual |
| B12 | `Subtitles.cpp:609,613,615,618` | Remove 4 empty "skipped" log lines | There are no blank lines in the log |

threshold:`veyra_ui_contract_tests`, `veyra_popup_selector_tests`, `veyra_subtitle_panel_tests`, 
`ui-layout-dpi.py`, `ui-fg-backends.py`, `ui-stack-budget.py` All passed; there is no new overlap in screenshot comparison.
Conditions for withdrawal: Either contract test fails or there is a new overlap in the screenshots.

## 3. Batch 2: UI Performance and Exit (estimated 1 day, low risk)

| serial number | Location | change | acceptance |
| --- | --- | --- | --- |
| D2 | `TelemetryWindow.cpp:43,53` | `WM_TIMER` First line `if(!IsWindowVisible(h))return 0;`;Save/restore before and after update `EM_GETFIRSTVISIBLELINE` and `EM_GETSEL` | Manual: The diagnostic panel can be scrolled and selected; the process CPU drops when the panel is closed |
| D6 | `AppShell.cpp:222,243`, `Subtitles.cpp:650` | `alignSubtitleToAudio` Increase `std::stop_token`, the packet reading loop checks every 64 packets; jthread lambda connects to token;`WM_DESTROY` inside `request_stop()` | Manual: Alignment in progress, close window ≤1 s, exit |
| D8 | `AppShell.cpp:1190,358,406–411`, `SettingsWindow.cpp:1217` | `WM_ENTERSIZEMOVE` period `WM_SIZE` Only dirty flags are set, merged by 16 ms timer `layout()`; `SetWindowRgn` Rebuild only when size changes; remove `RDW_UPDATENOW` | `ui-window-resize.py`, `ui-native-resize.py`;Log of layout times of dragging the border within 5 seconds |
| D9 | `AppShell.cpp:720,812`, `SeekPreview.h:23`, `CapturePanel.cpp:93–95`, `LiveStatusPanel.h:15,23` | Take once within tick `PlayerSnapshot` Pass reference; the three getters of CapturePanel share the same copy | Code review + above UI scripts |
| D10 | `AppShell.cpp:812` | Volume slider first `TBM_GETPOS` Judge and wait | manual |
| D12 | `AppShell.cpp:619`, `SettingsWindow.cpp:274–279` | Preference saving changed to 1 s merge delay (timer),`WM_CLOSE` Save immediately; the folded state no longer loads and then saves | `veyra_repair_preset_tests`;Manual: Continuously change settings and then restart to retain them. |
| D13 | `WorkspaceChrome.h:18` | Cache HFONT by (size,weight,dpi), clear when DPI changes | `ui-display-transition.py` |
| D14 | `SubtitleOverlay.cpp:43,74` | The signature removes zoom/center and instead rebuilds the DIB only when the size/content changes; only redraws when zoom/center changes. | `veyra_subtitle_overlay_tests`;Manual: middle-click dragging is smooth |
| D15b | `RemotePlayPanel.cpp:216`, `CapturePanel.cpp:64` | The worker uses the generation number + detached, and the result is delivered `PostMessage`;Global `std::future` Change members and be in `WM_DESTROY` before cancel | Manual: The window does not get stuck while the enumeration is in progress. |
| E4 | `ExportJobManager.cpp:40` | Wait up to 1 s after destructing cancel, and hand over to Job object KILL_ON_CLOSE after timeout | `veyra_export_worker_failure_tests` |

Threshold: All scripts from batch 1 + `ui-window-resize.py` + `veyra_subtitle_overlay_tests`; 
`ui-stack-budget.py` The stack is deep and does not retreat. The withdrawal conditions are the same as for the first batch.

## 4. Batch 3: Log and capture thread (estimated 1 day, at risk)

| serial number | Location | change | acceptance |
| --- | --- | --- | --- |
| C1 | `Log.cpp:101–108` | 4 `std::regex` change `static const`;Diagnostic event extraction moved to `mutex_` External (first format to local, then lock and only queue/write files) | `veyra_repair_contract_tests`; microbench: 1000 warn time-consuming |
| C3+ capture delay 3 | `CaptureCardSource.cpp:394–459`, `NativeCaptureSink.cpp:137` | Triple buffering: The callback holds the lock and only exchanges pointers and records timestamps.`copyCaptureSample` outside the lock;`log::warn` Limit frequency by count outside the lock | `veyra_capture_tests --rate-test`;Real card 4K60 30 s:`capture-callback entryToLockMs` p95 falling,`mailboxOverwritten` Not rising |
| C4 | `CaptureCardSource.cpp:429` | Compressed payload pre-allocated pool (by `compressedQueueLimit`+2) | `veyra_capture_compressed_tests` |
| C5 | `CaptureAudioSession.cpp:51–63` | `deque<float>` Change to ring shape `vector<float>` + Read and write cursors | `veyra_capture_audio_tests`, `veyra_audio_timeline_tests` |
| E1 | `NvencD3D12Encoder.cpp:28` | `check()` Only failures or first 8 records; one summary per second | `veyra_export_probe` 30 s export, number of log lines <100 |
| E5 | `EngineController.cpp:1601` wait | 4–5 info messages per second merged into one `player-second` OK; transfer the rest `verboseFrameLogs()` | Analysis script `analyze-fg-cadence.py`/`fg-independent-ab.py` Read new line instead |
| capture delay 4 | `EngineController.cpp` run() entry,`CaptureCardSource.cpp` The callback thread first enters | `AvSetMmThreadCharacteristicsW(L"Pro Audio")`, ignore the failure and record a log; exit `AvRevertMmThreadCharacteristics` | Real card 30 s:`real_callback_to_present_return` P99/max decreased |

Threshold: the above single test + `test-capture-version-comparison.ps1` 30 s A/B (user’s real card):
P50 does not regress, P99 decreases, and dropped frames do not increase. Withdrawal conditions: any real card indicator declines or `capture-discontinuity` New.

## 5. Batch 4: Decoding and Audio Resilience (estimated 1 day, at risk)

| serial number | Location | change | acceptance |
| --- | --- | --- | --- |
| B4 | `MediaFileSource.cpp:307–311` | `pts` Pick `frame->best_effort_timestamp`,Again `pkt_dts`, still untalented unknown | New single test material: naked H.264 ES;`veyra_source_tests` |
| B5 | `MediaFileSource.cpp:39` | Hardware decoding fails midway: record the current PTS, restart software decoding and seek back to the position, mark `Discontinuity` | `veyra_source_tests` Inject decoding errors |
| C2 | `MediaFileSource.cpp:52,173` | software decoding thread `min(4, hardware_concurrency())`;Only low latency capture limit 1 | 1080p60 software decoding 30 s `previewSkipped` decline |
| C6 | `WasapiAudioSink.cpp:358` | register `IMMNotificationClient`, the default is to actively rebuild the endpoint when the device changes (reuse the existing recovery path) | Manual: Unplug and plug in headphones during playback |
| C7 | `WasapiAudioSink.cpp:164–168` | Try to rebuild the resampler when the format changes; report failure `audioEndpointError` | `veyra_audio_track_output_tests` |
| E3 | `VideoExportJob.cpp:225–229` | Timeout/cancel settings specific `failureReason` | `veyra_export_worker_failure_tests` |

threshold:`veyra_source_tests`, `veyra_player_tracks_tests`, `veyra_multichannel_tests`, 
`veyra_capture_compressed_tests`; Three sections of handmade materials. Withdrawal conditions: Any existing material playback is regressed.

## 6. Batch 5: Engine hot path and capture delay (estimated 2 days, A/B required, medium to high risk)

For each independent checkpoint, use `fg-independent-ab.py` Stagger A/B for 30 s under the same working condition.

| serial number | Location | change | Estimated revenue | A/B decision |
| --- | --- | --- | --- | --- |
| A1 | `EngineController.cpp:727`, `PresentSink.cpp:27` | cache `IDXGIFactory1`/`IDXGIOutput6`,only `WM_DISPLAYCHANGE` Or rebuild when the monitor handle changes; query results are delivered by the UI thread | HDR operation saves 1–5 ms owner blocking every 2 s | HDR footage:`hdr-query-stall` is 0,`engine-stall` Number of segments decreased |
| capture delay 2 | `EngineController.cpp:650` `waitLive`, `DeadlineWait.h` | Wait for change to `WaitForMultipleObjects{ capture event, timer}`; capture callback `SetEvent` | Without FG approx. 0.5 ms | Real card:`mailbox_until_read` P95 down |
| capture delay 3b | `EnhanceGraph.cpp:1507`, `CaptureCardSource.cpp` | The callback writes directly to the upload heap three buffers and goes to AVFrame for transfer (connected to the third batch of C3) | 0.5–0.9 ms | Real card:`real_callback_to_ready` decline;`veyra_cpu_yuv_upload_tests` Pixel consistent |
| A2 | `EnhanceGraph.cpp:1327,2014` | `uploadFences_[parity]` Changed to fence after color conversion phase; FG output still consists of `generatedLeases_` Protect | SR+NR+6X reduces owner CPU blocking | `gpuReadyP95` decline;`frame-pool still leased`=0; `fgInvalid`=0 |
| capture delay 5 | `LivePairLatency.h:29,30` | margin `+10000`→`+3000`, step size `2500`→`5000` | 4X 1–2 ms | Real card:`real_ready_to_present_begin` decline,`generatedExpiredAfterEval` Not rising |
| A6+B3 | `EngineController.cpp:141,1151,1559`, `FrameFlowWindow.h:137` | `snapshot()` Copy first `snapshot_` release again `mutex_`;flow snapshot cache 100 ms;`:1151` Change dedicated getter | Reduce owner/UI lock contention | `engine-stall controlAndSchedule` Number of segments decreased |
| A4+A5 | `EnhanceGraph.cpp:1266,1344` | `DiagnosticEvent` Change POD; change members of histogram/sampling buffer | Save about 10 allocations per frame | `graphSubmitP95Ms` Not rising (may fall slightly) |
| A7+B7 | `CommandSlotRing.cpp:133`, `EnhanceGraph.cpp:2039` | Timestamp readback is only available under the profile switch Map;`fgDisableReadback_` Resident Map | Save 3–8 Maps per frame | Same as above |
| A8 | `EngineController.cpp:908–921` | Only when paused `refreshPausedFrame_`/present when view/size changes, otherwise wait 100 ms | GPU/CPU usage drops when paused | Pause 30 s Power consumption/occupancy |
| capture delay 1 | `AppShell.cpp:358`, `SubtitleOverlay.cpp:58` | **Measure first**: Professional mode (rounded region) vs full screen,`display-stats`/PresentMon's presentation mode; if Composed, the rounded corners are moved into the blit shader and the subtitle overlay is changed to be composited after the video blit | Possibly save one frame of synthesis (8–16 ms) | PresentMon `PresentMode=Hardware Independent Flip` |

Threshold: each A/B post-source rate,`epoch`, `gapsOver16_667ms` Do not regress more than two baseline fluctuations
(source rate ±3/s, gaps ±10); see the actual card indicators in each row. Retraction conditions: Any regression or new D3D12 bug.

## 7. Batch 6: Robustness (estimated 1 day, low risk)

| serial number | Location | change | acceptance |
| --- | --- | --- | --- |
| B2 | `EngineController.cpp:63`, `apps/veyra/main.cpp` | `SetUnhandledExceptionFilter`: write minidump to `logs/`, `Logger::flush()`; `run()` Outer SEH wrapper (helper without object destruction) | injection `VEYRA_TEST_RAISE_SEH`: The end of the log is complete and dmp exists |
| B1 | `EngineController.cpp:1319` | The required state of step lambda is included `LiveStepContext`, the lambda only captures it; declaration order plus `static_assert`/note | compile + `veyra_live_presentation_tests`, `veyra_fg_presentation_tests`, backend-switch |
| B6 | `FgRecoveryBudget.h:91` | Delete unreadable `recovering()` Or connect to UI | compile |
| C8/C9/E6 | `NativeCaptureSink.cpp`, `FFmpegVideoDecoder.cpp:643`, `CommandSlotRing.h:112` | Annotation level: EAGAIN cap associated with pool;`gpuCommandTimesMs_` Change to ring shape | compile |

## 8. User-determined items (not included in the batch, waiting for instructions)

| item | content | Influence |
| --- | --- | --- |
| U1 | capture delay "low latency file" default value (NR off/720 internal, FG off) | About 4–6 ms, image quality change delay; already a manual option |
| U2 | Is the upper limit of F2 2 frames or 1 frame? | Depends on the long-term smear look and feel |
| U3 | How F3's UI is presented (current "Target 6X / Current 2X" prompt) | user visibility |
| U4 | Batch 5 "capture delay 1" if confirmed Composed: Rounding corners into shader will change professional mode appearance | Appearance |

## 9. Make it clear not to do it

- Do not restore the XeSS suppress gate, do not cancel DLSS admission, do not add fixed waiting or buffering, and do not automatically reduce the magnification.
- No extrapolation is used instead of interpolation, and no timeline is presented backwards.
- No rewriting of the UI framework, no introduction of new dependencies, and no change of the NGX/XeFG calling sequence.
- The "estimated income" of Category A is not considered to have been measured; it will only be included after each A/B of the 5th batch.
- The withdrawn X2, X3, and all old directions in the experimental index will not be retried.

## 10. Time and sequence

| batch | content | expected | Agent threshold | User acceptance |
| --- | --- | --- | --- | --- |
| 0 | FG fix (completed) | — | Passed | 120 s long measurement, naked eye |
| 1 | UI correctness | 1 day | Contract test + screenshot | Spot check |
| 2 | UI performance and exit | 1 day | Same as above + scaling script | Drag feel |
| 3 | Logging and capture thread | 1 day | Single test + 30 s real card | 120 s real card |
| 4 | Decoding and Audio Resilience | 1 day | Single test + three pieces of material | Own materials |
| 5 | Engine hot paths and capture delays | 2 days | 30 s A/B | 120 s A/B, real card |
| 6 | Robustness | 1 day | Injection testing | — |

Batch 1 and 2 can be prepared in parallel but submitted sequentially; Batch 3 and 4 are independent of each other; Batch 5 depends on C3 of Batch 3.
At the end of each batch, "Revised/Withdrawn/Retained" is written in the "Status" column of this document, and the WORKLOG is updated.
