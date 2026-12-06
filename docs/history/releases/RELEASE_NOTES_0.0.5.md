# Veyra 0.0.5

## Chinese

### New additions and improvements

- PS5 LAN streaming: console search, manual IP, pairing save, wake, and software hardware decoding selection; streaming reuses existing enhancement, playback, and audio links.
- The PC controller supports touchpad, gyroscope, vibration and adaptive triggers (compatible devices, connection methods and games are required); the input failure after full screen is fixed.
- The fixed user directory is encrypted to retain the host; a new experimental PSN browser login is used to obtain the Account ID. An eight-digit pairing code is still required for the first time.
- Experimental H.265 HDR / Main10: Native output when enhancement is off and Windows HDR is on, otherwise mapped to SDR post-processing.
- The low-latency mode is turned off by default: the preview can be switched to NR → super resolution → frame generation, which may reduce time consumption or increase smearing or edge defects.
- Reworked real-time status panel: stage GPU time consumption, enhanced additional delay estimation curve, number of frames to be output, normal/overload/error status; detailed diagnosis can be carried out in the card.
- Adjust the order of professional settings, independent audio page, complete dark hover instructions and fix the prompts that cannot pop up.

### playback fix

- Fixed a scheduling issue in some 4K30 NR+2X combinations where generated frames repeatedly expired and returned to 30fps.
- Persistent under-speed real-time preview skips expired frame generation / source frame enhancement opportunities, keeping media time and audio continuous; export is still fully processed.
- Fixed the error of progress bar jump and rebound and output slot being occupied after seek, and improved overload recovery and setting switching.
- Improved streaming color signaling, input frame rate statistics, freeze frame diagnosis and recovery; there is no guarantee that sporadic freeze frames have disappeared on all devices.

### use

Download **Veyra-0.0.5-win64-portable.zip**, unzip it completely and run **Veyra.exe** without installing SDK. Do not download the source code package to run the software.

To upgrade, exit the old version first and extract it to a new directory; enhanced settings can copy the old version runtime_local/*.v1 and veyra.ini. The PS5 console is stored in %LOCALAPPDATA%/Veyra/remoteplay and is bound to the current Windows user. Do not share this directory.

PS5: Same LAN → Enable remote play → Search or fill in the IP → Pair the Account ID with the first eight-digit code → Connect the controller to the computer. The maximum streaming input is 1080p, and 2K/4K/8K is local super resolution.

OBS window capture Manually select **Windows 10 (1903 and above)**, don't rely on automatic/BitBlt.

### Boundaries and components

Basic PS5 connection and USB controller have been tested by users; PSN actual web page authorization, real PS5 HDR, Bluetooth/multi-device and long-term stability have not been fully accepted. First code-free registration, external network streaming and native HDR NR are not implemented. HDR enhancement currently maps routes to SDR.

Follow the original and community NR, DLSS, RTX Video, XeSS / XeLL runtime components, allowing users to replace DLLs. Community NR is a modified file, the signature status is HashMismatch, and cannot be called a valid NVIDIA signature original. NR/DLSS FG is community experimental, not manufacturer certified.

The corresponding source code of the application is located in the v0.0.5 tag. RemotePlay-source and FFmpeg-source are additional corresponding source code packages, and ordinary users do not need to download them. The streaming assembly program is applicable to AGPLv3 and upstream OpenSSL exceptions; SDK, DLL, and models do not enter the source code Git. Source, hash, signature, license and uninstall information can be found in the package component list and manifest.

## English

### Changes

- Added PS5 LAN streaming, discovery/manual IP, persistent pairing, wakeup and software/hardware decoding through the shared enhancement and audio pipeline.
- Added compatible PC gamepad touchpad, gyro, vibration and adaptive triggers; fixed input stopping in fullscreen.
- Added encrypted per-user console storage and experimental browser PSN authorization for Account ID retrieval. Initial pairing still requires the eight-digit code.
- Added experimental H.265 HDR / Main10: native output with Windows HDR and all enhancements off; otherwise tone-map to SDR before enhancement.
- Added optional NR → Upscale → Frame generation preview order, off by default. It may reduce processing cost but increase artifacts.
- Redesigned diagnostics with stage GPU timings, estimated additional enhancement delay, queued output frames and status indicators.
- Reordered Professional controls, separated audio settings and repaired dark hover help.
- Fixed scheduling that discarded generated frames in some 4K30 NR + 2X combinations. Overloaded preview skips expired video opportunities while media time advances and audio remains continuous; export keeps complete processing.
- Fixed seek-bar rebound and occupied output slots after seeks; improved recovery, streaming color metadata, FPS reporting and stall diagnostics.

### Download and Limits

Download **Veyra-0.0.5-win64-portable.zip**, extract fully, run **Veyra.exe**. No SDK installation is required. Source archives are for developers.

Keep PS5 and PC on the same LAN, enable Remote Play, pair once using Account ID and the eight-digit code, and connect the controller to the PC. Stream input is up to 1080p; higher resolutions are local upscaling targets.

Close the old version before upgrading to a new directory. Copy runtime_local/*.v1 and veyra.ini for enhancement settings. Console profiles remain encrypted under %LOCALAPPDATA%/Veyra/remoteplay and are bound to the Windows user. Do not share them.

In OBS select **Windows 10 (1903 and up)** explicitly for Window Capture.

Basic console/USB controller use passed user testing. Sony authorization, physical PS5 HDR, Bluetooth/multiple controllers and long sessions are not fully validated. Pinless first registration, Internet streaming and native HDR NR are not implemented.

Original/community NR and the existing seven enhancement DLLs are retained; replacements remain allowed. Community NR reports HashMismatch. NR and DLSS FG are community experimental, not vendor certification.

Application source matches tag v0.0.5; RemotePlay-source and FFmpeg-source assets provide dependency source. The combined streaming executable also falls under AGPLv3 with the upstream OpenSSL exception. SDKs, runtimes and models are excluded from source Git. See included component manifests and licenses.
