# PS5 Chroma and Display Sampling Fix

The user authorizes the implementation and shuts down the computer after completion; the audio buffering option is then explicitly revoked and the existing audio link is not changed. Baseline 320f860, archive checkpoint/ps5-sampling-2026-09-13, branch codex/ps5-sampling-repair.

Range: PS5 selectable fine sampling (default), retain compatible sampling for user A/B. Input reconstructs 4:2:0 chroma according to actual chroma_location; if missing, record and use left fallback. The output only uses Catmull-Rom resampling with local clipping when zooming in, retaining pixels 1:1, and retaining the original path when zooming out. This time we do not change the NR/SR/FG execution sequence, audio, scheduling, PS5 bandwidth feedback or add protocol fields of unknown origin.

Sampling options are saved in the existing RemotePlay local settings.ini and will take effect upon reconnection; existing pairing, codec, bitrate, and HDR selections will not be changed. File, capture, and export do not enable this PS5 fine sampling by default.

Not performing screen recognition, PS5 connection or runtime acceptance testing as requested by the user; completing shader and C++ builds, discrepancies and clearly reporting outstanding items. Build pass does not equal image quality acceptance. Update the construction record and WORKLOG, create a local Git archive, and do not push the release. Issue a Windows shutdown request after completion, without using the force close application parameter.

## Implementation results

- `ColorDescription` Added chroma position and explicit PS5 reconstruction switch;`resolveFrameColor` Parse FFmpeg's left/center/top-left/top/bottom-left/bottom. RemotePlay parses the metadata of the current frame. If it is missing, it remains Unknown and uses left fallback in the shader. The first frame log records fine, chromaLocation, and assumedLeft. Missing values do not pretend to be actual metadata.
- `YuvToLinearRgb.hlsl` Only perform four-neighbor chroma interpolation by position when reconstruction is turned on, edges are limited to the visible size, and the decoding padding area is not read. Brightness is still read pixel by pixel. NV12/P010 and software planar upload and share this implementation; the compatibility mode continues to use 2×2 chroma replication.
- `PresentBlit.hlsl` Add Catmull-Rom amplification sampling and local 2×2 range limiting to limit the halo introduced by negative lobes and retain the actual HDR neighborhood values. 1:1 pixel center is read directly; the reduction still uses the original bilinear, and does not pretend to be high-quality anti-aliasing reduction. The reference picture and the normal picture use the same sampling options, and the sRGB encoding is controlled by a flag alone.
- `EnhanceGraphDesc` / `VideoPresenter` Integrating PS5 settings into an existing rendering pass, there are no new queues, new intermediate textures, or normal playback GPU readback; existing GPU rendering timings will include new sampling work. The switch is retained with the configuration rebuild after initialization, and the PS5 restores and reconnects to retain the same connect desc.
- A new "Sampling (valid upon reconnection)" option is added to the PS5 panel: the default is "Fine Sampling · Chroma Reconstruction and Bicubic Scaling"; it can be switched to "Compatible Sampling · Original Method". Choose to click to connect and then deposit `%LOCALAPPDATA%/Veyra/remoteplay/settings.ini` of `FineSampling`. Old pairing, codec, bit rate, HDR, and decoding mode will not change automatically. The content at the bottom of the panel is moved down by 44 logical pixels, increasing the height of the window. Added hover description.
- **The audio buffering option has been withdrawn and has not been added. ** No modifications to audio sync, controllers, stream scheduling or bandwidth feedback. No claims are made that local sampling is equivalent to Portal's official high-quality mode, and no claims are made of fixed 100Mbps, lossless or higher source resolution.

## Build vs. Not Accepted Items

twice `cmd /c out\remoteplay\build-clock-product.cmd` Both exit0, equivalent to MSVC environment execution `cmake --build out/remoteplay/product-repair --target veyra -j8`. 

- first log `logs/ps5-sampling-product-build.log`: PresentBlit PS/VS, YuvToLinearRgb DXIL and C++ main program are completed.
- final log `logs/ps5-sampling-final-build.log`: After adding chroma fallback and help text, the main program is successfully linked.
- Keep existing FFmpeg C4244/WX coverage warnings; no compilation failures this round.`git diff --check` pass.
- Executable file:`out/remoteplay/product-repair/veyra.exe`, follow the desktop "Veyra PS5 Beta" entrance. This is only a local development version, not a new Github Release.
- The user explicitly requested not to test: no automatic regression was run this round, no NR/SR/FG Create/Evaluate was executed, PS5 was not connected, the game screen was not checked, and HDR or GUI visual acceptance was not executed. The previous old sampling test of 320f860 cannot be regarded as passing the new algorithm. The cost of the new sampling GPU has not yet been measured, and there is no guarantee that the look and feel will be improved or the original delay will be maintained.

## Acceptance tomorrow

1. Open the desktop PS5 beta version, keep the same codec, bit rate and display size, turn off enhancement first; select fine sampling and connect.
2. Switch to compatible sampling and reconnect, compare figures, colored thin lines and magnified display with the naked eye; do not count the difference caused by different codecs/magnifications in the two modes into the sampling.
3. If the fine mode is not suitable, keep compatible sampling directly without overwriting the DLL. The complete code fallback point is `checkpoint/ps5-sampling-2026-09-13`, there is no irreversible pair migration in this round.

The only next task is user acceptance of fine/compatible sampling. Source quantification and Portal high-quality protocols are still unresolved research items, and we cannot claim that serious ambiguities have been completely resolved just because of this local fix.
