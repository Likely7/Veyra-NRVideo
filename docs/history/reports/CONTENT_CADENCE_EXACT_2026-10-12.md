# Content rhythm correction: 60 → 30 restoration, deduplication changed to pixel-by-pixel comparison of the entire screen (2026-10-12)

## Authorization and issues

- User (2.0.7 test package actual measurement, MCS T911 2560×1440@60 P010 HDR): "capture 60→30" is embedded with content rhythm judgment, and the original frame rate is also jumping. It is required to restore to the simplest 60 frames AABBCCDD → ABCD and be stable; the new "automatic recognition of content rhythm" deduplication frequency changes too fast and unstable, VFG is time-consuming and jumps, GPU The usage fluctuates up and down; the game has been running but 6fps appears, and it is suspected that frames that are not 100% identical have been removed.
- Additional authorization: "Please help me close the software that is currently open, and then directly use the capture card to test... 2K60, NV12, the actual game screen is 30 frames."
- Inherit the rules: archive first, open a branch, then return if negative optimization occurs; test one for each type; do not merge/push/Release; do not disturb the Codex.
- Archive: Tags `checkpoint/pre-claude-cadence-exact-20261012` (main 05bc4b5); `archives/claude-cadence-exact-20261012/`(start.json, source-before/after bundle verified). branch `claude/cadence-exact-20261012`, working tree `worktrees/cadence-exact-20261012`. 

## Reason (user log test-2.0.7 package logs/veyra-qml.log)

- 60→30 (mode=5): `[content-dedup] observed=70 kept=7 repeats=63 held=7`, leaving only 6–16 frames per second. 85cbd5a changed 60→30 to "duplication + 30 cap", so it errors along with deduplication.
- Automatic (mode=1) also appears `kept=6~7 held=6~7`: All frames are considered duplicates, with only a 150–250 ms hold limit allowing an occasional frame.
- Judgment method: only compare 64×36 single pixel sampling points (1 for every 40×40 under 2560×1440, and only the high 8 bits for P010). A new picture will be considered if the change exceeds 8 levels. Small movements in the game that cannot touch the sampling point or are less than level 8 while standing still are treated as duplicates and removed.

## Correction

1. ** capture 60→30**: Return to `CaptureHalfRate`(Same as the code before 85cbd5a): Take one frame every two frames according to the timestamp, retain the original timestamp, and stabilize for 30 frames; without any screen judgment.
2. **Automatic recognition/recognition of 30·50·60fps content**: Each frame of the entire picture (all pixels, all planes) is compared pixel by pixel with the "last new picture". **The difference of each pixel is within ±3 levels** (8-bit scale; 10-bit is 12 levels). It is considered a duplicate; as long as one pixel exceeds it, it is a new picture (`include/veyra/pipeline/PictureCompare.h`). 
   - Why is it not "identical byte by byte": The first version did this (whole picture fingerprint), but on the T911 **not a single match** - the capture card outputs the same picture with noise every time. Actual measurement (`tests/claude-cadence-exact-20261012/harness/card_diff.py`, FFmpeg directly reads the card 2560×1440@60 NV12, 30 frames of the game, standing still, 173 pairs of adjacent frames): about 18% of the pixel difference of the repeated picture is 1 level, hundreds of pixels are 2 levels, occasionally 1 pixel is 3 levels different, never more than 3; new pictures have at least 240 pixel differences of more than 2 levels, and the maximum difference is 6–16 levels.
   - Compared with the "last new picture", the slow changes will accumulate more than ±3 levels and will not slip away bit by bit; v210/RGB10/RGB555/565, such byte-not-component packaging formats, are compared exactly the same.
   - The capture callback is used when the content is reopened (`CaptureCardSource::setPictureCompare`) Directly compare the driver samples (no reading and writing merged upload buffer), and assign a "picture number" to each frame; the engine only checks whether the picture number is the same as the one retained in the previous picture (when the first frame of a certain picture cannot be read, the second frame is still considered a new picture). Other CPU frames (converted frames, test playback) are compared on the engine side; hardware decoded frames and MJPEG do not have CPU original pictures and are not deduplicated.
   - Stutter: Duplicate frames are removed when the same picture lasts for less than 2.5 content cycles; after that, it is regarded as a still picture (pause, menu), and is retained according to the content rhythm grid (30/40/60 frames are still 30/40/60 when the content is still), and the GPU workload remains stable.
3. delete `EnhanceGraph::lumaSignature`;The content rhythm prompt text (in four languages) is changed to "Only remove the same picture as the previous one; capture 60→30, fixed to take one frame every two frames, stable 30 frames." log `[content-dedup]` One row added per second `repeatMaxDiff`(maximum difference between repeated frames, 8-bit scale),`newMinOver`(minimum number of pixels for new frame to be out of range) and `band`. 

## Real card test (T911, 2560×1440@60, game 30 frames, NR real-time + VFG 4X quality 3, private profile)

`tests/claude-cadence-exact-20261012/harness/capture.py`(Normal interface bridging: select card → select format → start capture, the content rhythm is switched during operation, each segment is 40 seconds, and the first 2 seconds are removed; nvidia-smi samples every second).

| Version/Mode | Reserved every second | Deduplication every second | frame generation output fps | VFG P95 ms | GPU usage |
| --- | --- | --- | --- | --- | --- |
| This version NV12 automatic | 30–31 | 29–31 | 119.7 ± 1.1 | 21.64 ± 0.02 | 84.8% ± 2.6 |
| This version NV12 60→30 | Constant 30 (GPU completed 30.0 ± 0) | — | 119.9 ± 0.6 | 21.65 ± 0.01 | 85.7% ± 0.8 |
| This version P010 automatic | 30–31 | 30–31 | 119.7 ± 1.1 | 21.52 ± 0.01 | 86.5% ± 0.6 |
| Version 1 (byte-for-byte identical) NV12 Automatic | ~60 (only 0.08 matches per second) | 0.08 | 100 ± 8.4, frame generation scheduling downshift | 21.70 | 82.8% ± 8.8 |
| 2.0.7 Original NV12 Auto (same scene) | 30–31 | 30–31 | 118.5 ± 2.0 | 21.58 | 88.1% ± 4.6 |

- This version of the log: NV12 has a maximum difference of 2-3 levels in repeated frames, and at least 25-287 pixels in each new picture are out of range; P010 has a maximum difference of about 1 level in repeated frames, and at least 13,000 components in new pictures are out of range. Interface: "Automatically identify content rhythm · About 30 fps after deduplication" "Capture 60→30 · Current about 30 fps", the status is normal.
- In the same scene, the 2.0.7 original version is also stable at 30: the user's previous 6fps appeared in P010 HDR and when standing in place (the old method only looked at the high 8-bit and 8-level threshold, which is easier to miss); the new method compares pixel by pixel and has nothing to do with the scene.
- Capture callback time consumption (entering → copying completed): NV12 about 0.27 → 0.5–0.8 ms, P010 about 0.6 → 1.35–1.6 ms; only increased in automatic/recognizing xx fps mode, 60→30 remains unchanged with the source timestamp.
- log:`logs/claude-cadence-exact-20261012/capture-*-{new-nv12,band-nv12,old-nv12,band-p010}/` (receipt.json, player.log), `card/nv12-diff.json`. 

## Other tests

| type | content | result |
| --- | --- | --- |
| unit | `veyra_live_timing_tests`: PictureCompare (noise within range, single pixel exceeded, slow gradient accumulation, P010 word, packaging format, layout change, picture number does not conflict); ContentDedup (30-in-60/58, 40-in-60, true 60, noise within/outside range, stutter, first frame not read, still picture 30/40/no cycle, no CPU picture); CaptureHalfRate original use case | All 100 items passed |
| Offline same frame A/B (only using CPU) | `reports/claude-cadence-exact-20261012/offline-ab-band.json` | Still + 20×20 low-contrast (8%) moving squares: old version 600 real frames only 134 (6–7 per second), current version 598 (29–30 per second; the 2-frame change itself does not exceed 3 levels and is indistinguishable from noise); GTA6 lossless 30→60 both 598/598; lossy x264 The compression difference of repeated frames is out of range and is basically retained in this version. |
| Engine playback (without frame generation) | Same material as above,`--dedup-auto-nofg` / `--dedup-half-nofg` | Automatic 29–30, 0 repeats per second; 60→30 constant 30 |
| return | original `--half-rate`(60→30 samples + hot switching) | 34 items passed (running in the byte-by-byte version, the path has not changed after 60→30) |
| interface | `veyra_ui_contract_tests`, private profile cold start | Pass |

## test package

`tests/claude-cadence-exact-20261012/Veyra-2.0.7-test-cadence-NVIDIA`: 2.0.7 NVIDIA test package is copied in full, only replaced `veyra_qml_ui.exe`(showing version 2.0.7-test-cadence) with `qml/Veyra/ProPage.qml`; `runtime_local/user-data-2.0.0` Copied the settings after the user's 2.0.7 package was closed (the settings are in the respective packages, the original package has not been changed).

## Unvalidated and borderline

- Changes within ±3 levels are indistinguishable from capture card noise: new images in which each pixel of the entire image has only changed 1–3 levels will be regarded as duplicates (the measured maximum difference in new images when standing in place is ≥ 6 levels).
- Noisier sources (MJPEG, compressed streaming, noisy analog capture) repeat frames out of range, and the automatic mode basically does not deduplicate, which is equivalent to "using source timestamps" and will not lose the real picture.
- Only measured on T911's NV12 / P010 2560×1440@60; the noise range of other capture cards has not been measured.
- Hardware-decoded streams (PS5 Remote Play, Moonlight, Xbox) and MJPEG are not deduplicated; 60→30 timestamp them by frames, the same as before.
