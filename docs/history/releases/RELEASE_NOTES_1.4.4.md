# Veyra 1.4.4

This version summarizes the fixes since the release of 1.4.3, focusing on the three independent causes of frame generation flickering, frame synchronization redo, and capture cross-coding and latency.
Only repairs with actual measurement evidence are retained; experimental directions that have been falsified (cost estimation of the same group of GPUs, removal of Present screen clearing, blind addition of queues,
Fixed waiting, single pending, unconditional acceptance of late arrivals, etc.) have not entered this version.

## frame generation and rendering

- **Fixed three types of flickering sources**. The three problems are unrelated to each other and have been confirmed by the log:
  - The NR/frame generation time domain history is no longer cleared after skipping frames during file playback. The original judgment was triggered by "skip frame count exceeds threshold", and the counter is still "submitting"
    The link is cleared, and misjudgments are frequent; it is judged according to the media time interval instead, and the history is retained within 250 ms.
  - Repeated rendering of the same frame is no longer considered a breakpoint: it used to `xessWasEnabled_` becomes false, forcing the provider to reset the history in the next frame.
    XeSS/FSR needs to be re-warmed every time.
  - capture dropped frames no longer resets the entire time domain history. Clearing the NR accumulation after losing one frame and allowing the provider to re-warm up is the direct source of flickering under capture.
- **Added "strict frame generation rhythm" switch** (Professional mode → frame generation page, off by default). Close = relaxed rules for 1.4.0: whole group can catch up
  Generate on deadline; turn on = the first generated frame must also meet its own deadline, otherwise the entire group will not be generated, the rhythm will be more orderly, and fewer frames will be generated.
  This version also corrects the layout of the switch: it overlaps with the previous two rows of controls.
- **Frame sync redesign**. The old three mode selectors (Low Queuing/Even Presentation/Reflex) have no measurable differences in actual testing and have been deleted;
  Changed to three independent controls: **Low latency queue, display synchronization, and output upper limit**.
  - **The output upper limit now determines how much frame generation actually generates**, no longer "calculate and then throw away". Actual measurement of native DLSS 6X turning on "Follow the Monitor":
    Generated frames 5636→1659 (−71%), GPU 88.5%→62.7%, **power consumption 221→174 W**; the true super resolution level only drops about 4 W,
    **Don’t go by the numbers in the native file expecting to save power**.
  - The speed limiter was changed to an absolute time grid, and the drift of the 100 FPS limit, which was only measured at 95.7–97.4/s, was removed. Now all four wheels are 100.0/s.
  - The exchange chain of XeSS/FSR is held by the provider, and the relevant controls are grayed out and state "Provider self-scheduling", which will not secretly lower the input frame rate.
- **Withdraw an indicator conclusion**:`display-stats` The counter does not reflect the actual number of frames displayed by the panel (tearing + flipping discarded under DXGI
  cannot be given), the log has been changed to only report raw counts and indicate limitations; all previous "stability" conclusions based on it have been withdrawn.

## capture card

- **Fix capture format string**: Format selection uses stable identifier (width and height + duration + subtype + format type + bit depth + compression), fixes some
  The driver will change the capability table, causing the problem of "selecting 1080p YUY2 but turning on 4K RGB24"; check the negotiation results item by item when reconnecting.
- capture color/HDR: Added input color space (Auto/PQ/HLG/Rec.709) and input range (Auto/Limited/Full) selection,
  Saved per device and compatible with old configurations; manual HDR override is only allowed on P010/P016.
- Added a dedicated entrance for Elgato 4K60 Pro MK.2: read the driver’s private HDR InfoFrame and close the card when receiving native HDR
  HDR→SDR mapping; does not modify other capture cards, nor does it change the global color formula. **This device still needs to be retested with actual cards. **
- **Capture link internal delay** (1440p60 NV12, measured on this machine): 2.3 ms without enhancement, 9.9 ms only with NR, 22 ms with NR+2X,
  NR+4X 26 ms. The extra part of frame generation is **pairing waiting** (you have to wait for the next frame before inserting the intermediate frame), not that the processing time is slower.
- Capture audio and thread resilience: callback copy removal from the mailbox lock, owner wake-up by capture event, compression capture buffer pool reuse, native frame
  256-byte row alignment and single plane single copy, software decoding thread number convergence, audio endpoint change recovery, owner thread MMCSS priority.
- Filter "continuously stuck" driver discontinuity flag (requires timestamp and arrival rhythm to both prove normal); orphan flag, compression
  Input and real breakpoints are still preserved.

## Interface, subtitles and export

- Fix professional mode **white shadow/overlap when scrolling quickly**: panel was previously used `SWP_NOREDRAW` After moving the child window, only asynchronous redrawing and scrolling are performed
  At that moment, the old position pixels were still on the screen (the difference between the measured and stable frames was 4263 pixels, now 0). Scroll instead submit within input message
  The entire frame is hidden, and rows that scroll out of the viewport are hidden. Only visible rows are redrawn once scrolled.
- Enhancement page and frame generation page rearrangement: controls no longer overlap each other;`How to turn on Smooth Motion` When the description is expanded, the entire lower rows will be moved downwards.
  No more covering other controls.
- Subtitles: Keep the set font size by default, double lines will no longer be automatically reduced; the target number of lines can be adjusted and saved.
- New full-screen lock: When locked, the control bar will not pop up due to mouse activity to avoid tonal jumps caused by repeated switching of HDR.
- Output frame limit: turn off/follow the monitor/customize frame rate, **off by default**.
- Other interface and stability fixes: Settings are saved and merged, the diagnostic panel is not refreshed when it is not visible, dragging corners no longer exhausts the stack, and press true when maximizing
  Maximize, write minidump and flush logs when crashing, export manager destruction wait, pause polling reduced to 50 ms.

## NR

- New **Time domain anti-flicker** (off by default): dual history textures, optical flow reprojection, neighborhood consistency, protection zone/feathering and invalid time/
  Cut the lens and reset to retain the HDR signed component; the residual fluctuation of the natural sample source is reduced by about 71–76%. **It is not independent of input denoising. **
- NR adds new nameable presets (save/overwrite/apply/delete), which only cover the NR model, residual, culling area and time domain switches, and do not touch super resolution,
  frame generation, color correction or audio.

## Verification and known issues

Native RTX 5070 threshold: UI contract 384 use cases, render worker 127, fix contract 205, frame generation render D3D12 errors=0,
Backend switch 16, as well as the new settings panel layout and scroll submission regression (including 96/192 DPI and expanded state). frame generation, capture delay,
The upper limit of frame synchronization and output is 30 seconds short test + alternating A/B; the portable package is packaged and verified and runs with smoke.

**Unresolved/Not Claimed**:

- True 1080p→4K super resolution + NR, DLSS 4X/6X still has long gaps, XeSS 4X has insufficient heavy load continuity; **Software submission FPS is not equal to
  Screen refresh rate or visual smoothness**, this version does not claim that "frame generation limitation has been eradicated".
- Independent input denoising is not yet implemented; time domain anti-flicker is not equivalent to source screen denoising.
- Final output frame limiting for XeSS/FSR provider switch chains is still not supported.
- Dolby Vision P5/RPU rebuilds are on hold at user discretion.
- GC551/GC573, Elgato MK.2 real card, multi-monitor, HDR screen look and feel and input-to-photon delay have not been accepted by the publisher;
  This unit only has one physical display, and the synthetic DPI check does not pretend to be a true dual-screen acceptance.
- `display-stats` The relevant conclusions have been withdrawn and no longer serve as any "stable" evidence.

NR and DLSS frame generation belong to **community experimental/community experimental integration** and are not officially certified or officially cooperated by NVIDIA
Or full game native integration. All enhancements are turned off by default on first launch; package does not include personal configuration, credentials or test media.

## Tips for getting started quickly

- ** capture card **: First turn off other software's use of the same card → click "capture" to select device/resolution/frame rate/pixel format → first turn off the enhancement to confirm the basic screen, and then turn on NR, super resolution, and frame generation one by one. In the same mode, try YUY2 / NV12 first. Audio monitoring is turned off by default, select by source `[DirectShow]` or `[WASAPI]`. 
- **Content Rhythm**: When the console game is 30fps and the capture card outputs 60fps, select "capture 60→30fps processing (PS5 30 frames)" in "Content Rhythm"; the real 60fps content keeps the source timestamp.
- **PS5 Streaming**: PS5 is on the same LAN as the computer, PS5 Settings → System → Remote Play is enabled; software click **PS5** to search for the console (if not found, use IPv4 to manually fill it in) → fill in the **PSN Account ID** (not a nickname) → the eight-digit pairing code on the PS5 is still required for the first time. The controller is connected to the computer, DualSense takes priority over USB.
- **Smooth Motion (NVIDIA App driver frame interpolation)**: When only driving frame interpolation, set the software frame generation magnification to **Off frame generation**, then go to NVIDIA App → Graphics → Veyra.exe → AI frame interpolation → On, and then restart the player. When you only want to use software DLSS / XeSS, turn off AI frame interpolation in the NVIDIA App and restart it. Both are allowed to be turned on at the same time, but the superimposed effect has not been verified.
- **NR running version**: Professional mode → Enhanced → NR running version, optional NVIDIA original (RTX 50), community compatible version (RTX 40/50 experimental) or RTX 30 compatible (experimental). The switching will pause briefly, and the previous set of settings will be automatically restored if it fails; manually turn on NR after selecting the version.
- **HDR**: capture follows device metadata by default; when the device fails to report, manually select PQ or HLG, and P010/P016 must be selected (10bit itself does not represent HDR). HDR preview requires the monitor to turn on Windows HDR; HDR video export selects HEVC (Main10 / BT.2020 / PQ).
- **OBS/Screen Recording**: Add "Window capture" and select Veyra, and set the capture mode **Manual** to **Windows 10 (1903 and above)**; "Auto" may select BitBlt, causing the video area to be completely black. The "Live Broadcast Compatibility·Experimental" in the software only switches the display of the swap chain, and it can be turned off by default.
- **Volume and Screen**: Use the up and down arrow keys and the daily mode wheel to adjust the volume; the professional mode screen wheel is for zooming, middle-click to drag and pan, and right-click to restore the fit window.
- **Keep settings**: Only copy the old directory when upgrading `runtime_local/*.v1` and `veyra.ini`;Do not use the old directory to completely overwrite the new version of the running components. Uninstall = delete the unzipped directory after exiting.

## Download / English Summary

Download **Veyra-1.4.4-win64-portable.zip**, extract to a new folder and run Veyra.exe.
**Veyra-1.4.4-source.zip** contains the application source plus the unchanged patched FFmpeg and
RemotePlay dependency source archives. SHA-256 files accompany both downloads.

This release fixes the three independent causes of frame-generation flicker (preview skips, repeated
presents and capture drops no longer reset temporal/provider history), adds a strict FG-cadence switch
(default off = the 1.4.0 admission rule), redesigns frame pacing into three independent controls where
the output cap decides how many frames are actually generated (native DLSS 6X + follow-display:
generated frames −71%, GPU 88.5→62.7%, power 221→174 W), fixes capture-format mix-ups by identifying
formats with a stable key, adds capture color-space/range selection plus an Elgato MK.2 HDR metadata
path, and fixes the professional panel's scroll ghosting (4263 → 0 stale pixels). Known limits:
true-upscale 4X/6X still shows long gaps, XeSS 4X continuity under heavy load is still open,
independent input denoising is not implemented, and submitted FPS is not physical refresh.

## Support and feedback

If this project helps you, you can invite the author for a cup of coffee (scanning the code on WeChat is completely voluntary and does not affect any functions); if you have any questions or want to get the beta version as soon as possible, please join the group.

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.4/docs/images/1.4.4/community-group.png" alt="Veyra communication group / bug feedback / beta version" width="220">
</p>
<p align="center"><small>Left: WeChat sponsorship Right: Veyra communication group (bug feedback and beta version release)</small></p>
