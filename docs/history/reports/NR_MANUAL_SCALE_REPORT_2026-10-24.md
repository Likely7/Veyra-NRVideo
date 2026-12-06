# 2026-10-24 NR internal manual percentage

A "manual" option for NR internal processing resolution has been implemented. After selection, a processing ratio slider of 25%–100% and 1% step is displayed; each layer of the list/node shares the same editor and parameter contract. Only the internal size of the video preview is changed, the final output remains unchanged. The frame generation schedule only diagnoses. For the report, see docs/FG_SCHEDULING_LOG_DIAGNOSIS_2026-10-24.md.

## Behavior

- The width and height are scaled by percentages at the same time, aligned downward to even numbers according to existing rules, and the minimum input is kept at least 1 pixel. 50% is about a quarter of the number of pixels, not "the total number of pixels is reduced by half." The scale is relative to the actual input of this NR layer: SR followed by SR basemap, NR first by source size.
- The slider is displayed only when manual is selected; the selected value is displayed when dragging, and is submitted when released to avoid dragging to rebuild the GPU characteristics every 40ms. Keyboard steps of at least 1%, double-click/Enter input, range limits, and 100% reset all work, and bindings are retained. Switching back to fixed mode and selecting manual again will remember the last ratio in the current editor; the currently selected manual ratio can be saved to the preset/session and restored upon restart.
- AMD manual scale is based on input within the original maximum 1080p budget, which is clearly indicated on the interface; there is no expansion of the model budget. NVIDIA image/video export is still at full size, and AMD video export retains the existing internal budget; real-time files are not passed off as native exports. Image preview follows the existing complete processing strategy.
- The old 0..6 gear IDs remain unchanged. Manual percentage as a named extension of the existing NrSizePolicy: 125..200 encoded 25..100, Manual=200. Verification/conversion is concentrated in ResolutionPlan.h and does not add shared POD fields or change the export process protocol layout; QML uses the bridged manualSize/sizePercent and does not calculate the archive encoding. The old version does not recognize the new manual file, and its defaults should be read from this update; the old format defaults can still be loaded.
- No changes to any NGX/model/runtime component bytes, capture/frame generation budget/rendering/state determination code or real user configuration. Inherit the completed recording, AMD super resolution shutdown, and rotation changes of the current branch; Lecram continues to be paused without main merge/push/Release.

## Modify and build

Main files: NR size planning of ResolutionPlan.h, GraphDescription.h, EffectChain.cpp; parameters and verification of each layer of QmlPlayerBridge.cpp; NrLayerEditor.qml shared editor, VSlider.qml optional stepping; catalog.json four languages; NrModelSettingsTests.cpp, tst_components.qml and this round of native test scripts. The new step parameter defaults to 0, and other sliders maintain continuous behavior.

Reuse `E:\项目\Veyra\build\claude-screen-recording-20261022`, no new working tree/duplicate build directory. Order:

```
python -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-nr-manual-scale-20261024 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.0-nr1 veyra_qml_ui veyra_qml_quick_tests veyra_ui_contract_tests veyra_ui_i18n_tests veyra_repair_contract_tests veyra_nr_model_settings_tests veyra_effect_chain_tests veyra_preset_library_tests veyra_repair_preset_tests
python -X utf8 -B -I scripts/i18n/extract.py --check
python -X utf8 -B -I scripts/acceptance/nr-manual-scale.py
python -X utf8 -B -I scripts/acceptance/nr-manual-scale.py --four-k
python -X utf8 -B -I scripts/acceptance/nr-manual-scale.py --four-k --pixels
```

The first round of the same-origin incremental build passed in 180 seconds; the subsequent explicit reconfiguration and build passed in 36.8 seconds, with the internal label 2.1.0-nr1, limited to -j2. --reconfigure is added to build-recording-handoff.py because the original script will not apply the new display version when reusing the existing build.ninja. CMakeLists.txt has not been modified.

## Actual measurement results

all evidence `E:\项目\Veyra\reports\nr-manual-scale-20261024`;log `E:\项目\Veyra\logs\nr-manual-scale-20261024`, the build log is in `logs\codex-nr-manual-scale-20261024`. 

- NR model settings, EffectChain, PresetLibrary, old PresetStore, Repair272, UI contract including 384 layout, i18n2664 are all passed. Added 76 integer percentage size/output/bounds contracts; also covers portrait view, 1×1 input, NR before SR, independent scaling of each layer, AMD budget, native export and actual disk serialization recovery of List/Node/unconnected drafts.
- QtQuick **110 passed, 0 failed**, new real mouse drag/release only submitted once, integer keyboard, out-of-bounds input, manual and fixed switching and reset; the original slider/mode/rotation test is retained.
- RTX5070 real SF310.9.16, performance model B, input 1080p30 and native 4K30, running 25/37/50/75/100 and node 75% respectively, NGX Feature18 Create was successful, with non-zero GPU NR timing and continuous playback; each size reconstruction has no errors, and the output maintains the input size. Two independent restarts successfully restored List50%/Node75%. See the complete log, Create return value and size `native-nr-verification.json`, `real-player.json`, `real-player-4k.json`. 
- In addition, the GPU output is read from the screenshot of the real 4K37% processing: PNG is 3840×2160, RGB standard deviation is about 82/97/86, non-blank/full black;`pixel-validation.json`Record path and SHA. This screenshot is a diagnostic readback, and does not add a normal playback readback, nor does it pretend that the size/non-black check is equivalent to the image quality of the upstream model.

| Proportion | NR size for 1080p input | NR dimensions for 4K input | output |
| --- | --- | --- | --- |
| 25% | 480×270 | 960×540 | Original 1080p/4K |
| 37% | 710×398 | 1420×798 | Original 1080p/4K |
| 50% | 960×540 | 1920×1080 | Original 1080p/4K |
| 75% | 1440×810 | 2880×1620 | Original 1080p/4K |
| 100% | 1920×1080 | 3840×2160 | Original 1080p/4K |

NVIDIA/AMD's proprietary running identity remains unchanged; the user's existing E:/App package contains 177 DLLs/models/shaders with read-only SHA audit zero differences. There is no acceptance of real RX9000 NR cards, other NVIDIA models, HDR, real capture/host streaming, cross-screen, long-term stability or optical latency; all hardware cannot be declared bug-free from native results. The AMD range is size/budget contract tested only.

## Failures and corrections (keep original record)

- The first time QtQuick ran the old staging test script, the old expected items 7 conflicted with the new 8 items; it was not a product rollback. After synchronizing the actual source code test directory and verifying it file by file, 110 passed, and the original failed. `contracts-084912` reserve.
- The first version of the native fixture requested media progress prematurely after cold start NR initialization. Although Create was successful and the frame was out, it still failed; it was changed to bounded waiting for the real progress. Subsequently, there was no NR node when entering the node mode for the first time, and it was explicitly added/connected according to the existing product process; the profile reuse failed for the third time, causing the preset with the same name to be rejected normally, and a new private profile was created in each round. All of the above only changed the fixture and did not lower the model running/error checking threshold; gpu-091045/restore-091133 and gpu-4k-091514/restore-4k-091602 were successfully recorded. The failure log remains in the task directory.
- During the reconfiguration, it was discovered that the previous round of dependency migration was omitted: the.git metadata of the eight submodules of the Chiaki stage work tree was positioned relative to the core.worktree across the C drive. Ordinary C-compatible entries and incremental builds did not expose the problem, and Git recursive verification only discovered it. First back up the 8 original configs, and then write core.worktree only to the absolute path of its original C drive source code working tree; there is no moving/rewriting of source code, sub-module submission or audited patches. Original `verify-chiaki-stage.py` The whole sub-module/full patch verification passed, and then the complete reconfiguration passed. evidence `dependency-git-path-plan/repair.json`, `chiaki-stage-verification.log`. The 149125 file hash at the time of migration was evidence at that time. The eight pieces of Git metadata were subsequently modified intentionally and should not be withdrawn from the list.

## local delivery

Delivered as a small update layer, reusing the existing runtime library of 2.1.0, only containing Veyra EXE, current QML/i18n and description/file-by-file list, and does not contain any new DLL/model/SDK/user configuration. Contains previously delivered rotation and recording fixes. The original package of user E:/App is read-only and not covered; the package path, precise SHA, source code submission and final verification are `reports\nr-manual-scale-20261024\update-package.json` shall prevail. Official Release with old intact rot1 donor retained. This round of private test apps/generated media are cleaned according to the closing list, the actual results are recorded separately, and are not presumed to have been deleted from the plan.

Closing: small update ZIP9886711 bytes (about 9.43MiB), 83 manifest files CRC/SHA passed; 79 program/UI running files are provided by the update, and the remaining 1523 running inputs are completely consistent with the user's original 2.1.0 package and do not rely on additional running components. The original complete rot1 donor 1739 manifest files and the user's four original log SHAs have not changed. After verification, it was found that the old donor manifest also contained log/startup generation state. The test helper subsequently explicitly excluded these variable files to avoid sharing hard links; they did not belong to the update load, nor were they used as component gaps. The product source code is submitted to f743556, and the follow-up will only test the tools/documentation, and will not recompile or change the verified EXE. Attempts to delete app/media intermediates on disk E this round were rejected by automatic approval blocked by policy. They were not executed and tools were not changed/moved to bypass them; both directories are still retained and test-cleanup.json is recorded truthfully.
