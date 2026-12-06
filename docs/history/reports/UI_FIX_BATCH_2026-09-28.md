# P4 pre-fix batch (2026-09-28, a30)

> After the user hand-tested a29-v2, he asked 9 questions and ruled that "you can start writing it and start working". This batch only fixes these 9 items and their direct regression, does not enter the new functions of P4, and does not change the engine algorithm/shader/CMake/capture/decoding/audio/Present. No commit/push.
> extended baseline `E:/项目/Veyra/archives/p3-fixbatch-20260928-a30/scope-baseline.json`(The a29 hash is inherited as is, and only the QML/document path of this batch is added). log `E:/项目/Veyra/logs/p3-fixbatch-20260928-a30/`,test `E:/项目/Veyra/tests/p3-fixbatch-20260928-a30/`. 

## The root causes and methods have been located

| # | question | Root cause (confirmed by reading the code) | Amend the law | acceptance |
|---|---|---|---|---|
| 1 | Cannot continue after pausing | `QmlPlayerBridge::togglePlayPause()` tune `engine.pause(snapshot.running)`;The working thread is still running when paused, and "pause" is always issued. | The same as the old version of AppShell: capture/picture/opening/stopping is ignored; it has ended or is not running and there are files → reopen; otherwise `pause(transport==Playing)` | Real app: Play → Pause → Continue, move forward; the space key is the same as the path |
| 9 | The node page capsule displays "minimalist"; click Professional to return to the list UI but switch to display nodes | TopDock only has min/pro/exp/set, the node page cannot be found → it falls to index 0; dock/other entrances are direct `page="pro"`, do not look at nodeMode | Main unification `goPage()`: pro and nodeMode=1→node; the highlighted node in the dock is regarded as pro; the pro/node page switches when the nodeMode changes. | In node mode, the capsule major is still on the node page and the major is highlighted; the list ↔ node switching page is consistent with the switch. |
| 4 | The minimalist "custom" text is misplaced; "Go to professional mode to manage presets" becomes full screen | The status point of VPill is the direct child of the pill (falling in the upper left corner), and the empty key still occupies the space; the FullscreenBar's in window mode `onRequestPage` unconditionally `toggleFullscreen()` | VPill adds in-line front slot and empty key to hide; exit full screen only when full screen, and then `goPage()` | Click the preset menu "Go to professional mode management presets" → the professional page is not full screen; take a screenshot to check that the text is centered |
| 3 | Window cannot be moved/zoomed, no minimize/maximize/close | Borderless windows do not implement system movement/scaling | Add minimize/maximize (restore)/close on the right side of the capsule; drag the blank and top hot area of the capsule to move the window (`startSystemMove`), double-click to maximize; four sides and four corners `startSystemResize`; Minimalist frame height rules are not applied when maximizing | Real window: dragging position changes, edge zoom size changes, three buttons take effect |
| 5 | List mode has no optical flow or HDR entrance | ProPage frame generation / image quality page not placed | The frame generation page adds "optical flow algorithm" (reuse `setOpticalFlowChoice`); image quality page plus RTX Video HDR card (multiplexed `videoHdr` with status text) | The settings will take effect after real selection in list mode, and will be retained after saving and restarting. |
| 7 | The switching node confirmation box does not conform to the UI; the copywriting is outdated | Dual use system `Dialog`+Standard button; the copy still says "free connection and arbitrary order execution are not yet connected" | new `VConfirm` Self-drawn confirmation box (theme color, VButton, video cover); update copy | Screenshot verification; confirm/cancel behavior remains unchanged |
| 8 | Node panel operations | Left-click the blank space to pan, double-click the blank space to add nodes; no toolbar | Right-click on the blank space → Add menu (the dropped point is the position of the new node); middle-click and drag to pan; left-click on the blank space to unselect; press the toolbar at the bottom of the design draft: adapt view, auto-arrange, add node, link summary; prompt text synchronization | Real mouse: right-click to add nodes, middle-click to pan, left-click not to pan, home/auto arrangement takes effect and the position is saved |
| 2 | List time-consuming panel exceeds | 172px card overflows in 8 vertical lines | Change to two columns × 4 rows and crop | Screenshot verification does not overflow |
| 6 | Scroll bar system style | DialogHost/SettingsPage uses default `ScrollBar{}`, VMenu/settings subarea has no style | unified `VScrollBar`(Already have thin scroll bars along ProPage) | Screenshot to verify the management preset/settings page |

## Sequence and stopping conditions
The first gear is 1→9→4→3, the second gear is 5→7→8, and the third gear is 2→6. Each file is built once after modification and verified by the real app. The same failure reason can be corrected up to two times with evidence; the final full regression (P3 regression set) + new candidate + archive + four documents. Test ≤300 seconds, build ≤900 seconds.

## Results (2026-09-28, all completed)

| # | result | evidence |
|---|---|---|
| 1 | **Passed**: position maintained after pause; real Space key recovery (0.983→1.950 s); API second round of pause/resume | tier1-v2 |
| 9 | **Passed**: Node mode point capsule "Professional" is still on the node page and highlights professional; minimalist ↔ professional round trip consistent; list mode returns to pro | tier1-v2 |
| 4 | **Passed**: "Go to professional mode management presets" in the default menu under the minimalist window → pro and not full screen; the status point is inline and the text is centered (pill.png) | tier1-v2 |
| 3 | **Passed**: maximize/restore/minimize; real mouse dragging the top bar to move the window (+138, +83), dragging the right edge to zoom (1280→1373) | tier1-v2 |
| 5 | **Passed**: The frame generation page optical flow selection takes effect; the image quality page HDR switch + contrast/saturation/mid gray/peak (mouse 922, out of bounds 5000 rejection); restart to maintain | tier23-v3 seed/restart |
| 7 | **Passed**: Self-drawn confirmation box, cancel without switching, confirm to enter the node page; copywriting update (confirm.png) | tier23-v3 |
| 8 | **Passed**: Right-click on the blank space to add (new node falls at the clicked location), left-click on the blank space without panning, middle-click on the blank space to pan, left-click on the blank space to unselect, adapt view/auto-arrange, move the output anchor point to the right without overlapping (node.png) | tier23-v3 |
| 2 | **Passed**: Two columns × 4 rows, grid bottom 121px ≤ card 172px (pro-quality.png) | tier23-v3 |
| 6 | **Passed**: All 10 scroll bars are VScrollBar style, and the long list of management presets can be scrolled (manage.png) | scroll-v1 |

Regression: Single test, QML component 21 passed, data/easing, S2 contract, export access control, right-click boundary, deep copy, reset, live broadcast restart all passed; node-by-node timing live broadcast retest passed (logo normal, generated frame rendering 100, untracked=0). final candidate`E:/项目/Veyra/tests/p3-node-backend-20260927/candidate-a30-v2` (EXE SHA256 `163eb9ea9feed1172b9daf3e8f39c5cea120880ef6fbdc759a93da0c20f82ae6`), archive`archives/p3-fixbatch-20260928-a30/fixbatch-slice`(251 files + 1398 candidate manifests).

Test process records: ① QtTest keyClick in the first round of Space does not trigger shortcut keys because the window is inactive, so the external real keys pass; ② The external assistant ALT unlocks the foreground, which will make the borderless window enter the keyboard menu mode, and then the real mouse is delayed for about 2 seconds (diagnosis 3 rounds), and has been changed to use ALT only when not in the foreground; ③ The real mouse of the canvas falls once to another instance window that the user is testing by hand (pid 61652), in order to avoid disturbing users, the canvas uses Qt synthetic events (using the same event distribution/button filtering), and window movement/zooming is still a real OS input. The archive receipt lists CineBar/FullscreenBar as "new relative to the a29 archive", simply because the a29 archive does not contain these two paths, and the hash is consistent with the a29 candidate and has not been modified. Known unchanged: The old s1-ui-check fixture still calls Dialog.standardButton, which is not in the regression set.

## Append a31 (user's second round)
Frame generation switch, DLSS 6X, XeSS "invalid", Alt handling see WORKLOG section a31; candidates `candidate-a31-v2`, archive `archives/p3-fgalt-20260928-a31/fgalt-slice`. 

## Append a32 (Node Editor, P3)
See WORKLOG section a32; Candidate `candidate-a32`, archive `archives/p3-nodeedit-20260928-a32/nodeedit-slice`. 
