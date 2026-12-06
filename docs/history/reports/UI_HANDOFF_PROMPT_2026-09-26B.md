# Historical handover prompt words (second round on 2026-09-26, abolished)

> This document only preserves historical evidence and does not directly restore the old B/R queue. For the latest complete roadmap, see [2.0.0 Complete Upgrade and Recovery Plan](../plans/UI_V2_0_0_MASTER_PLAN_2026-09-27.md), please see the unified progress `UI_MIGRATION_EXECUTION_2026-09-25.md`. The original design and new features have been re-incorporated, and R5.3 must be closed first; only the scheme is changed in this round, and the current backend security lock will continue to take effect before the new scheme P0 is explicitly migrated.

---

# Old handover content (not executable)

---

Front-end migration + back-end upgrade of Veyra DLSS Video Player, take over and continue. Below is the complete status, environment, pitfalls and red lines, don’t skip any section.

## 1. Where are you?

- storehouse:`C:\Users\123\Desktop\Veyra DLSS Video Player`
- Branch:`codex/ui-qml-migration-20260925`
- Current HEAD:`536e7fe`(Label `checkpoint/ui-mig-wip-handoff-2`), the work area is clean
- Stage labels:`checkpoint/ui-mig-g0.7` / `-g1.6` / `-g2.5` / `-g3.1`
- **Must read in full before starting work**:`AGENTS.md`(red line, highest priority),`docs/UI_FULL_GOAL_PLAN_2026-09-26.md`(In this construction plan, §0 is the continuation pointer table),`docs/UI_MIGRATION_MASTER_PLAN_2026-09-25.md`, `docs/UI_MIGRATION_EXECUTION_2026-09-25.md`, `docs/WORKLOG.md` tail
- The design draft is the only authority:`prototypes/ui-redesign-2026-09-25/`, the 17-screen list is in `board.js` of `FRAMES`

## 2. Current progress (about 20/50 steps)

| Stage | state |
|---|---|
| G0 tools and baselines | Finish |
| G1 basics (easing/background/font/icon/component animation) | Finish |
| G2 shell (dock/page switching/video window synchronization/drag and drop shortcut keys/full screen control window) | Finish |
| G3.1 Home Page | Finish |
| **G3.2 Minimalist page** | **Half done, not submitted for acceptance** (See Section 4) |
| G3.3 professional page / G3.4 node page | Not started |
| B1–B5 backend upgrade | **Not started at all** |
| G4 remaining screens / W finishing | Not started |

## 3. First priority: fix "the interface is not displayed at all, only a black bar"

After running on the actual machine, the user reported: **UI is not displayed at all, only a black horizontal bar** (He gave a screenshot, and the black bar is `CineBar` pill).

This has no positioning and no repair. **This is the first thing you do after taking over, don't push any feature steps until it's fixed. **

Known architectural facts, ordered by suspicion:

1. **The video is an independent native D3D12 sub-window, drawn on top of the entire QML scene** (airspace).`apps/veyra-qml/main.cpp` Create it as `WS_CHILD`, the geometry is named in QML `videoHost` The item driver. If its area/rectangle is miscalculated, an opaque black surface will cover the entire QML layer - and `CineBar` It is precisely the independent top-level window (`FullscreenBar`), will "live" on the black surface, and the ** and user screenshots are completely consistent**.
2. `syncVideoCovers()` inside `holes.isEmpty()` The branch will adjust `SetWindowRgn(g_video, nullptr, TRUE)`, that is, **cancel the digging area and restore the video window to a whole rectangle**. I added the cineIn indentation logic for the minimalist page this round (`insetBand`) is also in the same function and is the latest change and the latest suspect introduced. First break/add logs in these two places.
3. root `Window` yes `color: "transparent"` + `Qt.FramelessWindowHint`. If the QML scene layer is not composited, all that is left is the native video window + independent top-level pill.
4. The video window is only in `setPreOpenHook` inside `ShowWindow(SW_SHOWNA)`--That is to say, it should not be visible when the video source is not opened. If it is already displayed when there is no film source and is black, then the 2nd path is the focus.

Reproduction method: Start according to **normal user path** (**Do not** add `--reduced-motion`, `--page` Wait for the test switch), open a local video file, and see if the interface is still there.

## 4. What did G3.2 do and where is it stuck?

done (`536e7fe`, not accepted):

- `qml/Veyra/CineBar.qml`: The play pill component extracted from the minimalist page, shared between the minimalist page and the full screen (`cc`/Track/Preset menu, transport keys, progress track, peek time bar).
- `qml/Veyra/Main.qml`: `barBelow` Changed from 92 to 46 (design draft `BAR_BELOW = 46`), the pill is pressed against the lower edge of the frame by the independent top window.
- `qml/Veyra/MinimalPage.qml`:cineIn vector(`objectName: "videoInset"`, only bring `frac` values are not plotted).
- `apps/veyra-qml/main.cpp`: cineIn → Shrink the video window ** area ** (do not change the size to avoid rebuilding the swapchain), exit gracefully, flush the log when closing,`--data-dir` / `--exit-after` Test the switch.

Stuck/Unverified:

- There is no log evidence** for the cineIn animation. `cineIn inset band=...` That line was actually output.
- All hover/animation visual verifications were "not executed" (see Section 5 for the reasons).
- `--exit-after` When I run it, "it doesn't seem to exit" (PowerShell `Start-Process` Object `HasExited` Unreliable), gracefully exit the flash disk path **unconfirmed**.

## 5. Environment and tool chain (copy, don’t try again)

**Build (QML side)**

```bash
powershell -NoProfile -File scripts/build-qt-probe.ps1 -Targets veyra_qml_ui
```

Qt 6.8.3 in `E:\项目\Veyra\deps\qt\6.8.3\msvc2022_64`(Outside of source Git). The product is in `E:\项目\Veyra\build\qt-probe-20260926`. 

**Build (engine side, for B stage)**:`scripts/build-ui-migration.ps1` → `scripts/stage-ui-migration.ps1`

**Synchronize to the running directory** (QML must be run after every change, otherwise you will see the old interface)

```bash
powershell -NoProfile -File "E:/项目/Veyra/tmp/ui-qml-migration-20260925/sync.ps1"
```

Put exe and `qml/Veyra/*` Copy to `E:\项目\Veyra\tests\ui-qml-migration-20260925\qml-app`. 

**screenshot**

```bash
powershell -NoProfile -File "E:/项目/Veyra/tmp/ui-qml-migration-20260925/shoot.ps1" -Step <Step> -Frames "f-min,f-min169"
```

evidence falls on `E:\项目\Veyra\logs\ui-qml-migration-20260925\goal\<step>\`. Also `tools/qt_probe/capture-window.ps1` (PrintWindow `PW_RENDERFULLCONTENT=2`), `tools/qt_probe/hover-shot.ps1`(real pointer hovering),`tools/qt_probe/compose-compare.ps1`(Left design and right implementation merge).

**Three pitfalls that will make you work for a long time in vain**

1. **`PrintWindow` Can't capture the native video window** - it's always black in off-screen DC. **This is a capture limitation, not a broken interface**. But you must not ignore the report in Section 3 because of this: the all-black picture looks the same as the "one black bar" seen by your users, and must be distinguished by the actual machine/regional rectangular log.
2. **Log is 64 KB `_IOFBF` buffer**(`src/base/Log.cpp`), flush the disk only when Warn/Error occurs, the buffer is full of 64 KB, or ≥250 ms since the last write. **The process is `Stop-Process -Force` All tail logs will be lost when killed. ** I have actually tested: there are 4 lines of stdout redirection and only 3 lines of the log file in the same round of running. The key line is missing. `video host geometry 1280x536 at 0,0`. Use environment variables for log paths **`VEYRA_LOG_FILE`** Cover (note not `VEYRA_LOG`). **It is recommended to directly use stdout redirection to obtain evidence, and do not continue to invest in it. **
3. **Monitor often sleeps** (actual measurement `dwm-vblank.ps1` → `refreshes/s=1 composed/s=1`). During sleep, Qt Quick does not deliver hover or exit the frame. **All animation and hover verification cannot be done, and it can only write "not executed"**. This was one of the main reasons for the slow progress in the last round. If the new environment can keep the screen on, the efficiency will be completely different.

**Threshold script (must run at every step in phase B, see plan §1 for criteria)**:`scripts/hash-ui-migration.ps1`(17 hashes),`scripts/perf-ui-migration.ps1`(Submit P95 without degradation >10%),`scripts/gates/delivery.ps1` (PASS), `scripts/run-unit-ui-migration.ps1`(Baseline pass=44 fail=33 skip=3). Single test ≤ 300 seconds.

## 6. Red line (violation will result in suspension of work)

- **No push, no merge into main, no release, no GitHub Release. ** These require explicit authorization by the user in the current conversation.
- **Do not draw fake controls**: The engine does not have the ability. The interface says "Not yet connected" or is grayed out. You cannot draw a button that does not respond when clicked.
- **Only change one variable at a time**. You must look at the picture before making a judgment after changing. **For things that have not been run, write "not executed"**, and do not write "should be possible".
- Each step completed: Build → Run → Screenshot → **Look at the picture** → Compare side by side with the design draft → Submit → Tag `checkpoint/ui-mig-<stage>.<step>` → Update plan §0 table + execution record + `docs/WORKLOG.md`. 
- **All Agent-generated build/test/log/temporary file writes `E:\项目\Veyra\`**, do not scatter the desktop, Downloads, C drive root directory or system Temp; only set for child processes `TEMP`/`TMP`, does not change the global environment.
- `nvngx_dlssnr.dll` If the identity does not match, work will be stopped immediately; you are not allowed to search for "updated stolen versions" online, and you are not allowed to modify/re-sign/submit Git.`renodx-dlss5-1.addon64` May not be loaded/injected/linked/distributed.
- The NVIDIA/Intel runtime library only allows in-process modification** and does not change disk files, re-sign, or disguise identities.
- PSN credentials only DPAPI encrypts the user data directory and does not enter Git.
- Normal playback/capture/export paths disable GPU→CPU readback.
- When transplanting third-party code, the source warehouse, fixed submission, license, and change files must be marked one by one and written into `THIRD_PARTY_NOTICES.md`. 
- Add at the end of the submission information `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. 

## 7. Why was the last round slow (to avoid repeating it)

1. **I spent many rounds repairing the "evidence chain" instead of the product**: log flushing,`--exit-after`, screenshot script. All three are just testing conveniences. **stdout redirection can already be proven, so don’t invest any more time here. **
2. **I've been patching the edges of the native video window** (HREGION digging,`SetWindowRgn`, making the pill into an independent top-level window) does not directly solve the architectural contradiction of "two windows competing for one floor". The bug in the third section is probably the account of this chain. **If you judge that you need to reconstruct the window layering, do it head-on and don't continue to stack patches. **
3. **Chasing three lines of evidence at the same time (screenshots + logs + side-by-side comparison)**. Each step only leaves one piece of evidence that can be automatically determined.

## 8. Verify discipline

When any step is claimed to be "completed", it must be given at the same time: the build command and product, the actually run test command and the original output, the screenshot path and you have seen the picture, and the unexecuted items must be clearly written as "not executed". Only writing interface stubs, only compiling but not running, only displaying the theoretical frame rate, using manifest instead of provider, posing as repeated frames as frame generation, reducing software persistence and posing as screen delay reduction - **all are not completed**. The acceptance of the native RTX 5070 must not be extended to other models or actual card conclusions.

---
