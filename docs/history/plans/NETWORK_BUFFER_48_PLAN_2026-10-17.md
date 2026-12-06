# #48 Network playback stability and server video buffering: implementation plan and records

Date: 2026-10-17 Branch:`claude/network-buffer-48-20261017`(baseline main `26c0d61`) Author: Claude (subsession)

See Authorization and Scope `AGENTS.md` Top 2026-10-17 "#48 Network Stability and Server Buffer Authorization". The user's original words: "You can try http on-demand streaming on Twitch. I haven't tried this thing before. And the server video may be too slow. It can't run that kind of super large MKV. I don't have a server to test it myself, so you can just watch and start working." #48 Original error message:`The source video contains corrupt data; processing stopped` (`The source video contains corrupted data and has been stopped.`). 

Archive:`checkpoint/pre-claude-network-buffer-48-20261017` (main 26c0d61); `E:/项目/Veyra/archives/claude-network-buffer-48-20261017/{source-before.bundle,start.json}`(Full reference bundle verified, 75,282,603 bytes, 88 working trees / 108 dirty files logged). Product catalog unification `E:/项目/Veyra/{build,tests,logs,tmp,reports,archives}/claude-network-buffer-48-20261017`. 

---

## 1. Current status check (main 26c0d61 actual code)

| fact | Location |
| --- | --- |
| Damaged packets/damaged frames/failed to read packets will stop | `src/source/MediaFileSource.cpp` `read()`: `AV_PKT_FLAG_CORRUPT` → "The source video contains corrupted data and processing has stopped"; decoding frame `AV_FRAME_FLAG_CORRUPT`/`decode_error_flags` → "The source video contains corrupted footage";`readVideoPacket` Failed → "Source video read failed" |
| network deadline | `include/veyra/media/NetworkInput.h`: `rw_timeout`/`timeout`=5 s, `InputInterrupt::arm()` Each operation takes 5 s; open, detect, and read packets are shared |
| Open one each for video and audio `avformat` connect | video `FFmpegDemuxer::open`(synchronous reading, discarding non-video packets); audio `AudioPipeline::open`(Comes with packet reading thread and 2.5 second packet queue) |
| Scanning of embedded subtitles | `SubtitleLoader` Rectified read; **Network address not scanned**(`QmlPlayerBridge::openPath` Pass an empty path to the network), UNC/mapped disk scans the entire file based on local files |
| Live broadcast pause and resume | `QmlPlayerBridge::togglePlayPause`: `liveKind=="url"` Restore with unknown duration = reopen address |
| Engine reads frame | `EngineController::run`: first frame pre-reading `read()` Only accept Frame/Error; main loop `Waiting` The path is common to all sources (`advanceLive(); waitLive(); continue;`) |
| audio master clock | File playback is based on the WASAPI device clock; silence will be replenished and the silence will be included in the media time |

Planning document §1.2 "The subtitle loader will also open a third connection for http/https/rtsp" is inconsistent with the actual situation: the network address is no longer scanned for subtitles (see the table above). The essence of C5 is the way to obtain embedded subtitles through NAS paths and network on-demand.

## 2. Differences from the plan and reasons (implementation details are adjusted according to the actual code)

Plan C4 is written in two sets of mechanisms: "memory byte cache + one custom AVIO for each reader" for on-demand/NAS, and "single demultiplexing thread + packet queue" for live broadcast. After checking the code, change it to **set**:

- **Network and NAS input are unified through "shared demultiplexing session" (`media::DemuxSession`)**:one `avformat` Context, a demultiplexing thread, puts packets into bounded queues by stream; video (`FFmpegDemuxer`) and audio (`AudioPipeline`) all get packets from this session. There is no longer any distinguishing mechanism between on-demand and live streaming, but on-demand additionally supports seek.
- reason:
  1. Byte caching can only be hung on the "byte stream of the top URL". HLS on-demand fragments such as Twitch replays are connected internally by the HLS demultiplexer, and the byte cache cannot allow two `avformat` Shared shard download (bandwidth is still doubled); RTSP is the same. Package-level sharing is effective for HTTP files, HLS, RTSP, and HTTP-TS, guaranteeing "one connection per session."
  2. The packet queue naturally provides the criteria of "buffering seconds", "download speed", "code rate" and "pause buffering" (corresponding to mpv's demuxer cache + cache-pause), which is more direct than the byte window.
  3. During reconnection, existing packets in the queue can still be played, and a long enough buffer can completely cover up short interruptions; after on-demand reconnection, press "DTS of the last enqueued packet" to continue reading and deduplication, and the decoder does not need to be reset.
  4. Local SSD files do not enter the session at all, keeping the direct read path of 2.0.9 unchanged byte by byte.
- Not implemented/deferred: byte-level lookback window (small backoff of seek still repositions underlying connection, same as in 2.0.9); credited as a "known limitation".
- Session usage scope:`http/https/rtsp` Address, UNC path (`\\server\share\…`, excluding `\\?\C:\` local extension path) with `GetDriveType==DRIVE_REMOTE` mapping disk. test switch `VEYRA_TEST_FORCE_DEMUX_SESSION=1` Local files can also be processed in session for frame-by-frame comparison with the direct reading path.
- Slow IO for testing:`VEYRA_TEST_SLOW_IO=<MB/s>[,<ms latency>]` Limit the speed and add read delay in the session's custom file AVIO to simulate NAS; no new system shares will be created.

There are other differences from the plan text in the implementation (all have been updated according to the "Design" section below):

- **Reconnection backoff**: 1 s, then every 2 s (planned to be 1/2/4/8 s, capped at 8 s), total budget 60 s; HTTP inner layer `reconnect_delay_max=2`. Whenever the server recovers, the next retry will arrive in at most 2 seconds, leaving a margin of 5 seconds for "waiting for key frames + starting buffering" (when the first round of actual measurement capped 4 s, the recovery of an 8-second interruption of the live broadcast was 4.47 s, and the margin was only 0.5 s, so it was changed to 2 s).
- **Recovery target upper limit**: The slow server has enough "pause buffer" `clamp(60×(1−speed/bitrate), starting target, upper limit)` Seconds for release, the upper limit is 20 s (45 s for "large" mode), not "about one minute" as planned. Slow servers take as long to fill a 60-second window as it does to play it, leaving users waiting too long; switch to shorter multiple passes with a reason for each pause.
- **Damaged Screen**: No need `recoverAtKeyframe()` (`skip_frame=NONKEY` When used together with the frame thread, an exception is output); "Waiting for the next key frame" is changed to clearing the decoder and discarding packets to a clean key frame (released after a maximum of 5 seconds); decoder errors are counted using leaky buckets, and more than 12 times within 2 seconds are considered true failures.
- **Truncated packages are treated as disconnected**: package tape `AV_PKT_FLAG_CORRUPT` and `pb->error<0` Indicates that the connection was interrupted in the middle of the packet. When the HTTP on-demand version of 2.0.9 encountered a server disconnection, the MP4 demultiplexer handed over this truncated packet and was `MediaFileSource` Reports as "The source video contains corrupt data and has stopped processing" - This is another source of #48. Now discard the packet and reconnect.
- **HLS master playlist**: After opening, only the variant with the highest image quality is retained, and the streaming settings of the other variants are `AVDISCARD_ALL`, the HLS demuxer then no longer downloads them (FFmpeg still takes the first 1–2 shards of each variant when reading the header). Judging from the code, the video demultiplexer of 2.0.9 only discards non-video streams, opens a new context for the audio pipeline, and all image quality video streams will continue to be downloaded; it has not been tested on the 2.0.9 build.
- **Subtitle bypass is not implemented**: 2.0.9 originally did not scan the network address for subtitles and remains unchanged (no subtitle connections are opened for the network address); only the "delay + speed limit + yield" of the NAS path is performed, see §3.5.
- The engine is `open()` Li Jing `PlayerOptions::from()` Will be lost on round trip `PlayerOptions::deinterlace`(Existing defect in 2.0.9, the "automatic deinterlacing" switch in the settings does not work); has nothing to do with this task, only in `network` The same round trip remains next to the field, and the defect itself is unchanged and listed as a follow-up.

## 3. Design

### 3.1 New/modified code

| document | change |
| --- | --- |
| `include/veyra/media/NetworkInput.h` | split connection/read timeout;`NetworkSettings`(gear, start-up pre-buffering, automatic reconnection, damaged picture strategy);`NetworkStats`; `remoteMediaPath()`(UNC/Mapped Disk); HTTP `reconnect*` Options |
| `include/veyra/media/DemuxSession.h`, `src/media/DemuxSession.cpp`(new) | Shared demultiplexing session: thread, packet queue, seek, reconnection, bit rate and download speed measurement, buffer state machine, slow IO test file AVIO |
| `src/media/FFmpegDemuxer.cpp`, `include/…/FFmpegDemuxer.h` | Session mode: stream parameters are read from the session context,`readVideoPacket` Get queue packets and add non-blocking results |
| `src/source/MediaFileSource.cpp`, `include/…/MediaFileSource.h` | Network fault tolerance (C1), session access,`Waiting`, reconnection discontinuity mark, statistics export |
| `include/veyra/source/IFrameSource.h` | `SourceOpenDesc` Increase `NetworkSettings`, `nonBlocking`, `tolerateCorruption` |
| `src/sink/WasapiAudioSink.cpp`, `include/…/WasapiAudioSink.h` | `AudioPipeline::open(session)`: Fetch packets from session audio queue; suspend endpoint while network buffering is paused (clock frozen) |
| `src/engine/EngineController.cpp`, `include/…/EngineController.h` | first frame pre-reading and waiting for buffering;`Waiting` Status copy;`PlayerSnapshot::network`; `PlayerOptions::network` |
| `src/engine/Subtitles.cpp` wait | C5: NAS scanning delay and speed limit |
| `src/ui/QmlPlayerBridge.cpp`, `include/…/QmlPlayerBridge.h`, `qml/Veyra/SettingsPage.qml`, `qml/Veyra/ProPage.qml`, `i18n/catalog.json` | C6: Setting items, signal panel "Network" row, four-language translation |
| `tests/network/slow_server.py`, `tests/integration/NetworkBufferTests.cpp`(new) | Local testing server and regression |

### 3.2 Demultiplexing sessions

- Demultiplexing thread loops:`av_read_frame` → The video packets are put into the video queue, the packets of the selected audio track are put into the audio queue, and other streams (including subtitles) are set `AVDISCARD_ALL`. Set a reading period before each packet reading (20 s for on-demand, 10 s for live broadcast), 15 s for open connection, and 30 s for detection; the user stops or cuts the source (`cancelled`), session destruction, and seek requests will immediately interrupt blocking reads.
- Queue upper limit: soft target S (on-demand: small 8 s / medium · automatic 30 s / large 120 s; live jitter buffer small 1.5 s / medium 3 s / large 6 s, automatic 3 s; see the implementation `NetworkBufferPlan`), judged by "the shortest path relative to the playback position in advance"; there is also a hard upper limit of bytes (on-demand 64/256/1024 MB, live broadcast 32/64/128 MB). The automatic file can enlarge the window to 120 s / 1024 MB when the server is slow. If any path looks forward < S, continue reading. The other path will exceed the hard upper limit at most to avoid starving the other path due to interleaved offsets.
- The playback position is written by the engine each round (audio clock or last rendered PTS). **Look ahead (lead) = the sum of the duration of packets waiting in the queue + the part that has been taken but not yet broadcast by the consumer (upper limit 5 s)**, the "end time of the last enqueued packet − play position" is no longer used: 10 minutes 1% packet loss test, the HTTP-TS stream restarts midway (the timestamp jumps back 600 s), the look-ahead of the old algorithm is always "full", the queue is empty but no longer read, and it is permanently stuck; it is replaced by a duration that is independent of the timestamp and is eliminated after accumulation. There is also insurance: the video consumer finds that the queue is empty, and the producer ignores the lookahead and continues reading (still subject to the byte upper limit).
- Code rate estimation: container `bit_rate` Or queue bytes/PTS span (actual measurement after ≥3 s sample); download speed = bytes of the demultiplexing thread "reading the packet"/reading packet time (EMA), and a 2-second window average is also reported.
- State machine:`Prebuffering`(After starting playback or seek, look ahead ≥ start playback target or EOF before releasing) → `Playing`(lookahead < low buffer level (0.25–0.5 s, depending on gear) and no EOF → `Buffering`)→ `Buffering`(Look ahead ≥ recovery target or EOF → `Playing`); `Reconnecting` Superimposed on the reading thread, the consumer continues to use the packets in the queue and only enters when the queue bottoms out. `Buffering`. The gear position is "off" without pause (`holds=false`). 
- Adaptive recovery goal (C7): continuous (≥5 s packet reading time) download speed < bit rate × 0.95 time setting `bandwidthLow`(with hysteresis), recovery target = clamp(60 × (1 − speed/bit rate), starting target, 20 s ("large" file 45 s)); the interface prompts "Server speed x MB/s is lower than the video bit rate y MB/s, it is recommended to increase the buffer or download and play". It will never slow down playback or report a black screen error.
- Pause buffering: session notification `MediaFileSource::read()` return `Waiting`(The main loop of the engine has been processed as a live source, and the picture is stopped at the current frame); the audio thread pauses the endpoint due to session hold, and the device clock is frozen. It will continue after recovery, without losing PCM or using mute to pretend to be synchronized.

### 3.3 Reconnect (C2)

- Trigger: Read packet returns non-EOF error, read period times out, only damaged data for 10 consecutive seconds. When the user setting "Automatic reconnection after disconnection" is turned off, an error will be reported directly (with reason).
- Backoff 1 s, then every 2 s, total budget 60 s (test switch `VEYRA_TEST_RECONNECT_BUDGET_MS` Can be changed); the user stops immediately and the connection period is 15 seconds for each attempt. Read the truncated packet returned by the packet (`AV_PKT_FLAG_CORRUPT` and `pb->error<0`) and the read period timeout also trigger reconnection.
- On-demand (seekable and duration known): after reopening `av_seek_frame (last video DTS, BACKWARD)`, each channel discards the duplicate packets whose DTS ≤ the last enqueued DTS of this channel, the existing packets in the queue are played as usual, and the decoder is not reset. The same applies to HLS on-demand (relocation by shard).
- Live broadcast (not seekable): Re-open, discard the packets before the first video key frame, the timestamp is shifted so that the first key frame of the new connection is immediately following the end time of the previous connection (continuous timeline, the same shift amount for audio and video), the first packet in the queue is marked as "discontinuous", the decoder `flushBuffers()`, frame band `Discontinuity` Reset the graph history; if the audio packet after reconnection is decoded, it will report `AVERROR_INVALIDDATA` Treated as bad packets and skipped (8 consecutive times is considered a failure).
- **Live stream restarts midway/timestamp mutation** (encoder restart, corrupted timestamp; only for live broadcast): If the timestamp of the video key frame jumps back more than 1 s or jumps forward more than 3 s relative to the previous enqueue packet, re-anchor it in the same way as reconnection (the same translation amount makes the timeline continuous, discontinuous marking, decoder and graph history reset, 3 s Old timeline audio packets arriving within 10 seconds are discarded); non-critical video packets with mutations are discarded according to the damage timestamp, etc. Key frames. Only audio mutations are treated as sound gaps and passed through unchanged. On-demand only logs. Without this item, the engine will freeze the screen after the stream is restarted until the new timestamp catches up with the clock (measured 28 s).
- HTTP while opening FFmpeg `reconnect`, `reconnect_streamed`, `reconnect_on_network_error`, `reconnect_delay_max`(inner layer fast retry), HLS settings `seg_max_retry`. 

### 3.4 Damage Tolerance (C1)

- `SourceOpenDesc::tolerateCorruption`: The engine pairs network sources with `mpegts` Containers are set to true by default; export, test tools,`MediaFileSource` The default value remains strict.
- Damaged packets are sent to the decoder as usual (FFmpeg comes with hidden/patch); individual packets that fail to decode are counted and continued; with `AV_FRAME_FLAG_CORRUPT`/`decode_error_flags` Frames according to the "Corrupted Frame" strategy:`keep screen`(Default, shows decoder patch results) or `Wait for keyframe`(Clear the decoder and drop packets to clean key frames, and release after a maximum of 5 seconds). Decoder error reports are counted using leaky buckets, and a real failure is considered when more than 12 times within 2 seconds.
- Counting and frequency limiting logs (≥1 second); the interface prompts "Network packet loss detected, n places have been automatically skipped" (at least once every 20 seconds per session); no output for 10 consecutive seconds → forced reconnection (at least 30 seconds between two times).

### 3.5 Subtitles (C5)

- Network Address: Does not open any subtitle connections (same as 2.0.9: Network Address does not scan for embedded subtitles, and has no subtitle bypass; known limitations).
- NAS / mapped disk (`engine::subtitleServerFile`): `SubtitleLoader::setReadGate` Network statistics switch by bridge per engine - session `Playing`, the lookahead is ≥ 3 s and the server is not slower than the code stream (the lookahead is < 1 s, it is off, and the playback is allowed when the entire file is read). Scan does not open file before passing; rate-limited AVIO read with 64 KiB buffer after passing (≤ 40 MB/s,`VEYRA_TEST_SLOW_IO` The same applies), and reading will stop as soon as the door is closed. Containers such as Matroska need to read the entire file to find the subtitle package, so this is the entire file traffic; the entire scan will not start when the server is slower than the code stream. External subtitle files (small files) and local files follow the original path.

### 3.6 Settings and status (C6)

- Settings→Playback:`network buffering`(Auto/Off/Small/Medium/Large, default automatic),`Start broadcast pre-buffering`(Follow buffer file/no wait/3/5/10/20/30 seconds),`Automatic reconnection after disconnection`(on by default),`Broken screen processing`(Hold frame/wait for keyframe). are saved preferences (`networkBuffer` / `networkPrebuffer` / `networkAutoReconnect` / `networkCorrupt`), it will take effect next time you open an online video.
- A new "Network" row has been added to the Signal panel (ProPage's "Signal" card):`Buffer 18.2 s · Download 12.4 MB/s · Reconnect 0`(Added when there is packet loss `Packet loss n`, narrow card line wrapping); when buffering is paused or reconnected, the minimalist page displays pills (including reasons) at the bottom of the screen, the status light displays "buffering" instead of "output not up to standard", and the status bar follows the engine's network prompts. There will be one prompt each for successful reconnection and packet loss summary. Four language translation `i18n/catalog.json`(38 new items in total). UI change detection takes into account network statistics (still refreshed when location is frozen).

## 4. Test plan and acceptance (only one test per category, no stress test)

Test server `tests/network/slow_server.py`(Python standard library): Range, speed limit (two levels below/above the code rate), scheduled stutter 8–12 s, disconnection in the middle, proportional destruction of TS packets, connection number statistics. Material: This machine already has large files with high bit rates (≥60 Mbps 4K, the originals will not be changed).

| index | method |
| --- | --- |
| 1% TS packet loss, playback for 10 minutes without stopping | The server destroys TS packets at 1%; use loopback to speed up reading in "10 minutes" (based on 10 minutes of content time) and explain it truthfully |
| After 8 seconds of interruption, it will resume within 5 seconds. | Server-side stutter/disconnect for 8 seconds, measure the recovery time |
| On-demand connections per session = 1 | Server connection count |
| The cache does not exceed the upper limit | Session byte statistics |
| audio/video deviation < 40 ms | Engine Telemetry/Audio Clock vs Video PTS Comparison |
| Bandwidth is lower than bit rate | The speed limit is lower than the code rate level: enter the pause buffer, prompt with reason, no error |
| RTSP single session | mediamtx connection count |
| Local file playback is consistent with 2.0.9 | Same material: Direct read path output versus 2.0.9 build frame-by-frame PTS/pixel SHA; forced session path versus direct read path |
| True HTTP on-demand (user specified) | Twitch playback HLS/edit MP4 trial broadcast in Veyra; token desensitization; if you can’t get it, use Mux/Apple HLS test stream and W3C Sintel to record truthfully |

The real NAS and the user's live broadcast source cannot be verified locally and are listed as fields to be verified.

## 5. Progress record

(Updated item by item with implementation; see detailed commands and log paths. `docs/WORKLOG.md` and `reports/claude-network-buffer-48-20261017`. )

- [x] Archive, AGENTS.md authorization, solution document (this file)
- [x] Shared demultiplexing sessions (C2/C3/C4/C7 cores)`c6d933c`;Engine access, test server and `veyra_network_buffer_tests` `c4da72d`;Live broadcast reconnection correction `2ad5559`
- [x] Settings, signal panel and buffer interface (C6/C7)`0d07c9d`;Server file subtitle scanning waiting for playback and speed limit (C5)`3e513c1`
- [x] Flow control, live broadcast timeline restart, and reconnection interval limit independent of timestamps `d46d47a`
- [x] Closing (after the sub-session quota is exhausted, the coordination session takes over submission): HLS master list only opens the best bitrate variant (required for Twitch replay; with mpv `hls-bitrate=max` Same method), live reconnection only performs short detection and starts buffering in 0.5 s, bandwidth determination requires 3 s of packet reading evidence, bit rate history ages according to packet reading time,`selectAudioStream()` Locks with demultiplexing threads, reconnection backoff (once every second for the first 15 s, and every 2 s thereafter), and the connection period are changed to 40 s for the entire opening process (dead connections are still cut off by the 15 s read period).
- [x] Corrupted picture of interlaced Internet TV (1080i IPTV): Previously, the interlaced branch still stopped directly when encountering a damaged frame ("Interlaced video picture is damaged or the size changes"). Now it has the same strategy as progressive (display repair results/wait for key frames, size changes still stop; deinterlaced output is no longer counted repeatedly). Add test material `av-1080i25-60s.ts`(x264 interlaced TFF) with use cases `ts-flip-1pct-interlaced`;Test program added `deinterlace=1` options.

### Acceptance results (2026-10-18, native RTX 5070, single run)

complete matrix `tests/claude-network-buffer-48-20261017/results/matrix-claude-verify`(The same set of programs compiled with final changes): Passed on 19/19.

| use case | result | Second | use case | result | Second |
|---|---|---|---|---|---|
| selftest | Pass | 0.1 | live-outage-8s | Pass | 46.1 |
| local-ab (local direct reading consistent with session frame-by-frame/pixel hash) | Pass | 2.8 | stop-latency | Pass | 37.0 |
| local-engine (local files do not go into the session) | Pass | 12.2 | ts-flip-1pct-10min-decode | Pass | 11.2 |
| vod-fast | Pass | 22.3 | ts-drop-1pct-10min-decode | Pass | 11.2 |
| vod-slow (the server is slower than the code rate: pause buffering and explain the reason) | Pass | 45.4 | ts-loss-1pct-realtime | Pass | 200.4 |
| vod-big-4k-mkv (~70 Mbps 4K MKV, slow server) | Pass | 100.4 | live-restart | Pass | 65.3 |
| vod-stall | Pass | 50.4 | hls (single code rate / multiple code rates) | Pass | 1.0 |
| vod-outage-8s | Pass | 27.9 | rtsp (mediamtx only 1 reader session seen) | Pass | 25.1 |
| vod-reconnect-off | Pass | 10.1 | nas-slow-io (slow IO simulation) | Pass | 40.2 |
| subtitle-scan-nas | Pass | 18.2 | | | |

Interlaced damage supplementary testing `results/claude-interlaced`: `ts-flip-1pct-interlaced` Passed (deinterlaced output 2974 fields, 1363 corrupted frames tolerated, no errors and no reconnection),`ts-flip-1pct-10min-decode` and `local-ab` Passed the retest.

Real on-demand (user specifies "try any Twitch")`tests/claude-network-buffer-48-20261017/twitch`: Public Twitch replay (HLS) played in the engine for 69 s, first frame 5.3 s, 1 connection, 0 stutter 0 reconnects, server 6.4 MB/s / bitrate 0.74 MB/s, audio/video deviation p95 1 ms; Twitch clip (straight-link MP4) played out in 30 s, first frame 2.3 s, 1 connection, 0 stutter. The address with the signed token is only in the test process memory and is not written into commits, documentation or logs.

Unverified: User's own live broadcast/on-demand address (#48 original source), real NAS/SMB server (user has no server, simulated with slow IO and speed-limited server), AMD real card, long running time.
