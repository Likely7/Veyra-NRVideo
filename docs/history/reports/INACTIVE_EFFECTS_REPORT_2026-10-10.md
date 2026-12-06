# Turn off effect parameter editing stutter fix (2026-10-10)

Base point of this round `30c6f6095fc099963908945fcb1f11a3c84de5ff`, branch `codex/inactive-effects-20261010`. User feedback: When the effector is turned off, only the settings are adjusted and the screen pauses. Settings incorrectly triggering GPU revision changes have been reproduced in actual GTA6 4K file playback, and targeted fixes have been completed. No testing packages made, main merged, pushed, published, or shut down again.

## Causes and behavioral changes

old `requestSettings()` Compare complete video parameters; modifying the model/internal dimensions after turning off NR, selecting a file after turning off SR, selecting a backend after turning off frame generation, etc. will still change the GPU revision, enter the path of draining the queue, resetting history, and rebuilding the processing graph. These parameters are not involved in the current picture and reconstruction is not necessary. Another entry is the real-time parameter update with revision:`EnhanceGraph::applySettings()` NR history is reset even if all that is really modified is the bypass effect. Just blocking one or two items on the UI will not fix the problem.

Now continue to save the complete settings and select another one for comparison. `activeVideoSettings()`, only determines whether the current video processing has changed; it will not change the parameters of the closed item back to the default. When only saving closed items or non-video items, the controller updates the settings snapshot, does not call graph updates, does not drain the GPU queue, does not reset the history, and does not reprocess pause frames. When you turn on the effect later, the asset is created with the full, latest settings. Changes such as effect switches, models/resources/backends being used, etc. are still applied according to the original process. If necessary, rebuild and retain failure fallback.

Multi-layer NR is judged based on the enabled status of each layer; the second layer in use will not be misjudged due to the bypass of the first layer. SR/NR/FG shared optical flow is judged by actual consumers: for example, when NR is turned off and DLSS 2X still uses optical flow, the modified shared optical flow quality will still be applied. VFG's own optical flow will not be miscalculated as an external optical flow consumer. When HDR curves are turned off, its displayPeak may still participate in scaling with HDR metadata enabled, retaining this dependency; you cannot ignore it just by looking at the curves switch.

When mixing on and off items in the same transaction, the old bypass parameters in the graph no longer cause valid live updates to be rejected; turning off color correction does not load the newly selected LUT. Real-time updates of actual open items maintain existing historical processing, and there is no opportunity to modify algorithms, GPU priorities, frame scheduling, or image quality parameters in this round.

QML restart check also found that the global anti-flicker strength/tolerance did not enter the new chain session. only if there is already `qml-preferences.v1.json` Re-save and re-read; the engine saves after accepting the settings. Missing fields remain closed by default, and illegal values do not overwrite the default values. There is no extended chain session version.

## Actual verification

Hardware: Native RTX 5070, ~11,943 MiB of video memory, driver 616.56. Media direct read only `E:/Ai/Knowledge/Xiao Qijie/GTAVI_An_Extended_Look_4K_Native.mp4`(14,115,273,308 bytes, both SHA-256 `93db6129…`), the video is not copied. Each test session takes less than 300 seconds.

All relative evidence paths described below are located at **`E:/项目/Veyra/logs/inactive-effects-20261010/`**. 

| examine | Evidence and results |
| --- | --- |
| Reproduce before repair | `build-20261010-103623/receipt.json`, `tests-20261010-103731/receipt.json`: Original product implementation plus the same real GPU test, edits are accepted after turning off NR, but the "GPU revision should remain" assertion fails. It's not just speculation based on code. |
| Final native GPU behavior | `tests-20261010-104836/receipt.json`: 9 settings transaction passes for each list/node; 70 PASS/mode, 28.047 / 27.750 seconds. The closed item saves and retains the revision, epoch, and reset records, and the real frames/generated frames continue to be presented; editing does not add new processing when paused, and playback continues after resumption. |
| Turn on using saved values | Same as above: actually enable the saved second layer NR (original, 720p, style 1, total intensity 1.7); turn on Video SR to use the saved quality 2; turn on VFG 2X to use the saved quality 0, with actual generated frame rendering. Including counter-examples where the mixed-on color grading + bypass parameters and shared optical flow must be updated. |
| Unit/Contract | final `tests-20261010-105835/receipt.json`: effect chain 287 PASS, repair contracts 259 PASS, exit 0. Contains HDR metadata dependencies and counterexamples where valid model modifications must change the identity of the video. |
| Failure recovery/HDR | `tests-20261010-104836/receipt.json`: Settings rollback and audio/pause/4X/stop regression after injection failure passed in 18.375 seconds; HDR contract test exited in 5.344 seconds 0. |
| Actual QML editing and restarting | `gui-20261010-105839/receipt.json`: Production GUI, real bridge, independent configuration, same GTA6 file. Turn off item editing 9 times, GPU revision is always 2, settings reset 0, graph update 0, media time continues to advance; restart NR/SR/VFG/Video HDR/color correction/anti-flicker saved value restoration, illegal anti-flicker preference remains default, all three stages passed. |
| Auxiliary switching returns | `tests-20261010-104256/receipt.json`: At that time, the product passed 8 times of NR/FG/SR/viewport switching in 41.656 seconds and 8 times of rendering transaction SDR/HDR switching in 21.094 seconds. This group relies on counterexamples and QML save completions earlier than the last HDR parameters, which are listed separately as supporting evidence. |

final build `build-20261010-105757/receipt.json`: 16 EXE links were successfully linked, 30.109 seconds; 37 current source/head dependency closure objects have been compiled or reused according to source and dependency SHA, and 303 old caches/libraries/SDKs/tools, etc. have unchanged SHA before and after input. Compared to the last build `build-20261010-104636`, only the QmlPlayerBridge object has changed; the engine, pipeline, and test objects corresponding to the native GPU regression are all the same. They are checked one by one by the closing receipt, and they are not repeatedly passed off as a new round of actual testing.

Final GUI SHA-256:`f10aadd55c54c93e4d356884e160aff09439c7b56e26655195b009e8589d7856`. 

## Failure recording and review

- The first source code bundle uses bare SHA as tip, which is rejected by Git as an empty bundle; instead, the real branch name and `^main`, the start incremental backup has been generated and verified, without start being rewritten.
- `tests-20261010-104227` There were 29 failures in the chain test. Separately compile the unmodified previous task source,`baseline-chain/receipt.json` Reproduce the same 29 assertions: the old fixture only treated SR as a zoom operation, while the previous task already allowed Video SR 1:1. Only the fixture's NR-before-SR expectations are updated, the production size logic is not changed, and the original failure evidence is retained.
- First QML editing phase passed, but `gui-20261010-105102` The restart phase failed, positioning that the above global anti-flicker tolerance was not saved. After the completion, the latest three stages passed without deleting the restart assertion to make it pass.
- Self-adversarial review covers: shared optical flow still in use, bypassed NR + active NR, HDR curves off but metadata in use, off LUTs that shouldn't be loaded, mixed transactions, paused frames and fallback on failure. No external reviewer acceptance is claimed.

## Output, protection and boundaries

Source code:`E:/项目/Veyra/worktrees/inactive-effects-20261010`. Build, private run, logs, sub-process temporary files, receipts, source code incremental archives are respectively in `E:/项目/Veyra/{build,tests,logs,tmp,reports,archives}/inactive-effects-20261010`, without generating a new complete portable package or copying the entire project.

original `archives/inactive-effects-20261010/start.json` Protect 44 existing working trees, 495 dirty files and main `0e7018adab9b211d76dd05da40cfbaeb9d77cf2c`. All changes only allow files in this round; the SHA before and after the 1,614 files in the donor portable package remain unchanged, and the runtime library/model/SDK are not included in Git. GUI tests only use `--data-dir` Private configuration, the original bytes of the private Main.qml are restored after the injected test Loader completes. The closing manifest is in `reports/inactive-effects-20261010/final.json`, including actual commit, checkpoint, bundle, product/input SHA and protection checks.

This proves that turning off effect parameter editing natively no longer triggers meaningless GPU rebuilds/history resets, and cannot be used to claim that all devices have absolutely no stutter, screen end-to-end latency is reduced, or AMD/BMD real cards pass. When the user actually turns on the effect and changes the resources in use and shared parameters, the necessary initialization may still take time to switch; this work is not hidden in this round.
