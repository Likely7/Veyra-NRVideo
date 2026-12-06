# P3 node and color grading execution record - 2026-09-27

> Continuation: The user has explicitly agreed to open a new backend branch to complete node execution, independent configuration and recovery. Goal has returned to active, and construction has resumed`codex/p3-node-backend-20260927`,See`P3_NODE_BACKEND_EXECUTION_2026-09-27.md`. The blocked and frozen figures below are the historical conclusions of the original UI slice, and do not mean that they will continue to be blocked under new authorization; the original candidates and evidence are retained.

## status and scope

Goal blocked, P3 not completed. 2026-09-27 After three consecutive rounds of verification for the same interface/scope conflict, update_goal has been called and confirmed to return blocked, and automatic continuation has been stopped. Complete is not marked. Color wiring and real controls pass native orientation acceptance; nodes only handle UI defects of existing shared list chains. The user's latest UI-only freezing rules take priority, the back-end interface gap is explicitly shut down, and the scope is not automatically expanded. Restoring a complete P3 requires users to explicitly resolve authorization conflicts, open a new backend branch and accept it according to current requirements; the old word "active" only represents the historical status.

Workspace:`E:/项目/Veyra/worktrees/p0-p1-r53-20260927`; Branch inheritance `codex/p2-nr-20260927`;Start HEAD `53a2d31c6b34f74b7b6d2953ee2caaec63d44e1d`. 

P3-a baseline:`E:/项目/Veyra/archives/p3-node-color-20260927/scope-baseline.json`; SHA256 `e78c75f6716a7fc59f8a7610b4e11468ec2820bff4dbf631e185f074514b5c9a`;Same directory as snapshot before writing `before/`. The 18 whitelists are only for UI/bridge/direct testing and documentation. Other files are frozen, especially engine/pipeline/shader/playback, capture, decoding, audio, and Present. The backend interface gap is registered, and the whitelist cannot be quietly expanded or the old guard cannot be changed.

## phased plan

| slice | Work | acceptance | state |
|---|---|---|---|
| A | Color adjustment value/master switch writes back to the real Color instance; range/finite/default value; curve, 8-color mixer, and 4-zone color wheel multiplexing | Construction, production control mouse operation, real bridge readback and actual output comparison | Native directed pass, non-complete P4-g |
| B | Node entrance reachability, pop-up video avoidance, confirmation/cancellation, parameter instance selection and mode isolation | With/without video operation, status is retained on failure, save/restart without string modification | Shared chain entry/cancel/return/instance positioning and directional pass; independent mode and its save and restore interface are missing and not completed. |
| C | Check that R5.4 fixed order is compatible, and then the legal single chain can be executed in an orderly manner | Record interface gaps and authorization boundaries; represent chain texture/sequence/reset/performance evidence | Interface gap, currently frozen, stop this path |
| D | R5.5 edit/run/restore, no resources are allocated on standby, the layout is not rebuilt, and the document is closed | 200 fixed seed mapping attributes, 50 mode switches and representative chain actual measurement (not full matrix re-run) | Depends on C and independent state interface, not completed |

## Issues found (static evidence, not equivalent to operational acceptance)

1. `QmlPlayerBridge::Impl::commit`First, fromChain, the color setter only changes the flat settings, and the old node payload covers the newly changed value and enabled. The repair must be written to the real node and no second state will be created.
2. The ProPage color palette currently only has a scalar Repeater and clearly states that "the curve editor, color mixer, color grading wheel...have not yet been connected." Real point curve, 8-color HSL/B&W and 4-zone color wheel should be implemented, and labels cannot be changed to impersonate.
3. ResetColourParameter uniformly writes 0 error: gradingBlending defaults to 50, lutStrength defaults to 100; input must reject NaN/cross-border instead of polluting settings.
4. The arbitrary node order has not yet been executed; the visibility of the node page does not mean that its canvas is actually effective.

## Enforcing discipline and evidence

### Realization and actual evidence of this round

- `QmlPlayerBridge`Select the Color instance transaction writeback and failure recovery; use the existing curve preview`ColorGradeTables::curveValue`129-point sampling, no additional interpolation; correctly retain the split parameter belonging to the contract of curve bit2. Four new production QML components are added and reused into ProPage. Reset/load defaults clear old instance selections, add/delete/move maintenance indexes.
- Build 001/002/006 all have exit0 and post_guard pass; 006 is the EXE after restoration of the selected instance. Qt test 005 is 14 passed / 0 failed / 0 skipped, reported`E:/项目/Veyra/tests/p3-node-color-20260927/quick-a2.txt`. 
- `009-real-colour`: Real player master switch/exposure/curve mouse point addition/eight-color color mixer/four-zone color wheel write-back, NaN/Inf/range/index/curve sorting rejection does not pollute the state; default value reset; save, clear, same process recovery, second process recovery passed.`real-a3/result.json`Two processes exit0.
- `010-color-pixels`: 22.655 seconds, synthesize SDR grayscale/color band image, intercept native D3D window by OS instead of Qt grabToImage. Average absolute RGB difference (0..255) relative to neutral baseline: Exposure 59.7262, Curve 65.2859, Blue Mixer 7.3546, Global Color Wheel 29.7341; master switch off difference 0.0. Original images, screenshots, coordinates and results are in`pixels-a1/`, it has been visually verified that the neutral/mixer is indeed a ribbon screen. Only native RTX5070/fixed SDR image, does not represent real-screen HDR accuracy, all graphics cards or complete export.
- Node UI static repair: Confirm pop-up video avoidance; remove the false promise of "two sets of independent configurations have been implemented";`nrEnhance`Error type changed to actual`nr`; The three shortcut parameters are bound to the specific instance index and do not write the global NR; the complete parameters jump to the same list editor; the initial zero coordinate is expanded and the accumulated displacement is corrected by dragging. The view shares a chain with the list, arbitrary topology/independent state is not implemented.

### Final node and candidate acceptance

- Node 013 final retest (`node-a3/result.json`) Both active/passive processes exit0, 31.227 seconds, post_guard pass. Use the real mouse to confirm/cancel entering the node page, cancel and retain the entire chain, modify the first NR shortcut intensity without stringing the second layer, and return the complete NR/Color parameters to the correct list panel. The actual log of the playback use case displays during the pop-up window`SetWindowRgn covers=2 ... result=1 error=0`, restore covers=1 after shutdown.`node-a3/video/nodes.png`Two independent layers of cards have been visually checked, the first layer is 0.22 and the second layer is 1.0; this use case does not represent any topology or NR rendering resource isolation acceptance.
- Node 012 assertion passes, but`nodes.png`The asynchronous screenshot captures the list page after the jump and cannot be used as evidence of node layout. The test was changed to wait for the screenshot to be successfully saved before navigating. 013 passed and the screenshot was correct; the original evidence of 012 was retained. Qt screenshots are only used for UI. The black color of the native video area does not indicate the actual picture failure, nor does it serve as pixel proof.
- The final 014 control test exit0:`quick-final.txt`14 passed / 0 failed / 0 skipped, 1.917 seconds.`staging-final.json`Verify that the 45 module files in the source code, build, and candidate are consistent; synchronize the 3 old QML copies in the build without changing the product source code or CMake. The candidate Main has no test injection, and the EXE and control test EXE are consistent with the 006 build.
- current candidate`E:/项目/Veyra/tests/p3-node-color-20260927/candidate-a1/veyra_qml_ui.exe`, SHA256 `c9b4ceafe5e8950a3ef27aad850a0aeb76a6c1ebdb1237cd01657d380ee1f5db`. It is a candidate for this round of verification and does not replace the P2 hand test package, original desktop checkout or user configuration. The pop-up window still has the original light-colored title/button strip, and there is no claim that the design draft is 1:1 or that the complete animation is accepted.


- The original zone scope guard passed (474 frozen files, failures=[]); the independent P3 guard passed (original zone 1457, quarantined 1055 files, 18 whitelists),`git diff --check`pass. The evidence is under the current round of logs`canonical-scope-guard-closeout.json`and`isolated-scope-guard-closeout.json`. It only proves that there are no new out-of-bounds modifications in this round, and it cannot be inferred that all the underlying changes mixed in before are correct.

### Failure and correction cannot be omitted

- The large patch's transport encapsulation and newline escaping failed and was not written to the target; it was subsequently split into a single-layer small patch successfully, and the failed request was not counted in the actual implementation.
- The first round of QuickTest uses non-existent`mouseDoubleClick`;Check the local QtTest and change it`mouseDoubleClickSequence`, keep old failure reports. Copying tests to the non-existent build/qml-tests directory failed; the stage was actually copied from the source code test directory, and CMake/stage was not tampered with to cover up the problem.
- The first two failures of the real application test were found on the test side: the static QObject tree of the Window and the Repeater visual tree are different; they passed 009 after supplementing QtTest.findChild and root.contentItem recursion respectively. Product assertions are not removed.
- In the first test of the node's empty session, the pending setting without playback source was regarded as needing to wait for outgoing frame application and timed out; the empty session was changed to verify the pending/interface, and the playback use case was still waiting for the end of applying. The 012/013 retest passed. No modifications to the engine mask pending.

### Interface gaps that have been identified and must not be automatically bypassed

1. `EffectChain::toChain`Rebuild the settings into List fixed order,`fromChain`It only projects to existing fields and is not an arbitrary topology execution entry.
2. `setNodeMode`Only the mode is changed, Main previously only changed the page; independent list/node session and persistent recovery are not connected.
3. Because the user currently freezes engine/pipeline/source/shader and R5.4/R5.5, subsequent executors, bypass node resource contracts, and 200 chain attributes/50 switching pressure acceptance are not within the executable scope of this slice. Stop the path after recording; it is not allowed to rebuild the baseline for whitewashing, repeat the same test, or mark Goal complete.
4. LUT import/file selection, undo and redo/copy and paste/press and hold to see the original image and complete design animation belong to the remaining P4-g/P5. Currently, the existing LUT references and parameters are retained, and no false data is filled in.

- Preserve P2 final candidates, old baselines, and all existing dirty changes; the original checkout/main/1.4.4/User Configuration/Design Draft/Runtime Library remains unchanged. Anti-flicker and 1080p240 continue to be on hold.
- No sub-Agents are sent, no commit/tag/merge/push/Release is performed, and the old UI is not deleted. Test ≤ 300 seconds, build ≤ 900 seconds; the same cause can be fixed up to two times with evidence; the path will be stopped if there is no new evidence in 20 minutes.
- Tests, logs, and temporary files are written separately `E:/项目/Veyra/{tests,logs,tmp}/p3-node-color-20260927/`. When reusing bounded runner, its TEMP is located in the compliant `E:/项目/Veyra/tmp/p0-p1-r53-20260927/`. 
- Built QML must be explicitly synchronized and SHA verified on a file-by-file basis; it cannot be assumed that CMake POST_BUILD will trigger for QML-only modifications.
- 2026-09-27 started guard and passed: original checkout 1457, isolation 1055 files; no product source code has been written and a pre-write snapshot has been taken.
