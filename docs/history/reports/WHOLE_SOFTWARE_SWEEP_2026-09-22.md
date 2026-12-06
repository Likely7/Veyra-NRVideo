# Full software cleaning, troubleshooting and rectification plan

Date: 2026-09-22. baseline `codex/fg-independent-repair-20260922` `dc2e76a`(Including today's FG fix).
Method: Read-only source code audit (engine/pipeline/gfx is checked point by point by myself; UI/source/sink is sampled by myself after being read through by the audit agent
Review key items) plus evidence of existing operations. Each item listed in this article has `file:line`, new performance tests were not run;
"Estimated revenue" is an estimate based on the code path, not an actual measurement. Already have a ledger
[WHOLE_PRODUCT_ISSUE_LEDGER_2026-09-22](WHOLE_PRODUCT_ISSUE_LEDGER_2026-09-22.md) inside
Unresolved items are not listed repeatedly, only new discoveries or new evidence are listed this time.

Judgment caliber: **confirmation** = the code path is established and trigger conditions can be given; **inference** = the code is established but user visibility depends on it
Working conditions; **suspicious** = requires an experimental confirmation. The line number corresponds to this working tree and will be positioned by symbol in the future.

## 0. Overview

| category | number of items | highest priority |
| --- | --- | ---: |
| A Engine/pipeline performance drag | 8 | P1 |
| B engine/pipeline hidden bugs and life cycle | 7 | P1 |
| C input source/decoding/audio | 9 | P1 |
| D UI interaction and drawing | 15 | P1 |
| E Log/Diagnostics/Export | 6 | P2 |

None in the database `TODO/FIXME/HACK` annotation;`WM_ERASEBKGND`, double buffering,`WS_CLIPCHILDREN`, DPI merge
Refresh, full-screen switching, seek preview solo, export process isolation, and preference atomic writing have all been verified as correct and are not included.

## A. Engine/pipeline performance drag

| serial number | Location | question | trigger/cost | determination | minimal fix |
| --- | --- | --- | --- | --- | --- |
| A1/P1 | `EngineController.cpp:727–732`, `PresentSink.cpp:27–58` | When HDR input or Video HDR is turned on, the owner thread calls `displayHdrActive()`: `CreateDXGIFactory1` + Enumerate all adapters/outputs + `GetDesc1` | About 1–5 ms each time (driver side), on the owner thread, similar in magnitude to the user's "intermittent stutter" cycle; only affects HDR conditions | confirm | cache `IDXGIFactory`/`IDXGIOutput6`, only in `WM_DISPLAYCHANGE`/Rebuild when monitor changes; query moved to UI thread to deliver results |
| A2/P1 | `EngineController.cpp:1327`, `D3D12DeviceContext.cpp:274` | `graph.process` Entrance `waitForFenceValue(uploadFences_[parity])` Is the CPU blocked waiting,`uploadFences_` Assignment after FG (`EnhanceGraph.cpp:2014`), that is, waiting for the completion of "the entire set of GPU work containing FG two frames ago" | DLSS 6X 19–24 ms per group GPU, work is usually completed two frames ago, but will periodically block owner for ms under SR+NR+6X; this is `gpuReadyP95` One component of 25 ms | infer | Change the upload fence to the fence in the "upload + color conversion" stage (in `submitAndSignal` recorded before FG), FG output uses existing `generatedLeases_` Protect |
| A3/P2 | `EngineController.cpp:1303,1314,1319` | 2 per source frame `make_shared` + 1 big catch `std::function`(capturing 12 values), plus `LiveGpuScheduler::push` of `std::function` copy | ~3–4 heap allocations per frame, negligible at 60 fps, but at 6X step lambda touches shared_ptr every execution | confirm | 2 pre-allocated `CompletionWatch`/`LiveStepState` Object pool (occupancy limit 2) |
| A4/P2 | `EnhanceGraph.cpp:1266–1268` | Constructed per frame `DiagnosticEvent`(8 `std::string` + `std::to_string`)and `move` to thread_local | About 8 string allocations per frame, only read during warn/error | confirm | Instead only store the POD (identity, resolution, pointer to static string), or only the `verboseFrameLogs()` time structure |
| A5/P2 | `EnhanceGraph.cpp:1344–1360` | per frame `std::vector<double> hist(256)` + `std::vector<uint8_t> sample(2304)` + `previousLuma_` move; CPU samples 64×36 pixels | 2 allocations + 2304 memory accesses per frame; is this read from the GPU texture under the hardware decoding path? No, when reading from CPU frame, hardware decoding `sampleLuma` Walk `frame->data[0]`,D3D12VA frame `data[0]` yes `AVD3D12VAFrame*`, won’t go here | Confirm (only software decoding/upload path) | Reuse member buffer; for histogram `std::array<double,256>` |
| A6/P2 | `EngineController.cpp:1151,1460,1559,1601` | 3–4 times per source frame `frameFlow->snapshot()`, each time a deep copy is made within the mutex `FrameFlowMetrics`(4 `std::array` + optional), and do this on 8192 timing rings every 250 ms. `nth_element` | Each frame is about 1 KB copied ×4, plus the UI thread copies 3 times every 100 ms (see D); mutual exclusion competition between owner and UI | confirm | `:1151` Just Fg1 p95, changed to dedicated getter;`:1559` Once per frame; fetch once on UI side |
| A7/P2 | `CommandSlotRing.cpp:133–141` | every time `acquire` All `Map/Unmap` Timestamp readback buffering (3–8 times per frame) and `push_back` arrive `gpuCommandTimesMs_`(No more recording or cleaning after the 16384 upper limit) | Multiple Map calls per frame (driver lock), and the diagnostic vector silently fails after 16384 | confirm | only `verboseFrameLogs()` Or read back under explicit profile switch; vector changes to circular shape |
| A8/P3 | `EngineController.cpp:908–921` | Pause loop every 16 ms:`drainLivePresentation()`(cancel scheduler) + `present()` same frame + `sleep_for(16)` | Re-blit the same frame and present it 60 times/second when paused; the provider is still fed frames when XeSS is paused | confirm | After pause only in `refreshPausedFrame_`/Present when size changes/view changes, otherwise `WaitMessage`-Wait 100 ms |

## B. Engine/pipeline hidden bugs and life cycle

| serial number | Location | question | failure scenario | determination | minimal fix |
| --- | --- | --- | --- | --- | --- |
| B1/P1 | `EngineController.cpp:1319` step lambda `[&]` | capture the entire `run()` scope reference, including `nowMs`, `audioPipe`, `cadence`, `presentationEffective`, lambda in `LiveGpuScheduler` At most 2 source frames survive in the queue;`run()` Before exiting `OnExit stopPresentation` First `liveScheduler.reset()`, the order is correct | There are currently no overhangs; but any `stopPresentation` New local variables declared later will be dangling when referenced by lambda, and the compiler will not report an error. | Inference (structural risk) | Collect the state required by step into one `LiveStepContext` Structure, lambda only captures its reference; add static assertions/annotations to lock the declaration order |
| B2/P1 | `EngineController.cpp:63` `dispatch()` | capture only `std::exception`; SEH (access violation, NGX internal exception) directly terminates the process, no log flush | When the NGX/XeSS runtime library crashes, the last 250 ms of the diagnostic log are lost, and the user only sees the program disappear. | confirm | `run()` outer layer plus `__try/__except` wrapper (standalone helper without object destruction) and in filter `Logger::flush()`;or process level `SetUnhandledExceptionFilter` Write minidump + flush |
| B3/P1 | `EngineController.cpp:141–159` `snapshot()` | exist `mutex_` call within `activeFlow_->snapshot()`(another mutex + possible `nth_element`), while the owner thread is at 36 per frame `lock_guard(mutex_)` | UI 3 times every 100 ms, setting window 4 times/second, diagnostic window 4 times/second: owner is `mutex_` Waiting on will enter `engine-stall` of `controlAndSchedule` Segment (segment of p90 58 ms has been observed, although the main reason is Present) | infer | `snapshot()` Copy first `snapshot_` release again `mutex_`, and then take the flow snapshot; the flow snapshot result is cached for 100 ms |
| B4/P2 | `EngineController.cpp:967` + `MediaFileSource.cpp:307–311` | Any decoded frame `pts==AV_NOPTS_VALUE` Right now `status("Video decoding or timestamp error",true)` Off the air; the decoder has been calculated `best_effort_timestamp` (`FFmpegVideoDecoder.cpp:701`) but the source is not used | Naked H.264/partial TS/AVI will stop the whole segment if pts are missing in one frame. | confirm | source side `pts` Pick `best_effort_timestamp`, then degrade `pkt_dts`; An error will be reported if it is still unknown. |
| B5/P2 | `MediaFileSource.cpp:39` | hardware decoding → software decoding fallback only allowed `framesRead_==0` | Drive/Pool failed mid-play (`receiveStatus()==Error`) Directly "Video decoding failed" | Confirm (there is a comment explaining the first frame strategy) | Failed to record the current PTS, restart software decoding and seek back to the position, reset the history |
| B6/P2 | `EngineController.cpp:1091` + `FgRecoveryBudget` | When setting revision changes `fgBudget.reset()`, but under the XeSS backend `fgBudget` Never feed samples,`fgBudgetLimited` Snapshot field is always false; DLSS side `recovering()` no one reads | No functional error; dead state | confirm | delete `recovering()` Or receive a UI prompt |
| B7/P3 | `EnhanceGraph.cpp:2039–2043` | Each generated frame `resolveFrame` hour `Map/Unmap` 4-byte readback | 6X 5 Maps per source frame;`Map` The driver calls non-GPU wait, which is cheap but can be combined. | confirm | Once Map is resident (READBACK heap allows persistent mapping), read-only pointer |

## C. Input Source/Decoding/Audio

| serial number | Location | question | Visible to users | determination | minimal fix |
| --- | --- | --- | --- | --- | --- |
| C1/P1 | `Log.cpp:101–108` | Each warn/error is globally `mutex_` 4 internal structures `std::regex`(Compilation millisecond level) Then `fflush`;The caller contains capture callback thread (`CaptureCardSource.cpp:409/418/435`, and in capture `mutex` (inside), audio thread | The capture callback and audio thread are queued on the log lock during the warning storm; this is one of the software-side candidates not excluded by ledger C1's "1-second power outage" | confirm | `static const std::regex` Pre-compilation; diagnostic event extraction is moved outside the lock; only counting is done within the capture callback, and frequency-limited recording is outside the lock |
| C2/P1 | `MediaFileSource.cpp:52,173` | ≤1080p software decoding uses only 1 thread | Without hardware decoding 1080p60 H.264/HEVC software decoding is slower than real time → stutter | confirm | `min(4, hardware_concurrency())`, only low latency capture limited to 1 |
| C3/P1 | `CaptureCardSource.cpp:394–459` | 4K frames `copyCaptureSample`(memcpy 12–24 MB) in capture `mutex` Inside,`tryRead` Same lock | owner during callback `tryRead` Blocked for ~1–3 ms/frame; not related to A/B but adds to owner budget | infer | Double buffering: The callback holds the lock and only exchanges pointers, and the copy is performed outside the lock. |
| C4/P2 | `CaptureCardSource.cpp:429` | Compression path per sample `vector::assign` New allocation (MJPEG 4K MB) in lock | Assign jitter into capture callback | confirm | Pre-allocated payload pool |
| C5/P2 | `CaptureAudioSession.cpp:51–63` | `pull()` sample by sample `deque` copy with `pop_front`(8ch/48k approximately 3840 times per 10 ms) | and `push()`(capture thread) lock contention | confirm | ring `std::vector<float>` + cursor |
| C6/P2 | `WasapiAudioSink.cpp:358,633` | Render endpoint fixed default device, None `IMMNotificationClient`;Retry 500 ms after device switching error | When plugging or unplugging the headset, mute the sound first and then report the error and then restore it. | confirm | Register for endpoint notifications and proactively rebuild when default device changes are received |
| C7/P2 | `WasapiAudioSink.cpp:164–168` | Decoding audio layout/sampling rate changes mid-stream just writes log and `stopFlag_=true`, `snapshot_.status` Not updated | Silent and silent UI | confirm | Report `audioEndpointError` and try to rebuild resampler |
| C8/P3 | `NativeCaptureSink.cpp:137–149` | `Receive` exist `recursive_mutex` Internal callback (including 4K memcpy),`Stop()/GetState()` Blocked by the entire callback | Turn off delay only | Confirm (acceptable by DirectShow semantics) | Processed together with C3 |
| C9/P3 | `FFmpegVideoDecoder.cpp:643` | The EAGAIN buffer limit is 16 frames. In D3D11VA, each frame holds a pool surface. | Currently, the caller receives immediately after sending, which is difficult to trigger. | suspicious | Annotation level reminder, the upper limit is changed to be related to the pool size |

## D. UI interaction and drawing

| serial number | Location | question | Visible to users | determination | minimal fix |
| --- | --- | --- | --- | --- | --- |
| D1/P1 | `AppShell.cpp:399,773,790` | `statusBar` every time `layout()` All were `pos(...,false)` Hide, but subtitle shortcuts/auto-align/failure reason text are written into it | Press Z/X/T/Y/B, automatic alignment, no feedback on the screen when opening fails;`s.status` Reason for failure never shown | confirm | route to visible `ColourStatus` or subtitle overlay 2 s toast;`EmptyHint` exist `currentFile.empty()||s.failed` real display |
| D2/P1 | `TelemetryWindow.cpp:43,47,53` | Diagnostic panel 250 ms `SetWindowText` The entire EDIT; also runs when the panel is hidden (`WS_CHILD` Even if invisible, still collected `WM_TIMER`) | Users cannot scroll/select in diagnostic text; full snapshot + string assembly is added every 250 ms throughout the process | confirm | `WM_TIMER` First line `if(!IsWindowVisible(h))return 0;`;Save/restore before and after update `EM_GETFIRSTVISIBLELINE`, `EM_GETSEL` |
| D3/P1 | `AppShell.cpp:378,384` | `ColourStatus`(x=tw−600...tw−160) and `MediaTitle`(right end tw−162) areas overlap and both are opaque;`front()` MediaTitle only | Set the status text to be covered by the file name/flashing with each other | confirm | Shrink the MediaTitle width when the status is not empty, or stand on a separate line |
| D4/P1 | `AppShell.cpp:363,365`, `WorkspaceChrome.h:11` | Professional mode `w<772` hour `Save`[312,388] and `InspectorDrawer`[336,412] overlap 52 px (minimum width 720) | The two buttons cover each other and the click hits are confusing. | confirm | Drawer x takes `max(w-384, g.left+244+84)` |
| D5/P1 | `AppShell.cpp:649` | Total boost switch ignore `requestSettings` Return value; when the ability gate is rejected `desired_` constant,`masterPendingRevision` The rollback condition never holds | The button says "On" but the engine is still off | confirm | Restore immediately when false is returned `uiState.enhanced` and prompt (`enhancementCommand` :636 has done so) |
| D6/P1 | `AppShell.cpp:222,243`, `Subtitles.cpp:650–670` | `subtitleAlignWorker` The lambda of jthread is not connected `stop_token`, alignment loop without cancellation check (upper limit 1800 s); static destruction `join()` | Close the window while the alignment is in progress, and the process will hang in the background until the analysis is completed;`WM_DESTROY` Still writing logs after engine is released | confirm | `alignSubtitleToAudio` Increase `stop_token`, read packet loop check;`WM_DESTROY` inside `request_stop()` |
| D7/P1 | `PopupSelector.h:68` | Pop-up window nesting `GetMessageW(nullptr)` Loop distribution main window `WM_TIMER`, `windowTimer` Nei Ke `layout()`/`MessageBoxW`/`openFile` | The menu is automatically closed by layout refresh; modal nests modal; similar to the historical "UI stack exhaustion" | confirm | `windowTimer` beginning `if(popupSelectorOpen())return 0;` |
| D8/P1 | `AppShell.cpp:1190,358,406–411`, `SettingsWindow.cpp:1217` | Interactively zoom each `WM_SIZE` whole `layout()`: New `SetWindowRgn`, about 25 times z-order `SetWindowPos`, `RedrawWindow(RDW_UPDATENOW)` Synchronous repaint of color page | Drag border stutter, control jump | confirm | `WM_ENTERSIZEMOVE` During this period, the layout is merged into a 16 ms timer; the region is only rebuilt when the size changes; go `RDW_UPDATENOW` |
| D9/P2 | `AppShell.cpp:720,812`, `SeekPreview.h:23`, `CapturePanel.cpp:93–95`, `LiveStatusPanel.h:15,23`, `SettingsWindow.cpp:1809` | 4–7 complete times per 100 ms tick `PlayerSnapshot` Copy (including wstring, vector, metrics array, flow snapshot) | Superimposed with B3, owner mutually exclusive competition | confirm | Take a snapshot within a tick and pass the reference; the three getters of CapturePanel are shared |
| D10/P2 | `AppShell.cpp:812`, `Theme.h:121,45` | Volume slider unconditional every 100 ms `TBM_SETPOS` → unconditional `InvalidateRect` | Redraw slider every tick | confirm | Same as seekBar first `TBM_GETPOS` Judge and wait |
| D11/P2 | `AppShell.cpp:592`, `SettingsWindow.cpp:1815` | status sink direct `SetWindowTextW`(no diff); yes `backendWarning` every 250 ms `message()` | Bottom bar text flickers at 4 Hz during XeSS/FSR downgrade | confirm | For sink `setText`; `message()` Remember the previous text |
| D12/P2 | `AppShell.cpp:619`, `SettingsWindow.cpp:274–279` | Any pull-down changes on the displayed page will be written to the disk simultaneously (`CreateFile/WriteFile/Flush/MoveFileEx`); fold and click to load first and then save | UI thread disk IO | confirm | 1 s merge delayed save, or `WM_CLOSE` Save in one place |
| D13/P2 | `WorkspaceChrome.h:18`, `LiveStatusDashboard.h` | The dashboard draws 20–40 texts every 250 ms, each `CreateFontW/DeleteObject` | GDI object jitter | confirm | Cache HFONT by (size,weight,dpi) |
| D14/P2 | `SubtitleOverlay.cpp:43,74` | Signature contains `preview.zoom/center`, zoom/drag re-starts every tick `CreateDIBSection`(4K ~33 MB) and GDI+ redraws the entire image | Stutter when dragging with middle button | confirm | Reuse DIBs and rebuild only when size changes |
| D15/P3 | `AppShell.cpp:648,1308`, `RemotePlayPanel.cpp:216`, `CapturePanel.cpp:64` | "Maximize" button actually performs full screen; 'V' does not exclude Ctrl; panel destroyed in UI thread join worker thread; global `std::future` Block device enumeration on exit | Semantics/Exit Delay | confirm | respectively:`SW_MAXIMIZE`;examine `VK_CONTROL`;The worker is detached using the generation number |

## E. Log/Diagnosis/Export

| serial number | Location | question | determination | minimal fix |
| --- | --- | --- | --- | --- |
| E1/P2 | `NvencD3D12Encoder.cpp:28,33,35,157` | `check()` Unconditional info logs, 3 per frame; 4X 60fps export 720 lines/second + 250 ms flush | confirm | Only failures or first N times recorded |
| E2/P2 | `Subtitles.cpp:609,613,615,618` | `detail` When no value is assigned, "auto align skipped:" is printed, and each successful alignment generates 4 empty misleading logs. | confirm | Delete these 4 lines |
| E3/P2 | `VideoExportJob.cpp:225–229,274` | `resolveGeneration` 2 s timeout/cancel not set `failureReason`, the user only sees the generic failure copy | confirm | Set specific reasons |
| E4/P2 | `ExportJobManager.cpp:40` | Destruction `WaitForSingleObject(process,5000)`; When exiting, if the worker is stuck in NVENC drain (maximum 10 s per slot) for 5 s | confirm | The exit path is first canceled and then limited to 1 s. The timeout is handed over to the Job object KILL_ON_CLOSE. |
| E5/P3 | `EngineController.cpp:1601` (`output-queue` OK) etc. | Fixed 4–5 info logs per second (player-timing/present-deviation/output-queue/frame-trace/present-cost/display-stats), 30 s running log 200 KB | confirm | Merge into one JSON line or change to `verboseFrameLogs()` Lower output |
| E6/P3 | `CommandSlotRing.h:112` | `gpuCommandTimesMs_` After reaching 16384, it will no longer be recorded and will not be cleared. | confirm | See A7 |

## F. It has been verified that there are no problems (no further troubleshooting)

`WM_ERASEBKGND` Each window returns 1 and `PaintBuffer` double buffering;`WS_CLIPCHILDREN/CLIPSIBLINGS` complete;
`WM_DPICHANGED` use `PostMessage` Merge; ALT+ENTER/F11/ESC/double-click the full screen path to match and save
`WINDOWPLACEMENT`; `SeekPreview` Solo;`ExportJobManager` Process isolation + Job KILL_ON_CLOSE;
`UiPreferenceStore` Atomic replacement; file `seek()` `flushBuffers` + epoch + `discardBefore`; 
`SubtitleLoader` `interrupt_callback` Cancellable,`cuesAt` Two points; D3D12 debug layer only test tools are enabled;
Command slot ring 16 slots in all heavy load operations `slotWaits=0`; NVOF output queue side Wait No CPU waiting;
`FrameFlowWindow` Each container has an upper limit;`LivePairLatency`/`FgRecoveryBudget` The sample has 64 caps with time expiry.

## G. Correction plan

### G1. Batch and sequence

Prioritize according to "user visible × low risk", each batch has an isolation checkpoint, a minimum implementation, and then the next batch after regression.

| batch | content | Involving documents | regression threshold |
| --- | --- | --- | --- |
| Batch 1: UI Correctness (1 day) | D1, D3, D4, D5, D7, D11, D15 (maximizing semantics) | `AppShell.cpp`, `SettingsWindow.cpp`, `PopupSelector.h` | `veyra_ui_contract_tests`, `ui-layout-dpi.py`, `ui-fg-backends.py`;Manual: 720/960/1080 three-width screenshot comparison, button status when ability gate is rejected |
| Batch 2: UI Performance and Exits (1 day) | D2, D6, D8, D9, D10, D12, D13, D14, E4 | Same as above + `TelemetryWindow.cpp`, `SubtitleOverlay.cpp`, `WorkspaceChrome.h`, `Subtitles.cpp`, `ExportJobManager.cpp` | Drag the border within 5 s `WM_SIZE` Log of times and layout time consumption; close the window during alignment and exit in ≤1 s;`ui-stack-budget.py` |
| Batch 3: Logging and capture thread (1 day) | C1, C3, C4, C5, E1, E2, E5 | `Log.cpp`, `CaptureCardSource.cpp`, `CaptureAudioSession.cpp`, `NvencD3D12Encoder.cpp` | `veyra_capture_tests --rate-test`;Real card 4K60 120 s:`capture-callback entryToLockMs` p95 dropped, nothing new `capture-discontinuity`;Export the number of 30 s log lines |
| Batch 4: Decoding and Audio Resilience (1 day) | B4, B5, C2, C6, C7, E3 | `MediaFileSource.cpp`, `FFmpegVideoDecoder.cpp`, `WasapiAudioSink.cpp`, `VideoExportJob.cpp` | Three test materials: naked H.264 without pts, 1080p60 software decoding, and headphones unplugged during playback;`veyra_capture_compressed_tests` |
| Batch 5: Engine Hot Path (2 days, A/B required) | A1, A2, A6, B3, A4, A5, A7, B7, A8 | `EngineController.cpp`, `EnhanceGraph.cpp`, `CommandSlotRing.cpp`, `PresentSink.cpp`, `GpuTimer.h` | `fg-independent-ab.py` Same working condition as 30 s staggered A/B:`gpuReadyP95`, `engine-stall` The number of segments and source rate will not degrade; HDR working condition owner None `hdr-query-stall` |
| Batch 6: Robustness (1 day) | B1, B2, B6, C8, C9, E6 | `EngineController.cpp`, `main.cpp` | The end of the log is complete after SEH (test switch) injection; life cycle test `veyra_fg_presentation_tests`, backend-switch |

### G2. Stop/return conditions for each batch

- Any group of envoys `fg-independent-ab.py` source rate,`epoch`, `gapsOver16_667ms` any one of them regresses by more than
  The two baseline fluctuation ranges of the 30 s short test (source rate ±3/s, gaps ±10), the corresponding entries in this batch were withdrawn.
- UI batches are subject to screenshot comparison and contract testing. If new overlap/flicker occurs, the article will be withdrawn.
- If Batch 5 A2 is introduced `frame-pool still leased` error or `fgInvalid>0`, withdraw immediately.

### G3. Things not to do

- No rewriting of the UI framework, no introduction of new dependencies, and no change of the NGX/XeSS calling sequence.
- Category A "estimated income" is not regarded as measured income; each item is not included until the 5th batch A/B.
- D1/X1, etc. that have been marked as "Unresolved/Performance Upper Limit" in the ledger will not change their status due to this cleaning.

### G4. Verify product

All batches of products are written `E:/项目/Veyra/{tests,logs,tmp}/sweep-<batch>-<date>/`, each batch is in WORKLOG
Record commands, results and withdrawn items; the "Judgment" column of this document is updated to "Revised/Withdrawn/Retained" after the end of each batch.
