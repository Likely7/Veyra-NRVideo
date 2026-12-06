# 2.2.3 Preparation before release (2026-12-01, Claude)

User requirements: Review the current branches; fix the drag bar of the "NR image quality fine-tuning workbench" (the equalizer above can be dragged to the window, and the slider below can only be dragged a small amount at a time); fix other problems; make preparations before release, confirm that each effector can run normally; and finally merge the branches into main. Not pushed, not released.

- construction branch `claude/release-prep-20261201`, based on Antigravity `antigravity/2.2.3-beta4-20261202` (`d05df4d5`). working tree `worktrees/claude-release-prep-20261201`. 
- Build `build/claude-release-prep-20261201`(The configuration follows the beta4 build cache, showing the version `2.2.3-release-prep-test`). Total 1278 steps, 0 errors, concurrency 2,771 s.
- Private test run directory `tests/claude-release-prep-20261201/app`: Based on the beta4 portable package, large file hard link, QML copy; the program, shader and QML built this time are synchronized with "new file + atomic replacement".
- The script is in `tmp/claude-release-prep-20261201`, the log is in `logs/claude-release-prep-20261201`, the actual machine is recorded in `tests/claude-release-prep-20261201/runs`. 

## branch review

**New branches after 11-29 are all in the top of beta4**: Deep performance 1–7 batches and full load rollback (`claude/deep-perf-20261130`, Codex continued), frame generation anti-flicker, GPU optimization (VFG rendering resolution, 3X high + medium mixed downshift, edge patching default off, comparison reference texture lazy allocation), super resolution optimization (all RTX video super resolution changed to native D3D12 NGX `nvngx_vsr` 1.8.3, HDR native 10-bit PQ, 1:1 AI deblurring 12–15, super resolution intensity and NIS sharpening slider, SmartSR LDS tiles), interface refresh (classic default, light color matching, unified floating bar), Codex’s #391 AMD foreground stabilization, frame generation enablement and RIFE activation verification, fence reuse verification, capture DXGI present capacity recovery, and Antigravity beta1–beta4 (NR fine-tuning workbench, neural engine tuning hot reload, RIFE auto-download, #116, capture plug-and-play audio matching, 13 community PRs, etc.). The version number has been changed from 2.3.0 back to 2.2.3 in beta4.

`nvngx_vsr.dll` Packaged since 2.1.3, native super resolution introduces no new runtime components. RIFE downloads NuGet and vs-mlrt release pages (there is also a gh-proxy image), and the compressed package and member files are verified with fixed SHA-256.

**Old branch**: Codex/github-* and other branches of 11-26/27. All submissions whose content is not in main have equivalent submissions with the same name (rearranged versions) in main. Only two "Record..." pure document submissions are not included. Still staying in the branch as previously decided and not merged this time:

| branch | reason |
| --- | --- |
| 1080i candidate (`Preserve the bottom edge of NVIDIA 1080i…` Waiting for 4 commits, distributed on multiple codex/github-* branches) | 2.2.2 Integration conclusion: leaving branches |
| `codex/lecram-native-20261019`, `codex/lecram-nr-113-20261019` | Lecram two lines suspended |
| `codex/avermedia-51-switch-20260917` | Unfinished diagnosis, reserved in isolation |
| `codex/veyra-native-audio-20261109` | Native audio driver prototype, isolated and preserved |
| `claude/perf-diagnostics-20261127` | Unfinished WIP, superseded by the version included in 2.2.2 |
| Free working tree `codex-deep-perf-prep-20261130` (`a2325ed9`) | Early versions of Deep Performance Batch 6 and 7, have been `claude/deep-perf-20261130` replaced by the batch of the same name |

**Review discovery, unchanged this time (requires approval or known restrictions)**

1. **VFG high "480p / 448p" optical flow resolution** (`VfgFlowScalePatch`) Rewrite an instruction immediate value of NVIDIA VFG DLL in the memory (RVA 0x25019, verify the SHA-256 of the DLL and the instruction byte, and keep 540p if failed; the default 540p is not written to the memory). It does not modify the disk file, but it is a runtime code patch to a proprietary binary, which conflicts with the project rule "No modification of proprietary binaries" and may also violate the NVIDIA SDK license. RTX30 compatible (`VfgAmpereCompat`) are modified import tables and private copies, with different properties.
2. **Full trial backoff** (user decides to restore beta.2): The retry interval after fallback is 8/16/32/64 seconds. If a full-scale actual test exceeds the budget by 2%, the test will be stopped, and the judgment will be resumed after the settings or scene costs change. Backoff is cleared after being within budget for 10 consecutive seconds. This adjustment will first be verified locally.
3. **Cost of Neural Engine Tuning "Drag Live Hot Reload": Each preview has to wait for the GPU to idle and reconstruct NR features (measured ~128 ms). When dragging continuously during playback, the video will be played every ~135 ms, during which the video will be about 7 frames/second, and will resume to 30 frames immediately after letting go. There is no such problem when paused.
4. Equalize Flat resets Model A's entire Block Strength group, including the 27 axes outside of the five-band EQ (can only be modified by pasting the recipe). Model B only has the 30 axes of the equalizer and is unaffected.
5. `NrBlockEqMatrix.qml` No longer used with interface (replaced by five-band equalizer since beta3), still in qmldir and vocabulary.
6. The four QML/JS files in the beta4 portable test package are only missing the end of the line from the submission (the other one missing is a README), and there are no missed changes in the submission.

## This fix (3 commits)

**`27775228` NR Fine Tuning Workbench Drag**
- Equalizer "drag to window": The fader is in a page that can be scrolled up and down. After it is dragged vertically across the threshold, the page takes over and becomes scrolling. fader plus `preventStealing`, the 2D texture touchpad is handled similarly. Old version control: The page is dragged 390 px.
- The slider can only be dragged a small amount at a time: every time it is previewed in real time, the bridge will `nrLayersChanged`, the interface rereads the weight table, and hands the new array with values to Repeater/ListView. The entire column of sliders is rebuilt, and the one being dragged is destroyed. The three groups of neural master controls on the workbench and the "Neural Engine Tuning" list on the main panel all have this problem. The list is changed to only change with the model model, and each row has its own reading value; the equalizer is split into a fixed `bands` with separate `values`. Legacy control: Main panel lab row destroyed after first preview.
- `VSlider.dragging` Instead, the drag handler clears the release value before committing it. Originally bound `drag.active`, what is read in the release callback is still true, and NR Labs sends the final value as another "preview" (the undo record may therefore span two steps).
- The workbench is directly empty when the NR layer is removed or switched (beta4 actual machine logs have `NrTuningWindow.qml:113 TypeError`). 
- new test `tst_studio_drag`(6 items),`tst_nr_web_editor` Added a use case to refresh the laboratory during dragging; the laboratory value of the test pile is updated with the submission.

**`47e30060` Testing and product alignment**
- `PresetLibraryTests`: beta.2 intentionally raises the upper limit of the gain of the four residual components from 2 to 3.5, and the test is still asserted as 2.
- `tst_beauty_list_delete`: The test window is limited by the screen height to only 1421 px, the button is at y≈1693, and the click falls outside the window. This is the reason for the two "known failures" from 11-29. The function itself is normal.

**`ed27bec9` Engine level test recovery is runnable**
- 15 direct runs `EngineController` The integration tests are not based on the product's 8 MiB stack. 2.2.3 of `EngineController::run` A single frame is about 850 KiB, and the call chain exceeds the default 1 MiB, causing a stack overflow (0xC00000FD) at startup. The production program is an 8 MiB stack, which is plenty of headroom.
- `live_presentation`: Starting from beta.2, NR model parameters do not need to be rebuilt. When paused, change to "cache frames and re-render on the running graph". The assertion can be changed to one of the two paths.
- Deep Performance Batch 7 `VEYRA_TEST_VIDEO_WORK_MS` Changed to determine whether each process exists only once; the test that set it after three starts was changed to set it before opening for the first time `"0"`. The product code remains unchanged.

## Verification (RTX 5070, driver 32.0.16.2101, standalone)

| project | result |
| --- | --- |
| Full build | 1278 Step 0 errors; subsequent incremental builds all have 0 errors |
| Vocabulary `extract.py --check` | 4446 items, 9 languages, 0 missing translations, 0 placeholder issues |
| Unit testing | Effect_chain 627, live_timing 605, presentation_worker 314, preset_library 695, vfg_settings 683, video_ai_settings 355, repair_contract 391, nr_model_settings 57, frame_analysis 37 and other 23 groups all passed |
| Qt Quick interface testing | Total 338 passed, 0 failed, 1 skipped (two "known failures" from 11-29 have been identified and tested); drag related 4 files 81/0 |
| GPU shaders | NR downsampling encoding 0 byte difference, NR time domain (debug layer clean), patch shader, GPU timing 8/0, NR control FP32/FP16 each 63/0 (including "turn off control consistent with 2.2.2 official shader"), frame generation anti-flicker SDR/HDR10 PASS, edge patching 6/6, present geometry (including --fine) |
| NR Model Lab Real Regression | Preview 17, picture 12, color sequence 60, total 89/0 |
| engine level | Set transaction (debug layer 0 error), live_presentation default 28/0 / set rebuild 21/0 / file frame generation restore 8/0, frame generation backend switch 16/0, dispatch chain 11/0 |
| Real program effects matrix | 4 segments, 51 steps, 0 errors; see below |
| User actual test | The user manually drags the equalizer and slider in the same test program to confirm that there is no problem. Driver record: middle layer 1.00→1.21, shallow layer 1.00→0.94, "Global Semantic Reshaping" one continuous drag 1.00→0.83→1.27, page scroll position is 0 throughout, hot reload is successful 21 times |

**Effect Matrix** (privately configured real `veyra_qml_ui.exe`; After turning off all stages in each step, only turn on the effect of this step, wait 5–6 s and then sample for 4 s)
- 720p30 SDR: NR community SF model A/B, NVIDIA original, NR+residual layer; super resolution RTX standard medium, high bitrate high, streaming ultra high, 1:1 deblurred high, DLSS SR (default K), FSR 3.1.5, NIS, dual super resolution, NR+ super resolution, all activated, 30 frames. frame generation VFG low/medium/high 2X 60 frames, high 3X 90 frames (budget reduced to high + medium mix), DLSS 2X 60/4X 120, FSR 3 2X, Foreground optical flow; NR+ super resolution +VFG full link 60 frames. The logs step by step confirm that the actual backend is consistent with the settings.
- 4K30: 1:1 deblurred low/medium/high 30 frames, super high 24 frames (single frame is about 41 ms, 5070 cannot keep up with 4K30, and is the upper limit of gear performance); NR, VFG high 2X 60 frames, high 3X 89 frames (hybrid downshift), NR+VFG 60 frames, one-click smart super resolution, one-click deblurring (retain the current gear).
- 720p30 HDR10: NR, Category 3 super resolution (native 10-bit PQ path,`hdrPq10=1`), NR+ super resolution, VFG, DLSS frame generation, full link, all normal.
- Not covered: RIFE (needs to download about 250 MB components first, not connected to the Internet this time; Codex 12-01 has been verified with the downloaded version 720p 2X/3X); XeSS super resolution (needs to be prepared by the user) `libxess.dll`, the same as the 2.2.2 official package); AMD AMF FRC and AMD/Intel independent graphics; physical capture card; streaming source. Only tested on native RTX 5070.

## merge

`claude/release-prep-20261201` by `--no-ff` merge into local `main`. The items in the "retained branches" in the above table are not included.
