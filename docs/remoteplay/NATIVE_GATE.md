# Windows native Chiaki build threshold

> The current status has been resolved by [Fix Execution Log](../history/reports/REMOTEPLAY_REPAIR_EXECUTION_2026-09-11.md) Update: metadata patch has been restored, shared production CMake and UI have been connected, the old body is retained for traceability and is not used as the current failure/success conclusion.

**Current status: Windows x64/MSVC native threshold passed. ** Fixed chiaki-ng commit `0e16950165f06e5c3291537c2eeba6e852be7120` Complete 248/248 build steps on this machine; the real probe exit code is 0 and output `REAL_CHIAKI_CORE_INITIALIZED upstream_video_callback=1`. This only proves the truth `chiaki-lib` Able to build, link and initialize, PS5 connection, true stream decoding, audio, controller, Windows player and enhancements were not performed. The current status and subsequent tasks start with [`../REMOTEPLAY_INTEGRATION_HANDOFF_2026-09-11.md`](../history/reports/REMOTEPLAY_INTEGRATION_HANDOFF_2026-09-11.md) shall prevail.

Directory used this time:

```text
Clean checkout: C:\veyra-deps\chiaki-source
Patched stage:  C:\Users\123\Desktop\Veyra DLSS Video Player\out\remoteplay\chiaki-msvc-stage
Dependencies:   C:\veyra-deps\remoteplay-installed\x64-windows-static
Build:          out\remoteplay\native-fresh5
```

Full bounds output from native probe:

```text
REAL_CHIAKI_CORE_INITIALIZED upstream_video_callback=1
PS5_CONNECTION_NOT_TESTED VIDEO_DECODE_NOT_TESTED WINDOWS_PLAYER_NOT_TESTED
```

**Second audit supplement:** `upstream_video_callback=1` It is the fixed text of the probe, not the actual number of callbacks. The probe does not start a session or perform a video callback. The main program adaptation layer has experienced a true offline failure. Please refer to Section 18 of Handover for details. The record of the previous build step 248 is still valid, but the old command missed the tool parameters, so it cannot be considered that the new directory can be directly reproduced based on the successful cache.

## 1. Enter the conditions

Prepare CMake 3.24+, Ninja, Python and real development dependencies in a Windows x64 MSVC environment consistent with Veyra. The protocol library uses C, and Veyra's new base library remains C++20; the static MSVC runtime is unified with the original application. Don't put MinGW `.a` as MSVC `.lib` Mix it up.

Preparation: Matching toolchain versions and pkg-config/CMake package configurations for Opus, OpenSSL, json-c, libevent, miniupnpc; nanopb and protobuf generation tools; fixed upstream Jerasure, gf-complete, curl recursive submodules. Turning off RUDP does not mean that these CMake dependencies will automatically disappear.

This threshold does not introduce Qt, libplacebo, another set of FFmpeg, or any NVIDIA SDK. Do not create empty imported targets, delete FEC source code, or ignore link errors due to configuration failures.

## 2. Fix upstream source code

The following directories are examples and cannot overwrite existing workspaces; these commands require an Internet connection:

```powershell
git clone --no-checkout https://github.com/streetpea/chiaki-ng.git C:/veyra-deps/chiaki-source
git -C C:/veyra-deps/chiaki-source checkout --detach 0e16950165f06e5c3291537c2eeba6e852be7120
git -C C:/veyra-deps/chiaki-source submodule update --init --recursive
git -C C:/veyra-deps/chiaki-source status --short
```

currently in use `scripts/remoteplay/build-native.ps1` Create an independent git worktree and apply `patches/0001-chiaki-msvc-vla-compat.patch`. Original user package `prepare_chiaki.py` There is no import with the metadata JSON; the current backend uses an unexpanded upstream callback and lacks the real frame number/real profile metadata, which is listed as required. Do not mistake the two-file metadata patch in the original package for the current native five-file MSVC patch.

The full text of the current stage difference is relatively consistent with the MSVC patch after this audit; however, the script only checks the file name and reverse-apply, which is not enough to reject additional modifications in the same file. The next person must complete the full stage, index, commit and recursive submodule verification. When restoring metadata extensions, the new headers must be rebuilt together with the library, and old binaries must not be mixed.

## 3. Run native build

In the Veyra root directory, x64 Developer PowerShell with MSVC configured:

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

The above dependency path comes from the successful cache of the local machine, and the actual file needs to be located when changing machines. The old parameter group does not have a ProtocPath and actually fails in a new directory. `Could not find protoc`,log `logs/remoteplay-audit-20260911/configure-from-handoff.log`;This completed command has not been re-executed in full. When using vcpkg you can pass `-ToolchainFile` Specify the real file; the library should be selected with `/MT` Consistent triplet. The script does not automatically switch/overwrite Veyra's original FFmpeg package.

If native staging has been generated before and you want to run CMake directly, do not delete the old directory; you must pass clean verify checkout and tool location at the same time:

```powershell
cmake -S services/remoteplay-probe -B out/remoteplay/native-handoff -G Ninja `
  -DCMAKE_BUILD_TYPE=Release -DVEYRA_RP_BUILD_NATIVE=ON `
  "-DVEYRA_RP_CHIAKI_SOURCE_DIR=C:/Users/123/Desktop/Veyra DLSS Video Player/out/remoteplay/chiaki-msvc-stage" `
  -DVEYRA_RP_CHIAKI_VERIFY_DIR=C:/veyra-deps/chiaki-source `
  -DCMAKE_PREFIX_PATH=C:/veyra-deps/remoteplay-installed/x64-windows-static `
  -DPROTOC=C:/veyra-deps/remoteplay-installed/x64-windows/tools/protobuf/protoc.exe `
  -DPKG_CONFIG_EXECUTABLE=C:/veyra-deps/vcpkg/downloads/tools/msys2/3e71d1f8e22ab23f/mingw64/bin/pkg-config.exe `
  -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build out/remoteplay/native-handoff --config Release --target veyra_remoteplay_native_probe
ctest --test-dir out/remoteplay/native-handoff -C Release -L native-core --output-on-failure --timeout 30
```

## 4. True passing standards

Must be linked to actual `chiaki-lib`,implement `chiaki_lib_init`, upstream profile presets and handle idle contract checks. Log CMakeCache, compiler, architecture, dependency versions, complete command and exit code.

Only printed after actual execution `REAL_CHIAKI_CORE_INITIALIZED` The ability is the result of this small threshold; strings appearing in the source code do not count as execution. **Even if passed, PS5 connectivity, decoding, audio playback, GPU and enhancement were not tested. **

## 5. Protocol bridge usage contract

all `ChiakiBackend` Operations (including snapshot) are called on the same session owner thread. Network callbacks only copy input and post to the SessionInbox; no enhancement graph, Present, UI, disk log, or join calls are made.

Each time you create a session:`SessionInbox.begin(commonOrigin)` → Pass its token to `ChiakiBackend.start(request, token)`. Requests include explicit host, 720/1080p 30/60 SDR presets, and 8/16/16 byte pairing credentials; do not stuff them into paths, environment variables, or the command line.

Decoding the consumer side `RemotePlaySource` Already placed but has unrepaired defects.`configBefore` An input contract must be formed with the AU that has been verified by true decoding; currently, sending the H.264 configuration header alone has failed, and the UI cannot be directly connected as usual. See the main handover for detailed actions of decoder reset, PTS/size, EAGAIN adapter and metadata.`PacketPump` Independent testing cannot prove that the actual source uses it.

`takeIdrRequest()` Must be taken and called periodically by owner `backend.requestIdr()`, the current source has not been forwarded yet. PCM adapts to the existing AudioRenderer/WASAPI via the Remote Play dedicated audio owner, and does not apply the CaptureAudioSession of the capture card DirectShow. Samples are counted per channel, the audio segment anchor point + sample offset is fixed, and the clock is not reconstructed block by block with arrival.

Termination must be: inbox.invalidate → backend.stop (contains stop/join/fini) → confirm successful cleanup → inbox.finishStop. Really close the old backend before the new session. You can't just reset the inbox to pretend that the thread has stopped.

## 6. Unfinished items and strategic risks

Conservative packet loss handling waits for an IDR; H.265 CRA is not considered an IDR. Real machines are needed to confirm coding habits and recovery behaviors.`pairLocalPs5` The timeout is the point at which the request is canceled, not the underlying join timeout; the UI should not wait for it synchronously.

The log only records safety counts and operation error codes, and the original upstream log/hexdump is not enabled. If more detailed diagnosis is introduced in the future, desensitization is required one by one, and the string containing the registration response cannot be forwarded directly.

The native threshold is documented as passing, but it cannot be assumed that other Windows environments or full product CMake are compatible. The next batch of work is to repair `RemotePlaySource` Correctness and build stable ON/OFF configurations of production CMake.
