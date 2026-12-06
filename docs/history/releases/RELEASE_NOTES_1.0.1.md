# Veyra 1.0.1

## Chinese

Download **Veyra-1.0.1-win64-portable.zip**, decompress it completely and run **Veyra.exe**. There is no need to install another SDK, and the additional source code package is not necessary for operation.

### Fixes and improvements

- Fix for capture audio connection not requesting low-latency buffering: now requests ~10ms batches of audio from the driver before connecting, aligned to actual sample rate, channel, and format. This is for the situation where the audio of some devices is delivered in large chunks, and the sound lags significantly behind the picture.
- Keep compatible connections when the driver does not support or refuses buffer negotiation and logs the actual results.
- Added audio input block duration, arrival interval, and actual allocator capacity diagnostics to facilitate differentiation between driver delivery, software compensation, PCM queue, and output wait.
- Existing audio/video sync, continuous resampling, PS5, screenshots and enhancements are retained.

**10ms is the requested input block length, not the end-to-end latency commitment. ** The driver may not accept it; the feedback device still needs to be updated and tested. Builds, capture contracts, and synthetic PCM/WASAPI regressions are passed and do not equate to auditory acceptance of the full capture card.

### upgrade

Exit the old version, unzip it to a new directory, start it, and reopen the capture device to make the new buffering request take effect. PS5 pairing is saved in the current Windows user directory and does not need to be moved again. When you need to retain the enhanced presets, you can copy the `runtime_local/*.v1` and `veyra.ini`. 

The seven enhanced run files and original experimental boundaries of 1.0.0 are used. Community NR signature status is still `HashMismatch`, the software allows users to replace DLLs; the component manifest is not a load lock. The SDK/runtime does not enter the source code Git, and the corresponding source code, patches and licenses for FFmpeg and streaming dependencies are provided as additional assets.

## English

Download **Veyra-1.0.1-win64-portable.zip**, extract it completely and run **Veyra.exe**. No separate SDK installation is needed. The source archives are not required to run the player.

### Fixes and Improvements

- Fixed missing low-latency buffer negotiation when connecting capture audio. Veyra now requests approximately **10ms input blocks** before connection, aligned to the actual sample rate, channel count and format. This addresses large delivery blocks that can leave audio noticeably behind video on some devices.
- Devices that do not support or reject the advisory request retain the compatible connection, with the result logged.
- Added input block duration, callback interval and actual allocator-capacity diagnostics alongside software compensation, PCM and endpoint queues.
- Existing audio synchronization, continuous resampling, PS5 streaming, screenshots and enhancement features are retained.

**10ms is the requested input block duration, not an end-to-end latency guarantee.** Drivers may not honor it; affected hardware still requires a post-update test. Build, capture-contract and synthetic PCM/WASAPI regression checks passed, which is not listening validation on every capture device.

### Upgrade and Components

Close the old version, extract to a new directory and reopen the capture device to apply the new request. Encrypted PS5 pairing remains in the current Windows user profile. Presets can be migrated using `runtime_local/*.v1` and `veyra.ini`.

The seven enhancement runtime files and experimental feature boundaries from 1.0.0 are unchanged. Community NR retains `HashMismatch` signature status; user DLL replacement remains allowed. Component manifests are publisher records, not loading locks. No proprietary SDK/runtime enters source Git. Matching FFmpeg and streaming dependency source, patches and licenses are provided as separate assets.
