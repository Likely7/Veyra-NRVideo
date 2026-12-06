# Veyra 0.0.4

## Chinese

### renew

- Fixed the issue where when a video is imported and played, the sound starts before the first enhanced image. Audio and video are realigned after opening files, jumping, pausing and resuming, and adjusting enhancement settings.
- Fixed the problem of repeated sound pauses when NR processing time fluctuates slightly, retaining tolerance for short-term jitter; still limits the sound lead when overloaded to avoid becoming more out of sync with playback.
- Corrected audio timing when comparing XeSS frame generation and original painting to avoid incorrectly shortening the full source frame duration to the frame generation interval.
- Fix capture card's sync compensation cap under long software processing delays, and clear out-of-sync status when pausing and rebuilding the enhancement pipeline. Only the video wait added by the software is compensated, and the common input delay of the capture card audio and video is not recalculated.
- Added audio continuity, jump recovery, processing fluctuation and overload recovery regression checks; updated Chinese and English instructions.

### Download and upgrade

Download **Veyra-0.0.4-win64-portable.zip**, decompress it completely and run **Veyra.exe**. The running components are included and there is no need to install the SDK. To upgrade, please exit the old version and extract it to a new directory; only copy the old version when retaining settings. `runtime_local/*.v1` and `veyra.ini`. 

**FFmpeg-source.zip** is the corresponding source code for open source dependencies, and ordinary users do not need to download it. OBS window capture should still be manually selected **Windows 10 (1903 and above)** to avoid "automatically" selecting BitBlt which can only capture the UI.

### Validation and Boundaries

In the 1080p30 and native 4K30 NR+XeSS short tests on the RTX 5070, the observed additional audio pauses were all 0; the 30/35ms synthetic capture audio test that handles fluctuations did not show additional resets or underruns. File jump, pause recovery and recovery regression after intentional overload passed. The above is a short test of the software and does not represent a measurement of long-term live broadcast or physical screen/speaker synchronization.

This version does not reduce the computational complexity of NR itself. When the GPU continues to be unable to process it, the sound may still wait for the video. Please reduce the image quality, magnification or target resolution.

Continue to provide NVIDIA original NR and RTX 40/50 community experimental version switching, and allow you to replace the DLL yourself. The community version is a modified file, and the signature status is **HashMismatch**; RTX 40 actual machine verification is still to be completed. NR and DLSS frame generation belong to **community experimental/community experimental integration** and are not officially certified by NVIDIA. The SDK, runtime and models do not enter the source code Git; component sources, hashes, licenses and removal methods are included in the package `docs/RUNTIME_COMPONENTS_0.0.4.md` with the list.

## English

### Changes

- Fixed file audio starting before the first enhanced video frame. Playback now re-establishes synchronization after opening, seeking, resuming, and rebuilding enhancement settings.
- Fixed repeated audio interruptions caused by small NR processing-time fluctuations. Brief jitter has a tolerance window; sustained overload still limits audio lead to prevent accumulating drift.
- Corrected audio coverage with XeSS frame generation and original-image comparison, preserving the full source-frame interval.
- Raised the capture synchronization compensation limit for longer software processing delays and cleared stale synchronization state on pause or graph rebuild. The capture card's shared audio/video input delay is not compensated twice.
- Added regression coverage for audio continuity, seeks, timing fluctuations, and overload recovery; updated both READMEs.

### Download and Upgrade

Download **Veyra-0.0.4-win64-portable.zip**, extract it fully, and run **Veyra.exe**. Application runtimes are included; no SDK installation is needed. Close the old version and extract into a new directory. To retain settings, copy only the old `runtime_local/*.v1` files and `veyra.ini`.

**FFmpeg-source.zip** contains corresponding source for an open-source dependency and is not required to run Veyra. In OBS Window Capture, explicitly choose **Windows 10 (1903 and up)**; Automatic may select BitBlt and capture only the controls.

### Validation and Limits

Short RTX 5070 tests with NR + XeSS at 1080p30 and native 4K30 recorded zero additional audio pauses. Synthetic capture audio with 30/35ms processing fluctuations recorded no additional resets or underruns. File seek/resume and deliberate overload-recovery regressions passed. These are software tests, not long-session streaming validation or physical display/speaker synchronization measurements.

This release does not reduce NR's computational cost. Sustained GPU overload can still require waiting for video; reduce quality, multiplier, or resolution if needed.

The NVIDIA original and community RTX 40/50 NR variants remain selectable, and DLL replacement remains permitted. The community variant is modified and reports **HashMismatch**; RTX 40 hardware validation is pending. NR and DLSS frame generation are community-experimental integrations, not NVIDIA certification. SDKs, runtimes, and models remain outside source Git. See `docs/RUNTIME_COMPONENTS_0.0.4.md` and the included manifests for provenance, hashes, licenses, and removal instructions.
