# Local integration status / Local integration status

> Follow-up updates: The "Historical Snapshot" section below retains branch, candidate, and backlog evidence for the dc44c48 phase. 1.3.0 has been integrated with subsequent fixes and officially released; the latest completion items, boundaries and remote asset evidence are shown in [1.3.0 update instructions](../releases/RELEASE_NOTES_1.3.0.md)with [Release Record](../releases/RELEASE_1.3.0_EXECUTION.md)It includes real capture noise repair, new mapping from HDR to SDR and subframe-by-subframe presentation.

Update date: 2026-09-15. Current source code baseline:`0605304`;Historical snapshot baseline below:`dc44c48`. This article is not a release note or live card acceptance report.

## Current 1.3.0 status

- Current public version: [`v1.3.0`](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v1.3.0), Release has been made public, all six assets have been uploaded and remote size/SHA-256 verification has been completed.
- current `main`: `0605304`, release tag `v1.3.0` Keep pointing to release commit `05dea56`;Subsequent submissions only supplement the release audit documents and do not change the release package code.
- Construction, software delivery, portable package isolation startup and AV1 playback verification have been completed; physical capture card plugging, OBS, PS5, RTX30/40 and monitor scan output are still accepted on a hardware-by-hardware basis.
- For a detailed function list, please see [1.3.0 Update Notes](../releases/RELEASE_NOTES_1.3.0.md), for construction and dependency sources, see [Build Instructions](BUILD.md). 

## Releases and Branches (Historical Snapshots)

- The download version of the original record in this section is `v1.2.0`;This value belongs to the historical snapshot, and the current download version has been updated to `v1.3.0`, for remote verification, see the current status and release record above.
- `main` Already from `edabd3c` Fast forward to `dc44c48`;The latter and reserved `codex/capture-fg-clock-repair-20260914` The fix branch points to the same code baseline.
- When the merge is complete `git status --short` is empty, the original 23 unsubmitted files have been `dc44c48` save. Build and run components, test media, and logs remain in the ignored directory without creating a clean state by deleting them.
- Media compatibility, capture format, HDR/multi-channel, RTX30 and previous PS5 repair branches are already included in the mainline history and do not need to be merged one by one again.
- Old source code archive `codex/github-source-archive` with the superseded `codex/smooth-motion-experiment` Not merged; original branch retained. Officially adopted Smooth Motion guidelines that allow users to overlay and do not enforce mutual exclusion.
- "Not pushed, not released, not changed application version number" is the conclusion of the dc44c48 stage and has been replaced by the subsequent 1.3.0 release.

## Fixes that have been integrated since 1.2.0 but have not yet been released (historical snapshot, absorbed by the 1.3.0 release)

| repair | submit | Actual Evidence and Unverified Boundaries |
| --- | --- | --- |
| AV1 software decoding and file hardware decoding first frame security fallback | `9b6c414` | AV1 MP4, ProRes MOV and other samples pass; native FFmpeg enables dav1d and retains the PS5 slice patch. Not all MOV encoding combinations are guaranteed, and AV1/ProRes export has not been added. |
| Legal negative AAC timestamp causes MOV black screen | `de17c2b` | Start the audio clock with actual prefilling and limited PTS; the original problem MOV short test 542 frames, failed=false. |
| Capture card built-in audio cannot be selected | `d9a94eb` | Added video filter built-in audio pin binding, stable DevicePath and old connection string compatibility; local independent audio enumeration and special pass, the feedback built-in audio card has not been accepted. This commit is titled checkpoint, but does contain the fix. |
| Long-term real-time frame generation deadline drift | `ebba6f1` | The live frame pair is re-anchored, and the source PTS remains true; five-minute drift simulation, DLSS 2/3/4 Create/Evaluate, etc. pass. The feedbacker's graphics card/capture card is not tested from the same source. |
| Audio continuity, formatting and recovery | `dc44c48` | Preserves continuous resampling history, limited floating point margin, and distinguishes between software idle and device disconnection; including validBits/packed24, prefill, and video reset isolation repairs. Cancel the direction of cubic and block-level AGC; the real rustling sound has not been accepted. |
| WASAPI recording endpoint input | This round of local integration | UI is displayed simultaneously`[WASAPI]`and`[DirectShow]`; Shared mode, stable endpoint ID, QPC timeline, silent packets and bounded reconnection into existing PCM chains. Native USB3 endpoints and video+WASAPI combinations return via mute; user equipment and hearing are not accepted. |

Detailed records: [Media Compatible](../plans/MEDIA_FILE_COMPATIBILITY_PLAN_2026-09-14.md), [audio device selection](CAPTURE_AUDIO_DEVICE_SELECTION_REPAIR_2026-09-14.md),[FG clock](CAPTURE_FG_CLOCK_REPAIR_2026-09-14.md),[Current audio fixes§6](../plans/CAPTURE_AUDIO_WAVEFORM_REPAIR_PLAN_2026-09-15.md). The old audio construction conclusions are only retrospective and shall be subject to §6 of the new plan.

## Changes retained in published baseline

- **1.1.0**: capture format extension and step size/UV/high bit depth SDR repair; Smooth Motion usage guide.
- **1.1.1**: The first startup effect is all turned off, and the saved settings are retained; RTX30 experimental compatibility option, RTX30 real card acceptance has not yet been completed.
- **1.2.0**: HDR input/enhance/export, SDR display switch and file/capture 5.1; also corrected FP16 screenshot line data, six-channel buffering and mono/stereo matching issues. True HDR display, 5.1 speakers and specific capture equipment still need to be accepted, and PS5 maintains stereo sound.
- The previous PS5 decoding thin strips, reconnection quota, streaming recovery and frame generation scheduling fixes will continue to be retained. There is no reinstatement of the old 32-slice FFmpeg limit, nor the incorporation of the deprecated forced mutual exclusion experiment.

## Current Candidates and Verifying Evidence (Historical Candidates)

Candidate for the native full build directory for the dc44c48 stage, not the current 1.3.0 portable release. When moving the EXE, do not miss the dependencies and shaders in the same directory.

- path:`out/build/audio-continuity-repair-20260915/veyra.exe`(relative to the project root directory).
- Size: 11,463,168 bytes (candidate for automatic synchronization repair in this round).
- SHA256: `F060238E39311D9E2D3D8B8CB4EA50B0CBB6E4BD24E67BC10D90A249F417BACC`. 
- RemotePlay ON; FFmpeg prefix `C:/veyra-deps/ffmpeg-ps5-dav1d-installed`. SDK, DLL and models are not added to the source code Git.
- The final special project of the front wheel: 12 groups of short use cases all exit0; offline production of DSP47/47; each two groups drifted back to exit0 for 120 seconds ±1000ppm, P95 software deviation 4.24594/4.30137ms, missing=0, resets=1 (start), queue high buffer level 89.6458ms. Neither pretends to be a user's acoustic acceptance.
- log:`logs/audio-continuity-repair-20260915/final/`, including `results.json`, `drift-results.json`, waveform/endpoint/drift log; the log is ignored by Git and only exists on this machine.
- Merge round review:`cmd.exe /c out\build\veyra-build-x64-release.cmd` exit0 (ninja no work to do); `veyra_audio_waveform_tests.exe --offline` 47/47; `git diff --check`pass. The merged rounds did not rerun the full endpoint/drift/GPU package.
- This document update only checks document differences and local file links, and does not add new run verification for document submission claims.

## Unclosed loop problems and next steps (history)

Users hear continuous rustling in fire and whistle scenes, but OBS does not have this phenomenon. The confirmed audio code defect has been fixed, which does not mean that the entire listening problem has been located and cured; old `clipped=0`, silent endpoint testing, and successful builds are not enough to prove fidelity.

Users are currently unable to test remotely and do not require immediate card acceptance. The only subsequent diagnostic main line is to obtain the same source PCM of the problem scene, locate the first additional distortion in the original input, after conversion, and before the final output, and then perform conditional matching and comparison with the system output/OBS. The complete production chain segmentation tap has not yet been implemented and cannot be written as an existing function. No more guessing overdrive based on pitch, no blindly adding lowpass or block-level automatic gain.

The above "Subsequent release requires separate authorization" is a historical status; 1.3.0 has completed the authorized release. The capabilities and hardware boundaries that are not yet closed are subject to the 1.3.0 update instructions.

For WASAPI special records, see [WASAPI Access Plan and Evidence](../plans/WASAPI_CAPTURE_INPUT_PLAN_2026-09-15.md). 

Historical candidates also include [ capture automatic compensation and slow start backlog fixes](CAPTURE_VRR_AUDIO_SYNC_AUDIT_2026-09-15.md): Verify the cross-stream timestamp by matching the arrival time of the original frame, and fall back to local processing time estimation when exceptions occur; clean up expired audio and record it clearly during startup/recovery. The test results of this candidate are subject to this special document and do not replace the hardware acceptance of the 1.3.0 release package. The reason why the respondent's VRR is stuck has not been confirmed; whether the old startup script in the root directory points to the current release package, it is still necessary to use a clear portable directory according to the build instructions.
