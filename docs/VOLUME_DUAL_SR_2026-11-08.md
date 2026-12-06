# Volume memory and full back-end dual super resolution (2026-11-08)

## scope and handover

The original task given to Claude by the user: return the volume to 100% every time it is restarted, and enable DLSS SR and FSR to participate in dual super resolution. Claude's quota is exhausted after implementation and main acceptance, Codex completes the launcher, independent review, submission and delivery records after reading the latest chat records.

- Branch:`claude/volume-dual-sr-20261108`, baseline `0079ed9`, product submission `356013b6e7dec7e6200602ea9b997673e024206e`. 
- Source code:`E:/项目/Veyra/worktrees/claude-volume-dual-sr-20261108`. 
- Claude's original 20 modified files are compared with the snapshot by SHA256 one by one, and the contents are saved as they are. There are no other changes to the product logic in this round.
- This task has not been merged with main, has not been pushed, and has not been released. Independent NR inference multiplexing branch `claude/nr-reuse-20261107` Leave it as is.

## Behavior

### volume

Save the volume to the current configuration directory `qml-preferences.v1.json`,key `volume`, range 0–1. It will be written 500 ms after the drag is completed; unexpired changes will be saved synchronously when exiting normally. The engine volume and UI snapshot will be restored first upon startup. Missing, illegal or out-of-bounds values will not be restored and the default 100% will be used. Mute remains a conversation.

### dual super resolution

The process is: source image → basic super resolution → first result → linear light area downsampling → second super resolution → original subsequent effect. Common to lists and nodes `SrStageEditor`, turn on "double super resolution" under super resolution, expand the second algorithm, reduce size/percentage and target size.

You can choose DLSS SR, FSR 3.1, RTX video super resolution standard/high bit rate/streaming media twice, and select the RTX gear independently. The two DLSS SRs share the K/M/L model selected in the interface, but the GPU backend instance and history are separated; the two FSRs use independent contexts. Motion vectors are scaled per input/output contract, and reset, lifetime, memory estimation, and recovery checks are covered twice at the same time.

Continue to execute the existing conditions of each backend: DLSS/RTX is limited by NVIDIA capabilities; the original HDR and static image limitations of FSR are retained; only RTX video super resolution provides a single "shrink to after super resolution" option. It is still possible to copy the input according to the original strategy when the base stage does not need to be amplified. For such use cases, the stage count cannot be called two actual AI inferences. Dual super resolution increases time consumption and video memory, does not guarantee that image quality will inevitably improve, and does not break the upper limit of sustained GPU throughput.

Normal single shot 8K rules remain. There is no rerun of the "8K+NR+VFG" combination that historically caused the entire machine to freeze.

## Configuration compatible

Use new format when second algorithm is DLSS SR/FSR: Setup Default v36, Default Library v19, Mode Session v14; Library/Session Write `.dual-sr-any` Next to the file, the old version of the file is retained. The original RTX-only setting maintains the existing format path. Secondary algorithms whose capabilities are not supported will be fixed or rejected based on the actual available backends, and there is no promise that older versions can read new settings.

## Build and Acceptance

Build tags `2.1.3-volume-dual-sr-test`, the native RTX 5070, reuses the existing build of the task, and does not add a new copy of the entire project.

Final order:

```powershell
python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task claude-volume-dual-sr-20261108 --root E:/项目/Veyra/worktrees/claude-volume-dual-sr-20261108 --label 2.1.3-volume-dual-sr-test --jobs 2 veyra_qml_ui veyra_video_ai_settings_tests veyra_effect_chain_tests veyra_preset_library_tests veyra_repair_preset_tests veyra_ui_contract_tests veyra_sr_quality_tests veyra_video_ai_export_probe veyra_qml_quick_tests veyra_ui_i18n_tests veyra_export_workflow_tests veyra_settings_transaction_tests
```

12 Goals passed, clean product commit incremental build in 1.0 seconds; initial compilation completed by Claude, 305.9 seconds. final receipt `E:/项目/Veyra/logs/claude-volume-dual-sr-20261108/build-20261108-023124/receipt.json`, main program SHA256 `91b93b45618d85bd119a6e5d8101f7315b36bb4415fc9766bb0a344c4a836d6b`, consistent with the previous actual acceptance procedure.

Projects executed by Claude and recorded by Codex:

- GPU dual super resolution 25 use case passed, including different backend combinations, two motion sources, no amplification of the first segment and HDR FSR rejection; original RTX dual/supersampling regression passed.
- Full software QtQuick: 172 passed, 0 failed, 1 skipped. The skipped item is the menu grid test that requires an explicit image output directory. The subsequent Codex input directory is successfully executed and six images are saved; do not pretend that two runs are completed once. 173/0.
- real program `sr-families`, `dual-sr` UI fixture passed; setting transaction, export configuration freezing and actual processing regression passed.
- Six groups of actual graph+NVENC exports: DLSS/DLSS, DLSS/FSR, FSR/standard, standard/DLSS, high code rate/FSR, FSR/FSR; each group has 60 frames, 720p→4K→1080p→4K.
- Volume 37% Save and restart to restore; related presets, contracts, and translation checks passed.

Codex independent review:

- Setup and compatibility with 274 items with zero failures; all effects chains and preset libraries passed.
- The real program does not open the media: change to 23% and exit immediately (500 ms timer is not triggered), still writing; restart to restore 23%, mute is not inherited; out-of-bounds storage value 2 is not restored. The above startup keeps the QML compilation cache turned on.
- The six groups of existing exports were compared frame by frame with the source adjacent frames, and 0 frames out of 360 frames were misaligned. This check can only support frame alignment and cannot prove that everything is artifact-free.
- Corrected the test launcher, the actual cmd startup, independent configuration establishment and timed exit passed, without engine ERROR; Main.qml injected by all tests was restored.

There is no image quality acceptance certificate for AMD's real cards, all models in this round, or all materials.

## Failure record

Claude once encountered an old test that was still limited to RTX-only/old gear defaults. He corrected the assertion and reran it and passed; the export freeze fixture mistakenly used 720p for the first time and required 1080p, and passed after changing the correct input. The launcher originally had control characters and cmd quotes/working directory issues, which have now been fixed and verified on actual launch.

The scratch directory is created in advance when the Codex is run for the first time to set up the test, and the test exits 2 according to the contract; after the non-existing directory is changed to 274/0, the call log before passing is retained. These are acceptance call/assertion issues and are not advertised as product fixes.

## Delivery location and retesting

- Manual entrance:`E:/项目/Veyra/tests/claude-volume-dual-sr-20261108/Start volume and dual super resolution test.cmd`. 
- Program: same directory `app/veyra_qml_ui.exe`;Configuration:`manual-profile`;log:`E:/项目/Veyra/logs/claude-volume-dual-sr-20261108/manual/engine.log`. 
- Build:`E:/项目/Veyra/build/claude-volume-dual-sr-20261108`. 
- Reports and Orders:`E:/项目/Veyra/reports/claude-volume-dual-sr-20261108`, including `FINAL.json`, takeover snapshot, Claude output excerpt, Codex regression and launcher results.
- Original UI and private configuration experiments: report directory `run.py`; `stage` The stage will be rebuilt and should not be executed on the directory in use.`codex_verify.py` Use a new private directory. The task test suffix should be changed when reusing. The real configuration cannot be deleted to pass.

The test stage extracts the running components from the official package, and then covers the main program/QML/shader of this branch; no new running components are added, and the runtime library or driver is not modified. Keep a copy of the currently available stages, builds, and necessary evidence without compressing it into a complete set of duplicate test packages.
