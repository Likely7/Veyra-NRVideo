# 2026-10-25 Variable refresh/refresh rate changed to event-triggered query (Claude)

After reviewing the frame generation link, the user decided: VRR status will no longer be queried regularly, but will be triggered by events, and a "Redetect" button will be added next to "Variable Refresh"; the 2-second polling will be removed from both the engine and the interface. Starting from main 68def10 `claude/vrr-event-query-20261025`, starting point label `checkpoint/pre-vrr-event-query-20261025`, start-up status `archives/claude-vrr-event-query-20261025/start.json`. Single Agent, all E disks, multiplexing `build/claude-screen-recording-20261022`(-j2, ≤900 seconds), single test ≤300 seconds; no changes to the runtime library/model/driver/real configuration, no merge/push/Release, and Lecram is paused.

## status quo

- 2.0.8–2.1.0: The playback thread synchronously calls NVAPI to check VRR every 2 seconds (native 10.5–22 ms), regardless of the VRR switch. 038beac has been changed to background execution, but it still checks every 2 seconds.
- When the interface is not playing,`QmlPlayerBridge::updateRunStatus()` Called synchronously on the interface thread every 2 seconds `gfx::queryVrr`. 
- Each time a new renderer is created or the processing graph is rebuilt, the VRR/refresh rate is reset to zero: press "Unknown" to configure it once, and reconfigure it again after the result comes back.

## plan

1. Added intra-process sharing `engine::DisplayStateService`(Depend on `EngineController` Hold, shared by renderer and interface): cache refresh rate and VRR status according to the display; only run one query at a time in the background, and the rest are queued; never wait for reading, only the first configuration of the broadcast can wait ≤100 ms. Don't add any timer.
2. Query time:
   - The first refresh state of the interface after the software is started (idle, the screen where the main window is located).
   - Create a new presentation chain (start broadcast): first use the screen cache to configure it immediately, and check it once in the background; if there is no cache, wait ≤100 ms. Process graph reconstruction (along with the same swap chain) retaining the current state without querying.
   - Change the window to another screen: use that screen to cache, and only check if there is no cache.
   - Show configuration changes (`WM_DISPLAYCHANGE`: Resolution, refresh rate, HDR, plug-in screen), turn on the "Variable Refresh" switch, click "Recheck": all statuses will be invalidated, and each screen in use will be checked once.
   - Variable refresh rendering has been turned on but the driver has not confirmed that it is taking effect: after turning it on, or after stopping the screen size change (in and out of full screen) for 3 seconds, a recheck is performed to update the status to "valid".
   - Query failure (NVAPI returns error, window changes during query): Automatically retry up to 2 times after 2 seconds, and then wait for the next event or button.
3. Interface: Remove the 2-second synchronous query when idle and read the shared cache instead. There is an icon button next to "Variable Refresh" (refresh icon, prompts "re-detection", circle during detection), a "display" box on the professional page and an output box on the node page. The switch remains gray when the screen does not support it, and the button is always available; a result prompt pops up after manual re-detection is completed.
4. Log: Each actual query records one line of reason (ui, session-start, monitor-change, display-change, manual, vrr-confirm, retry) and time consumption, no longer one line every 2 seconds.

## verify

- CPU single test (`veyra_async_display_query_tests`): No query for cache hits, only one query for each screen after invalidation, no duplication of the same screen in transit, queuing, limited retry on failure, bounded waiting, and old screen status will not be applied when changing screens.
- Build `veyra_qml_ui` with related test goals; running asynchronous queries, live previews, UI contracts, Repair contracts, translation tests, and `scripts/i18n/extract.py --check`. 
- Actual operation of the private configuration (confirm that there are no other Veyra processes): play local video for ≥30 seconds, the number of queries in the log does not increase over time; click "Recheck" and toggle the switch to check only once. The native screen driver reports that VRR is not supported, and whether the real VRR takes effect still needs to be verified by the user on a device that supports VRR.

product:`E:/项目/Veyra/{tests,logs,tmp,reports,archives}/claude-vrr-event-query-20261025`;Build reuse `build/claude-screen-recording-20261022`. 
