# Virtual camera 3X/4X live broadcast stutter repair (2026-11-17, Claude)

User feedback: When the Codex virtual camera is used at 3X, 4X or over 60 frames in the software, the OBS becomes obviously stuck; 30-frame game 2X is normal, but 3X, 4X is stuck; changing the OBS capture frame rate to 120 has no effect. Asking for a fix and build for version 2.1.9 with virtual camera. The same working tree that was not committed in Codex `worktrees/virtual-camera-20261117`(branch codex/virtual-camera-20261117, baseline bf596e1, including 2.1.9 release d442b4e), the snapshot before the change is at `reports/claude-virtual-camera-cadence-20261117/codex-snapshot`. 

## root cause

1. The camera module (DirectShow filter in the live broadcast software process, adapted from the OBS virtual camera) takes the "latest frame" according to its own clock. Its clock beats Veyra's out-of-frame moment: the same frame is fetched twice (duplicated) or a frame is skipped. The denser the outgoing frames are (90 and 120 frames for 3X and 4X), the more obvious it is; when OBS is set to 120, the camera will still take it at its own pace, so it is useless.
2. The Veyra-side frame sending thread waits for 2 ms for polling (the maximum time is about 15.6 ms when this program maintains the system's default timing accuracy), and publishes by slot number rather than recording order, possibly sending an older frame first.
3. The upper limit of the output frame rate is 60 by default, and the live broadcast software cannot provide 120.
4. During the repair process, two more points were discovered in the actual measurement of OBS: the adaptive delay of the camera module is reduced by 2 ms every 2 seconds, and the frame sending time has been drifting. If it drifts past OBS's own frame fetching time, it will repeat and skip frames in a series; OBS does not buffer this device by default, and only takes the latest frame for each rendering beat. If the frame sending time is too close to the beat, it depends on luck.

## repair

- Shared Queue Protocol 2 (`third_party/obs_virtualcam/ipc`): 6-frame ordered ring, each frame with serial number, camera grid time, and writing time; the live broadcast software registers the frame rate it wants (up to 8 consumers, whichever is the fastest, and if there is no heartbeat within 3 seconds, it will be discarded). The object name contains V2 and is not interoperable with the old module.
- Veyra end(`src/engine/VirtualCamera.cpp`, `include/veyra/engine/CameraGrid.h`): Build a uniform grid according to the frame rate required by the live broadcast software, select the presented frame closest to the grid point and mark the grid time; the GPU readback is awakened by the fence event and released in the recording order. The camera output frame rate defaults to "auto" (following the live broadcast software), and can be optionally set to 30/60/120 as the upper limit.
- camera module (`third_party/obs_virtualcam/module/virtualcam-filter.cpp`): Each frame is sent only once in sequence, and is sent in "grid time + adaptive delay" (high-precision timer). The delay is calculated in frames, and is adjusted immediately. If there is a margin of more than 2 ms for 600 frames, it is adjusted down once, and the frame sending phase remains unchanged. Expose the interface through libobs within the OBS process `obs_get_video_frame_time`/`obs_get_frame_interval_ns` Read the rendering beat of OBS and place the sent frame in the middle of the two frame captures (about 8 ms margin on both sides at 60 frames); when the OBS capture frame rate is an integer multiple of the canvas frame rate (such as canvas 60, capture 120), the frame is sent according to the canvas frame rate, and the extra frames cannot be seen by OBS. The sample timestamp uses the target sending time; the monotonic protection is only +1, and the entire frame is no longer pushed forward (otherwise the downstream with the clock will get stuck in the frame sending thread in Receive for one frame, which was discovered and corrected during the test). The frame sending thread is raised to HIGHEST priority.
- Settings page: Camera output frame rate is "Auto/30/60/120"; when the system-level component expires, it prompts and changes the button to "Update Component"; when the output frame rate is not an integer multiple of the live broadcast frame rate (such as 30-frame game 3X=90 frames vs. 60-frame live broadcast), the "Live Screen Rhythm" prompt is displayed, and it is recommended to use 2X or 4X instead. Four language translations are synchronized.

## Verification (native RTX 5070, results in reports same task)

Test material: 1080p 30 frames texture translation, 8 px per source frame; DLSS frame generation; displacement per frame measured by screen texture cross-correlation.

| scene | before repair | After repair |
| --- | --- | --- |
| Portable OBS 33.0.1 (non-admin, 1080p60 canvas, video frame by frame) 4X, capture 60 | 443 Repeat in step 53, skip frame 54 | 443/443 even (5 times) |
| Same as above 4X, capture 120 | Repeat 60, skip 61, wrong frame 107 | 443/443, 444/444 |
| Same as above 2X / Buffer on / Buffer off | — | average 443/443 |
| Same as above 3X, capture 60 | There happens to be no duplication in this round | Strict 2.67/5.33 px alternating (90→60 intrinsic), 0 repeat/frame skipping |
| Same as above 4X, all CPU cores are fully loaded | — | 437/441; the remaining 4 steps correspond to the stutter when Veyra itself is fully loaded |
| Directly connected to the consumer (without OBS) actual program 4X→60/120, 3X, 2X | 4X→60 repeats 22, 4X→120 repeats 418/837 | 0 repeats, delivered to jitter 0.2–0.3 ms |
| Synthetic production end 8 groups (including 144→60, slow readback) | — | All 0 duplicates |

Regression: 73 items each for 64/32-bit transmission unit, 10 items for native 64+32-bit simultaneous capture (480p/720p/4K, ffmpeg two formats, production end exits black screen, slow consumer end), 523 items for GPU camera, 0 debugging errors, UI contract, QtQuick 209/0/0, i18n missing 0, actual program "live screen rhythm" prompt 3X Show/2X·4XHide.

## limit

- 3X outputs 90 frames in a 30-frame game. A 60-frame live broadcast must alternate between two frames and one frame, making it impossible to achieve uniformity; the interface has prompted to use 2X or 4X instead.
- OBS running as an administrator only loads system-level components: machines with old system components installed need to click "Update Components" in the settings (confirmed by the Windows administrator), otherwise the administrator OBS will still have the old module and old behavior. Native testing uses non-administrator OBS to load new modules registered by the current user.
- Beat alignment only takes effect in OBS (including software using libobs); Zoom, Teams, browsers, etc. only have stable phases and precise timestamps, and have not been measured one by one.
- Only verified on native RTX 5070, 320 Hz screen; not tested on AMD/Intel real card, user 5090, real capture card, real game live broadcast.
- For testing only:`VEYRA_TEST_VIRTUALCAM_TRACE`(Veyra side per frame) vs. `VEYRA_TEST_VIRTUALCAM_FILTER_TRACE`(The camera module sends the time of each frame).
