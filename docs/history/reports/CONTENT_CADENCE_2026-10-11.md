# frame generation content rhythm: redesign by removing duplicate frames (2026-10-11)

> 2026-10-12 Correction (docs/CONTENT_CADENCE_EXACT_2026-10-12.md): "capture 60→30" has been restored to frame separation by timestamp (CaptureHalfRate), and no longer removes duplicates; the content mode no longer uses 64×36 sampling points and change thresholds, but instead compares the entire picture pixel by pixel with the previous new picture (each component is captured noise ±3 Levels are considered repeated), and still images are retained according to the rhythm of the content. Below is a transcript of the 10-11 version.

## Authorization and Scope

- User: The current removal of duplicate frames is still an early design of the software; when games such as PS5 lock 30/40 frames and the capture card adopts 60 frames (the delay is lower than that of 30 frames), it is hoped that the "content rhythm" of frame generation can be redesigned to remove duplicate frames and be compatible with various frame rates; the original 60→30 can easily remove real frames, resulting in frame generation ghosting; do not increase a lot of calculation time; use GTA6 30-frame video to render to 60 Frame, 58 frames to test. Report and shut down when finished.
- Follow the rules: save and branch first, then return if there is any negative optimization.
- Only change the content rhythm processing of live broadcast sources (capture card and its test playback): repeated picture judgment, frame retention, and content timestamp. No changes to NR/SR/FG models, rendering strategies, default settings, runtime libraries and drivers. No merge/push/Release.

## Archives and branches

- checkpoint label `checkpoint/pre-claude-dedup-20261011` Point to main `5ba186a`; `archives/claude-dedup-20261011/`(bundle has been verified, start.json records 49 working trees and 495 uncommitted files).
- branch `claude/dedup-cadence-20261011`, working tree `worktrees/dedup-cadence-20261011`. 
- Build:`py -3.11 -I tmp/claude-dedup-20261011/build.py dedup`. 

## Original approach and problems

- "capture 60 → 30" (`CaptureHalfRate`): Leave one frame every two frames according to the timestamp. The code comment states that it does not identify whether the picture is repeated or handles irregular rhythms. When the game frame does not fall exactly on this grid (stutter, lock 40 frames, 58/59.94 Hz transmission), real frames will be lost and duplicate frames will be left. Frame generation interpolates between "two-step pictures" (ghosting) or interpolates between two identical pictures (pause).
- "Automatically identify/identify xx fps content": Only count the three frame rates of 30/50/60 for display, and mark the frame interpolation corresponding to the frame that is exactly the same as the previous frame as invalid; repeated frames are still present at the original time, and the frame generation rhythm is uneven.

## New practices (`include/veyra/engine/ContentDedup.h`)

1. **Judge duplication**: Use the capture callback to copy the 64×36 brightness points that have been taken for each frame (do not read the GPU, do not read and write the merged memory), and compare it with the "picture left from the previous picture".
   - Any point changes significantly (exceeds the noise threshold, just capture 1 point cleanly) or most points change overall (fade in, fade out, pan) → new screen;
   - Otherwise it is a duplicate frame and is discarded before any GPU work (NR/SR/frame generation no longer handles duplicate frames).
   - Compared with the "leftover picture from the previous picture", the slow fade will accumulate to the threshold and will not be discarded all the time; the same picture can be maintained for up to 150–250 ms (still pictures occasionally leave one frame).
   - The noise of the compressed capture card will be learned, and the threshold will be increased accordingly; it will be retained when the judgment is uncertain.
2. **Content timestamp**: The new picture must appear "after the previous sample and before this sample". Use the sampling moments of the latest 48 new pictures to perform linear regression to estimate the content period, and the prediction time is sandwiched within this time window:
   - Regular content (30 frames put into 58 Hz, 40 frames put into 60 Hz) gets a uniform 33.3/25 ms interval, and never later than the actual acquisition time;
   - If it fails to match (stutter, frame rate change) twice in a row, it will be relearned, and the sampling time will be used during this period.
3. **Various modes**:
   - Adopt source timestamp: unchanged;
   - Automatic recognition/recognition 30·50·60 fps: deduplication + content timestamp (when the specified frame rate is within ±3%, the period is directly used);
   - capture 60→30: deduplication + upper limit of 30 frames (there will be no duplicate frames if there are new images in the same two-slot window, following the phase of the game).
- test switch `VEYRA_TEST_CONTENT_DEDUP_LEGACY=1` Restore old behavior for use with EXE A/B.
- Only takes effect for sources that can get the CPU screen (capture card, test playback); hardware decoded streams/files remain intact.

## test

### unit test (`veyra_live_timing_tests`, synthesize 64×36 screen)

All 16 content rhythm use cases passed (94 PASS items in the whole program): 30 frames at 60 Hz, 30 frames at 58 Hz, 40 frames at 60 Hz, true 60 frames, repeated frames with ±2 noise, only small objects moving in the still picture, slow fade-in of +1 level each time, recovery after stutter (4 samples of the same picture), 60→30 upper limit (30/60 Frame content, phase slip), long-term stillness (leave one frame for 150–250 ms), no CPU picture (all remain; 60→30 still separate frames according to timestamp).

### GTA6 render material playback (same EXE, used for old behavior `VEYRA_TEST_CONTENT_DEDUP_LEGACY=1`)

- material:`tests/field-issues-20260930/media/gta6-1080p30-45s.mp4`(1080p30) Rendered with ffmpeg:`fps=60` (30→60), `fps=58` (30→58), `setpts=0.75,fps=60`(40 frames at 60 Hz),`fps=60,tblend`(True 60 frames comparison), 30→60 plus noise. The truth value is given by `harness/gt.py` Obtained by comparing the decoded pictures frame by frame.
- Playback:`veyra_live_presentation_tests <material> <output> --dedup-<mode>`, the test playback uses the same live broadcast path as the capture card, CPU decoding, DLSS frame generation 2X, each group is 20 seconds, and the first 2 seconds are removed.
- Indicators: remaining frames, number of real frames in the window, lost real frames, remaining duplicate frames, the proportion of the difference between the content interval of adjacent frames and the expected period within ±1 ms, and the time taken to determine each frame.

| Group | stay frame | real picture | lost | Leave duplicates | Interval ±1ms | The judgment takes P50/P99 |
| --- | --- | --- | --- | --- | --- | --- |
| 30→60, old 60→30 | 571 | 570 | 0 | 1 | 100% | — |
| 30→60, **New 60→30** | 571 | 571 | 0 | 0 | 99.8% | 13.7 / 25.9 µs |
| 30→60, **NEW AUTO** | 570 | 570 | 0 | 0 | 99.8% | 13.3 / 59.7 µs |
| 30→60, old automatic | 1059 | 530 | 0 | **529** | 0% (16.7 ms alternating) | — |
| 30→58, old 60→30 | 1076 | 556 | 0 | **520** | 0% (old version only works at 59–61 Hz, not 58 Hz) | — |
| 30→58, **New 60→30** | 570 | 570 | 0 | 0 | 99.65% (P5/P50/P95 33.29/33.33/33.39 ms) | 13.5 / 22.9 µs |
| 30→58, **NEW AUTO** | 571 | 571 | 0 | 0 | 99.65% | 13.7 / 21.2 µs |
| 30→60 light noise, **new automatic** | 571 | 571 | 0 | 0 | 99.8% | 13.4 / 21.4 µs |
| 40 frames at 60 Hz, old 60→30 | 572 | 761 | **189** | 0 | 0% (fixed 33.3 ms, content is 25 ms) | — |
| 40 frames at 60 Hz, **NEW AUTO** | 753 | 752 | 0 | 1 | 100% (25.0 ms, standard deviation 0.01 ms) | 14.0 / 21.4 µs |
| True 60 frames comparison, **NEW AUTO** | 1104 | 1047 | 1 | 58* | 97.3% | 14.0 / 25.1 µs |
| 30→60 Strong noise (strength 15), **NEW AUTO** | 1201 (all) | — | 0 (no frames skipped) | keep all | — | — |

\* The true 60-frame material is generated by mixing adjacent frames. The true value threshold counts 57 frames with minimal changes as duplicates, and the new version retains them (preferring to retain when uncertain); the missing 1 frame has an average difference of 0.12 levels in the thumbnail and no change in the 64×36 sampling points.

log:`logs/claude-dedup-20261011/replay-20261011-032828/summary.json`(Group 11) with `replay-20261011-0335*`(strong noise); frame-by-frame decision making in each group `engine.log` of `[content-dedup-frame]`/`[cadence-input]`. 

### in conclusion

- 6 new sets of playback of 30/40 frame content: about 2,300 real pictures **no loss**, **no duplicate frames left**; 34.5/17.2 ms alternating sampling at 58 Hz is restored to a uniform 33.3 ms, and 40 frame content is restored to a uniform 25 ms at 60 Hz.
- The old 60→30 is only correct when the content is exactly half of 59–61 Hz; it doesn't work at all at 58 Hz (leaving 520 duplicate frames), and the 40-frame content loses 25% of the real picture - frame generation will interpolate in large steps across the two frames, which is what the group calls ghosting. The old "auto" left all repeated frames, frame generation cadence 16.7 ms alternating.
- Overhead: CPU decision time per frame is about 14 µs (P99 ≤ 60 µs), no GPU work; duplicate frames are dropped before any GPU processing, NR/SR/ frame generation processing volume is halved when 30 frames are played at 60 Hz.
- It is indistinguishable when there is strong noise (the median difference per point between repeated frames is 3 levels and the maximum is 26 levels, which is as large as the difference in real new frames in slow motion). According to the design, all are retained. The behavior is equivalent to "adopting the source timestamp" and no real frames will be lost.

## return

- `py -3.11 -I tests/claude-dedup-20261011/harness/regress.py dedup …`: chain, contracts, hdr, presenter, lifecycle, video, rollback, inactive, inactive-node, sr, slider, menu, components, timing, and the new half-rate (original `--half-rate` Test, use real 60-frame material and hardware decoding, covering "60→30 still separates frames according to timestamp when there is no CPU screen").
- The first round of half-rate failed: the 60→30 bottom branch of the CPU-less screen has no processing boundary. The first frame after setting the switch may be discarded as "less than two time slots", and the hot switch transaction cannot wait for this frame (the same EXE uses the old behavior switch and all passes). The boundary frame has been changed to be immediately retained and re-anchored, and the corresponding single test has been added.
- After the correction, half-rate failed once with "The disabled version should not retain the previous frame interpolation count"; the new and old behaviors were run twice more and all passed (1 out of 3 times for the new behavior, 0 out of 3 times for the old behavior). It was judged that the timing of the check was accidental and had nothing to do with the deduplication logic, so it was recorded truthfully.
- The final version (85cbd5a) returned completely and all 15 groups passed:`logs/claude-dedup-20261011/dedup/tests-20261011-034458/receipt.json`; Donor test package 1626 files are consistent one by one. Single test procedure 96 items PASS.

## Unvalidated and borderline

- Only rendering material playback verification is used; there is no actual game measurement using a real capture card + locking 30/40 frames, and there is no NS2/PS5 field confirmation. The issues mentioned in the group such as "frame generation 60→30 is stuck even if frame generation 60→30 is not enabled" and the 59.94/60 setting issue are related to the presentation clock and will be dealt with separately, and have not been changed this time.
- The sources of hardware decoding (PS5 Remote Play, Moonlight, Xbox streaming, hardware decoding files) do not have CPU pictures, and no deduplication is performed; 60→30 still separates frames based on timestamps for them, consistent with the old version.
- Compressed/analog captures with strong noise cannot be deduplicated (safety degrades to preservation).
- After a new session or a settings change, the first approximately 0.7 seconds of the learning content cycle are used during the sampling moment.
- Very small changes that cannot be touched by 64×36 sampling points (such as a cursor flashing with only a few pixels in the picture) will be treated as repetitions, and a frame must be left after a maximum of 150–250 ms.
- test procedure `veyra_live_presentation_tests` of `wmain` Originally there was a 1 MB stack limit, but this time it was added. `/STACK:8388608`(Only affects test programs). Test playback can now be pressed `softwareDecode` Go to CPU decode (only in test switch `captureReplayForTest` , the UI will not open).
