# Veyra 2.1.6 update instructions

This roundup has released **post-2.1.5** features and fixes: instant replay, microphone recording, full effects culling, as well as automatic deduplication, 60→30 and real-time frame generation scheduling improvements.

## New: Instant replay and microphone

- **Keep the scene just now. ** Instant playback is turned off by default. When turned on, the last **1 minute** will be scrolled and cached, optional **15 seconds to 10 minutes**. Switch directly next to the recording button, or go to "Settings → Playback" to adjust the length; press **F9** or the top playback button to save to the recording directory. The shortcut keys can be modified, and game mode is also supported; **F8 and normal recording can be run at the same time**.
- The cache stores the actual processed and rendered images and sounds. Saving starts from the key frame, which may be one GOP more than the selected length; when it is just turned on, when the source/size/HDR changes, or when the memory limit is reached, the saveable length will be shortened and will not be spliced across different sizes.
- **Recording microphone. **Supports selecting a device, mixing with game sound, or saving as a standalone AAC track; microphone-only recording is also available. Dual-track recording requires selecting the audio track in the player/editing software. Ordinary players usually play the first track by default. If the microphone is disconnected or the permission is insufficient, a prompt will appear, and the screen and game sound will continue to be recorded.
- After instant playback is turned on, it continues to occupy an additional channel of hardware encoding and memory, and does not start working when F9 is pressed. Shortening the cache mainly saves memory; reducing the recording frame rate can reduce the encoding burden. There is no guarantee that frames will not drop after a fully loaded machine is turned on.
- Fixed the issue of playback audio exceeding the memory limit when the picture stops updating, a single too large GOP being unable to be cropped, and the clip ending during the saving process causing the save cutoff to cross the boundary; limiting fast source cutting and backlogged encoding threads, and verifying concurrent save rejection, save failure recovery, and exiting saves.

## Screen protection and frame generation

- **Full effect culling area. ** Supports up to four rectangular/elliptical areas and feathering; the original picture is restored in the area and refreshed according to the original picture rhythm, and frame generation is not involved. List and node settings can be saved. Corrected the order of coverage area synthesis after ANR generation, and performed pixel regression for SDR/HDR, scaling, NR+SR and multi-magnification frame generation.
- **Restored independent NR guard zones and output stabilizer nodes**, retaining different scopes than full effect culling. The beauty layer is deleted from the repair list. If the deletion fails, it can be rolled back.
- **Refined optical flow is extended to DLSS, FSR, and ANR within the image** and continues to reuse existing edge repairs; VFG uses its internal optical flow. ANR/FSR edge errors are reduced in synthetic panning scenes, but static HUD blur is not resolved and there is additional GPU overhead.
- **ANR FG adaptation source code has been integrated into** shared images, 2×–6×, settings/presets, HDR, export and failure fallback. **Public packages do not carry ANR DLLs, models or packages**: Current Beta third-party redistribution was expressly prohibited by upstream collaborators on 2026-11-13. This option is not available without external running components; native experimental data does not represent a pass for AMD/Intel or all graphics cards. [Upstream Statement](https://github.com/apex-compute/ANR/issues/9#issuecomment-6857895225)
- The frame generation option adds VFG golden crown, ANR red and current interface prompts. These labels are not objective image quality rankings across graphics cards.

## Automatic deduplication, 60→30 and intermittent stutter

- "Remove duplicate frames" is unified into an independent switch, and the drop-down retains "Automatic removal" and "60 → 30"; the old redundant mode is migrated to automatic when reading.
- Automatic deduplication no longer accepts only stable cycles: variable frame rates are recognized using independent rolling change windows, and still images do not fake new frames. Software missed reads will no longer reset the entire content clock, and the previous pause span will not be used as the waiting time for each pair of frames after recovery.
- 60→30 Only use adjacent "new pictures → duplicate pictures" to establish phase evidence, giving priority to retaining the first copy of each pair, and repairing static recovery or missed readings and then continuously pursuing them. No halving is forced outside the 59–61 Hz range. **It is a fixed half-speed sampling, 40/60 FPS content will discard some new images, and cannot replace automatic deduplication. **
- Priority is given to sending expired frames, and non-blocking checkpoints are added before graph processing/after frame generation is submitted; the physical capture path without frame generation uses GPU fence handover to reduce CPU observation and waiting. capture frame generation deadline margin is adaptive within **0–1 ms**; XeSS preserves provider-internal pacing.
- Relax the phase upper limit for heavy frame generation that can be completed within one source interval; after the frame generation continues to be rejected by the budget for one second, the real frame is sent as soon as it is ready to avoid continuing to withhold the phase of the unreachable frame generation. Heavy load detection still comes at a cost, see data and limitations below.
- The capture callback ends the comparison early after discovering an obvious new picture, and the reference frame is copied and placed after release. Real-time application logs are changed to bounded asynchronous writing, and the playback/capture thread does not perform file/stdout writing and flushing; queue pressure discarding will be counted and reported. Fixed missing last frame progress snapshot after Waiting/EOF.

## Defaults, interface and compatibility

- **The default GPU priority is changed to "High"; VFG automatic regulation is turned off by default. ** Explicitly saved priorities and switches are maintained and do not overwrite user selections. VFG automatic regulation is still limited by magnification, quality level and real-time input conditions.
- NVIDIA Low Latency only retains "Off/On" and removes Boost; the old boost value is migrated to Normal On. When the driver Sleep repeatedly waits for an abnormally long time, the session rolls back to avoid further blocking.
- **HDR curve presets, brightness curves and metadata are collapsed by default**. After expansion, they are fully adjusted. When collapsed, the parameters are not reset; the HDR output format is still directly visible.
- To obtain the PS5 Account ID, switch to the PSNTools webpage and manually pair it, and remove the old PSN OAuth login in the app; the existing host/credential data will not be deleted.
- The sponsorship entrance was changed to the Patreon homepage and coffee support, the communication group was updated to 10 groups, and WeChat sponsorship, Discord and knowledge base were retained.
- Packaged recursive verification of **88 shaders**, including GPU DIS subdirectory; avoid copying just the top layer and missing an effect.

## Data for this round: conditions and costs are listed together

The following is **the same scenario A/B** in each repair stage of this round**. Not all projects use the public 2.1.5 and final 2.1.6 packages for direct comparison. Subsequent integration made functional regressions and did not re-run all performance comparisons. The main devices are RTX 5070, Ryzen 7 9700X, 1440p/320 Hz monitor, T911 4K60 NV12; the capture test uses a layer of 1080p NR. FPS and latency are both software side timings, not physical screen refresh rate or controller to photon end-to-end latency.

| Same condition capture comparison | before repair | After repair |
|---|---:|---:|
| DLSS 2×: Commit interval converted to 1% low, window/full screen | 105.39 / 106.66 FPS | 115.19 / 115.76 FPS |
| VFG 2×: Same as above | 107.08 / 109.10 FPS | 114.67 / 115.36 FPS |
| No frame generation: callback to Present returns median, window/full screen | 1.548 / 1.564 ms | 1.067 / 1.081 ms |
| 60→30+VFG high+low 4×: 1% low | 97.5 FPS | 111–114 FPS |
| Number of late GPU frames in each segment of the same scene | 300 | 2–9 |
| VFG High 3×Continuous Rejection: Real Frame Software Waiting | 38–46 ms | about 6.5 ms |

Cost: Accuracy/checkpointing increases the machine's total CPU usage by about 0.4–0.8 percentage points; the above-mentioned 60→30 heavy-duty phase adjustment makes the real frame late by about 0.3–2.2 ms. High 3× overload detection will still produce long intervals, and 1% low will change from 29.8 to 26.5–29.4 FPS in this overload scenario. The shortened wait cannot be promoted as a full load smooth problem that has been eradicated.

| 1080p synthetic panning, refined optical flow off → on | closure | turn on |
|---|---:|---:|
| ANR edge band average absolute error (0–255, lower is better; native experiment) | 4.93 | 0.74 |
| FSR 3.1 edge band mean absolute error | 2.62 | 0.27 |
| DLSS optical flow stage median GPU time | 1.360 ms | 2.443 ms |
| ANR optical flow stage median GPU time | 1.261 ms | 2.269 ms |
| FSR optical flow stage median GPU time | 1.261 ms | 2.314 ms |

The above error is improved by about 85%/90%, only for the edge band of the synthetic scene; the DLSS edge error is basically unchanged. Ten completion timestamp samples per set, measurements include reverse optical flow and refinement, and cannot be converted to overall image quality/framerate gains for all games.

Verification coverage: Qt Quick **199/0/0**; playback buffer **37/0**; VFG settings 683, presets 629, repair contract 308 passed; 19 sets of GPU regressions, 12 sets of actual programs, 28 output files independent decoding/track and timeline checks. The deduplication reference film was checked for a complete 60 seconds/3600 samples, and all 1898 observed screen changes were retained; the real 30-frame game verified the dynamic recognition and about 3 frames of the first 60→30 lock. There is no cross-tracking when recording/playing back dual audio tracks; the audio/video deviation of marked film playback is 0 frames, and the normal recording is 1 frame (30 FPS). The actual T911-MIC 48kHz dual-channel capture switch is normal. These counts are from different modules/phases and are not added together as total number of independent use cases. [Detailed conditions and evidence](RELEASE_VALIDATION_2.1.6.md)

## Known limitations and upgrades

- Windowed mode VFG high-end may still be limited by DWM on-screen compositing; submitting 60 FPS does not mean that the panel displays 60 different images. High magnification and super budget will not make up for the hardware performance out of thin air.
- Static UI/HUD blur, intermittent stutter of all devices, and reporter’s RTX4070Ti SUPER/160Hz driver full-screen anomaly cannot be collectively claimed to be cured; HDR dynamic real cards, RTX30/40, and AMD/Intel real machines still need to be verified individually. The two-layer NR load in the old 5080 log cannot be eliminated by deduplication repair.
- Choose the full NVIDIA/AMD package that matches the actual graphics card used by Veyra. After exiting the old program, extract it to the **new directory** and migrate the old directory `runtime_local/user-data-2.0.0` and custom `runtime_local/luts`; The custom data directory is subject to "Settings → About". Instant replay/microphone is off by default; saved effects and settings are retained. The public package does not contain user configuration, logs or test media, the installed VB-CABLE continues to be used.
- Experimental running components do not represent official cooperation or certification from NVIDIA/Intel/AMD. For identity/license/uninstallation information, see the package list. ANR upstream currently prohibits third-party redistribution, and the public package explicitly does not contain its running assets.

## English

**Everything since 2.1.5:**

- Added instant replay: off by default, a rolling 60-second buffer with 15-second to 10-minute choices. Toggle beside Record or in Settings; F9/the replay button saves the past segment. Rebindable in game mode; F8 regular recording can run concurrently. It consumes an additional hardware encoding session and RAM. Keyframe alignment may add a GOP; memory limits or source/size/HDR changes can shorten the clip.
- Added selectable microphone capture, mixing or a separate AAC track, including mic-only recording. Missing/denied devices report an error while picture/game audio continue. Fixed replay capacity enforcement, oversized GOPs, save cutoff across segment retirement, and bounded encoder retirement; tested save concurrency, recovery and exit.
- Added feathered rectangular/elliptical all-effect exclusion regions, including generated frames; restored independent NR protection/stabilizer nodes and fixed beauty-layer deletion. Refined flow now serves graph-based DLSS/FSR/ANR. The independently written ANR host supports 2×–6×/HDR/export, but **no ANR runtime/models are distributed** following the upstream collaborator's explicit beta redistribution prohibition linked above.
- Automatic dedup now handles variable content cadence; 60→30 retains the first sample without extra catch-up after static/missed frames. Expired-frame-first scheduling, bounded checkpoints, 0–1 ms adaptive capture margins, overload real-frame release, earlier capture publishing and bounded asynchronous logging address several software stall mechanisms. XeSS retains provider pacing.
- GPU priority now defaults to High, VFG automatic regulation to Off; explicit saved choices remain. Removed Reflex Boost with legacy migration and added a long-Sleep fallback. HDR curve/preset/metadata controls start collapsed; PS5 Account ID lookup uses PSNTools/manual pairing. Updated Patreon/community links and recursively audited all 88 shaders.

**Measured, not universal:** stage-by-stage A/B on an RTX5070/9700X/T911 4K60 with one 1080p NR layer improved DLSS 2× submission-derived 1% low from 105.39/106.66 to 115.19/115.76 FPS (window/fullscreen), and VFG from 107.08/109.10 to 114.67/115.36. No-FG callback-to-Present-return medians fell from 1.548/1.564 to 1.067/1.081 ms. These are software timings, not optical latency, and the old program was an intermediate test build rather than the public 2.1.5 ZIP. CPU cost increased about 0.4–0.8 total-utilization percentage points on this machine.

In a 1080p synthetic translation test, ANR/FSR edge-band error fell from 4.93/2.62 to 0.74/0.27, with about 1 ms additional measured flow work; this does not establish HUD or overall game-quality improvement. A heavy 60→30 VFG4× case improved 1% low from 97.5 to 111–114 at a 0.3–2.2 ms real-frame delay cost. Releasing real frames during rejected VFG3× reduced software waiting from 38–46 to 6.5 ms, but overload probes worsened that case's 1% low from 29.8 to 26.5–29.4; overload is not solved.

Qt Quick 199/0/0, replay buffer 37/0, GPU/content/audio/lifecycle checks are recorded in the linked validation note. Windowed high-quality VFG/DWM behavior, static HUD blur and other-GPU/device validation remain limited. Exit Veyra, extract the matching GPU package into a new folder, and migrate `runtime_local/user-data-2.0.0` and custom LUTs (or use your existing custom data directory). Existing VB-CABLE installations are reused.

[Full commit record / Full changes](https://github.com/Likely7/Veyra-NRVideo/compare/v2.1.5...v2.1.6) · [Corresponding source code / Corresponding source](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.6-sources)
