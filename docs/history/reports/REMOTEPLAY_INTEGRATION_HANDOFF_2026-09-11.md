# Veyra PS5 Remote Play Integrated Handover

> Construction has continued and resulted in an executable native beta version. **The current results, Git nodes, evidence and remaining actual machine items are listed in [Final section of execution record](REMOTEPLAY_REPAIR_EXECUTION_2026-09-11.md#Final delivery status waiting for user-ps5-real machine connection) and [PS5 Acceptance Steps](REMOTEPLAY_PS5_ACCEPTANCE_2026-09-11.md) shall prevail. ** The following, especially Section 18, retains pre-repair facts and is not a current defect list.

> After the second audit, the user authorized the current Agent to continue construction, and the node status changed to [Repair Execution Record](REMOTEPLAY_REPAIR_EXECUTION_2026-09-11.md) maintain. Section 18 of this article retains pre-fix evidence and should not rely on the old defect list to conclude that the new code is still unfixed.

Date: 2026-09-11  
Current branch:`agent/remoteplay-integration`  
Code baseline:`0f78cc29f34365589bcd4757e7017236e3ac9cb1`  
Start of construction archive:`checkpoint/remoteplay-preintegration-2026-09-11`  
Chiaki fixed commits:`0e16950165f06e5c3291537c2eeba6e852be7120`

**2026-09-11 Second code audit revision: This working tree cannot be delivered as a usable streaming function. ** In addition to the flaws listed in the original handover, we have actually reproduced the H.264 configuration header causing the first frame to fail, and confirmed that the metadata callback was deleted by the migration process, the audio restart was discarded, and the size and build recurrence issues were confirmed. Read Section 18 Audit and Evidence first, then follow Section 17; the audio PTS revision of the old handover has been corrected. The following "passed" is only true within the respective test scope.

This article is the only handover entry for the subsequent construction of Remote Play.`docs/remoteplay/WORKLOG_CODE01.md` And the reports in the user-provided package are historical stage records.`NATIVE_GATE.md` The native status has been updated; "Windows native not executed" has expired, but passing native initialization does not mean that the video callback is running or the main program is connected.

## 1. Ultimate Goal

Plug PS5 Remote Play into existing products as Veyra’s fourth input source:

```text
PS5 / Chiaki transport
  -> compressed H.264/H.265 access units + Opus PCM + controller channel
  -> RemotePlaySource
  -> existing EnhanceGraph
  -> existing realtime scheduler
  -> existing VideoPresenter

RemotePlay PCM
  -> dedicated audio owner thread
  -> existing AudioRenderer / WASAPI
```

Must reuse existing `FrameSource -> EnhanceGraph -> FrameSink`, cannot be copied `EngineController::run()`, Enhancement Graph, Presenter, NR/SR/FG or reset logic. Remote Play is a real-time preview source and does not enter the video export path.

Complete status means that the user can pair or select a saved PS5 in the Win32 interface, connect to stream, see video, hear continuous audio, use controllers, stop/reconnect normally, and enable NR/SR/FG on the same Veyra enhancement chain. Only probe initialization is not completed.

## 2. Current conclusions

User provided `C:\Users\123\Desktop\Veyra_RemotePlay_Code_01` Not a shippable PS5 feature, but a set of acceptable quality protocol bridge prototypes. You can continue to use it, but you must first correct the data accuracy before connecting to the main program.

Established facts:

- Fixed chiaki-ng source code to actually compile and link under native Windows x64/MSVC.
- `ChiakiBackend` able to call truth `chiaki_lib_init()`, not a stub.
- The callback boundary, bounded compression queue, PCM queue, generation isolation and basic input verification have been implemented; the IDR request is only received in the queue and has not been forwarded from the source to the backend, so the recovery chain cannot be said to have run through.
- `RemotePlaySource.cpp` Already compiled and linked with Veyra's FFmpeg, source and sink libraries.
- The current code is not entered `EngineController` or `AppShell`, so users still cannot see the Remote Play entrance.
- There is no proof of physical PS5 connection, PS5 stream decoding, Remote Play audio playback, controllers, enhancements, OBS or latency verification. The second audit added a fault reproduction of local synthesized H.264 decoded by real FFmpeg, which does not pretend to be a PS5 actual test.

## 3. Verified evidence

### 3.1 Offline core

Current executable file:

```text
out/remoteplay/core-windows/veyra_remoteplay_core_tests.exe
```

The results of re-running before this handover:

```text
TOTAL 67 PASS 67 FAIL 0
```

Covered: input validation, Base64 Account ID, sequence number expansion, relative clocks, Annex-B classification, bounded video/PCM queues, IDR recovery, EAGAIN state machine, input defocus zeroing, and SessionInbox life cycle. It does not include full FFmpeg decoding, WASAPI, PS5 or GPU.

### 3.2 Windows native Chiaki core

Real build directory:

```text
out/remoteplay/native-fresh5
```

Actual environment:

```text
Generator: Ninja
Compiler: MSVC 19.44 / Visual Studio 2022 Build Tools
Build type: Release
Chiaki stage: C:/Users/123/Desktop/Veyra DLSS Video Player/out/remoteplay/chiaki-msvc-stage
Clean verification checkout: C:/veyra-deps/chiaki-source
Static dependency prefix: C:/veyra-deps/remoteplay-installed/x64-windows-static
```

Build completed in 248/248 steps.`Testing/Temporary/LastTest.log` Record:

```text
rp.native_core_initialization PASS
REAL_CHIAKI_CORE_INITIALIZED upstream_video_callback=1
PS5_CONNECTION_NOT_TESTED VIDEO_DECODE_NOT_TESTED WINDOWS_PLAYER_NOT_TESTED
```

Rerun directly before this handover `veyra_remoteplay_native_probe.exe`, the exit code is 0, and the output is the same. Normal PowerShell currently does not `ctest.exe` join in `PATH`;You need to use the absolute path of VS Developer PowerShell or CMake’s built-in tool. This is not a product failure.

Notice:`upstream_video_callback=1` yes `native_main.cpp:15` The fixed literal, **not the callback count**. The probe only calls `initializeChiaki()`, profile preset and handle idle initialization; no start session, registration/triggering video callback, pairing or input sending. The next Agent should change the copy to a sign that cannot be misinterpreted as a successful callback test.

### 3.3 Veyra source returns

`out/build/x64-release/veyra_source_tests.exe` The results of this rerun: 23 checks, 0 failures. It validates existing file sources and does not validate Remote Play real streams.

The main project has been compiled before `veyra_sources.lib` and `veyra_engine.lib`. old `veyra.exe` Link attempts only report because a running program occupies the target file `LNK1104`;The next Agent should use a completely new build directory and do not close the program the user is using.

## 4. Working tree and external dependencies

No code changes are currently committed:

```text
M  CMakeLists.txt
M  include/veyra/pipeline/FramePacket.h
?? docs/remoteplay/
?? include/veyra/remoteplay/
?? include/veyra/source/RemotePlaySource.h
?? scripts/remoteplay/
?? services/remoteplay-probe/
?? src/remoteplay/
?? src/source/RemotePlaySource.cpp
?? tests/remoteplay/
```

This handover will also be modified `docs/WORKLOG.md` and added this article. Do not reset, checkout, or rerun user packages `apply.py`;The code has been merged into the working tree, and running it again may overwrite the completed local repairs.

Native dependency location:

```text
clean chiaki-ng checkout:
  C:\veyra-deps\chiaki-source

Stages containing only censored MSVC compatible patches:
  C:\Users\123\Desktop\Veyra DLSS Video Player\out\remoteplay\chiaki-msvc-stage

Static dependency prefix:
  C:\veyra-deps\remoteplay-installed\x64-windows-static
```

Clean checkout: The current HEAD has been checked as a fixed commit, and the tracked status is empty. Do not submit the above dependency directories, builds, credentials, PS5 captures or logs to Git.

## 5. Current Code Responsibilities

| module | Location | Current responsibilities | Current status |
|---|---|---|---|
| Type and validation | `include/veyra/remoteplay/Types.h`, `src/remoteplay/Validation.cpp` | Host, Account ID, PIN, profile, PCM/video data structure | Pass offline |
| Annex-B | `src/remoteplay/AnnexB.cpp` | H.264/H.265 config/picture/IDR classification | Synthetic input passed; real code stream not tested |
| bounded ingress | `VideoIngress.cpp`, `SessionInbox.cpp` | Generation isolation, backlog recovery, IDR requests, PCM queues | Pass offline |
| Chiaki protocol bridge | `ChiakiBackend.cpp`, `ChiakiRegistration.cpp` | Session, Callback, Opus, Pairing, Control Input | Passed native initialization; not tested on PS5 |
| Veyra source adaptation | `RemotePlaySource.cpp` | AU -> FFmpeg AVFrame, PCM -> AudioPcmSource | Compilable; has the following correctness defects |
| main engine | `EngineController.cpp` | Existing file/capture/image enhancement and rendering | Remote Play Missed |
| UI | `apps/veyra/ui/AppShell.cpp` | Existing local media, capture, professional settings | Remote Play Missed |
| Credential storage | none | DPAPI profile | Not implemented |
| Discover/Awaken | none | LAN discovery / wakeup | Not implemented |
| handle | only `InputGate` | state gating | Device enumeration and polling are not implemented |

## 6. Correctness issues that must be solved first

These problems must be fixed before wiring the main program. Otherwise, real-machine joint debugging will disguise basic data errors as network, performance or PS5 problems. the following `P0.x` It is the original handover step number; the defect priority and recurrence status of this audit are unified in Section 18. These numbers cannot be regarded as "fixed".

### Added primary blocking: H.264 configuration header submission failed (audit R01, P1)

`read()` alone first `submitPacket(configBefore)`, the current FFmpeg H.264 decoder actually returns only SPS/PPS packets `AVERROR_INVALIDDATA` (`-1094995529`, stderr `no frame!`), source returns Error before the first AU is submitted. The audit uses locally generated legal 1280×720 H.264: two ingresses are delivered successfully,`read_status=2 frame=0`;The same SPS/PPS merged with the first AU `decoded=1`. 

It is necessary to establish a correct decoding input contract between config and AU, such as combining the configuration prefix and the first AU into a legal package, or setting extradata in the initialization process that has been verified by H.264/H.265 true decoding. You cannot simply swallow all INVALIDATA as success. The same applies when restoring/changing configurations. First add a source test that can reproduce the current first frame failure, and then fix the implementation.

### P0.1 PCM tail is permanently discarded

Location:`src/source/RemotePlaySource.cpp` of `pullAudio()`, about 320 lines.

Currently every time from `SessionInbox` take out the whole `PcmBlock`, copying only those frames that the caller still needs. If the output buffer is smaller than the block, the uncopied block tail is simply lost. must give `RemotePlaySource` Increase the current PCM block and frame offset cursor, for example:

```cpp
std::optional<remoteplay::PcmBlock> audioBlock_;
std::size_t audioOffsetFrames_ = 0;
```

A block must be completely consumed before the next one can be played. discontinuity comes not once `pull()` Splice across two time periods; return the current segment and let the AudioRenderer pull and re-anchor next time or explicitly reset.

### P0.2 Audio PTS and video PTS zero points are inconsistent

Location:`pullAudio()` About 329 lines.

video `RemotePlayClock::video()` Outputs 100ns PTS relative to common origin; audio is currently `commonOrigin100ns` The absolute value is added back again to get the steady-clock absolute time. The two timelines cannot be compared.

**Withdrawal of old handovers block by block `audioPts(firstSample, rate, arrival100ns)` suggestion. ** The third parameter of this function is fixed `audioStart`; Each block transmits the current arrival, and the arrival time increase and cumulative sample increase are added at the same time, and the timing is repeated. In the actual offline demonstration, the two blocks are 10ms apart and the number of samples increases by 480, but the calculation result increases by 20ms.

Each continuous audio segment is fixed with a starting anchor point: the common relative time of the arrival of the first block corresponds to the first sample sequence number, and only subsequent `(block.firstSample - firstBlockSample + cursor) / rate`. arrival is only used for first anchors, network breakpoints and diagnostics, and does not chase arrival jitter block by block. Since the arrival time is not the remote audio and video sampling time, the actual machine still needs to be calibrated/estimated to fix the relative offset; "shared steady-clock origin" itself does not prove physical synchronization. The sampling sequence number of the first block may be non-zero, and the segment starting sequence number must be saved at the same time during recovery.

### P0.3 decoder reconstruction will overwrite `decoderFrame_`

Location:`openDecoder()` Approximately lines 135-174.

Release first when encoding or size changes `codecContext_`, and then directly add the new `av_frame_alloc()` assigned to the old `decoderFrame_`. The old frame needs to be `av_frame_free(&decoderFrame_)`. Failed paths should also keep objects reconnectable.

### P0.4 first frame state never enters Streaming

Location:`read()` About lines 300-311.

Must be called after the first AVFrame is successfully delivered:

```cpp
inbox_->decodedFrameReady(sample.generation);
```

Only called on the first real decoded frame of the corresponding generation.`waitingForFirstFrame_` Should become this one-time gate, or be removed and replaced with an explicit state. Streaming cannot be marked in advance when compressed packets are received.

### P0.5 IDR request not sent back to PS5

`VideoIngress` IDR requests are set in response to packet loss, backlog, or configuration changes, but `RemotePlaySource` never consume `inbox_->takeIdrRequest(now)`. 

The session owner thread must periodically check and call `backend_.requestIdr()`. Fixed operation names and error codes are logged, unfiltered Chiaki raw text is not logged. The call must remain in the create `ChiakiBackend` of the same thread.

### P0.6 decoding output PTS mismatch

Location:`submitPacket()` / `drainDecoder()`, about lines 206-259.

Currently `sourceIndex` write `AVPacket::pts`,but `drainDecoder()` Unconditionally use the "current input package" `sourcePacket`. When there are B frames, decoder delay, EAGAIN drain or single packet multiple frames, the output may correspond to earlier packets.

Strictly bounded input timestamp/packet metadata tables should be maintained to `AVFrame::best_effort_timestamp` / `frame->pts` Check the corresponding input packet according to the real decoding contract, and set the consistent `pkt_timebase`. Fail explicitly when there is no match or process according to the defined estimation strategy, mark LocalEstimated, cannot silently apply the current package or refer to the reconstructed value as the true source PTS. The time of multi-frame output must have a verifiable source; the same timestamp cannot be directly copied into the same PTS for several frames. Clear timestamp history when flush, config change, stop, reconnect.

It is recommended not to use only `std::map<int64_t, FramePacket>`: There may be multiple frames with the same timestamp. Use a deque entry with an upper limit, including timestamp, basic packet and number of sent subframes; the upper limit is deeply bound to the decoder reorder, and an exception exceeding the limit triggers reset/IDR.

### P0.7 Opus sampling rate contract is too wide

Location:`src/remoteplay/ChiakiBackend.cpp` of `opusSettings()`, about 94 lines.

The existing WASAPI path is fixed at 48 kHz, but the backend accepts 8 kHz to 192 kHz. The current minimally safe implementation only accepts 1/2 channel and 48000 Hz; other rates fail explicitly. If there is evidence of a non-48 kHz device later, add libswresample, and do not assume that AudioRenderer will automatically resample.

### P0.8 stop and failure status need to be completely covered

The current correct order has been changed to:

```text
inbox.invalidate
  -> backend.stop / chiaki_session_stop + join + fini
  -> inbox.finishStop
```

This is just the order of the normal success paths, **The current failure path is incorrect**:`close()` throw away `backend_.stop()` After returning the value, unconditionally finishStop and clear the token; the old session may still exist when wrong-owner/join fails. The actual results of stop/join/fini must be confirmed, failures are left in an explicit fault state, and Idle must not be declared or new sessions started. After adding audio, controllers and pairing workers, stop input and audio owner first, and then destroy the source; inbox, decoder or credential storage must not be released before callback join. Successful close and connect should be cleared after failure. `request_.credentials`, cannot rely solely on final destruction.

## 7. CMake and build issues

root `CMakeLists.txt` Currently unconditional `RemotePlaySource.cpp` Integrated with remoteplay core `veyra_sources`,but `ChiakiBackend.cpp` Only added if all three undeclared variables are true:

```cmake
VEYRA_ENABLE_REMOTEPLAY
VEYRA_REMOTEPLAY_INCLUDE_DIR
VEYRA_REMOTEPLAY_LIBRARY
```

This is not a maintainable product configuration. The static library may be temporarily referenced by no one. `RemotePlaySource` While dangling symbols are hidden; the link will fail in the default configuration once the UI actually references it.

Must be declared explicitly:

```cmake
option(VEYRA_ENABLE_REMOTEPLAY "Enable PS5 Remote Play through pinned chiaki-ng" OFF)
set(VEYRA_REMOTEPLAY_CHIAKI_SOURCE_DIR "" CACHE PATH "...")
set(VEYRA_REMOTEPLAY_CHIAKI_VERIFY_DIR "" CACHE PATH "...")
```

Fetch/refinement when enabled `services/remoteplay-probe/NativeChiaki.cmake` of reality `add_subdirectory()` Connection method, direct link `chiaki-lib`;Do not copy the complete target definition of the probe to the main project as it is. The existing provenance check still needs to be fixed: the HEAD of clean verify checkout cannot prove the content of another stage, and the restricted file name change and reverse-apply checks cannot prove that there are no additional changes in the file. Stage HEAD, all diffs, index/worktree and recursive submodules must be checked. Don't invent a bypass that only has the include/lib path and cannot trace commits. Backend and backend should be excluded when closing.`RemotePlaySource`, Remote Play UI and corresponding tests, or provide a complete compile-time disabled implementation.

`scripts/build.ps1` The Remote Play parameter has not been passed yet. The above three native directories should be detected and CMake parameters appended when explicitly enabled. Do not write the machine path into `CMakePresets.json`. Native Ninja/MSVC was affected by code page 936 `/showIncludes` affect and generate missing `rules.ninja`;Build batch processing and execute it first `chcp 65001 >nul`, and use Windows native TEMP.

## 8. Main program wiring scheme

### 8.1 Request model

`EngineController::open(HWND, path, options)` Currently, the capture card is identified by the string prefix, which is not suitable for inserting the key. Add independent entrance:

```cpp
void openRemotePlay(
    HWND video,
    source::RemotePlayConnectDesc request,
    PlayerOptions options);
```

`PairingCredentials` is move-only, existing `post(std::function<void()>)` Requires closures to be copyable. Don't change the credential type to copyable just for convenience. Requests can be placed in `std::shared_ptr<RemotePlayConnectDesc>`, the closure copies the shared_ptr, and immediately moves it to the object that belongs only to this session after the worker obtains it, and clears it when it is closed. A more thorough solution is to make the task queue support move-only callable, but don't rewrite the entire dispatcher this time.

### 8.2 Unify run paths

Don't add a new one `runRemotePlay()` Copy about a thousand lines of playback loop. Converge source selection to internal `OpenRequest`/variant: 

```text
Local file/image request
Capture request
RemotePlay request
```

After completing source creation and open/connect, still use the same extent, ResolutionPlan, EnhanceGraph, LiveGpuScheduler, FrameFlowWindow and VideoPresenter. Remote Play needs to follow the same real-time admission/latest-deadline policy as physical capture, but source identity must be maintained `SourceKind::RemotePlay`, it cannot be disguised as a CaptureCard.

`gd.rgbInput`, `gd.yuy2Input` Must be set according to the actual decoded AVFrame format. The source code has been confirmed to be available `EnhanceGraph.cpp:818` Supports the upload path of YUV420P/YUVJ420P/NV12. Do not add another set of repeated color conversions. Pictured in `:663` will pass `resolveFrameColor` Reading the clear VUI can alleviate the problem of unresolved colors in the source; however, the current 720p BT.601 fallback error in the source will be transparently transmitted to the image by default in the VUI. It is necessary to output uniform and correct metadata and assumed tags in the source, and verify the rejection behavior of unknown formats/unsupported HDR.

The new independent decoding owner is a necessary link for real-time integration: Chiaki network callbacks are only delivered, and the CPU owner continues to decode in the compression reference order, and then passes the existing `LatestMailbox<owned AVFrame>` Or equivalent bounded candidates hand the decoded results to the sole GPU owner. Keeping the same engine/graph/presenter does not mean stringing the protocol, decoding and slow NR all in one thread. The FFmpeg job of the current source is `read()` within; if read is called directly after each enhancement, the 4 AU/100ms queue will repeatedly overflow and wait for IDR when the GPU is underspeed, which cannot be solved by expanding the queue.

### 8.3 Real-time scheduling and reset

Remote Play is applicable to the existing real-time preview rules: when the speed is continuous, the real PTS will be used to evenly skip expired enhancement opportunities, the audio will remain at one speed, and unbounded delays cannot be accumulated. Network packet loss, IDR recovery, codec config, resolution changes, reconnection and decoder flush must atomically reset SR/NR/FG/NVOF history.

At least add these reset cause logs:

```text
RemotePlayOpen
RemotePlayPacketGap
RemotePlayDecoderReset
RemotePlayReconnect
RemotePlayResolutionChange
```

If the existing enum does not allow expansion, map to the existing accurate semantics and mark the remote source in the log detail; do not write Seek.

## 9. Remote Play Audio

Remote Play PCM has been generated by Chiaki's Opus decoder callback and cannot save files. `AudioPipeline::open(path)`, nor should it cover the capture card DirectShow audio class.

Add Remote Play dedicated audio owner:

```text
wait until first real PCM block is available
  -> AudioRenderer::start()
  -> AudioRenderer::startAnchored(RemotePlayAudioSource)
  -> event-driven AudioRenderer::pumpOnce(...)
```

The specific implementation can be as `RemotePlayAudioSession`,hold `RemotePlayAudioSource`, `AudioRenderer`, stop token and thread. WASAPI objects are only created, pumped, reset and destroyed in the audio owner thread. The engine thread only publishes volume, pause, and diagnostic status.

Audio uses a common relative PTS as the media clock. Skip expired video opportunities when video processing slows down, can't stop PCM, drop PCM, or re-anchor frequently to chase 5-10 ms jitter. True network discontinuity, queue overflow or reconnect only allows a controlled reset/re-anchor. Put underrun, buffered ms, audio PTS, video PTS, A/V delta and reset times into the existing real-time state.

Lifecycle sequence: stop the Remote Play audio thread and shutdown endpoint, then stop/join the Chiaki session, and finally destroy the source. The audio thread cannot be allowed to continue calling after source is destroyed `pullAudio()`. 

## 10. Pairing, Credentials and UI

### 10.1 DPAPI profile

achieve independence `RemotePlayProfileStore`: 

- Profile metadata can save nickname, host, MAC, and the last used video profile.
- Account ID, registration key, session key use Windows DPAPI `CryptProtectData`, bind the current user.
- disk file written to `runtime::localDataDirectory()` Remote Play subdirectory under.
- Use atomic temporary files + rename, set reasonable ACL; parse length is strictly bounded.
- Decrypted buffer and temporary `PairingCredentials` Clear immediately after use.
- Writing to INI, command line, environment variables, logs, crash diagnostics, or UI text is prohibited.

### 10.2 Pairing process

`pairLocalPs5()` This is a synchronous ownership operation that can take up to 30 seconds and must be performed on a separate setup worker. The UI provides cancellation, request stop when exiting the window and wait for the worker to clean up. Cannot be called on the HWND thread.

The first page contains at least:

- Manual IP/Hostname.
- PSN Account ID, supports decimal or Base64 as accepted by the current validator.
- The 8-digit pairing code displayed by the PS5, leading zeros retained.
- Pair, cancel.
- List of saved hosts: connect, delete, re-pair.
- 720p/1080p, 30/60, H.264/H.265 and bitrate options.
- Connection status: Connecting, waiting for first frame, streaming, login PIN required, failure code.

Remote Play should be used as an independent entrance to the left rail of professional mode, and should not be inserted into the "capture card" pop-up window. In the daily mode, you can add the "PS5 streaming" command to the existing empty page, but the fine connection parameters are left in the professional mode.

### 10.3 Discovery and awakening

Complete the real connection of the manual IP first, and then connect to discovery/wakeup. Reuse the discovery and wakeup APIs of fixed chiaki-ng commit, and do not copy the chiaki-ng GUI/Qt page. The discovery result is a volatile network state and cannot directly override the persistent profile. Failure to wake up should not delete pairing credentials.

## 11. Handle

`InputGate` Only performs generation, focus and stale timeout gating, and is not responsible for discovering devices. It is necessary to add a new device service and map the Windows controller status to `remoteplay::ControllerState`, called in the session owner thread `backend_.submitController()`. 

Minimum behavior:

- When there is focus, the sample is sampled at a fixed frequency and sent without duplicates.
- A neutral status is sent immediately when the window is out of focus, the device is unplugged, stopped, or reconnected.
- Input threads cannot wait for GPU or network callbacks.
- When the connection generation changes, old input cannot enter the new session.
- First cover the commonly used buttons, dual joysticks, L2/R2, direction keys, Options/Create, PS, and touchpad clicks.

You can choose SDL or Windows native GameInput/XInput, but you can only introduce an explicit set of dependencies. If using SDL, document version, license, build and Release files; do not integrate the chiaki-ng GUI entirely into Veyra.

## 12. Recommended construction sequence

After passing each step, you can proceed to the next step. A single test should not exceed 300 seconds.

1. **Source layer correctness**: First fix H.264 config/AU first frame failure; then fix PCM cursor/common audio anchor point, metadata and decoding PTS, size/color, IDR/recovery, first frame status, 48 kHz/audio segment restart and cleanup failure according to Section 18.
2. **Source layer testing**: Write independent regression for each of the above defects; add real FFmpeg config + AU decoding fixture to verify the output frame number, PTS, flush and size changes.
3. **Production CMake**: explicit option, fixed upstream validation, main project link real `chiaki-lib`,renew `scripts/build.ps1`, Remote Play OFF/ON Both new builds pass.
4. **Engine wiring**: Add a new secure remote open request to reuse the same run loop, enhanced graph, real-time scheduling, reset and diagnosis.
5. **Audio**: Dedicated owner thread + AudioRenderer, common PTS, stop/reconnect complete life cycle.
6. **DPAPI and Pairing UI**: Background pairing, cancel, save host, connect/delete/reconfigure.
7. **Discovery, Wake and Handle**: Added after manual IP baseline is passed; background owner must be able to receive login PIN, IDR, control input and cannot wait for GPU. Currently the source does not expose these control entries.
8. **Offline total regression**: Remote Play tests, source tests, engine tests, UI smoke,`scripts/gates/delivery.ps1`. 
9. **PS5 actual machine acceptance**: video, audio, controller, disconnection recovery, pause/stop, NR/SR/FG, OBS, window adjustment and delay.
10. **License and Submission**: Supplement notices, exact source/build recipe, scan Git without credentials/dependencies/binaries; push or release only after explicit authorization from the user.

Don't write the complete UI first and then go back to fix the PTS, and don't connect the hardware decoding first. The first real machine baseline is decoded using the current software to first prove that the protocol, timing and life cycle are correct; after the baseline is stable, we can then evaluate whether D3D12VA zero copy is worth doing.

## 13. Build command

### 13.1 Offline core

In x64 Developer PowerShell with MSVC configured:

```powershell
powershell.exe -NoProfile -File scripts/remoteplay/test-core.ps1 `
  -Root . `
  -BuildDirectory out/remoteplay/core-handoff `
  -Configuration Release
```

### 13.2 Native Chiaki probe

If the existing stage already exists, do not delete or overwrite it. The script will verify the patch:

```powershell
powershell.exe -NoProfile -File scripts/remoteplay/build-native.ps1 `
  -Root . `
  -ChiakiCheckout C:/veyra-deps/chiaki-source `
  -StageDirectory "C:/Users/123/Desktop/Veyra DLSS Video Player/out/remoteplay/chiaki-msvc-stage" `
  -BuildDirectory out/remoteplay/native-handoff `
  -PrefixPath C:/veyra-deps/remoteplay-installed/x64-windows-static `
  -ProtocPath C:/veyra-deps/remoteplay-installed/x64-windows/tools/protobuf/protoc.exe `
  -PkgConfigPath C:/veyra-deps/vcpkg/downloads/tools/msys2/3e71d1f8e22ab23f/mingw64/bin/pkg-config.exe
```

The last two items were missed in the previous version and can be reproduced in the new configuration directory of the same machine. `Could not find protoc`(exit 1); cannot be relied upon `native-fresh5` old cache. The above path comes from the CMakeCache of the success directory. You need to locate the actual tools when changing machines. The secondary audit only reproduced the failure of the old command, without re-executing the complete 248-step build of this revised command.

### 13.3 Main project

Users may still be running old `out/build/x64-release/veyra.exe`. Use new directory:

```powershell
powershell.exe -NoProfile -File scripts/build.ps1 `
  -Root "C:/Users/123/Desktop/Veyra DLSS Video Player" `
  -Preset x64-release `
  -BuildDirectory "C:/Users/123/Desktop/Veyra DLSS Video Player/out/build/remoteplay-main-fresh"
```

After completing the production CMake wiring, the command must be executed in Remote Play ON and OFF modes respectively. The specific parameters of the ON mode should be changed from the updated `scripts/build.ps1` Generate, do not handwrite non-auditable `.lib` bypass.

## 14. Acceptance Matrix

| project | current | Completion standards |
|---|---|---|
| Offline core | PASS 67/67 | After the new return is added, it is still all green |
| Native Chiaki init | PASS | Fixed commit, real library, clean source reproduction |
| Production OFF build | No stable configuration has been formed | New directory construction and original gate passing |
| Production ON build | Not completed | `veyra.exe` Link to real chiaki-lib |
| FFmpeg synthesizes true AU decoding | Audit failure: split H.264 first frame, rearrange PTS | After repair, H.264/H.265 fixture frame number and PTS are correct; PS5 input is individually accepted |
| Pairing | Not executed | Background pairing, cancellation, DPAPI save successfully |
| PS5 video | Not executed | Continuous pictures, real resolution/frame rate, recoverable after disconnection |
| PS5 audio | Not executed | 48 kHz continuous, no PCM tail loss, A/V maintained sync |
| Controller | Not executed | Commonly used inputs, out of focus/reset to zero by plugging and unplugging, no stuck input |
| EnhanceGraph | Not executed | NR/SR/FG reuse the same image and the reset is correct |
| OBS/window/fullscreen | Not executed | Windows Graphics Capture is visible and the adjustment window is stable |
| Latency | Not executed | Queuing, decoding, enhancement, rendering and total software delay after callback are respectively measured; PS5 rendering/encoding/network and screen scanning are clearly not measured if there is no evidence. The callback time cannot be passed off as the source time. |
| License/package | Not completed | AGPL corresponds to complete source code, notices, dependency list and package scanning |

## 15. Licensing and Security Boundaries

The license for chiaki-ng fixed commits is `AGPL-3.0-only`, with OpenSSL exception. Veyra's current root license is GPLv3. When linking Chiaki into a released Veyra package, you can't just keep the current GPL files and claim to have met the requirements; the release needs to fulfill the terms of the AGPL applicable to the combined program, providing the complete corresponding source code used to build the binary, Veyra modifications, Chiaki fixed source code/patches, build scripts, and license/exception text. Accurate attribution should be added before publishing `THIRD_PARTY_NOTICES.md`, and the entire distribution method is confirmed by the project maintainer.

Allowing reference or calling chiaki-ng's protocol library does not mean that its Qt GUI can be mechanically copied. If any upstream implementation is copied, the copyright, source path, and modification records are retained. Call upstream first `chiaki-lib` API, and independently implement the Veyra UI/engine adapter.

Strictly prohibited:

- submit `C:\veyra-deps`, stages, static dependencies, caches in build directories or user-provided packages.
- Submit Account ID, registration key, session key, pairing code, PS5 MAC, packet capture or key log.
- Directly forward Chiaki original logs or hexdump; the current backend deliberately only counts warning/error.
- Mix NVIDIA SDK, runtime, models or other native binaries into Remote Play source code submissions.
- Push, create a Release, or upload any binary without explicit authorization from the user.

## 16. Confrontation Checklist

The next Agent must ask questions and give evidence every time before claiming completion:

- Is the initialization passed mistakenly said that the PS5 is connected?
- Is the receipt of a compressed packet mistakenly stated as a decoded frame being displayed?
- `SourceReadStatus::Frame` Does it really come with valid AVFrame, real PTS and correct pixel format?
- Are you throwing away expired video opportunities when dealing with underclocking, rather than piling up lag, stalled audio, or missing PCM?
- Is it possible for old callbacks, audio and controllers to enter the new generation when disconnected/reconnected?
- Is the UI waiting 30 seconds for synchronized pairing?
- Does the run directory have unaudited files loaded due to DLL/dependency search order?
- Does the Git diff include credentials, upstream checkout, SDK, DLL, LIB, PDB, logs, or frame grabs?
- Is the source code corresponding to AGPL exactly the same as the released binary?

Maintain any item without evidence `NOT_RUN` or `INCOMPLETE`, must not be replaced by "should be available".

## 17. The only next step

Only do the source layer correctness repair and corresponding testing in Sections 6 and 18. First write the real H.264 config/AU test that will currently fail, and then fix the first frame; do not connect to the UI first. Completion threshold:

1. Configuration and real AU decodable, H.264/H.265 and newer configurations have independent evidence.
2. PCM pulls in any block without losing samples; fixed anchor point plus sample offset, no mixing of continuous segments, overflows and restarts.
3. Decoded actual size/color consistent with source/graph contract; reconstructed without frame leaks.
4. The first real decoded frame enters Streaming; the IDR is indeed forwarded, and decoding recoverable errors do not directly terminate the entire player.
5. Decoder delay/rearrangement will not mismatch PTS, the real frame number is fully expanded; without source time, the native estimate is marked.
6. The 48 kHz contract and audio in the same format are restarted correctly; if the stop fails, it must not be pretended to have been stopped, and the credentials are cleared in time.
7. core, new source tests, existing 23 file source regressions passed; fault recurrence logs cannot be counted as successful tests.

After completion, append the command, exit code, log path, and hardware items that have not yet been executed to `docs/WORKLOG.md`, and then enter the production CMake wiring.

## 18. 2026-09-11 Second code audit (user’s request is handed over to other Agents for repair)

### 18.1 Review Scope, Code Sources and Conclusions

This round of review comes from an archive of users requesting a port of Remote Play `0f78cc29` Cover all working tree increments: root CMake,`FramePacket.h`, all Remote Play header/cpp,`RemotePlaySource`, independent probe, 67 core tests, build scripts and MSVC patches, and check the user's Code 01 original package, fixed Chiaki upstream and existing EnhanceGraph/AudioRenderer interface. This is a re-review of this Agent. There is no second Reviewer, and it is impossible to confirm which model the platform has routed to based on the screenshots.

After comparing the text with UTF-8 unified line breaks, the core headers, Validation/Timeline/Ingress/Registration and CoreTests of the original package have not been substantially rewritten; they have been substantially rewritten during the transplant. `ChiakiBackend.cpp`, native build/probe, new `RemotePlaySource`, root CMake wiring, SourceKind and MSVC patches. The byte-by-byte initial comparison also includes the CRLF difference as changed, so the `origin-comparison-normalized.json` shall prevail. original package `prepare_chiaki.py`, `chiaki_metadata_patch.json` and `PatchToolsTests.py` It is an error for documents to still reference them without entering the current working tree.

**Conclusion: The basic modules can be retained; this batch of code cannot be directly connected to the UI and then delivered. ** The problems focus on the real data adaptation layer, the removal of the original package metadata contract and the misreading of documentation/test coverage. The following distinguishes the risks of actual failure, static confirmation, and triggering after wiring; do not describe the UI/controller that has not yet been implemented as "badly written."

### 18.2 Defect List and Repair Requirements

| serial number | priority | Location (line number at the time of audit) | Confirmed issues and triggers | The action of the next Agent |
| --- | --- | --- | --- | --- |
| R01 | P1 | `RemotePlaySource.cpp:296` | Independent send of configuration header leads to legal H.264 first frame Error; real FFmpeg has reproduced it | Clarify the config/AU input contract, first frame/configuration updates are all photo decoding returns; see Section 6 |
| R02 | P1 | `RemotePlaySource.cpp:320–346` | The tail of the PCM block is permanently discarded; 480 frames are pulled twice and only 100 frames are obtained. | Save block/cursor, the total samples of any legal pull granularity are consistent |
| R03 | P1 | `RemotePlaySource.cpp:329`, `Timeline.cpp:44` | source outputs absolute PTS; the old handover's "current arrival + accumulated samples" scheme will double time again | Fixed audio segment anchor point + sample offset; handles non-zero first samples and breakpoints, and does not mix time periods |
| R04 | P1 | `RemotePlaySource.cpp:206–227` | The decoded output always matches the current input packet; all 10 B-frame sample outputs have mismatched PTS; the multi-frame annotation is the same as the actual PTS, and the PTS is also inconsistent. | Bounded metadata matching and real send/receive adapter; cannot replace source test with standalone FakeCodec test |
| R05 | P1 | `ChiakiBackend.cpp:77–91,152` | The original package metadata callback is replaced by a normal callback, wireFrameIndex is forever missing, and width/height uses the requested value to pretend to be the actual value. | Restore censored metadata channels, or implement and prove equivalent restricted schemes; do not apply the entire package to overwrite revisions |
| R06 | P1 | `RemotePlaySource.cpp:282,286,219` | openDecoder is no longer called after decoderReady; reset only flushes. SourceInfo/Resize/graph contract not updated for actual size change; observed info.width=1920 and AVFrame.width=1280 | First frame creates the image according to the actual frame, and configures/sizes changes to trigger atomic reconstruction; reject mismatches first to prevent YUV upload from using wrong buffer/stride |
| R07 | P1 | `RemotePlaySource.cpp:275–302` | No consumption of takeIdrRequest; recoverable decode error although requireKeyframe returns terminating Error | The owner periodically forwards the IDR to distinguish between Waiting and fatal errors during recovery; the real error code, throttling, cancellation/recovery timeout must be observable |
| R08 | P1 | `ChiakiBackend.cpp:94–97`, `VideoIngress.cpp:111–112` | In the same format, Opus settings will reset the sampleIndex to zero, and the nextSample of AudioIngress will still be the old value; the discontinuity mark will also be rejected out of order, and the sound will be muted until the count catches up. | Use explicit audio segment/generation restart or continuous counting contracts; cannot accept old data just based on arbitrary out-of-order block discontinuity |
| R09 | P1 | `RemotePlaySource.cpp:353–358,89–95` | The return value of stop is discarded. If the join is not confirmed, it will be marked as Idle and the token will be lost. Subsequent reconnection fails and the old session may be isolated and leaked. | Separate state machines are built for success and failure cleanup; wrong-owner/join/ startup failure is injected into the test, and failure is not reconnected. |
| R10 | P1 (wiring threshold) | root `CMakeLists.txt:412–441` | The source is unconditionally compiled by default, but its backend is conditionally defined; static libraries can hide unresolved symbols when no one references them; ON has no formal options/dependency closures | Production OFF/ON New build, ON executable file real reference/link source, complete dependence on target and build parameters |
| R11 | P2 | `RemotePlaySource.cpp:168` | When the decoder is actually reconstructed, it overwrites the old AVFrame pointer and is not free; the reconstruction defect of the current read also partially covers it | RAII/release first; add repeated reconstruction/allocation failure regression after fixing R06 |
| R12 | P2 | `RemotePlaySource.cpp:262–311` | The real frame is successfully delivered and decodedFrameReady is still not called; the observation Frame returns and the status is still WaitingFirstFrame | The status of the two delivery paths is updated uniformly, and the generation is consistent. Failure/recovery cannot resurrect old frames. |
| R13 | P2 | `RemotePlaySource.cpp:110,219` | 720p fallback incorrectly sets BT.601; source does not parse VUI. Clarify that VUI will be parsed again by existing graphs, which is still wrong by default. | HD SDR fallback BT.709; reuse color analysis and keep assumed; specify VUI/default VUI for each test, do not repeat color conversion |
| R14 | P2 | `RemotePlaySource.cpp:292–294`, `VideoIngress.cpp:59` | The 16-bit expansion result of the queue is not passed to the source; the source directly uses the original 16-digit number, and PTS unknown after 65535→0 | Pass the extension serial number to the source and use it uniformly; the current ordinary callback does not have a wire index. This is a potential problem that will inevitably be exposed after restoring R05. It has been proven that the current PS5 freezes every 18 minutes. |
| R15 | P2 | `ChiakiBackend.cpp:94–108`, `RemotePlayAudioSource::pull` | Opus accepts multiple rates, and the AudioRenderer/tail PTS is hard-coded to 48000; the effective 24k, etc. will be interpreted as 48k | The current range explicitly requires 48k and the outgoing fails; or add resampling of the real test and play in 48k without silence |
| R16 | P2 | `RemotePlaySource.cpp:72–77,348–364` | Manually copy the credentials to request_, successful close and partial connection failure will not be cleared until the next connect/final destruction | Limit the credential owner and survival time, and clear temporary/session copies in time; no real credentials have been found to be submitted. |
| R17 | P2 | `NativeChiaki.cmake:10–32`, `build-native.ps1:43–48` | The stage verification only looks at the file name/patch and can be applied in reverse, without checking the complete content; directly CMake does not check the stage HEAD, index/submodule closed loop | Tighten source code build traceability, not restore NVIDIA DLL loading hash lock; the full text of the current stage difference is consistent with the review patch, and there is no evidence that abnormal changes have been mixed in |
| R18 | P2 | Section 13 Old Orders,`NATIVE_GATE.md`, `SOURCES_CODE01.md`, `dependency-lock.json` | The old command lacks protoc (configuration failure has been reproduced), and the document reference does not exist in the metadata script; the fixed output of the probe is easily misread as callback verification | The handover/document entry has been revised in this round; the native probe copywriting, build dependency discovery and corresponding test/machine-readable status will be revised in the future. |

R02/R03/R04/R06/R07/R11/R12/R14/R16 are mainly located in the sources added during migration; R05 is a substantial degradation of the original package backend. The basic behavior of R08/R15 already exists in the original package. The transplanter still needs to be responsible for making corrections before connecting to the AudioRenderer, and cannot just release it as "written by another AI".

R06 must be resolved before connecting to graph: the existing YUV branch will be `srcW_/srcH_` Allocate/sample, while source may return an AVFrame of another size. Only the size contract mismatch is reproduced here, no GPU out-of-bounds test is run, and no crash is claimed.

The ordinary callback of R05 only carries data, frames_lost and reference_recovered, but does not carry the real frame number and actual profile. The current fallbackSourceIndex only increments according to the consumed AU, not the remote frame number; FramePacket.sequence is only the decoded output number. The local nominal cadence PTS cannot be used as the remote native PTS or end-to-end delay basis.`TimestampProvenance::LocalEstimated` It exists in the clock type, but source does not transmit this source information to product diagnosis, and must be retained later.

### 18.3 Unfinished architectural work cannot be confused with fixed defects

- There is still no Remote Play entry for the production engine and UI; the playback loop of existing files/captures has not been changed this round. This batch of transplants was not found to modify the already completed underspeed audio strategy.
- It is necessary to decouple the continuous decoding of the compressed stream from the GPU slow task and reuse the existing reference frame mailbox/limited candidate.`PacketPump` and `LatestMailbox` There are already single tests, but the actual source does not use them.`ready_` There is also no explicit capacity/time budget. This cannot be used to claim that normal FFmpeg will produce infinite frames; testable upper bounds and cancellation points should be established.
- Remote Play audio owner, DPAPI, asynchronous pairing/unpairing, discovery/wakeup, controller polling, and public login PIN/control message entries are all missed.`SessionInbox` Does not replace the owner thread,`InputGate` Not a substitute for equipment service.
- Keep the complete source error cause, frame provenance, queue/clock statistics; timeout, source interruption, and GPU underspeed need to be reported separately. Timing after callback cannot be named PS5→Total Screen Delay.
- The Windows allocation/free, error branch of the MSVC VLA patch was statically reviewed; no evidence was found that warranted immediate retraction. Its modifications include size checking and error handling, and it cannot be claimed that all network behaviors are equivalent simply as "compilation compatibility"; the RUDP/penetration/pairing/OOM branches have not been implemented in real machines. The current task is to do LAN first, and these files cannot be compiled and made available for public network streaming.

### 18.4 Actual orders, results and reproducible evidence of this round

Evidence catalog:`logs/remoteplay-audit-20260911/`. Temporary observation procedures and synthetic samples:`out/remoteplay/audit-20260911/`(all gitignored). The program only changes the access control of RemotePlaySource in the isolation shadow header to public to inject it into the inbox; **The actual compilation is the currently unchanged one. `src/source/RemotePlaySource.cpp`**, linking against native real FFmpeg DLLs, Veyra base and existing real Chiaki/core static libraries. No fake backend initialization/connection success, no network connections, WASAPI or GPU operations.

```powershell
# Create diagnostic compile parameters and two natively synthesized H.264 samples; each ffmpeg process has a 60 second cap
python out/remoteplay/audit-20260911/prepare.py
# MSVC x64 /MT; load vcvars64, codepage65001 in build.cmd
cmd.exe /d /c out\remoteplay\audit-20260911\build.cmd
# Locate the existing FFmpeg DLL for this diagnostic process, no file copy/replacement
$env:PATH='C:\veyra-deps\installed\x64-windows\bin;'+$env:PATH
& scripts/run-short-test.ps1 `
  -Exe out/remoteplay/audit-20260911/audit.exe `
  -Arguments @('out/remoteplay/audit-20260911/single','out/remoteplay/audit-20260911/reorder.h264') `
  -TimeoutSeconds 30 -LogPrefix logs/remoteplay-audit-20260911/observations2
```

Observer exit 0 only means that the results have been collected, not the product PASS.`build.log/build2.log` Log two diagnostic compilations;`observations.stdout.log` It is the first output,`observations2.stdout.log` Supplementary color analysis and real frame status comparison; both times are retained. Representative results:

```text
PCM supplied=480 pulled=100 first_pts_ms=1.36365e+08 expected_relative_ms=30
HANDOFF_AUDIO_RECIPE first=300000 next=500000 expected_step=100000
AUDIO_SAME_FORMAT_RESTART accepted=0 rejected=1
WIRE_WRAP before_known=1 after_known=0
avcodec_send_packet failed code=-1094995529
SPLIT_H264 config_accepted=1 au_accepted=1 read_status=2 frame=0 session_state=2
COMBINED_H264 ok=1 decoded=1 ... resolved_matrix=2 info_width=1920 decoded_width=1280
REAL_FRAME_STATE read_status=0 frame=1 session_state=2 streaming_enum=3
REORDER input=12 output_before_eof=10 wrong_pts=10
```

here `REORDER` EOF drain was not sent intentionally, so the two frames that were not output were not extra "lost tails"; the error was that the 10 frames that had been output were all covered with the PTS of another packet. AVs for color enums are different from Veyra numbers and must be interpreted by type;`resolved_matrix=2` Veyra expressed BT.709, which proves that the image can be read clearly VUI, and color errors cannot be judged just by looking at the different raw values.

Rerun existing tests (all passed `scripts/run-short-test.ps1`, 30 seconds upper limit per process):

| Exe | LogPrefix | actual results | scope |
| --- | --- | --- | --- |
| `out/remoteplay/core-windows/veyra_remoteplay_core_tests.exe` | `logs/remoteplay-audit-20260911/core` | exit0, 67/67 | Basic module, does not contain real source adapter |
| `out/remoteplay/native-fresh5/veyra_remoteplay_native_probe.exe` | `logs/remoteplay-audit-20260911/native` | exit0, initialization successful | Do not perform pairing/video callback/session |
| `out/build/x64-release/veyra_source_tests.exe` | `logs/remoteplay-audit-20260911/source` | exit0, 23 checks/0 failures | Existing file source, Remote Play is not covered |

Build Reproduction: Execution Isolation `out/remoteplay/audit-20260911/configure.cmd`(vcvars64+UTF-8+Windows TEMP, create a new native-doc-repro directory from the old parameter group in Section 13), CMake exit1,`Could not find protoc`,log `configure-from-handoff.log`. This proves that the old handover command is incomplete and does not overturn the previous record of successful directory real build/initialization. The ProtocPath/PkgConfigPath of the revised command is taken from the successful cache and is yet to be fully reproduced by the next execution.

Source code evidence:`origin-comparison-normalized.json` Save a list of text differences from the user's original package;`reviewed-files-sha256.json` Save file hashes within the scope of review;`stage-current.patch` Text consistency comparison with project MSVC patch is True, stage submodule status version matches. Do not commit these log, binary or native dependencies to Git.

### 18.5 This round of updates and unfinished items

This round only corrects the handover, document entry/native guide/source record and WORKLOG, and creates an audit tool in the ignored directory. There is no product repair, SDK/runtime modification, user program shutdown, PS5 connection, commit, push or release. There is no new complete Veyra build/delivery/GPU test; the next one must re-build and verify with the new code after repair, and cannot be released with the exit0 or old 67 results of this fault observation program.

API check reference: [FFmpeg send/receive official contract](https://ffmpeg.org/doxygen/trunk/group__lavc__encdec.html), [Fixed version Chiaki decoder](https://github.com/streetpea/chiaki-ng/blob/0e16950165f06e5c3291537c2eeba6e852be7120/lib/src/ffmpegdecoder.c),[Fixed version video receiver](https://github.com/streetpea/chiaki-ng/blob/0e16950165f06e5c3291537c2eeba6e852be7120/lib/src/videoreceiver.c). Source code location uses a local clean checkout of the same submission; the simplified decoding processing of the upstream player does not constitute proof of correctness beyond the copying license.
