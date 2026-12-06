# PS5 power outage restoration construction record

## Tasks and baselines

The screen freezes during the user's game, the reception and decoding are both 0, and a fix is required. baseline `b5cb1b5`, construction branch `codex/ps5-stream-recovery`. Do not publish, do not replace the running DLL, and do not modify the pairing file.

## Confirmed facts

field log copy `logs/ps5-stall-20260913-before.log`(Local ignore, do not submit): After 2026-09-12 19:42:05 UTC (local September 13 03:42:05), the complete video input and decoding counts stopped at 7053, the queue was 0, and the decodeBusy was -1. Previously, NR was about 6.23 ms, SR was about 2.12 ms, and FG was about 2.65 ms, and no GPU timeout was seen. The old logic requested keyframes three times but was not restored, and an error was reported after 30 seconds; it was restored after manual reconnection.

This is because there is no new complete video input before decoding, which is not enough to determine whether it is network packet reception, Chiaki framing or adapter rejection. Some audio callbacks continue to arrive, and it cannot be said that the entire connection is completely disconnected. An existing decoding error count of zero does not mean that the underlying layer is error-free.

## Fix design and code

- `StreamRecovery.h`: After there is a picture, the stream will be interrupted for 1 second, and key frames will be requested for 3 seconds. If the stream does not recover after 6 seconds, the streaming session will be rebuilt. If the initial connection does not appear, the screen will remain for 30 seconds; the login PIN will remain for 120 seconds. Automatically reconnect up to 3 times, with waiting intervals of 1, 2, and 4 seconds; occasional recovery of one frame will not refresh the times budget.
- `RemotePlaySessionSource`: Reuse source with the same owner, first stop monitoring, PCM feeder, WASAPI, then stop/join/fini Chiaki and decoder, and create a new session after exiting the old session. Active disconnection cancels backoff. Credentials are only retained in the memory of this connection request, cleared when destroyed, and will not be re-paired or written to the disk.
- The application frame numbers after reconnection are continuous, the source epochs are separated, and the first frame carries Discontinuity; even if the first frame is overwritten by the latest mailbox, the reset tag is passed to the next frame. Continue sharing EngineController/EnhanceGraph/Presenter; do not create another play loop.
- `ChiakiBackend` Added new fixed field logs: number of complete callbacks, number of rejections, underlying package statistics window, upstream warning/error classification and termination code. The underlying packet window may be reset by upstream and cannot be used to accumulate UDP or adjacent window differential rates. The original upstream string/key is not output.
- Known host shutdown, explicit termination, or authentication rejection does not automatically reconnect. The upstream termination codes that can be retried are CTRL_UNKNOWN, CTRL_CONNECT_FAILED, STREAM_CONNECTION_UNKNOWN, and SESSION_REQUEST_RP_IN_USE. Screenless timeouts without termination codes can also be retried. RP_IN_USE is the measured state that occurs when the host has not been released after the old session exits. It can only consume the original 3 budgets; it does not automatically retry when the initial connection never receives the picture, and does not force preemption of other sessions.
- The UI panel and status card display "Recovering", the final failure displays the streaming reason, and it is no longer generally displayed as the capture card is disconnected.

## Verification status

Build and offline:`cmd /c out/remoteplay/build-extra-delay.cmd` Build the main program, actual playback testing and existing product testing successfully. MSVC has existing FFmpeg header C4244 warning.`cmd /c out/remoteplay/build-clock-tests.cmd` Final Core 73/73 (`logs/ps5-stream-core-result.log`). `cmd /c out/remoteplay/build-boundary-clock.cmd` After execution `veyra_remoteplay_boundary_tests.exe` Passed, including continuous reconnection sequence numbers and first frame reset tag coverage across mailboxes;`veyra_repair_contract_tests.exe` 103 checks / 0 failures. 

Added real-machine testing options:`out/remoteplay/product-repair/veyra_live_presentation_tests.exe --last-paired-ps5 <log directory> --reconnect`, the explicit environment variable stops testing its own held transfers at the 600th decoded frame and does not send the PS5 shutdown command. Verify actual playback before disconnection, NR/SR/DLSS frame generation and audio continuous advancement after recovery.`--cancel-reconnect` In the 120th decoded frame injection, the verification reconnection backoff phase actively stops. This injection is a controlled outage and cannot be pretended to have reproduced the original network failure.

### Actual machine results and failure records

All running on RTX 5070, PS5 H.264 1080p60 hardware decoding, 80 Mbps requests, video SR to 4K, real-time NR, DLSS 2X; no more than 50 seconds plus stop and wait per round, less than 300 seconds per round. The test uses the actual output of silent WASAPI, which does not represent the subjective listening experience or the acceptance of the handle.

1. `logs/ps5-stream-reconnect-result.log` / `logs/ps5-stream-reconnect/engine.log`: Automatically reconnect once, FG and audio recovery. However, the first version stopped streaming before the 120th decoded frame and enhanced initialization was completed, and the FG dropped from 60 to 5 in the last second, resulting in a single-point performance assertion failure. This round does not count as an overall pass. Subsequently, it is changed to the 600th frame, and checks have been rendered and generated before the interruption, at least 300 new frames/100 generated frames and at least 250 healthy samples after recovery, without modifying the product performance admission logic.
2. `logs/ps5-stream-reconnect2-result.log` / `logs/ps5-stream-reconnect2/engine.log`: The initial playback is successful, but PS5 returns quitReason=4 / error=2004 (RP_IN_USE) when reconnecting, and the old strategy fails directly. This adds a capped occupancy status retry and keeps a failure log.
3. `logs/ps5-stream-reconnect3-result.log` / `logs/ps5-stream-reconnect3/engine.log`:PASS. There was a picture and frame generation before the interruption; the first reconnection was occupied by the host, and the second recovery; healthy sampling after 730 recovery times, exiting idle=1. The 45-second sampling presentation submitted 110 fps, the generated accumulation was 1000, and the audio compensation was 103.945 ms. NR Feature18 Create=0x1, DLSSG Create 3840×2160=0x1, SEH=0; when closed, DLSSG evaluates=1276, Release=0x1. Not a fixed 120 fps or screen scanout measurement.

4. `logs/ps5-stream-cancel-result.log` / `logs/ps5-stream-cancel/engine.log`: `--cancel-reconnect` PASS. Actively stop during the recovery phase, manualCancel=1, idle=1, and observe for an additional 2 seconds that the session is not started again; this test only verifies the cancellation and does not claim that the recovery output is successful.

`git diff --check` pass. Only source code, tests and documentation are submitted, no SDK/DLL/pairs/logs are entered into Git; no push or release. Product EXE is `out/remoteplay/product-repair/veyra.exe`, the original desktop PS5 beta shortcut path remains unchanged. The next step is for the user to reopen the beta version for long-term play; if the stream is naturally cut off again, the new version will be retained. `remoteplay-transport` and `remoteplay-recovery` The log continues to locate the original cause.

## boundary

There is no guarantee of audio/video continuity during interruptions, nor masking of timeline breakpoints for new sessions. If the underlying decode/driver call or join itself is permanently blocked, the recovery on the owner cannot safely kill the thread; the callback resource cannot be released after detach. The root cause of the initial natural outage remains to be determined in new logs. The real controller tactile state during hour-level network fluctuations, hibernation/resume, and disconnection has not been verified.
