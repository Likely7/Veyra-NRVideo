# RTX 4060 persistent underspeed and audio stutter diagnosis

Follow-up implementation plan: [Continuous audio and real-time video scheduling repair](../plans/REALTIME_AV_SCHEDULING_REPAIR_PLAN_2026-09-11.md). It is still in the planning stage and the 0.0.4 product behavior has not been modified.

Users discovered in 0.0.4: 60fps files turn on 2X frame generation, and there is still audio stutter when the output does not reach 120. This time, we only checked the user logs and the current source code, and did not modify the product, test or released assets.

## log facts

input log `C:/Users/123/Desktop/veyra-app.log`, the local read-only analysis copy is saved in the ignored directory. `logs/4060-audio-20260911/veyra-app.log`, do not submit the original log. The device is RTX4060, 7957MiB, driver 32.0.15.9186. The main session is a 1080×1920, 60fps file, AAC44100Hz to WASAPI48000Hz; not a capture card session.

press adjacent `player-timing` The real timestamp calculation of `processed` and `displaySubmits` The cumulative count difference only takes the same revision, 0.5-2 second interval and non-negative count difference; the result is the average rate of these windows, not the theoretical magnification FPS, nor the screen scanning frame rate. The rebuild/pause window does not prove continuous playback.

| Set revision | sample window | Source frame advancing average | Presents commit average | Notes |
| --- | --- | --- | --- | --- |
| 8 | 29 | 47.39fps | 47.39fps | FG continues to be below 60 even if FG is not enabled |
| 11 | 32 | 51.45fps | 102.89fps | DLSS2X/NVIDIA optical flow, approximately 07:32:54–07:33:26 UTC |
| 12 | 3 | 49.87fps | 99.73fps | DLSS2X/AMD optical flow, short window |
| 13 | 15 | 52.96fps | 52.96fps | XeSS subframes are presented by the SDK. This column cannot be directly used as the total output FPS. |
| 15 | 40 | 59.67fps | 59.67fps | Another setting for XeSS, close to source timeline speed |

When revision 11 exits, the original frame is displayed as 1712, the generated frame is displayed as 1711, and the generated frame is expired and discarded as 0, which is consistent with pair-by-pair processing/frame-by-frame rendering. There is no active pursuit by discarding the generation work. The normal log does not record each AudioVideoContinuity status change; the number of sound pauses or the precise listening time cannot be directly given from the log. No logged audio endpoint recovery events were found, but this is not sufficient to rule out all audio issues.

## Code attribution and restrictions

`AudioVideoContinuity.h` When it continues to lead by more than 20ms and reaches 100ms or leads by 80ms, it enters waiting and resumes after the video coverage catches up.`WasapiAudioSink.cpp` Apply wait to WASAPI pause. 0.0.4 fixes the short-term processing of jitter and XeSS coverage length, and does not change the strategy of maintaining the timeline by parking audio when under continuous underspeed. Combining the user's sense of hearing and the log's underspeed, periodic rebuffering is the main explanation; the log lacks sequential audio events and cannot claim to have achieved 4060 acoustic reproduction.

It is necessary to distinguish between "insufficient number of output frames" and "insufficient source media time advancement": 60 original frames + 50 generated frames can still output 110 frames at one speed; 55 original frames + 55 generated frames only advance 55/60 seconds of media time. The latter is lagging behind by about 83.3ms per wall-clock second, and fixedly increasing buffering or raising the pause threshold will only delay desynchronizing again.

## Follow-up repair directions

1. Added a new bounded state transition log with PTS, coverage, lead amount and reason for underspeed/audio waiting. It cannot only record FPS or success count.
2. The real-time preview prioritizes audio continuity and source media time advancement; when the frame generation budget is insufficient, optional generation work is reduced before generation work is submitted, and expired generation rendering is skipped. Simply dropping frames after the build is complete does not recoup its GPU cost. The control boundaries of DLSS and XeSS are checked separately.
3. When NR alone is also lower than the source frame rate, less frame generation alone is not enough. There must be a clear strategy for handling downshifting/bypassing or video preview frame skipping; the existing "do not lose file source frames" rule and the decision to automatically downgrade image quality need to be dealt with clearly, and cannot be secretly changed to drop source frames, nor affect the integrity requirements of offline export.
4. Subsequent regression should cover the continuous underspeed of 60 → 120 which is only enough for 110, NR single underspeed, intermittent jitter, restoration of full budget, pause/seek/set reconstruction. Acceptance checks audio continuity and media time rate, and "deviation is bounded but audio stops periodically" cannot be passed as continuity.

No new builds, RTX runtime or 4060 hardware tests were run in this round; only user 4060 run logs and local 0.0.4 source code were analyzed. There are no new releases.
