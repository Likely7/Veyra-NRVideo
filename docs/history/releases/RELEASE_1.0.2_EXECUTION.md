# 1.0.2 Reconnection repair and release record

User authorization fixes and releases 1.0.2; baseline aad8ce4, start tag checkpoint/ps5-retry-budget-20260913, construction codex/release-1.0.2. Includes previously unreleased PS5 occupation retry, 30-second first frame wait, specific error prompts, and log retention across reboots.

## field and design

Field copies logs/ps5-network-20260913/incident.log and analysis.json are only kept locally. About 60fps/47–51Mbps before 23:16:42, then the complete input and decoding stopped at 8116, missing packets/transmission/framing errors increased; decodeBusy=-1, queue 0, no enhanced timeout. The user confirmed that the PS5 uses Wi-Fi and the computer uses 1Gbps Ethernet; 12 subsequent pings averaged 2–4ms with no packet loss. Instantaneous wireless faults cannot be ruled out, nor can upstream statistics directly determine packet loss on the router. 23:16:48 The software gave up because it had retried three times, once again proving that "one entire user connection is only allowed three times" is not suitable for continuous play.

Changed to a maximum of 3 times/continuous failures: the quota will be restored after 30 seconds of continuous decoding and the interval between adjacent frames is less than 1 second; the continuous time will be recalculated for interruptions, rewind time, and new sessions. The cumulative number of reconnections is retained for sourceEpoch isolation from history; UI/backoff uses the number of current rounds to avoid epoch rollback or shift exceptions caused by the quota being reset to zero. 1/2/4 second backoff, user stop priority, and explicit rejection will be retained without retry. Only testing explicit environment variables can stop testing its own transmission again after the quota is restored to verify the second interruption; the normal GUI does not set this variable.

## Verify and publish

The construction, offline regression, repeated disconnection of the real machine, in-package startup and upload verification results are shown below. The seven enhanced run files remain unchanged from patched FFmpeg, the source code/run package is separated, and the complete portable ZIP, RemotePlay/FFmpeg corresponding source code ZIP and respective SHA256 files are released. All tests should take no longer than 300 seconds. It is not claimed that the root cause of Wi-Fi outage has been fixed.

### Actual build and recovery regression

- `cmd.exe /c out\ps5-reconnect-build.cmd`Built with relevant product/core tests;`cmd.exe /c out\gpu-dis-build-all.cmd`Complete 21-step incremental build passed. EXE ProductVersion=1.0.2, SHA256 B693547F722C01E583F1B549507E355540618B628740147154A212F61D3BFFE2; desktop shortcut points to the same out/remoteplay/product-repair/veyra.exe.
- `scripts/run-short-test.ps1 -Exe out/remoteplay/core-windows/veyra_remoteplay_core_tests.exe -TimeoutSeconds 30 -LogPrefix logs/release-1.0.2/core`:77/77. Added a new limit check for continuous 30-second recovery after three exhaustions, cumulative number keeping 3→4, and intermittent frame non-recovery. Please also refer to the PS5_RECONNECT_REPAIR document for the previous 107 product contracts/GUI log retention/manual actual machine records of aad8ce4. This round will not pretend to be a rerun.
- `scripts/run-short-test.ps1 -Exe out/remoteplay/product-repair/veyra_live_presentation_tests.exe -Arguments @('--last-paired-ps5','logs/release-1.0.2/repeat-outage','--repeat-outage') -TimeoutSeconds 150 -LogPrefix logs/release-1.0.2/repeat-outage`: 115 seconds to observe PASS, episodes=2, resumeWithFgAndAudio=1, postHealthySamples=2319, idle=1. The first time 15:23:51.837Z was restored; 15:24:21.847Z quota was renewed, and then the test stopped its own transmission for the second time; 15:24:31.655Z was framed again; 15:25:01.683Z was renewed again. This is a controllable fault, not a recurring Wi-Fi outage.
- Real machine NR Feature18 Create=0x1/non-empty handle/SEH=0, DLSSG 3840x2160 Create=0x1, Release=0x1, evaluates=4851. Second restore rendered around 100–118fps with audio output boosted; no claims of fixed 120fps or subjective handle/sound acceptance.

### Carrying bag and source code

`scripts/package-portable.ps1 -Root . -Version 1.0.2 -OutputDirectory out/releases/1.0.2 -BuildDirectory out/remoteplay/product-repair`success.`package-remoteplay-source.py --version 1.0.2 --output out/releases/1.0.2/Veyra-1.0.2-RemotePlay-source.zip`and`package-ffmpeg-source.py --version 1.0.2 --prefix C:/veyra-deps/installed/x64-windows --vcpkg C:/veyra-deps/vcpkg --source C:/veyra-deps/ffmpeg-ps5-slices-source --output out/releases/1.0.2/Veyra-1.0.2-FFmpeg-source.zip`success. Python uses the Codex native runtime.

| assets | byte | SHA256 |
| --- | ---: | --- |
| Veyra-1.0.2-win64-portable.zip | 303913945 | 12D8B1F3CA891EF14B76117E43093A814CC8C2DC76D874B17B62FFD2C10D152D |
| Veyra-1.0.2-RemotePlay-source.zip | 143744092 | 9DA3A6B6CD51BB137249311765457B6C4B708F5159AEA679E9DC69969D3C152E |
| Veyra-1.0.2-FFmpeg-source.zip | 23253198 | 3E885B2A9FE33867B9F2C9DF0C098A32CEF480083C2391A40E9E2691C15AD747 |

Each is attached with.sha256, a total of six published assets. Portable 99 files, remote source code 17714 files, FFmpeg source code 10451 files; path/file size by file and hash/source code disabled binary check passed, FFmpeg upstream.mp4 suffix text reference is retained according to content verification. README relative link passed. The identity of the seven running files is consistent with 1.0.1. The original signature Valid and community NR are still HashMismatch. See RUNTIME_COMPONENTS_1.0.2 for the license; FFmpeg avcodec remains 0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F.

The first 7-second check of independent portable smoke failed in the original DLSS combination: there was only 1 processing frame and 0 generated frames after initialization and automatic seek. NGX did not fail, but it only completed the warm-up before the end of the test. Logs/release-1.0.2/portable-smoke is retained and will not be counted as passed. The script adds optional CaseSeconds (the default is still 7, the range is 7–20), and 15 is used in this round; the original assertions such as the actual number of generations, module paths, screenshots, and manifest removable are maintained, as well as the 35-second single hard timeout, and the product FG access is not relaxed.

Final order:`powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/portable-smoke.ps1 -PackageDirectory out/releases/1.0.2-verify/Veyra-1.0.2-win64-portable -InputFile loop/local/fixed_clips/test_av_1080p.mp4 -OutputDirectory logs/release-1.0.2/portable-smoke-15s -CaseSeconds 15`. 5/5 PASS, 15.54–15.85 seconds each; baseline 817 frames, community 528 processed/526 generated, original 562/560, Video SR707/665. Even if the PATH is simplified, the decompression directory is independent, and the manifest is temporarily disabled, the modules in the package can still be loaded successfully; the results and failure logs are retained. The product files in the ZIP have not been changed, and the source code package only needs to provide new test scripts with the tags, without relying on source code changes.

Source code changes: StreamRecovery.h, RemotePlaySessionSource.cpp, CoreTests.cpp, LivePresentationTests.cpp, portable-smoke.ps1, version/README/build component description and this record. The previous fix aad8ce4 was also released with this tag. git diff --check and change path check passed, without SDK, running binary, logs or credentials.

### GitHub release completed

The main and annotation tags v1.0.2 have been pushed to nrvideo (Likely7/Veyra-NRVideo), and the tags point to 09c054c. The six assets are all uploaded, and the item name, byte count, and server-side SHA256 match the local file (including the digest of the three.sha256 files themselves). The verification record is logs/release-1.0.2/github-draft.json.

2026-09-13T15:32:29Z has been disclosed as latest, not draft, not pre-release, Release ID 387942841; query releases/latest again to confirm v1.0.2 and six assets, record logs/release-1.0.2/github-published.json. Release address: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v1.0.2. The old version of the asset has not been modified. After publishing, only document records are appended, and no repackaging or tags are moved. The next step is for users to test and accept it after long-term play in daily Wi-Fi environment. Instantaneous network interruption is still not a problem that has been eliminated.
