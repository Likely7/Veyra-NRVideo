# Remote Play fixes and product integration execution records

After the second audit, the user authorizes the Agent to continue repairing and completing product integration, and requires the local Git of the large node to archive and update documents. Remote publishing is not authorized for this round. The original problem, architecture, dependencies and acceptance boundaries are found in [Handover Section 18](REMOTEPLAY_INTEGRATION_HANDOFF_2026-09-11.md#18-2026-09-11-Second code audit user request is handed over to other-agent-for repair). 

## Archive and current node

- Archive before repair `bf21bef`,Label `checkpoint/remoteplay-audited-2026-09-11`. Keep the original code and audit, and do not pretend to be a usable version.
- current branch `agent/remoteplay-integration`. 
- Node 1: Source layer first frame/PCM/time stamp closed loop. The following modifications and targeted verifications have been completed, but the main program has not yet been accepted.

## Node one has been implemented

1. The H.264 configuration prefix is merged with the first AU and sent to FFmpeg to prevent input containing only SPS/PPS from terminating the first frame.
2. Assign an independent ID to the submitted package, and the decoded output returns the bounded metadata table according to AVFrame PTS; the current input package is no longer included. Unknown/duplicate output IDs explicitly fail and trigger recovery without forging extra frame time.
3. PCM saves the block/cursor and fixes the relative starting point of the audio segment + the sample difference; the continuous playback speed does not change when reaching the jitter, and the breakpoints do not mix into the same pull.
4. The first frame is delivered to Streaming; the actual color and size are parsed, SourceInfo/Resize is updated, and the 720p fallback is changed to BT.709; the old decoder frame is released and rebuilt.
5. The source owner path consumes the IDR request and sends it to the backend; if the decode fails, flush, request the key frame and return to Waiting. Still need to make up for the simulated backend failure/recovery timeout test.
6. The 16-bit wire serial number enters the source through the expander (the metadata has not been restored by ordinary callback, and this cannot be counted as actual machine verification).
7. Opus settings maintain the sample serial number within the session and will not reset it to zero due to headers of the same format; the 48k limit is clarified. close checks the stop result. If it fails, it will not mark Idle and refuses to reconnect. Clear the request credentials in a timely manner. The above-mentioned abnormal backend branch only has static checking and compilation, and regression needs to be injected.

## Actual verification

Log directory `logs/remoteplay-audit-20260911/`, add `tests/remoteplay/SourceTests.cpp` Access the real source through the friend test entrance, compile independent implementation, no shadow header is used, and the production implementation is not copied.

- `native-source-build.log`: Configure and build the 254 target from a new directory, and the /WX upgrade failed at the end due to the conversion warning of the FFmpeg header. Only mark the third-party include as SYSTEM and retain your own code/WX;`native-source-build2.log`Subsequent configuration/compilation/linking is successful.
- Full build entry: ignore directory `out/remoteplay/audit-20260911/build-native-source.cmd`, vcvars64+UTF8+Windows TEMP, CMake directory `native-source-repair`;Pass fixed stage/verify, PrefixPath, PROTOC, PKG_CONFIG_EXECUTABLE,`VEYRA_RP_FFMPEG_ROOT=C:/veyra-deps/installed/x64-windows`. Build real Chiaki adapter/native probe/core/source targets.
- New source target output `REMOTEPLAY_SOURCE_REGRESSIONS_PASS`, `source-fixed.stdout.log`: PCM 480/480, relative PTS 30ms, subsequent jitter arrival still advances by sample, breakpoint segmentation; split config first frame Frame/Streaming; SourceInfo1920 → real 1280; rearrange 10 frames mismatch 0.
- Newly compiled core 67/67, native initialization exit0:`core-fixed/native-fixed.stdout.log`. 
- All runs are `scripts/run-short-test.ps1`, 30 second upper limit; local synthesized material ffmpeg has an upper limit of 60 seconds each time.`scripts/remoteplay/make-source-fixtures.py --output <ignored-directory>` Generate reproducible fixtures without submitting media.
- The first diagnostic compilation of this round failed due to misuse of the old shadow header, but succeeded after regeneration; another short-term source code editor mistakenly put the connect guard into destructor, which was discovered and corrected when reading back before building. These statuses are not used as evidence of passing.
- When temporarily saving a baseline `git diff --cached --check` It was discovered that Markdown's hard line breaks and patch context blanks were not tracked before; previously `git diff --check` Untracked files are not overwritten and old format conclusions should be understood accordingly. The patch context blank cannot be deleted, otherwise the patch will be changed. The current source code diff check passes.

## The follow-up must continue and is not considered complete.

1. Restore the real metadata channel and verify the 16-bit wraparound and actual profile; improve the stage full text/index/sub-module verification.
2. H.265, configuration switching, bad packet → IDR, stop failure, audio restart in the same format/non-48k, PCM random granularity, etc. will be returned. All 18 acceptance points at the source level have not been completed.
3. Officially produce CMake OFF/ON closed loop, decouple the decoding owner from the GPU, and reuse the same EngineController/run/graph/presenter.
4. Independent audio owner, DPAPI, pairing/cancellation/PIN, Win32 entry, handle, discovery/wakeup.
5. Complete Veyra build/delivery, PS5 actual sound/picture/input/enhancement/reconnection and delayed acceptance.

There is no user player closed, capture card occupied, PS5 connected, NVIDIA runtime or full product testing performed. The node 1 test only proves the above-mentioned real FFmpeg and offline behavior, but does not prove that streaming is available. Section 18 of the original handover is the defect ledger before repair, and the current implementation status is updated with the node evidence in this article.

## Node 2: Real metadata, shared product entrance and independent owner (code and offline acceptance have been completed)

The code has been accessed and the `out/remoteplay/product-repair` Link complete `veyra.exe`;Still awaiting final UI/delivery inspection and user PS5 acceptance.

- `0002-chiaki-video-metadata.patch` Generated from user Code01 change description, checked by fixed upstream corresponding context; backend uses real wire frame index / profile size. Compilation fails without this extension. The original MSVC patch is retained.
- `verify-chiaki-stage.py` Use the isolated temporary Git index to rebuild the expected tree from pin+two patches and compare the actual complete content; check clean checkout, stage HEAD/index, recursive submodules and additional source code.`stage-rejection-test.log` Actual proof: Adding an additional change to the same permission file will be rejected and passed after restoration. User dependent changes are not covered.
- `cmake/VeyraRemotePlay.cmake` Build for product and native probe sharing; root `VEYRA_ENABLE_REMOTEPLAY` There is explicit OFF/ON, OFF does not encode source/backend; ON encodes from fixed source code `chiaki-lib`, it is no longer required to fill in the LIB manually.
- `RemotePlaySessionSource` The network + FFmpeg owner continues to decode, and the mailbox with a capacity only covers the decoded pictures and propagates historical breakpoints. The GPU continues to use the same `EngineController::run` / `EnhanceGraph` /Presenter/LiveGpuScheduler. The actual size resource is created after the first decoding, and the size changes are drained and the image is reconstructed.
- Independent PCM feeder consumption source, relative audio PTS promotion; multiplexing `CaptureAudioSession` Compensation for generic PCM/WASAPI owner and software rendering, without creating DirectShow audio devices or duplicating players. The stop sequence is feeder join → WASAPI stop/join → Chiaki stop/join → decoder cleanup.
- `ProfileStore` Use the current Windows user DPAPI to encrypt the complete profile, verify the version and length, and replace temporary files in the same directory atomically after being placed on disk; no clear text credentials, command lines or logs are written. A single saved profile is located in localDataDirectory `remoteplay-profile.dat`. 
- `RemotePlayPanel` Provides hand-filled address, LAN lookup, Account ID, pairing code, 720p/1080p ×30/60, H264/H265 SDR, pairing/cancel/connect/wakeup/login PIN. The working thread does not operate HWND, and the timer receives the result; closing the panel does not stop the connected stream.
- SDL3 3.4.14 is statically built via native vcpkg, for handles only. Win32 UI owner is independent of GPU polling; out-of-focus output is neutral, and network owner is zeroed for input that has not been updated for more than 100ms. Mapping basic buttons/dual joysticks/dual triggers/PS/touchpad clicks; touchpad coordinates, gyroscopes, microphones, adaptive triggers/vibration feedback are not implemented.
- This new code, two patches and SDL/Chiaki notices are all source code/text; no SDK/DLL/LIB/credentials are entered into Git. The SDL source and installation products are still in dependency directories outside the project. For the first time, the vcpkg command refused single-package installation due to the root directory manifest mode. Change to `C:/veyra-deps` The installation was successful and took 27 seconds.

### current actual evidence

The logs are all in `logs/remoteplay-audit-20260911/`: 

- `metadata-build.log` / `shared-cmake-build.log`: Chiaki, adapter, and native/source probe are compiled successfully after real modification;`metadata-source` / `metadata-native` exit0. The native tag is changed to `metadata_api_available=1 session_started=0 video_callbacks_observed=0`, the interface existence is no longer called the number of callbacks.
- `product-build.log` The first new product was successful in 314 steps;`product-engine-build` / `product-panel-build` / `product-input-build` Incremental compilation and linking is successful.`product-full-build.log` Officially `scripts/build.ps1 -RemotePlay` The entire target is appended to 112 steps, and the script returns to exit0 and copies the existing FFmpeg running dependencies.
- `hevc-source-fixed.stdout.log`: Real H264/H265 both decode the first frame and enter Streaming. Both streams cover 65535→0, and PTS is still growing; 10 frames are rearranged to output mismatch 0; PCM check passed. Initially, the H265 synthesized single frame used the default B frame encoding, and correctly returned Waiting, causing the "immediate output" assertion to fail; the clear first frame use case was passed after encoding zerolatency, and the decoder was not forced to change to cover up the B frame delay.
- `profile-test.stdout.log`: Actual Windows DPAPI roundtrip/replace/ciphertext corrupt reject/invalid host reject passed; only synthetic credentials.
- `boundary-test.stdout.log`: The three rounds of invalid connect→close→reopen of the real session owner, SDL initialization, and defocus neutral passed; the decoded mailbox real method test has been added subsequently, waiting for the new compilation to return.
- `file-source-test.stdout.log`: 23 checks / 0 failures; `ui-contract-test.stdout.log`: 384 layout combination, PCM gain/mute, setting persistence/damage check passed.

Next step: Supplement the latest owner mailbox return, Remote Play OFF new construction, panel testing and complete delivery; after completion, the local Git node will be handed over to the user's PS5 connection. The actual PS5 code stream, hardware controller input, sound synchronization and enhanced performance have not yet been verified. The current Remote Play decoding is clearly FFmpeg software decoding, and it cannot be claimed that D3D12 hardware decoding is connected.


### Node 2 adds additional verification before closing.

- `product-mailbox-build.log` Increment 8 steps successful;`boundary-final.stdout.log` Actual product call `publishDecoded`: Capacity one coverage count, delivery of the latest frame, historical breakpoints and non-replay after consumption pass, together with invalid connection reopening and SDL defocus testing all exit0.
- `scripts/remoteplay/test-ui.ps1` Actual start of new exe isolation empty smoke: find PS5 button, open/close panel 2 times, empty parameter pairing is rejected locally, exit normally,`ui-panel-test.log` PASS; No network request was sent. screenshot `ui-panel/remoteplay-panel.png` It has been manually reviewed, and the text/input/buttons are complete and not blocked by old controls on a white background; clear the Account ID and PIN before taking a screenshot.
- Delivery executed with the official SDK/runtime has not yet been run. Remote Play OFF Brand new directory build is being executed. The above screenshots/automated behavior do not prove PS5 connection.


## Final delivery status: waiting for user PS5 physical connection

- Product Integration Archives:`9e5c034`,Label `checkpoint/remoteplay-product-integrated-2026-09-11`; Then close the connection status/disconnection, code rate 5–100Mbps, select/delete/reconfigure multiple paired addresses, save the last connection format, and close the document with another commit.
- Current executable file:`out/remoteplay/product-repair/veyra.exe`, SHA256 `E66D01B3E5060EAAB508F35E4DE16FDBF1A08CE179290121EDAEF30B43C41203`. The five FFmpeg DLLs and shaders are already in the same directory, and SDL/Chiaki is statically linked; the existing native NR/SR/FG running components continue to be used, and NVIDIA files are not added/replaced.
- The desktop shortcut "Veyra PS5 Beta" points to the exe, which starts with a blank and initially turns off NR/SR/FG. Users can turn it on one by one after pairing.
- `product-off-build.log`: The whole target 176 steps of the new Remote Play OFF directory are linked successfully, and the official build.ps1 exit0. The official full-target build of ON also exit0. root CMake has no dangling source/backend variables.
- `native-ctest-final.log`:69/69 PASS (67 core + real native initialization + actual DPAPI).`hevc-source-fixed`It is a true FFmpeg source regression, run alone instead of pretending to be CTest coverage.
- `boundary-final`:True decoded mailbox/invalid connect→close→reopen/SDL initialization and defocus zeroing PASS.
- `ui-profiles-final-test.log`: In the end, the actual exe panel is opened and closed twice, local invalid pairing is rejected, and the code rate and profile controls have PASS;`ui-profiles-final/remoteplay-panel.png`Viewed, all controls and text are visible. There is no login/connection to the real host via the test script, nor is the user pairing deleted.
- `scripts/gates/delivery.ps1` The first PASS, 47.53 seconds,`logs/delivery/bec2ca6893d84738a4111be1b4c580e9/result.json`;Replenish the connection status and then run PASS, 46.76 seconds.`logs/delivery/d8b637d3d5c247dea1fd3a39f420e684/result.json`. It actually covers NR/NVOF, 4K playback, pause/seek, picture saving, H264/HEVC NVENC including audio track export, and cancel export. The second time corresponds to the exe hash`0BD67E3D...`, then changed the code rate/profile management of the PS5 panel and completed the final UI regression, then increased the allocation limit for RemotePlay decoding and re-ran the source and boundary regression, without re-running the entire set of GPU gates for the third time; it is not allowed to claim that the two hashes are the same.
- Finally, the original file source23/23 and UI384 layout combination PASS; RemotePlay GUI is an independent short test of the actual UI.
- The original handover audit ledger is retained as history. The next task is for the user to press `docs/REMOTEPLAY_PS5_ACCEPTANCE_2026-09-11.md` Connect to PS5 to verify the real network/sound/controller/NR-SR-FG/reconnection. It does not claim to have completed actual PS5 acceptance.

### Commands can be continued

```powershell
# Run from the project root, dependencies are in controlled directories outside the local project
./scripts/build.ps1 -Root $PWD -Preset x64-release -BuildDirectory "$PWD/out/remoteplay/product-repair" -RemotePlay `
  -ChiakiCheckout C:/veyra-deps/chiaki-source `
  -ChiakiStage "$PWD/out/remoteplay/chiaki-msvc-stage" `
  -RemotePlayPrefixPath C:/veyra-deps/remoteplay-installed/x64-windows-static `
  -ProtocPath C:/veyra-deps/remoteplay-installed/x64-windows/tools/protobuf/protoc.exe `
  -PkgConfigPath C:/veyra-deps/vcpkg/downloads/tools/msys2/3e71d1f8e22ab23f/mingw64/bin/pkg-config.exe
./scripts/remoteplay/test-ui.ps1 -PlayerExe ./out/remoteplay/product-repair/veyra.exe -OutputDirectory ./logs/remoteplay-ui-recheck
./scripts/gates/delivery.ps1 -Root $PWD -BuildDirectory ./out/remoteplay/product-repair -PlayerExe ./out/remoteplay/product-repair/veyra.exe
```

The Native/source independent build entry and fixture commands are shown above; each run-short-test is limited to 30 seconds, each fixture encoder is 60 seconds, and the entire delivery set is about 47 seconds. SDL is installed via vcpkg outside the project`sdl3[core]:x64-windows-static`, the source code version/archive summary is written in dependency-lock.json, and all third-party binaries are still not in Git.

### Clear boundaries before actual machine

LAN PS5, SDR720/1080, 30/60, and software H264/H265 decoding are the scope of this round. The time is based on local arrival and continuous sample estimation, not the host's native PTS; audio/video fixed deviation/network jitter needs to be verified on the actual machine. Public network PSN, HDR, hardware decoding zero copy, touch coordinates/gyroscope/vibration/adaptive trigger return are not included in this round of delivery. The rare Chiaki join failure isolation path has no real failure injection evidence; no code exists to treat the test as passing.

This round is only local Git and local testing, there is no push, release or SDK/runtime upload. The source code format check excludes the upstream license and unified patch context that are left intact; there is no DLL/LIB/EXE/model/credential in the temporary list.

Finally, the source layer is closed: FFmpeg max_pixels constraint is 1920×1088, allowing 1080p encoding to fill the line to avoid only checking the size after decoding; the actual error code is recorded on open failure. The product-bounded-build.log/source-bounded-build.log link is successful; both source-final-bounded.stdout.log and boundary-bounded.stdout.log are exit0, covering the real H264/H265 first frame, rearranged PTS, PCM and owner boundaries. Did not change the file/capture GPU path.

2026-09-12 added: Host discovery has been repaired and real PS5 response received; see REMOTEPLAY_DISCOVERY_REPAIR_2026-09-12.md for details. Previously, the exe hash only corresponded to the current version.
