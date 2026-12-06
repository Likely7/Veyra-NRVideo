Windows video player and capture card enhancement tools. Supports video, pictures, capture card real-time preview and PS5 LAN streaming, and can be combined with super resolution, NR picture enhancement and frame generation.

**Assets on this page**:`Veyra-1.4.0-win64-portable.zip`(No need to install the package, just unzip it and use it). For complete changes, see [1.4.0 Update Notes](https://github.com/Likely7/Veyra-NRVideo/blob/v1.4.0/docs/RELEASE_NOTES_1.4.0.md). 

## 1.4.0 Update

**New color page**: a full floating point color chain before all effects (zero overhead when the master switch is off, consistent with the old chain pixel by pixel). The panel is made according to the look and feel of Lightroom: gradient color track, draggable control point curve (monotone cubic spline, black/white points at both ends can be dragged freely), four color grading color wheels, color mixer 8 color point bar + black and white switch,`.cube` LUTs (with input space inspection and rejection), named color presets and `.vpcolor` Import and export, undo/redo, copy/paste, press and hold to see the original image, and the "eyes" of each group are temporarily disabled. Full-link linear light + output jitter (measured grayscale color band 16 px → 5 px); HDR is graded in the linear domain and before tone mapping.

**Fixed (more than 40 items, please refer to the update instructions for each item)**: IMAX/HEVC MKV cannot be opened (new D3D11VA hardware decoding path), exporting the entire slot is missing frames causing failure (honestly filling in a frame instead of forging interpolation), color correction parameters are not real-time/do not refresh when paused, load `.cube` Chances of crashing, no color grading applied when exporting (video and large images), PS5 streaming "cannot connect/cannot open video", only 2 frames left in the native capture format, capture card window not recognized by third-party live streaming tools, Dolby/DTS capture is silent, 5.1 pass-through of AVerMedia GC553G2/PRO/GC575, XeSS 2X silent failure and uneven rhythm at high magnification, RTX 30 After unlocking `FG.Available=false` wait.

**Removed**: AMD FSR frame generation interface entrance (switching back to DLSS is easy to get stuck, and the effect is average); the engine backend is retained, and the old settings will automatically fall back to DLSS and write logs.

## Actual measurement comparison

**MJPEG / Compression capture link** (2 minutes real machine retest, native machine ¥30 UVC, no enhancement)

![MJPEG capture before and after link optimization](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/mjpeg-latency.png)

**YUY2 and other native format capture links** (same baseline, multiple samples each)

![YUY2 and other native format capture link optimization before and after](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/native-latency.png)

**Before and after the color correction link is turned on** (capture card YUY2 1080p60, 2 minutes each; 0.037 ms more GPU per frame, no measurable change in software side delay)

![Delay changes before and after color grading is turned on](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/colour-latency.png)

## known boundaries

- There are no physical measurements of glass-to-glass latency for the capture card → screen; the above table is an in-process metric.
- AVerMedia 5.1 passthrough only has unit testing, which requires actual testing by card holders; 10bit P010, AMD/Intel combination, and full-length playback have not been tested.
- Capabilities after Color Page P1 (Texture/Sharpness/Dehazing, Point Color, Lens Profiles, etc.) belong to subsequent releases.
- HDR exported MaxCLL/MaxFALL is not recalculated (brought as is and marked "Not updated").

## Support and feedback

If this project helps you, you can invite the author for a cup of coffee (scanning the code on WeChat is completely voluntary and does not affect any functions); if you have any questions or want to get the beta version as soon as possible, please join the group.

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/community-group.jpg" alt="Veyra communication group / bug feedback / beta version" width="220">
</p>
<p align="center"><small>Left: WeChat sponsorship Right: Veyra communication group (bug feedback and beta version release)</small></p>
