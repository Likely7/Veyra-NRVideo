# NR reasoning reuse (automatic reasoning reuse) 2026-11-07

branch `claude/nr-reuse-20261107`, based on main `0079ed9`, working tree `E:/项目/Veyra/worktrees/claude-nr-reuse-20261107`, build directory `E:/项目/Veyra/build/claude-nr-reuse-20261107`. 

## reason

- User 11-07 decided: not to copy or transplant the code of SAOG0721/Magpie, but to develop a stronger NR speed-up solution.
- See proposal `E:/项目/Veyra/reports/claude-nr-own-optim-20261107/PROPOSAL.md`. The user chose option A and required:
  - The switch is called "automatic reasoning reuse";
  - Manual mode is also provided, with options of 1/2, 1/3, and 1/4.
- This implementation starts from Veyra’s existing modules: optical flow, residual synthesis, scene/reset rules, and automatic gear controller ideas. Magpie source code is not opened or referenced.
- It is a common practice to "reuse previous calculation results for motion compensation", for example:
  - reverse reprojection caching (Nehab et al., 2007);
  - TAA; 
  - Motion compensation for video coding.

## Behavior

**Only for live preview. **Only preview images will be marked `nrReusePreview`; Exporting, pausing single frames, and pictures will not be marked, and the reasoning will be complete frame by frame as usual.

**How to produce a picture of a multiplexed frame**: This frame does not run NR inference, and the output is

```
out = source of this frame + w × (NR output of the previous inference frame − source of the previous inference frame), the position is aligned according to optical flow
```

- What is transferred is the "change" brought by NR, not the old picture, so the details and position of the source picture are always in the current frame.
- weight `w` Dropping to 0 at the following locations, these pixels display the unenhanced source of this frame:
  - The moved key frame source does not match the current frame source: the average brightness of the 3×3 box is compared under about 2.2 power encoding, and the difference smoothly transitions between 0.03–0.08;
  - The aligned position is out of the screen;
  - Within the NR global protection area, recalculation is performed on the pixels of this frame, and the multiplexing changes will not extend into the protection area.

**Changes moved in two parts**:

- Neighborhood means (hue, color) are copied when the 3×3 neighborhood matches;
- The detail part is only moved when the details of the pixel itself are consistent with the corresponding position of the key frame, with a threshold of 0.03–0.09 (under the same encoding).
- In this way, the grain and noise that change from frame to frame will not be overlaid with the details of the previous frame, only its own details plus the transferred tones will be retained.

**Complete inference during pause**: When entering pause, if the last frame processed is a multiplexed frame, the engine will follow the redraw path of "Change settings during pause" and reprocess the cached frame with reset, and this frame will be fully inferred. diary `pause began lastFrameReused=...`, the product contract requires the complete processing of a single frame to be paused.

**The next frame must be re-inferred**: Two consecutive frames will not be multiplexed, so the change in handling is at most one source frame ago, and the wrong motion vector affects at most one frame.

**Scale**: 0 = inference per frame; 1 / 2 / 3 = multiplex 1 frame every 4 / 3 / 2 frames.

- Manual 1/2, 1/3, and 1/4 are fixed to 3rd, 2nd, and 1st gears respectively.
- The user's "1/2, 1/3, 1/4" is implemented by "multiplexing 1 frame every 2/3/4 frames". If the user's original intention is to "only infer once every 2/3/4 frames", the restriction of "maximum of continuous multiplexing of 1 frame" needs to be relaxed, and the interface text must also be changed accordingly.

**AUTO**: Engine `AutoNrReuseController` Select file.

- The input is the average enhancement time within a 1 second window, and the NR time on the inference frame (sum of spans for each layer). The budget inherits the automatic NR size: transport frame interval × 0.8.
- Multiplexing only reduces the average time consumption. P95 is still the time consumption of inference frames, so it is judged based on the average value.
- If the budget is exceeded for 0.5 seconds, it will increase to one gear. Wait 1.25 seconds after changing gears so that only the frames of the new gear are left in the window before making a decision.
- Two points must be met for downshifting: the average elapsed time after downgrading the prediction (current average + increased inference share × NR elapsed time) is less than 0.85 times the budget, and lasts for 3 seconds.
- Shifting is only in-map scheduling, without rebuilding or emptying the display, so there is no gear-shifting pause.
- Automatically multiplex up to 1 frame every 2 frames.

**NR's own time domain history**: The inference after the multiplexing frame, the history of NR stops two frames ago.

- The motion input to NR in this frame (nrFlow_ and motion of each layer) is changed to the concatenated motion. `D(p) = f(p) + D_prev(p + f(p))`. 
- The temporal stabilizer also reads the motion of the multiplexed pass: after the inference frame, it is equal to the original optical flow, bit by bit; after the multiplexed frame, there is concatenated motion.
- The stabilizer's frameMs uses the interval since the last inference frame.

**Reset**: Any reset will cause the scheduler to restart the next frame of inference. reset includes:

- seek, PTS breakpoint, scene switching (software decoding has CPU scene analysis), size change, source change, pause refresh;
- Real-time modification of settings.

**Effective conditions** (if not met) `nr-reuse ... inactive reason=`, the interface displays "Not effective: reason"):

- preview image;
- NVIDIA NGX NR without AMD backend;
- SDRWorkspace(!hdrWorking);
- The source of NR motion is optical flow;
- NR is not divided before and after super resolution;
- There is no protected area between NR layers;
- List mode (non runtimeNodeOrder);
- Not used with automatic NR size pooling. When reuse is enabled, the engine will not be allowed to enter the automatic size pool; the preheating and recent image cache will not recover the reused configuration.

**How the switch takes effect**:

- Off ↔ Meeting to rebuild the graph, because pass is only created when it is turned on; no resources are created when it is turned off, and the command flow is the same as before the change.
- Switching between automatic, 1/2, 1/3 and 1/4 takes effect in real time.

**Video Memory**: Two RGBA16F keyframes at link resolution, plus displacement (2 RGBA16F) and motion (RG16F) at optical flow resolution, are included in the mapping memory estimate.

## 11-07 Adjustments after user feedback

**Current verification (real program, 4K60, 4-layer NR)**:

| | Turn off reuse | 1/2 |
|---|---|---|
| NR Tier 4 Average / P95 | 3.50 / 3.79 ms | 1.77 / 3.66 ms |
| Total time spent | 16.24 ms | 8.36 ms |
| submit | 52.8 fps | 60.0 fps |

- The status only shows "1 frame multiplexed every 2 frames".
- screenshot:`logs/claude-nr-reuse-20261107/ui/window-half.png`(Stage time consuming),`item-list-nr-stage.png`(Three cards inside NR picture enhancement, tied with NR layer).
- "Output stabilizer" and "NR global protection zone" `shield` The icon was originally not in the icon library and was always displayed as a blank square. Already in `prototypes/ui-redesign-2026-09-25/icons.js` Add Lucide shield and use `tools/qt_probe/make-icons.py` Regenerate `qml/Veyra/IconData.js`, only this item is added.
- New single test 33/0, GPU 7/0, QtQuick 172/0/1.


- **Rename and location**: The card was renamed "NR Automatic Inference Multiplexing" and moved to "NR Picture Enhancement" together with "Output Stabilizer Anti-flicker" and "NR Global Protection Area". The three are global options under the NR level, juxtaposed with the NR layer card, and ranked after the "Add NR layer" button; when clicking the protection area in "Processing Order", the NR card will be expanded first.
- **Status text**: No longer displays "N frames multiplexed". Playing for a long time will reach millions of frames, which is meaningless; only keep "Auto·Multiplex 1 frame every N frames" or "Multiplex 1 frame every N frames".
- **The bottom operation time changes in real time with multiplexing**:
  - Reason: The stage elapsed time row shows the average of "frames that have executed this stage". Multiplexed frames do not run NR and are not included in statistics, so the NR line always stops at the time taken for a single inference, which seems to have no effect.
  - Modification: The multiplexed frame records a zero-length GPU timing sample for each layer NR and NR row. The average value of the stage row therefore becomes "the average time spent on NR for each source frame", for example, it is halved when 1/2 is multiplexed; the P95 in the hover prompt is still the time spent on single inference.
  - Zero-length samples fall within the residual synthesis interval and do not change the time-consuming union calculation of whole-frame enhancement. The automatic file estimates the cost of single inference using P95 of each layer.

## Change files

| part | document |
|---|---|
| Setting | `include/veyra/engine/EnhancementSettings.h`: `NrReuseMode`, `nrReuse`, verification, normalization when NR is turned off |
| describe | `include/veyra/engine/GraphDescription.h`; `include/veyra/pipeline/EnhanceGraph.h` (`nrReusePreview`, `nrReuse`, access function, count) |
| Scheduling | `include/veyra/pipeline/NrReuse.h` (`NrReuseScheduler`) |
| GPU | `include/veyra/pipeline/NrReusePass.h`, `src/pipeline/NrReusePass.cpp`, `shaders/NrReuseCompose.hlsl`, `shaders/NrReuseWarp.hlsl`, and reuse `FlowAdapt.dxil` |
| picture | `src/pipeline/EnhanceGraph.cpp`: Create pass, effective conditions, frame-by-frame decision-making, skip NR chain, multiplex synthesis, save key frames, concatenate motion, stabilizer motion and interval, real-time file change, video memory estimation, release |
| engine | `include/veyra/engine/AutoNrReuseController.h`; `src/engine/EngineController.cpp`(Preview mark, automatic control, status, automatic size access only);`src/engine/EffectChain.cpp`(switch rebuild);`src/engine/PreviewGpuSession.cpp` and `include/veyra/engine/RecentGraphCache.h`(Preheating, COMPUTE, and recent pictures will not be reused) |
| interface | `include/veyra/ui/QmlPlayerBridge.h`, `src/ui/bridge/Enhancement.cpp` (`nrReuseMode`, save preference `nrReuse`), `src/ui/QmlPlayerBridge.cpp`(Start recovery),`src/ui/bridge/Playback.cpp`(status text),`qml/Veyra/ProPage.qml`(List mode "Automatic Reasoning Reuse" card) |
| translate | `i18n/catalog.json`, 27 new items |
| Build and test | `CMakeLists.txt`; `tests/unit/NrReuseTests.cpp`; `tests/integration/NrReuseGpuTests.cpp` |

## acceptance

See the receipt for this task `E:/项目/Veyra/reports/claude-nr-reuse-20261107/FINAL.json` with the execution log at the end of this file.

## Execution record

Native RTX 5070, driver 32.0.16.2101, 320 Hz screen.

**Build**:`python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task claude-nr-reuse-20261107 --root E:/项目/Veyra/worktrees/claude-nr-reuse-20261107 --label 2.1.3-nr-reuse-test --jobs 2 <targets>`

- First configuration 223.4 seconds;
- After that, all are incremental builds, and the successive logs are in `logs/claude-nr-reuse-20261107/build-*`. 

**NEW TEST**:

| test | result |
|---|---|
| `veyra_nr_reuse_tests`(No graphics card required) | 33/0. cover:<br>• Multiplexing modes of 1/2, 1/3, and 1/4; two frames will not be multiplexed continuously;<br>• Reset; only save key frames in the previous frame of multiplexing;<br>• Automatic gear ups, downs and does not shake;<br>• Setup validation, normalization with NR off, on/off reconstruction, live switching, preview marking only |
| `veyra_nr_reuse_gpu_tests`(D3D12 debug layer) | 7/0. cover:<br>• Zero movement;<br>• Pan following: inside +0.2001, exposed zone 0;<br>• If the content does not match, the source will be displayed as it is;<br>• The motion behind the inference frame is the same as the optical flow bit by bit;<br>• Chain motion −2−3=−5, −10 at NR scale;<br>• Debug level 0 error |

**return**:

| test | result |
|---|---|
| QtQuick complete set (software drawing) | 172/0/1, what is skipped is the pixel comparison that requires a special product catalog |
| effect_chain | Pass |
| preset_library | Pass |
| repair_preset | Pass |
| nr_model_settings | 0 failed |
| nr_antiflicker | 0 failed |
| repair_contract | 300/0 |
| ui_i18n | 0 failed |
| nr_hold_gpu | 9/0 |
| settings_transaction (in the running directory) | passed=1, debug layer 0 |
| amd_nr_graph (in the running directory, false lmxxf) | 128/0 |

- translate `extract.py --check`: missing 0. 
- When running directly in the build directory: settings_transaction is missing `ngx-local.json`, amd_nr_graph lacks the FidelityFX running component, which is an environmental problem; it passes after being put into the running directory, and the failure log is retained.

**Real program**: running directory `tests/claude-nr-reuse-20261107/app`, replace the exe, shaders and QML of this branch with the official 2.1.3 NVIDIA package.

- Cache root directory with independent configuration, TEMP, logs and QML each time;
- Probe QML is responsible for adding NR layers, setting modes, pausing and screenshots;
- script `reports/claude-nr-reuse-20261107/nr_reuse_run.py`. 

The previewed NR inference is up to 1080p (the selected size is only used for export), so single-layer NR can keep up with this machine. To create the overload, 4 layers of NR were used.

| Scene (4K60 HEVC q60.mp4) | Average enhancement time | frame skipping | Notes |
|---|---:|---|---|
| 1st floor, off | 4.49 ms | 0 | There is no nr-reuse record, the shutdown path remains unchanged |
| 1 layer, manual 1/2 | 3.11 ms (3.17 ms after detail splitting) | 0 | Status "Multiplex 1 frame every 2 frames", ~+30 per second |
| 4th floor, off | 15.24 ms | 1→3 in 4 seconds | Exceeded 13.33 ms budget |
| 4 layers, automatic | 15.07 → 11.64 ms | stop at 2 | It takes about 2 seconds to rise to multiplexing 1 frame every 4 frames and then stabilizes, no longer rising or falling. |

- **Real-time switching**: 720p30 panning clips, automatically → 1/2 → 1/3 → 1/4 → off.
  - Multiplexing about 15, 10, 7.5 frames per second; no reconstruction when switching files;
  - When closed, it takes about 0.35 seconds to rebuild the graph, and then the status is cleared;
  - 0 errors.
- **Pause**: Pause 6 times in 1/2 mode. 4 times it falls on the multiplexing frame, all inferences are immediately completed and redrawn; 2 times it falls on the inference frame, no redrawing is required.
- **Interface**: Screenshots of the three states of the card are at `logs/claude-nr-reuse-20261107/ui/`, the text is consistent with the actual status.
- **Startup script**:`tests/claude-nr-reuse-20261107/Start inference reuse test.cmd` Smoke passes: Independent configuration, normal exit after 6 seconds, no remaining processes.

** image quality **: Offline comparison tool `veyra_nr_reuse_quality_probe`. The same set of decoded frames is first run through inference for each frame, and then run through 1/2 multiplexing, and the 8-bit sRGB output is compared frame by frame; the image is `logs/claude-nr-reuse-20261107/quality/`. 

| material | Multiplex frame average difference | PSNR | Pixels with difference >8 | Average difference of inference frames after multiplexing | The average change in NR itself |
|---|---:|---:|---:|---:|---:|
| 720p real game panning | 0.70 | 45.7 dB | 0.13% | 0.58 | 4.19 |
| 1080p composite test chart | 2.09 | 34.4 dB | 2.17% | 1.73 | 39.4 |
| 4K60 synthetic test chart | 1.98 | 34.2 dB | 1.93% | 1.53 | — |

- The difference picture of the real picture is almost completely black, with only a light outline on the edge of the character's bow and arrow, and the newly exposed column on the right returns to the original picture.
- The differences in the test cards focus on two areas: a random checkerboard of noise every frame (new noise that only inference can handle), and moving thin lines and edges of boxes.
- After adding detail splitting, the average differences of the three items decreased slightly, and the real picture did not deteriorate; the P95 of multiplexing and synthesis under 4K increased from 0.52 ms to 0.85 ms.
- The number of inferences is halved, and debugging layer 0 is wrong.

**Not verified**:

- Other graphics cards (especially 30/40 series, notebook cards);
- HDR, node mode, NR scores before and after super resolution, AMD NR: all rejected according to design, not tested;
- real capture card 4K60;
- Play for a long time;
- Physical display delay;
- The conclusion drawn by the user’s manual viewing of the screen.
