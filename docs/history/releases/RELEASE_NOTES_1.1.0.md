# Veyra 1.1.0

## Chinese

Download **Veyra-1.1.0-win64-portable.zip**, decompress it completely and run **Veyra.exe** without installing SDK. The attached source code package is for developers to use.

- **Support NVIDIA App Smooth Motion (AI frame interpolation) usage**: Added expandable tutorials below the frame generation magnification in professional mode, using existing interface themes. Frame generation is completed by NVIDIA driver, no additional driver files are downloaded or packaged.
- **Free combination of frame generation**: When only using Smooth Motion, the software selects "Turn off frame generation"; it is also allowed to be turned on at the same time as DLSS / XeSS, without forcing mutual exclusion. The superposition effect has not been verified and is not guaranteed to be better.
- **Extended capture card format**: Native input supports RGB24, RGB32, ARGB32, RGB555, RGB565, YUY2, UYVY, YVYU, NV12, NV21, I420, IYUV, YV12, P010, P016. Fixed the problem of P010 / RGB and other formats being displayed as GUID, and completed the step size, line alignment, UV order and high bit depth conversion processing.
- Retains PS5 streaming and reconnect recovery, capture audio buffer repair, NR / super resolution / internal frame generation, screenshot and export functions.

### How to turn on Smooth Motion

1. Set the frame generation magnification in the software to **turn off frame generation**; NR and super resolution can continue to be used.
2. **NVIDIA App → Graphics → Add/select current Veyra.exe → AI frame interpolation → On**, restart the player after application.
3. When you only want to use DLSS/XeSS, go to the NVIDIA App to turn off AI frame interpolation and restart it, then select the software frame generation. You can also try to combine the two on your own.

The software's "turn off frame generation" and total enhancement switches will not turn off the driver function. Software FPS, time consumption and queue do not include the driver generation part; screenshots and exports do not include driver intermediate frames, audio/video synchronization and live broadcast capture need to be measured in practice. Users have reported that Smooth Motion on this machine is effective and stable, and other graphics cards/drivers and overlay combinations have not been verified one by one. When upgrading to a new path or switching from an old experimental EXE, make sure the NVIDIA App has the current program selected.

The capture format conversion has passed the layout and composite color check, and the specific capture device of the respondent has not yet been accepted by the actual card; P010/P016 support does not mean that the capture card native HDR full link is promised.

Exit the old version and upgrade again; PS5 pairing remains in the current Windows user directory. The seven enhanced runtime files are inherited from the previous version, and the community NR is clearly marked as a modified version, allowing users to replace the DLL. Keep patched FFmpeg and the corresponding source code, build records, and licenses; experimental function boundaries will not be canceled due to changes in version numbers.

## English

Download **Veyra-1.1.0-win64-portable.zip**, extract it completely and run **Veyra.exe**. No SDK installation is needed. The additional source archives are for developers.

- **NVIDIA App Smooth Motion usage support** with an expandable setup guide below the professional frame-generation multiplier. Generation runs in the installed NVIDIA driver; no driver files are bundled or downloaded.
- **Optional stacking**: turn internal generation off to use Smooth Motion alone, or try it alongside DLSS / XeSS without an application-level block. Stacked quality and performance have not been validated.
- **Expanded capture formats**: RGB24, RGB32, ARGB32, RGB555, RGB565, YUY2, UYVY, YVYU, NV12, NV21, I420, IYUV, YV12, P010 and P016. Fixed GUID labels for P010 / RGB formats and added handling for stride, row alignment, UV order and high-bit-depth conversion.
- Retains PS5 streaming/reconnection recovery, capture-audio buffering repairs, enhancement, internal generation, screenshots and export.

### Enable Smooth Motion

1. Set Veyra's internal frame-generation multiplier to **Off**. NR and super resolution can remain enabled.
2. In **NVIDIA App → Graphics**, add/select the current **Veyra.exe**, enable **Smooth Motion**, apply and restart the player.
3. For internal DLSS / XeSS alone, disable Smooth Motion in NVIDIA App and restart. Stacking both is also permitted for experimentation.

Veyra's generation and master-enhancement switches do not disable driver generation. Software FPS, timings and queues exclude driver-generated work; screenshots and exports do not contain driver-generated intermediate frames. A/V timing and recording capture need separate verification. The user reports effective, stable operation on this machine; other hardware/drivers and stacked combinations have not all been tested. Check the program entry after changing executable paths or upgrading from the separate experiment.

Capture conversion passed layout and synthetic color checks; the reporting user's physical capture device remains unverified. P010/P016 support is not a promise of a full native-HDR capture pipeline.

Close the old version before upgrading. PS5 pairing remains in the Windows user profile. The same seven enhancement runtimes, clearly marked modified community NR, user-replaceable DLLs, patched FFmpeg, matching source and licenses are retained. Existing experimental feature boundaries remain.
