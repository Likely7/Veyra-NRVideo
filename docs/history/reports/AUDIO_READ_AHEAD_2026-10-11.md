# File playback interval stutter: audio pre-reading thread (2026-10-11, logs(16))

## Authorization and Scope

- User Submissions `logs(16).zip`, feedback "Play video, turn on frame generation, intermittent stutter". Inheritance rules: archive first, open a branch, then return to negative optimization; no merge/push/Release.
- Only change the audio packet reading method for file playback (`AudioPipeline`), diagnostic logs and audio tests. The default settings, frame generation/NR/rendering, runtime, driver, and user configuration remain unchanged.

## Archives and branches

- checkpoint `checkpoint/pre-claude-logs16-20261011` → main `5ba186a`; `archives/claude-logs16-20261011/`(bundle has been verified, start.json records 50 working trees and 495 uncommitted files).
- branch `claude/audio-reader-20261011`, working tree `worktrees/audio-reader-20261011`;Build `py -3.11 -I tmp/claude-logs16-20261011/build.py audio`. 

## field evidence (RTX 3060 Ti, driver 617.14, 2.0.6, 4K HDR HEVC 24-frame movie, TrueHD/E-AC-3, DLSS frame generation 2X/3X/6X)

- There are 20 0.25-0.59 second pauses in the log of about 1 hour that have nothing to do with setting switching or dragging progress (`[engine-stall] controlAndScheduleMs`), one of which occurs when frame generation is turned off (05:00:55, x1).
- When paused, the engine is waiting in rendering backpressure: the processed frames are waiting to be rendered according to the audio clock time, but the audio clock itself has not moved. Example: The audio clock only moved 0.59 seconds within 1 second of 05:31:15→16; at 04:59:45, the audio thread's digest once per second was 0.56 seconds late.
- There is no lag in the video reading packet (only once, 49 ms, while dragging), it is the audio thread that is stopped.

## reason

- The file audio is supplemented by the audio thread to WASAPI every 22 ms, while its own `av_read_frame`. To fetch an audio track, it has to read the interleaved 4K video packets together, and it leads the video read by about 1 second, so the slow disk read always falls on it.
- When the audio thread is stuck reading the disk, the sound card buffer (22 ms) quickly bottoms out and the device position freezes. The main clock for file playback is the device clock, and the video stops; the silence will not be added while the thread is stuck, so there is no underrun in the log.
- Frame generation is not the reason, but after frame generation, the picture is smoother and the pauses are more noticeable.

## repair

- After starting pre-filling, start an independent packet reading thread: it is exclusive during stable playback `av_read_frame`, only put the packets of this audio track into the bounded queue (2.5 seconds of audio / 4096 packets / 16 MiB). When decoding, get the packet from the queue. If you can't get it, go back and feed it to the sound card immediately, no longer waiting for the disk to be read.
- When dragging, starting pre-filling, or sound card recovery, first pause the packet reading thread and clear the queue, read the target position according to the original synchronization method, and then continue pre-reading from the new position. Switching tracks still stops the thread and reopens it with the current position (it will be repositioned).
- Give `avformat` Add interrupt callback:`stopThread()` A stuck read on a slow disk can be aborted.
- per second `[audio-continuity]` Abstract new `underruns`, `pcmMs`, `queuedPacketMs`, `maxReadMs`(The slowest time to read a file),`maxLoopMs`(The longest audio loop is one round, and it will become larger when the sound card is out of power, even if there is no underrun),`readAhead`. 
- Test switch:`VEYRA_TEST_AUDIO_DIRECT_READ=1` Restore the old pronunciation;`VEYRA_TEST_AUDIO_READ_STALL_MS` / `_EVERY_MS` Inject slow reading.

## test

### Audio pipeline (same EXE,`veyra_audio_timeline_tests --read-stall[-direct]`, reading the file every 700 ms takes 300 ms)

| pronunciation | Audio clock in 5 seconds | longest clock pause | underrun |
| --- | --- | --- | --- |
| Old: Audio thread reads directly | 3.84 seconds | 297 ms | 0 |
| New: Pre-read thread | 5.009 seconds (wall clock 5.009 seconds) | 0 | 0 |

### real player (`veyra_live_presentation_tests --file-continuity`, GTA 4K files, NR + XeSS frame generation, real audio)

| run | Audio clock/wall clock | The longest audio loop | Engine pause ≥150 ms |
| --- | --- | --- | --- |
| New pronunciation | 1.000 | 26 ms | 0 |
| old pronunciation | 1.000 | 25 ms | 0 |
| New reading method + slow reading | 1.000 | 25 ms | 0 |
| Old reading method + slow reading | **0.727** | **309 ms** | **4** |

`--file-continuity` The own judgment fails due to start timing failure in the four runs of this machine (the same is true for the old reading method and slow reading without injection), which is an environmental problem and has nothing to do with this change; the above table is taken from each time `engine.log`. 

### Return (all passed)

- Audio: Default full set (decode/drag/pause/endpoint resume/video gating),`--jitter`, `--underrate`, `--startup-seek`, two kinds of read-stall,`veyra_audio_playback_rate_tests`(440 Hz 5 seconds PCM):`logs/claude-logs16-20261011/audio/tests-20261011-142349`. 
- Player:`--seek-stress`(9 drags, audio positioning P50 27.6 ms, max 42 ms, no errors),`--file-endpoint`(recovered at 570.7 ms after sound card loss), video (settings reconstruction), rollback, lifecycle, presenter, timing, chain, contracts:`logs/claude-logs16-20261011/audio/tests-20261011-142812`. 

## Unvalidated and borderline

- The field disk and files are not at hand, and the "slow reading" is inferred from the log (the audio thread is blocked for 0.25–0.6 seconds, and the video packet reading is normal). If the user is still stuck after updating to the new version, the new `maxReadMs`/`maxLoopMs` It will directly indicate whether the card is stuck in disk reading or elsewhere.
- A single read that exceeds about 1 second (the upper limit of the decoded buffer) will still cause audio interruption; the read-ahead queue is only responsible for keeping the audio thread from waiting for the disk.
- There is an independent known issue in the old path that has not been changed: when the silence is really cut off and the silence is added, the silence will also be included in the media time, and then the audio will be delayed by the corresponding length of time than the video until the next drag.
- The 30-series DLSS-G reconstruction takes about 1.5–1.9 seconds when switching settings, and the frame generation expires when 1440p60 files are opened at 3X (180 frames, over 170 Hz monitor). These are other issues that have not been corrected this time.
