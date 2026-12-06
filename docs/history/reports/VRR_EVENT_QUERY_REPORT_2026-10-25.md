# 2026-10-25 Variable refresh/refresh rate changed to event-triggered query (Claude) results

branch `claude/vrr-event-query-20261025`, starting point main 68def10 (label `checkpoint/pre-vrr-event-query-20261025`), feature commit 5a80948. See the plan `docs/VRR_EVENT_QUERY_PLAN_2026-10-25.md`. No merge, push, release, no changes to the runtime, models, drivers or real configuration, Lecram is suspended.

## What has been changed

- New `engine::DisplayStateService` (`include/veyra/engine/DisplayStateService.h`, `src/engine/DisplayStateService.cpp`),Depend on `EngineController` Held, the renderer and interface are shared across sessions. Cache refresh rate and VRR status according to the display; only one query is run in the background at a time, and the rest are queued;`request()` Nothing is done while the screen state is still in the current generation, so each frame and each state refresh call is just a lock plus a table lookup.
- render(`VideoPresenter`) Remove 038beac’s background recheck every 2 seconds:
  - When creating a new presentation chain, use the cache to configure it immediately, and force a check in the background; without caching, you can wait up to 100 ms.
  - The processing graph of the same swap chain rebuilds the reserved state and no longer clears and reconfigures it twice.
  - When changing screens, the status of the old screen will not be applied; if the new screen has cache, it will be used directly.
  - After variable refresh rendering is turned on, or after the screen size changes (in and out of full screen, window size change) stop for 3 seconds, a supplementary check will be performed.
- interface(`QmlPlayerBridge`): 
  - Remove the synchronous call in the interface thread every 2 seconds when not playing `gfx::queryVrr`, read the shared cache instead.
  - Native event filter received `WM_DISPLAYCHANGE` The cache is invalidated when the switch is turned on, and it is also invalidated once when the switch is turned on.
  - New `recheckDisplay()` and `vrrChecking`; After the retest is completed, a result prompt will pop up. If there is no reply within 5 seconds, it will prompt that it is not completed.
- QML: Add a refresh icon button next to the "Variable Refresh" switch in the "Display" box of the professional page and the output box of the node page, and the circle will be displayed during detection. Now only the switch is grayed out when the screen doesn't support it, the button is always available.
- Translation: 3 new items added (retest, retested: %1, retest not completed, please try again later), complete in Traditional Chinese/English/Japanese.`scripts/i18n/extract.py --check`: 2667 items, 0 missing translations, 0 placeholder issues.
- Failure handling: When NVAPI returns an error, the window changes during query, or an exception is thrown, it will automatically retry up to 2 times within 2 seconds in the same generation, and then wait for the next event or button.

## Build and test

- Build:`py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task claude-vrr-event-query-20261025 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.0-vrr1 veyra_qml_ui veyra_async_display_query_tests veyra_realtime_preview_tests veyra_presentation_worker_tests veyra_ui_contract_tests veyra_repair_contract_tests veyra_ui_i18n_tests veyra_qml_quick_tests`, 190 seconds passed, -j2. log `logs/claude-vrr-event-query-20261025/build-20261026-001118`; `veyra_qml_ui.exe` SHA256 `cc35f381121023d166d955e673970771c6271a7747a1848dd334401fcdf2e062`. The product source code was not changed after the build, and the tested program was the content of 5a80948.
- Oriented Test (`tmp/claude-vrr-event-query-20261025/run_tests.py`,result `reports/claude-vrr-event-query-20261025/tests.json`): 
  - Asynchronous query: 33 items passed (original 10 items + 23 new items: no check for cache hits, only check once per screen after invalidation, no duplication in transit, queuing, forced verification to run only once, limited retry, retry after discarding the screen change result, no stuck on exception, bounded wait, destructor only wait for in-transit query).
  - Real-time preview, rendering thread, UI contract (including 384 layouts), Repair contract 272 items, translation: all 0 failed.
  - QtQuick: 115 passed, 0 failed. When running for the first time, the log is empty and does not count as passing; according to the parameters of the previous script (off-screen, software rendering,`-o` Output file) and rerun to get the above results.
- Real machine operation (`scripts/acceptance/vrr-event-query.py`): Private configuration, 2.1.0 NVIDIA runtime base hard-link copy, replace this program with QML/i18n, real 1080p30 file, VFG 2X, no other Veyra processes, no capture device. The script marks each step in the engine log and counts the actual queries started between each step:

| step | Real screen (native, level 3, VRR presentation after switching) | Simulation does not support VRR (novrr, level 1) |
| --- | --- | --- |
| start up | ui ×1 | ui ×1 |
| Idle for 4 seconds | 0 | 0 |
| Start broadcasting | session-start ×1 (with cache, not waiting) | session-start ×1 |
| Play 15 seconds (VFG 2X, 60 fps submission) | 0 | 0 |
| Click recheck | 1. The result prompt pops up after 19 ms. | 1 |
| Turn on variable refresh | 1 + vrr-confirm ×1 after about 3 seconds | 1 |
| Change window size (simulate entering and exiting full screen) | vrr-confirm ×1 after about 3 seconds | 0 |
| Stop broadcasting for 5 seconds and switch to the node page | 0 | 0 |

  - The real screen completes a round of about 70 seconds with a total of 6 queries. The simulation does not support VRR with a total of 4 queries, each time corresponding to an event. Comparison: The similar running log of the Codex version (fg1) was checked 15 times within 28.5 seconds, with a median interval of 2.0 seconds (`reports/claude-vrr-event-query-20261025/query-rate.json`). 
  - There were no QML errors or query failures in both rounds, and the node page was displayed normally. Screenshot of the "Display" tab on the professional page:`tests/claude-vrr-event-query-20261025/shots/display-tab-{native,novrr}.png`. 
  - result:`reports/claude-vrr-event-query-20261025/native-{native,novrr}.json`. 
  - Two problems with the script itself have been corrected: first, the mark is marked after the action is executed, causing the query to turn on the switch to be recorded in the previous step; second, the 250 ms sampling cannot capture the short-lived "detecting" state.

## Unverified and known boundaries

- Native screens now report support for VRR (G-SYNC Compatible, level 3), unlike logging "not supported" in 2.0.8. However, in window mode, the driver never reports "active" (requested/active=false), so the "active" file is not seen on the real device. The real VRR picture and delay gain, and the status after entering and exiting true full screen still need to be verified by the user on their own VRR device; changing the window size only simulates the trigger condition of size change.
- When the G-SYNC settings are changed in the control panel and the screen display mode is not reset, Veyra will not know until "Recheck" is clicked, the broadcast is restarted, or the next display change occurs. Button tips are designed for this purpose.
- The original behavior has not changed: when the VRR changes from "Requested" to "Active", the presentation status text ("Display synchronization: automatic + variable refresh · Requested, waiting for driver confirmation") will not automatically update because it is only generated when reconfiguring the presentation; the "Variable Refresh" line prompt and status bar will update with the new level.
- `AsyncDisplayQuery.h` No longer used by the renderer, retained for testing; may be deleted later.
- Private program directory for real machine operation `tests/claude-vrr-event-query-20261025/app` Is a hard link to the 2.1.0 base and only takes up additional replacement EXE/QML/i18n. There is no user package and no coverage. `E:/App`. 
