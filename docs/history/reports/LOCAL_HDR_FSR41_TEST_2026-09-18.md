# RTX Video HDR / NVIDIA FSR4 local test

> Withdrawn experiment record: The user requested to stop and roll back FSR4 on 2026-09-18. The old test packages, commands and interface passing results on this page are only for traceability and are no longer recommended to be run. This entry has been removed from the current source code and rollback builds, and RTX Video HDR is retained; subject to CURRENT_STATUS and WORKLOG.

This is a local experimental build based on 1.4.1, unreleased, unmerged main.

The latest conclusion: FSR4 measured by users is obviously blurred, details are lost, and image quality acceptance fails; the following pass is only evidence of the interface/stability at that time. Confirmed fixed model layout does not match 4K request, full fix not yet complete. The user has asked to stop the build; subsequent source code modifications to the HDR status prompt are not compiled. See [ image quality repair record](FSR41_QUALITY_REPAIR_2026-09-18.md). 

## use

- Video HDR: Pro Mode -> Enhancement page, scroll down to RTX Video HDR. Off by default, supports contrast, saturation, middle gray, and peak brightness; settings will be saved.
- Preview requires Windows HDR and an HDR monitor; SDR preview is retained when HDR is not enabled on the current monitor. Off-screen HDR video export does not rely on monitor HDR, using HEVC Main10 / BT.2020 / PQ.
- Native HDR input no longer converts SDR to HDR. Subtitles and OSD are combined after FG. The gaming version of RTX HDR is not included.
- new version `-hdr-fsr41-ui-test` The package already contains an independent FSR4 provider: Professional mode -> Enhanced -> Check super resolution resolution -> Algorithm selection "FSR 4.1 AI (Experimental)". Set up automatic saving; choose other algorithms or turn off super resolution to exit, no environment variables are required. old `-video-hdr-test` The package does not have this interface entry.
- The FSR4 DLL is located in `runtime_local/amd/fsr41-int8/`, does not cover the official FSR. Available to developers `VEYRA_FSR41_PROVIDER` Override experimental DLL path; this variable no longer changes normal FSR options. For details, see `scripts/fsr41/README.md`(Inside the bag `docs/FSR41_EXPERIMENT.md`). 
- FSR4 failure will report and close the SR, without FSR3 success impersonating FSR4. The original runtime library can be freely replaced, and the identity log is not a load lock.

## Actual measurement

Native RTX 5070, driver 616.56/32.0.16.1656. The following is local evidence and does not replace actual measurements of the 30/40 series.

HDR: TrueHDR Create/Evaluate/Release are all 0x1, SEH=0; independent HDR, DLSS 2X/4X/6X, NR+DLSS SR+6X, and native HDR regression pass. The 90-frame HDR export has been confirmed by ffprobe and decoding during the development period for Main10, 10bit, BT.2020/PQ; the SDR export fallback passed when the DLL is missing. The product export ended the scan without recovery. Default roundtrip with 66 legacy formats migrated through. The parameter page has no text overlap in the 1280x800 window, and the slider is grayed out 44 -> 59. It is updated immediately; the current SDR display cannot prove the actual screen HDR effect.

FSR4: CPU smoke and six-slot caller ABI pass. Real ML passes using upstream fixed commits, including R11G11B10 input/output adaptation. Experimental DLL 874496 bytes, unsigned, SHA256 `F6EB66096E80CB9A8C066FA7519CF5C82442D0876C8C7A461F489402A6AD44F2`. 

| test | result |
|---|---|
| 720p -> 1080p continuous processing | 12000 frames, 11675 SRs, 53.24 seconds; command GPU average 1.84 / P95 4.34 ms; video memory 345 -> 388 MiB |
| 1080p -> 2160p continuous processing | 3600 frames, 3502 SRs, 23.39 seconds; command GPU average 1.66 / P95 3.88 ms; video memory 1088 -> 1131 MiB |
| 1279x719 -> 1919x1079 | 90 frames / 87 SRs, D3D12 debug errors=0 |
| NR + FSR4 + HDR + DLSS 6X | NR 12, SR 10, generate batch 10, pixel and parameter change check passed |
| Actual video 720p -> 1080p | The same 60 frames: normal scaling SR=0, FSR3/FSR4 58 times each; the output is not empty and the content is maintained |

Continuous processing is two processes that are restarted separately and cannot be called continuous ten minutes. The GPU time is the entire command list, not the time of the complete playback link or a single SR, and is not equal to screen FPS. If there is no optical flow in the first frame and every 37 frames, the SR will not be performed temporarily, and the count will not be forged; the pending reset will be retained until the next actual dispatch.

The actual video frame PNG is located in `E:/项目/Veyra/tests/fsr41-nvidia-20260918/media-{baseline,fsr3,fsr4}/fsr-frame.png`. Visual inspection of content and geometry shows that FSR4 differs slightly from the baseline and there are edge/tonal differences in the synthetic checkerboard; there is not enough evidence to claim an image quality improvement. This comparison is not a feature film dynamic smear/flicker acceptance.

## Limitations and next steps

The intermediate working class of FSR4 upstream models is fixed at 960x540, and PRE/POST support for different geometries does not equal the native 4K model quality. Video has no game engine jitter, true motion/depth; uses zero jitter, estimated optical flow, constant depth, and fixed exposure. The first time Create was measured was 23.7 seconds, and the subsequent process took about 0.5 seconds; there was still a significant wait for the cold start.

Not implemented: RTX 30/40 new feature matrix, true HDR display/cross-screen, physical capture/PS5 HDR conversion, all color formats and full dynamic image quality scenes. The existing 30/40 DLSS compatibility code has not been modified in this round, but 5070 testing will not be used instead of returning to real cards.

Next steps: HDR monitor and RTX 30/40 native test package acceptance; FSR4 remains experimental until reliable evidence of dynamic image quality is established.

## Products and source code

- HDR submission `3477ed2`, branch `codex/video-hdr-20260918`. 
- FSR branch `codex/fsr41-nvidia-20260918`, the source code is in `E:/项目/Veyra/worktrees/fsr41-nvidia-20260918`. 
- Build, test, log, and temporary files are located respectively in `E:/项目/Veyra/{build,tests,logs,tmp}/{video-hdr-20260918,fsr41-nvidia-20260918}`. 
- Local package directory:`E:/项目/Veyra/test-packages/hdr-fsr41-20260918`. Binary, SDK, movie, and generated model data are not entered into source Git.
