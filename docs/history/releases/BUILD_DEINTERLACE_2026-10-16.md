# Deinterlacing module construction and access

This round adds LGPL avfilter to the independent E drive prefix, and does not recompile/cover the approved player FFmpeg5 DLL, dav1d or proprietary NR/FG components. default `VEYRA_ENABLE_DEINTERLACE=ON`, the selected FFmpeg prefix is required to have the libavfilter header file when configuring. When this compilation option is explicitly turned off, the interface display component is unavailable and the unavailable switch is not left as a valid setting.

Execute in this source tree:

```powershell
python -X utf8 -B -I scripts/ffmpeg/build-deinterlace-module.py --task issues41-45-20261016
```

Fixed FFmpeg n9.0.1 commit `bf1b838f2ab88b4f8fd83443325c782ea0e0f7fa`, upstream ZIP SHA256 `d16837ddbb0963753aa2739971a09b07fe14fe855a6e84f253f851127f99c746`. The script checks the identity and applies the patch in Git, and only enables bwdif/deinterlace_d3d12; uses the native MSVC14.44 and the existing MSYS build tool, and does not submit the SDK/header file/DLL to Git. Repeat compilation and add existing configurations `--compile-only`. 

Output prefix `E:/项目/Veyra/deps/ffmpeg-filter-issues41-45-20261016`;CMake selects the directory as `VEYRA_FFMPEG_ROOT`, the remaining engine/vendor SDK parameters inherit the currently accepted configuration. The module is placed in the same directory as the EXE, and the absolute path is restricted for loading. Old running components from `deps/ffmpeg-subtitle-formats-20261009/installed` Reuse and verify file-by-file SHA; no migration/overwriting of old directories.

logs/commands/config:`E:/项目/Veyra/logs/issues41-45-20261016/ffmpeg-filter`. module metadata `share/ffmpeg/veyra-filter-build.json` Contains DLL/patch/corresponding source code SHA. Complete corresponding source code `E:/项目/Veyra/archives/issues41-45-20261016/FFmpeg-9.0.1-deinterlace-module-source.zip`, including complete upstream source code, actual modifications, build scripts/configurations; does not include compiled DLL or Microsoft SDK. The software portable build script has been cut to this prefix, and the release audit will add the module to the file list and carry the license. Subsequent delivery must deliver this new dependent source code at the same time, and cannot only link the old subtitle FFmpeg source code package; there is no user test package or release in this round.

Automatic de-interlacing is enabled by default, and only processes files/network videos with decoders marking interlacing; priority is given to the D3D12 video processor (CUSTOM/BOB capabilities are determined by the driver), and software decoding uses bwdif dual-field output. Marked progressive video is bypassed directly. The settings are saved and will take effect the next time you open the video. Adaptive mode is not claimed for all drivers; comb videos incorrectly marked as progressive will not be automatically recognized. Capture paths and offline export retain the original behavior.

Test entrance `veyra_network_interlace_tests`:Soft/hardware decoding ×TFF/BFF/1080i/non-zero PTS single frame/progressive/off, repeated seek with EOF full frame number/PTS/flag; GPU readback only exists in test executables. The real EngineController also verifies normal playback and NR+XeSS combination; network verifies HTTP on-demand/RTSP dual streams, cancels connection, UI entry/illegal protocol/privacy and settings saving. See this round’s report and log for details.
