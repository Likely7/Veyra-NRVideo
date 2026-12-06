# Veyra 2.1.4 update instructions

This update has been rolled out since 2.1.3. Added capture card audio switching, NVIDIA DLAA and NR inference multiplexing, expanded dual super resolution algorithm combinations, and fixed volume memory, recording shortcut keys, RTX super resolution options and AMD NR initialization.

## capture card audio transfer

- Added optional **Veyra virtual speakers** to the capture card panel. The program comes with the original VB-Audio VB-CABLE Pack46. Select "Install" and confirm to open the installer offline. Veyra will detect the installed drivers in the system and can reuse them directly during software upgrades.
- When the capture card is silent and Windows "Listen to this device" has sound, open "Windows Recording Settings" from the panel, enter the "Listening" page of the capture card audio properties, and select **CABLE Input** as the playback target. Return to Veyra, select the corresponding virtual speaker in "Audio Monitoring", and select real headphones or speakers in Audio Output. Veyra receives PCM via WASAPI playback and continues to apply audio/video sync, manual offset and software volume.
- The installation status, usage instructions and uninstallation entrance are displayed separately. You can check the uninstallation instructions first during capture, and then confirm the uninstallation after disconnecting capture. The loopback line will intercept the output to the same endpoint to prevent sound from being fed back. VB-CABLE is licensed as a donation software and sources and support are provided with the package. [VB-Audio official description](https://vb-audio.com/Cable/) · [VB-Audio Support and Distribution Terms](https://vb-audio.com/Services/licensing.htm)

## Dual super resolution, DLAA and HDR

- **Two super resolutions can mix and match algorithms. ** After the basic super resolution is completed, reduce the size according to the settings, and then perform the second super resolution. You can choose DLSS SR, FSR 3.1, RTX video super resolution standard/high bit rate/streaming media twice, and set the target size and available gears respectively. Two DLSS SRs or two FSRs each maintain processing context and time-domain history.
- **Anti-aliasing added to NVIDIA DLAA. ** Process video frames in DLSS mode of the same size, enabled by available capabilities, and adapt adjacent frame optical flow for DLAA when needed. Professional mode lists and nodes can be used, and corresponding presets are supported. [Dual super resolution compatible with configuration](VOLUME_DUAL_SR_2026-11-08.md)
- **Improve super resolution and anti-aliasing under native HDR. ** FSR can enter the HDR processing path. DLSS SR, FSR and DLAA share wide color gamut recovery, preserving color components beyond BT.709. The two super resolutions each handle HDR color, and the related video memory budget and initialization failure fallback are also improved. [HDR, DLAA and Recording Acceptance](RECORD_HDR_DLAA_2026-11-08.md)

## NR inference reuse and monitoring

**Source of inspiration** Veyra's NR inference multiplexing is inspired by the DLSSNR "every frame" mode of Magpie Experimental v0.6.12. Thanks to the experimental version of SAOG0721 and the every frame processing idea shared by yejincheng420. Veyra is independently implemented based on its own optical flow and enhanced residual pipeline. [Magpie Experimental v0.6.12 Release Notes](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.12-experimental)

- **NR Automatic Inference Multiplexing** is located in the "NR Picture Enhancement" in the professional list and is turned off by default. Manual 1/2, 1/3, 1/4 means multiplexing 1 frame every 2, 3, and 4 frames respectively. The automatic mode selects the reuse frequency based on the time required for enhancement. During multiplexing, optical flow is used to align the enhancement changes of the previous inference frame to the current frame, and reduce the weight in content mismatches, out-of-bounds or protected areas.
- This option is used for eligible NVIDIA NR, SDR optical flow previews. Pausing a single frame and exporting will result in complete inference. The output stabilizer and NR global protection area are grouped under NR picture enhancement, and related icons are completed. The stage time consumption is calculated based on the NR average time for each source frame. Hovering P95 still reflects the time consumption of the inference frame. [NR reuse conditions and implementation](NR_INFERENCE_REUSE_2026-11-07.md)
- Frame rate card shows **Committed FPS with 1% low**. 1% low is estimated by the render commit interval within the last 10 seconds. The negative color temperature response of color correction is smoother, reducing the excessive blue cast when the cold end is full. [Frame rate indicator and color temperature correction](FPS_LOW1_AND_COLOR_TEMPERATURE_2026-11-07.md)

## Stability and compatibility

- **Volume Memory** will automatically save the adjusted value and rewrite the volume that has not yet been placed on the disk when closing the software. Restore volume after reboot.
- **Recording Shortcut Key** Filters automatic repeat events generated by long press. The recording start and stop log recording trigger source, the effective mapping when the shortcut key log record is triggered, making it easy to distinguish between button and keyboard triggers.
- **RTX video super resolution selection** isolates the compilation cache according to the QML module content, overwrites and uses the cache that matches the new version of the interface after the upgrade, and fixes the problem that some users jump back to DLSS SR after clicking standard, high bitrate or streaming media.
- **AMD lmxxf NR** uses independent sub-process preflight HIP initialization before the main process is created, and selects the scheduling priority according to the passed gear. When preflight fails, you can downshift or intercept initialization to avoid trying failed files directly in the player process. [QML Caching and HIP Preflight](CLAUDE_FIXES_MERGE_2026-11-06.md)

## test data

| project | results and conditions |
|---|---|
| 2.1.4 Two carrying bags | Minimum PATH independent cold boot, NVIDIA and AMD packages each fully render 90-frame H.264 test footage. Basic playback of AMD package accepted on the same RTX 5070 host |
| Interface and upgrades | Qt Quick 175 passes. After the same directory is overwritten from 2.1.3 to 2.1.4, the old cache is retained, and the new version reuses its 81 QML cache files at the second startup. |
| capture audio | 19 WASAPI contracts and 2 backwater prevention projects were approved. Synthetic PCM to real WASAPI output, manual offset 100 ms via |
| image quality regression | The HDR use cases of NR multiplexing and DLAA, DLSS SR, and FSR on RTX 5070 passed. The test of 1440p DLAA combined with 4K super resolution completed 4 frames, 3 of which used optical flow |
| NR reuse example | During the development stage, RTX 5070's 4K60 input, 4-layer NR sample, and 1/2 multiplexing reduced the average enhancement time from 16.24 ms to 8.36 ms, and the submitted frame rate increased from 52.8 to 60.0 FPS. Results depend on source, parameters and hardware |

## Download and migration settings

Select the **NVIDIA or AMD** portable package that matches the actual graphics card used by Veyra, completely unzip it to a writable directory and run `veyra_qml_ui.exe`. 

It is recommended that after exiting the old and new versions, the old version `runtime_local/user-data-2.0.0` Copy to the corresponding location in the new version. Copy the custom LUT separately `runtime_local/luts`. If the data directory has been changed, the path displayed in "Settings → About" shall prevail. The same graphics card package also supports overwriting and decompression after exiting. The new directory makes it easy to retain legacy and original configurations.

For the source code corresponding to the application and RX 7000 network, see [2.1.4 Source Code Release](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.4-sources). [Build and fix dependency source code](BUILD_2.1.4.md)

## English

- Optional capture-card audio routing through the bundled, original VB-Audio VB-CABLE installer. Select **CABLE Input** as the Windows **Listen to this device** target, select the virtual speaker in Veyra, and use real speakers or headphones as the output. Veyra applies its existing A/V sync and manual offset to the captured audio.
- Dual super resolution supports independent DLSS SR, FSR 3.1 and RTX Video SR passes. NVIDIA DLAA is available under anti-aliasing. DLAA, DLSS SR and FSR share HDR wide-gamut restoration.
- The NR inference reuse feature was inspired by the DLSSNR alternating-frame mode in Magpie Experimental v0.6.12. Thanks to SAOG0721 and yejincheng420 for sharing the approach. Veyra implements it independently using its own optical-flow and residual pipeline. [Magpie Experimental v0.6.12 release notes](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.12-experimental)
- Real-time NVIDIA NR inference reuse is off by default and offers automatic, 1/2, 1/3 and 1/4 modes. Frame-rate monitoring now shows presentation-submission FPS and 1% low. Cool color-temperature adjustments are smoother.
- Volume persists across restarts. Recording shortcuts filter key repeats and log the trigger source. Content-based QML cache isolation fixes RTX Video SR selections reverting to DLSS SR after some upgrades. AMD lmxxf NR uses a HIP preflight before initializing in the player process.
- Extract the matching GPU package and run `veyra_qml_ui.exe`. For settings migration, exit both versions and copy `runtime_local/user-data-2.0.0` and any custom `runtime_local/luts`. For a custom data directory, use the path shown in Settings → About.
