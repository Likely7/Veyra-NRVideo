# 1.1.0 Release Record

Explicit authorization from the user: Release 1.1.0, README marked Smooth Motion support and tutorials, shut down after release verification is completed. Baseline 54fe32a; construction branch codex/release-1.1.0, start of construction archive checkpoint/pre-release-1.1.0-20260914.

## scope

Contains the normal version of Smooth Motion expansion tutorial and capture card format expansion. The regular version does not enforce FG mutual exclusion and does not incorporate the 27c17eb restricted experimental build; driver settings are managed by the user in the NVIDIA App. Users have reported that this machine is actually effective and stable, and do not claim that the built-in algorithm or the superimposed effect has been accepted. Updated bilingual README, version number, Release Notes, components and corresponding source code descriptions.

## Actual verification

- `cmd.exe /c out\release-1.1.0-build.cmd`: Complete build passed, EXE ProductVersion=1.1.0, SHA256 `F4106617DD743E2913729D3BDF9DF8A8DE911E1E28EAC482F3204ECD4967AE39`. 
- `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/remoteplay/product-repair`: Passed on 23/23, 46.8241855 seconds. evidence `logs/delivery/f3bba8f704634831ab09ab62e7c233b7/result.json`;The actual RTX5070 executes NR Create=0x1/SEH0, native 4K Evaluate=12, and passes playback, pictures, H.264/HEVC export and cancellation.
- `veyra_capture_color_tests.exe`: 127 items passed;`veyra_hdr_color_tests.exe`: 30 groups of capture color/accuracy and 8 groups of HDR passed the inspection. Feedback: The capture device has not yet been approved for card verification.
- The portable package is independently unzipped to `out/releases/1.1.0-verify/`,run `scripts/acceptance/portable-smoke.ps1 -PackageDirectory out/releases/1.1.0-verify/Veyra-1.1.0-win64-portable -InputFile loop/local/fixed_clips/test_av_1080p.mp4 -OutputDirectory logs/release-1.1.0/portable-smoke -CaseSeconds 15`: 5/5 passed, about 15 seconds each. No load, baseline 820 frames, community 707 processing/664 generation, original 712/669, RTX Video SR712/669; the actual module recorded is in the package, the manifest can still be started after being temporarily removed, and the screenshot is generated successfully.
- `out/audit-release-1.1.0.py`: ZIP path, file size/hash by file, source code binary exclusion, seven run files, FFmpeg identity check passed. No SDK, personal configuration, credentials or test media enter the portable package; the source code package only contains the corresponding open source dependencies.`git diff --check`pass.

All individual tests this time were below 300 seconds. There is no redo PS5 long-term test, Smooth Motion screen frame rate measurement, or actual measurement superimposed with the internal FG; the driving effect is based on the user's local feedback.

## Packaging and Identity

actual use `scripts/package-portable.ps1 -Version 1.1.0 -Root . -OutputDirectory out/releases/1.1.0 -BuildDirectory out/remoteplay/product-repair`, and use `package-remoteplay-source.py --version 1.1.0`, `package-ffmpeg-source.py --version 1.1.0 --prefix C:/veyra-deps/installed/x64-windows --vcpkg C:/veyra-deps/vcpkg --source C:/veyra-deps/ffmpeg-ps5-slices-source` Generate the corresponding source code package.

| assets | byte | SHA256 |
| --- | ---: | --- |
| Veyra-1.1.0-win64-portable.zip | 303921572 | FC94D54A24F90F104B613D85D3AD260CD1D7EE70144143017DAA56E76BE18E2E |
| Veyra-1.1.0-RemotePlay-source.zip | 143744092 | F1702457EEB4DBB5924F1CB8F2544A4292F6B5AF840E824A944C0531983C93EB |
| Veyra-1.1.0-FFmpeg-source.zip | 23253198 | E091411D5FE3AB29F6453B60E8AB5CC091BC76267B4525B5EC815B16BD92021E |

Each is attached with.sha256, a total of six assets. Portable 99 files, RemotePlay source code 17714 files, FFmpeg source code 10451 files. The seven enhanced run files are used as they are: six file signatures Valid, designated community NR still HashMismatch, source/version/complete SHA256 see RUNTIME_COMPONENTS_1.1.0 and package-audit.json, applicable licenses are retained with the package; no Smooth Motion driver files are added.

The patched avcodec SHA256 is still 0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F, and the corresponding source code, patch and build record are attached. Source Git does not include a runtime, SDK or build products.

## Release Verification

The pre-upload check and command results are in `logs/release-1.1.0/`. Create a draft and upload it first, check the bytes and digest of the six assets on the server side, and then officially publish it as latest; append the WORKLOG to the completed result without moving the version label or changing the verified assets.

### Release completed

2026-09-13T18:50:38Z, GitHub Release 387998437 has been officially disclosed as latest, tag v1.1.0 points to 1523ddb, not draft, not pre-release. main/tag is pushed successfully, and the remote README matches the tag blob. All six assets are uploaded, and the server size/digest matches local one by one. The evidence logs/release-1.1.0/remote-assets-verified.json and published-release.json. Address: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v1.1.0.
The tag will not be moved or the ZIP will not be modified after publishing. The documents in the package are consistent with the source text; for the first time, the README is inconsistent according to the original bytes of the working tree due to the CRLF/LF difference of the Git switching branch. After normalization and line breaks, they are all consistent, and the byte-by-byte manifest verification of the package itself still passes. According to user authorization, perform shutdown after saving this record.
