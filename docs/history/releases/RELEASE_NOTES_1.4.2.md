# Veyra 1.4.2

The focus this time: **RTX Video HDR** and **frame synchronization that can be completely turned off**, while integrating player, capture, subtitles and interface fixes after 1.4.1.

## RTX Video HDR: SDR video to HDR

- Professional mode → Enhance → **RTX Video HDR**, adjustable contrast, saturation, mid-grey and peak brightness.
- Access to a shared enhancement chain that can be combined with NR, DLSS / RTX super resolution and frame generation; no duplication of conversions for native HDR input.
- Supports converted HEVC Main10 HDR export. HDR preview requires a compatible HDR monitor and Windows HDR turned on; SDR screens maintain SDR and will not intentionally turn gray. HDR export does not require the machine to have an HDR screen.
- The actual preview status is displayed under the switch, distinguishing between "request to open" and "actual operation". This integrated video version of RTX Video HDR is not the game version of RTX HDR.

<p align="center"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.2/docs/images/1.4.2/rtx-video-hdr-comparison.jpg" alt="RTX Video HDR user test: top off, bottom on" width="720"></p>
<p align="center"><small>Comparison of camera shots provided by the user on the same device: the above picture is off and the bottom picture is on. Photos show the look and feel of the device and do not represent raw HDR pixels or screen brightness measurements; software FPS is not a representation of the physical screen refresh rate.</small></p>

## Frame synchronization: control queuing and rendering pacing on demand

Entrance: Professional Mode → **Sports → Frame Sync**. Off by default, options and settings can be saved.

| Options | Actual effect |
| --- | --- |
| closure | Close the new frame synchronization strategy and retain the normal media clock and necessary frame generation dependencies |
| low queuing | Reduce advance processing and presentation queues and control backlog |
| Uniform presentation · Front-end synchronization | Arrange submission according to media time on the basis of low queuing to avoid crowded submission of a series of frames |
| NVIDIA Reflex · Experiment | Use NVAPI Sleep/markers when there is no frame generation; explicitly fall back to low queuing when enabling frame generation and retain the frame generation magnification |

Display sync also has the option to allow tearing, vertical sync, or automatic; automatic currently uses VSync and will not modify G-SYNC for you. XeSS maintains provider scheduling and does not overlay this set of front-end pacing controls.

Fixed expired generated frames blocking waiting for ready original frames; reduced extra phase margin for some capture DLSS paths. Frame synchronization does not mean increasing GPU computing power, nor does it guarantee reduced latency for all combinations. [Software side delay comparison and test caliber](https://github.com/Likely7/Veyra-NRVideo/blob/v1.4.2/docs/FRAME_PACING_ACCEPTANCE_2026-09-18.md). 

## Other new additions and fixes

- **Window/monitor capture**: Enter the left window icon of professional mode, supporting WGC, DXGI display compatibility, target selection, cropping, mouse pointer and frame rate cap. By default, the refresh rate of the target monitor is used; only the picture is taken, and the sound is played by the original application. Still images do not repeatedly fill frames to make up FPS.
- **Capture card device frame rate**: Manually enter 30, 40 or decimal, 0 will follow the selected format. Negotiate directly with the DirectShow device after reconnecting; clearly report an error when rejecting or returning to other gears, and do not secretly use software to drop frames speed limit. Whether the device supports it depends on the driver and format; automatic removal of game duplicates is not guaranteed.
- **Graphic subtitles**: Add MKV embedded PGS, DVD, DVB subtitle display, retain text subtitles and audio track switching.
- **Color Preset**: You can name it when saving, and provide clear feedback. Fix no response when saving.
- ** capture HDR**: Fix P010's default value when PQ/HLG is clear but the color gamut field is missing, and color anomalies caused by color correction truncation of HDR negative components. When the device does not report HDR metadata, it still needs to be manually selected. P010 itself is not equal to HDR.
- **XeSS**: Fixed issues such as rebuilding rendering resources when zooming; withdrawn the drag pause generation scheme that caused the inability to start, and continued frame generation when dragging the screen.
- **Interface**: Fixed full-screen operation prompt residue, professional mode PS5 button being blocked, settings scrolling residue and selection box hover flickering.
- **Diagnosis**: Break down the cause of "limited frame generation" to avoid showing insufficient input as a GPU bottleneck. 5060 The specific root cause of the problem has not been confirmed, and we do not claim to have solved it completely.
- **Withdrawal of NVIDIA FSR 4.1 experiment**: The image quality did not meet expectations, and the old experimental configuration was migrated to RTX video super resolution "high"; retaining the original DLSS SR, RTX video super resolution and official FSR capabilities.
- Retains 1.4.1's RTX30/40 DLSS up to 6X compatibility fixes, continuous playback frame generation limited fixes, MKV opening and drag optimization, settings saving and export fixes. RTX50 maintains native DLSS paths.

## Download and verification scope

Download **Veyra-1.4.2-win64-portable.zip**, completely decompress and run Veyra.exe. The first time the effect is all off. To upgrade, please unzip it to a new directory, migrate the old configuration if necessary, and do not completely overwrite the old runtime library.

**Veyra-1.4.2-source.zip** contains the corresponding application source code, as well as the unchanged FFmpeg / Remote Play dependent source code package; there is no need to download the source code to run the player.

Native GPU verification environment RTX5070 / 616.56; evidence of TrueHDR creation, execution, NR/SR/FG combination and Main10 export available. The user provided this HDR display comparison photo. The manual frame rate of the capture card has been verified on the OBS virtual camera at 30/40/default 60 FPS. VC-007PRO was not connected this round; RTX30/40 HDR, different physical capture cards and PS5 were not accepted one by one in this round. NR, frame generation compatibility layer and related integrations remain experimental features and do not represent official certification or support from NVIDIA.

## Support and feedback

If this project helps you, you can invite the author for a cup of coffee (scanning the code on WeChat is completely voluntary and does not affect any functions); if you have any questions or want to get the beta version as soon as possible, please join the group.

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.2/docs/images/1.4.2/community-group.png" alt="Veyra communication group / bug feedback / beta version" width="220">
</p>
<p align="center"><small>Left: WeChat sponsorship Right: Veyra communication group (bug feedback and beta version release)</small></p>
