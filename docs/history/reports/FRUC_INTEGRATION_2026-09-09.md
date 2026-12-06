# FRUC and high frame rate access - 2026-09-09 (Cycle87–88)

## current scope

This machine has an optional experimental backend. Professional mode → frame generation → Select "NVIDIA FRUC · Video frame generation", and select Close / 2X / 3X / 4X below; real-time application. The DLSS backend is retained and the default is still DLSS; restore the default to turn off frame generation. The backend is saved with the default. The default schema4 is compatible with the old 1–3, and the old version defaults to DLSS. Selecting only FRUC but turning off frame generation does not start the auxiliary process and does not require the FRUC DLL to be available.

The sharing order is source → SR (DLSS or RTX Video) → NR → FG (DLSS or FRUC) → render/export. The three entries still use the same EnhanceGraph, without duplicating the NR/color/guidance implementation. The optical flow gear configures the NR/DLSS shared NVOF and does not configure the FRUC internal algorithm; the FRUC public interface does not have the same quality slider.

## The exact meaning of 1000fps

Present originally did not have a 60fps hard lock, and Present uses a non-vsync path; what was discovered and relaxed was the 120fps policy upper limit in capture interval estimation and CFR export admission, which is now allowed to 1000fps (1ms source frame interval). Integrity judgments such as PTS continuity/VFR rejection are retained. Display refresh rate, decoding, GPU budget, driver rendering, and encoder support each still limit actual throughput.

actual `app-1000fps.log`: 256×144, 1000fps, 2 seconds to synthesize H.264, turn off NR/SR/FG, completely process 2000 source frames, processedFps=999.34, failed=false, source reading and processing are unlocked 60. It is not proof of 4K 1,000 frames, turning on enhanced 1,000 frames, or the physical display of the screen at 1,000 frames per second. 1080p/4K general video is still decoded by current software, and this change does not claim that NVDEC has been connected.

## Official interface and implementation

According to NVIDIA [FRUC guide](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvfruc-programming-guide/index.html) It is implemented independently from the user's native Optical Flow SDK5.0.7 header file and does not copy other projects/SDK sample implementations.

- The interface inputs the current frame and caches the previous frame, specifying the target timestamp between any two frames; the same instance is prohibited from repeatedly calling the same input to fake multiple frame generations.
- The SDK does not have 2X/3X/4X enumerations. Veyra uses 1/2/3 independent FRUC instances to calculate the positions of 1/2, 1/3+2/3, and 1/4+2/4+3/4 respectively. Called only once per source frame per instance, generated frames are not recursive as source frames.
- Still have to wait for B to arrive before frame generation can occur between A/B. The lookahead of a frame with a source of 15fps is about 66.7ms. The 9ms phase time cannot be used as an end-to-end delay.
- Windows interface D3D11. The parent process D3D12 shares RGBA8 textures/shared fences, and the child process opens them with D3D11 of adapter LUID. Enter copy → fence signal → FRUC in sequence wait/signal → parent D3D12 queue wait → output copy. The normal path has no GPU→CPU pixel readback.
- `veyra_fruc_worker.exe`A hidden helper process built for this project's source code; only inherits the whitelisted memory map/event/texture/fence handle. Shared memory only contains control parameters/status/repeat flags, no pixels. Job Object limits the lifespan of the child process, and only terminates the worker it owns when exiting.
- IPC waits for the CPU API return/submission confirmation (10 seconds failure limit), and the GPU completes it by sharing the fence. The FRUC SDK itself may block the CPU, this path does not claim that the SDK is fully asynchronous.
- After each FRUC instance is created, it records the CUDA context left by the SDK, switches before calling, and restores afterward; if you directly omit the context switching, result16 will appear.
- The SDK duplicates the fallback flag mapping GenerationValidity::Disabled and is not counted as a valid generated frame. The export retains the original explicit hold count; the hold is not written as a real frame generation.

Local DLL identity:`NvOFFRUC.dll` SHA256 `5A0B6701D30709E25E7E5B92CA46B18AAB1459160CECD4F629872369D85C8B0A`, 783416bytes, Valid NVIDIA signature. Only loads from native SDK absolute paths ignored, not copied/uploaded/distributed; CUDA uses System32 absolute paths. Reliance agreements and distribution rights are still subject to audit.

## Reconstruction failure evidence and processing

When trying the same process method, the first 2/3/4 times generation can be successful, but re-registration after destruction returns 4 (InvalidHandle); creating a replacement instance first and then destroying the old instance will cause 0xC0000005 to appear in the next warp. Normal context recovery, reverse order destruction, and keeping module resident unresolved duplicate registration failures. No continuing endless attempts with the same failed fingerprint, no modifying or replacing the SDK DLL.

Eventually it was changed to start a clean worker process every full reset, retaining GPU shared textures. The test covers three consecutive resets and processes again after each reset, not just checking the seed frame.`bSkipWarp`It only promises to update the state and skip the warp. There is no evidence that it clears the entire optical flow history, and it does not pretend to be a complete reset in this round.

Cost: seek, scene-cut, capture-drop, and parameter history reset will have worker reconstruction costs. Especially when the high magnification exceeds the source frame budget and the capture continues to drop frames, it may be repeatedly rebuilt and deteriorate the stutter. This is a known actual card risk in this round, and it is not claimed to be a stable 4X that can be used with any 4K/60 card. Subsequent optimization should first compare the consistency of the next pair of pixels after reset with the fresh worker, and then decide whether light reseeding is possible. The reset threshold cannot be removed directly.

## Actual testing (Maker)

The single command duration is ≤300 seconds; the common upper limit in this round is 8-60 seconds, and no real card is occupied.

- Build:`powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root <project> -Preset x64-release`;Final source code candidate `logs/video-sdk-trial-20260909/build-fruc-lazy.log`. 
- CPU: `veyra_live_timing_tests.exe`16 items,`veyra_repair_contract_tests.exe`27 items,`veyra_repair_preset_tests.exe <stand-alone temporary file>`All passed. The first time preset misses the path exit2, it is a calling error. It passes after passing the independent path.
- GPU Pixel/PTS:`veyra_fruc_tests.exe 2|3|4 logs/video-sdk-trial-20260909/pan.nv12`, it is known that 8pixel/frame translates 6 source frames, and 5/10/15 frames are effectively generated respectively; the maximum RGB8 MAE is about 0.00008 / 0.29943 / 0.14638, all better than keeping the previous frame; the PTS error of each subframe is ≤ 1 100ns tick; no cross-epoch generation occurs after 3 consecutive resets, and the next process is successful. log `fruc-worker2/3/4.stdout.log`. This only proves the construction of translation samples, and cannot infer the overall image quality of occlusion/subtitles/natural scenes.
- True player known-pan15: 2X is generated by 60 sources + 59; 3X is generated by 59 sources + 116; 4X is generated by 57 sources + 168, each failed=false. log `app-knownpan2/3/4.log`. The median of the FRUC phase interval is about 9.22 / 18.36 / 27.13ms, and the P95 is about 11.69 / 22.86 / 33.92ms; this is the phase interval where the GPU timestamp covers the shared queue waiting/IPC submission, and the non-pure CUDA core is time-consuming and non-end-to-end delay.
- Normal testsrc2 does not meet the SDK quality threshold for every frame:`app-fruc4-controls.log` and `app-fruc2-srnr.log` Successfully executed but generated=0 (repeat rollback), keep it as it is. This shows that opening the magnification does not guarantee that every pair of source frames is effectively generated, and you cannot just look at the API success code.
- SR→NR→FRUC: `app-fruc2-srnr.log` Actual execution of VSR, NR and FRUC, 87 NR frames, no failure; repeated regression of this sample does not serve as evidence of passing image quality.
- UI real-time switching:`python scripts/acceptance/ui-fruc-switch.py`;2→3→4→DLSS→FRUC→Close→2→Restore to default and pass without changing user startup preferences. Maker log `logs/fruc-switch-ae7549842be3415b937af9e0ac6a307d.log`(In the end, lazy creation needs to be re-run independently after changes).
- NVENC D3D12 export:`veyra.exe --export-out <new file> --max-frames 12 --no-nr --no-sr --fruc --fg-multiplier 2|3|4 <known-pan15.mp4>`. 12 sources + 11 generated + 1 tail hold = 24 frames / 30fps, 12 + 22 + 2 = 36 frames / 45fps, 12 + 33 + 3 = 48 frames / 60fps respectively; ffprobe is 1920×1080, 0.8s. log `export-fruc2/3/4.log`, `.ffprobe.json`. This material has no audio track, and this round of FRUC export does not separately claim that there is a sound source; a unified gate has been established to continue to verify the existing integrity without intensifying the inspection.

## pending/restricted

The independent read-only review and preflight/phase7 results are shown in the additional records below. The overall Phase7 is still in_progress; the subjective quality of natural video, real-card FRUC delay/frame drop, 4K high-magnification sustained performance and long-term stability have not yet been accepted. The NR dial is still only in the NR stage, and the problem of mixed configuration of the old statistics window is not included in this fix. Proprietary runtimes may not be packaged publicly.


## Independent review and user feedback supplement

Independent review_fruc has reported that CPU16+27 items/preset, actual 2/3/4pixel/PTS/continuous reset, UI full backend switching and its own worker process failure test passed, and there are no new confirmed P0/P1/P2 messages. preflight69 PASS; its actual phase7 log `logs/video-sdk-trial-20260909/review-fruc-gate-phase7.log` For 73 PASS, delivery `logs/delivery/1c195ef6d3684879b220fc8c13439e83/result.json`. The Reviewer subsequently exhausted its quota and did not return the final overall conclusion; therefore, the record was independent_checks_passed / final_verdict_unavailable, and the final Reviewer PASS was not forged. The user then made it clear that "I have tested it and there was no problem", recording that the user's experience passed, without extrapolating its unspecified configuration and long-term stability. Program SHA256 BD76BA1F3D66DF30286E450AD1742E773F48989B5815C175BDC0A297ABF4E94D; workerSHA256 B6F267C3B1C73DE0CB99C4BAD4B5DA9355C42DF7E7F37F21C9891B02B80412A3.
