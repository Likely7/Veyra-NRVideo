# Native capture color and real-time scheduling fixes - 2026-09-09

Status: Native fix candidate built; Phase 7 still in_progress. This article is the actual implementation record this time, replacing the "repair has not yet been implemented" in the previous plan. Do not regard software short-term testing as actual image quality, long-term stability, or performance acceptance under the same conditions as other software.

## Latest user decisions

The user first prepared a real card, and then made it clear "**No need to test this, you can be sure it is the conversion of YUY2**". This round stops real card A/B based on this, without opening or occupying the device, directly transforming the confirmed uncontrolled conversion path; using structural pixels and file playback to verify the implementation. It cannot be written that it has been proven step by step that all color bands have only one root cause.

Export integrity checks, existing SR/NR/FG backends, and user default image quality decisions remain. No depth model, OCR, new SDK or front-end rework will be added; NVIDIA DLL will not be modified; no remote publishing operations will be performed.

## Modified production path

### 1. Native capture enters the shared image

Old uncompressed captures are also forced through DirectShow's RGB32 converter. Now YUY2, NV12, and RGB32 all use their own DirectShow receiver and `ConnectDirect` connect. YUY2 does not convert RGB32 first, nor compress it into NV12 first; compressing MJPEG still follows the clearly documented decoding/RGB32 compatibility path. The diagnostic portal can explicitly select the old RGB path. The product UI does not enable this diagnostic switch.

The receiver parses VideoInfo/VideoInfo2, line spacing, plane offset, direction, sample time and color range/matrix. YUV reads top-down for both biHeight symbols, and RGB retains the DIB bottom-up rule. The end-of-line padding is removed, and short samples are rejected before copying; incompatible dynamic formats after concatenation require reopening, and the old size is not used to continue reading. The first time the driver declares the same media type repeatedly, the sample is received normally. The entrance reserved capacity is 1 mailbox, and no unbounded cache is added.

Color sources are clearly marked: explicit full/limited, BT.601/BT.709 takes precedence; missing information uses default values marked as assumed. SDR capture performs a round trip to the sRGB working space based on the display-end encoding value to avoid brightening the display color extracted by YUV based on the camera OETF. Unsupported explicit color types are rejected and do not pretend to support HDR. Whether the real driver provides the correct range still needs to be judged by the user.

### 2. A GPU YUY2 conversion

`Yuy2ToLinear.hlsl` Read Y0/U/Y1/V directly, maintain 4:2:2 chroma, and use the shared SR → NR → FG → output path after reaching the linear FP16 working texture. Range normalization and YUV matrices are done here only once, without intermediate 8-bit RGB quantization. Ultimately there's still normal quantization of the SDR 8-bit output, not end-to-end 10-bit.

When they are of the same size and have no SR, source/work share textures; source/base comparison references share the same saved texture of the same frame, skipping repeated blit/copy. NR inputs of the same size also share the work, skipping identity scaling. Historical textures, leases, barriers, and fences that protect asynchronous rendering are still retained without removing the synchronization that is really needed.

The RGB explicit limited range is also normalized to 16–235. Universal color resolution no longer overrides source-resolved color contracts that are marked assumed.

### 3. Separate capture processing and display deadlines

capture adds a new independent rendering worker with a capacity of two batches (including the batch being displayed). Waiting for subframe display time does not directly occupy the frame fetching/processing thread. When fully loaded, wait for available leases before reading the latest input in the mailbox; history interruption, pause, setting switching, saving and exiting are canceled/drained before changing resources.

Operations on GPU queues and rings are still protected by mutex serialization.`graph.process` Internal waits and FRUC interworking may still block render submissions; this is a limited pipelining improvement and cannot claim full parallelism or the GPU footprint of other software. File playback preserves audio clock and source frame order; export does not use the dropped frames policy.

### 4. Statistics and logs

- The statistics window is cleared after the applied revision actually changes; source frame, generated frame, and commit counts use the same revision base. GPU timestamps are no longer blocked from collection by old source IDs, and GPU samples from older revisions show pending.
- Presents the worker with a direct cumulative statistics window when each batch is completed to prevent the producer from losing intermediate samples due to slow reading. Unpreserve committed subframe count; no false 0ms latency samples are generated without actual commits. Window size zero skips Present without overriding the last valid commit time.
- CPU graph commit time corrects calculation direction. The capture "callback to Present return" is calculated by the actual submission time of the worker, which is still not the physical delay of HDMI to display photons.
- P95 uses up to 1200 samples, 250ms buffering to avoid complete sequencing of each frame. File logs are flushed in batches based on the number of bytes/next write reaches the time threshold. Warnings, errors, and explicit flushes are flushed immediately; there is no background timer to ensure 250ms flushing when idle.

## Modify files

| scope | document |
| --- | --- |
| capture | `include/veyra/source/CaptureMediaType.h`, `NativeCaptureSink.h`, `IFrameSource.h`; `src/source/NativeCaptureSink.cpp`, `CaptureCardSource.cpp` |
| GPU Colors and Resources | `shaders/Yuy2ToLinear.hlsl`, `RgbToLinear.hlsl`; `include/veyra/pipeline/ColorMetadata.h`, `EnhanceGraph.h`; `src/pipeline/EnhanceGraph.cpp` |
| Scheduling/Statistics | `include/veyra/engine/PresentationWorker.h`, `TimingWindow.h`, `EngineController.h`, `VideoPresenter.h`; `include/veyra/diagnostics/GpuTimer.h`; `src/engine/EngineController.cpp` |
| log | `include/veyra/Log.h`, `src/base/Log.cpp` |
| FRUC dependencies | `scripts/package-portable.ps1`: Add a fixed-identity cudart dependency whitelist for FRUC, only modify the script, and do not perform packaging |
| Build/Verify | `CMakeLists.txt`;Added CaptureColorContract, Yuy2Color, PresentationWorker, and LivePresentation tests; adjusted the original CaptureSource test;`tools/capture_color_probe/main.cpp` |

## Actual verification

Evidence catalog:`logs/baseline-repair-20260909/`. The GPU test was actually performed on the native RTX 5070, without using a real card. Each item is executed through an independent sub-process, with an external timeout=290 seconds, and a single execution time of no more than 300 seconds.

Build command (final production binary counterpart `final-build4.log`, exit 0): 

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root 'C:\Users\123\Desktop\Veyra DLSS Video Player' -Preset x64-release
```

| Actual running goals/parameters | result | log |
| --- | --- | --- |
| `veyra_capture_color_tests.exe` | 26 passes: production sink, COM allocator, direction, stride, NV12, short sample, dynamic format | `final-capture-contract.log` |
| `veyra_presentation_worker_tests.exe` | 11 passes: double batch cap, cancel, resume, failed propagation, stat reset | `final-worker-contract.log` |
| `veyra_yuy2_color_tests.exe` | 601/709 × full/limited four groups, maximum error 1/255; display error 0 | `final-yuy2-pixels.log` |
| Same as above `--rgb` | full/limited channel and endpoint, maximum error 1/255; display error 0 | `final-rgb-pixels.log` |
| Same as above `--4k` | Actual 3840×2160, maximum error of four groups is 1/255; display error is 0 | `final-yuy2-4k.log` |
| Same as above `--nr` | 1080p YUY2 true NR implementation, non-black output, display error 0 | `final-yuy2-nr.log` |
| Same as above `--temporal` | 8 frames NR, NVOF Execute 7 times, NR motion 7 frames, display error 0 | `final-yuy2-temporal2.log` |
| `veyra_live_presentation_tests.exe loop/local/fixed_clips/test_av_1080p.mp4 logs/baseline-repair-20260909/final-live-replay2` | 10 passes: actual live worker, NR/2X/4X, pause and change settings/resume, statistics after shutdown, exit | `final-live-replay2.log` |
| Ditto test goals `logs/video-sdk-trial-20260909/known-pan15.mp4 logs/baseline-repair-20260909/final-live-fruc-pan --fruc` | 15fps given pan input, same 10 passes for FRUC backend | `final-live-fruc-pan.log` |
| `veyra_preview_geometry_tests.exe logs/baseline-repair-20260909/final-preview` | fit/zoom/pan/reference/reset pixel regression passes | `final-preview.log` |

NR is the process of modifying the picture. The sourceError in NR mode is not the basic color error acceptance value; these NR tests check the actual execution, non-black output and whether the display color is changed again. Large errors after NR cannot be interpreted as bypass errors, nor can they be used to prove that the subjective image quality of NR is excellent.

The real running log contains NR `CreateFeature result=0x1 (NVSDK_NGX_Result_Success)`, DLSSG `Evaluate ... result=0x1 ... seh=0`, temporal `nvOFDestroy status=0 executes=7`. CPU contract test injects dynamic format errors `0x80040200` Is expected rejection, final failures=0.

Failure is retained faithfully: the d3d9 type/std::abs header file missing in early compilation has been completed; the first temporal test missed the test description `enableNvofStandalone`, the execution count is 0 and fails, and after completing the test settings according to the product configuration, it is 7/7. The first delivery passed all 23 functional checks, but at the end `Get-FileHash` Exit 1 because the module is not loaded in the startup environment, so the entire set of PASS cannot be impersonated. Just ignore the ones in the directory `delivery-env.ps1` from `$PSHOME` Import the system Utility module and rerun without modifying the acceptance script or control hash.

## Independent review and boundaries

Independent read-only reviewer `review_native_capture` Receivers, colors, resource aliases, double-batch leases, reset/drain/destruction and statistics checked. The discovered dynamic media types, RGB limited and statistical boundaries have been revised; final qualification comments: all questions raised in this round are closed, and there are no other unrevised P0/P1/P2 in the scope of review. Reviewer checked the real logs but did not run the GPU itself, nor did it accept the real card.

existing `AGENTS.md`/`README.md` Relative to the drift retention of CONTROL_HASHES, this round does not change the control surface or declare that preflight has passed. Complete Phase 7 is not therefore changed to complete. Not yet complete: connection compatibility and subjective color confirmation of new paths on user devices, same size/same configuration performance comparison, FRUC rebuild costs, intermittent cadence issues, and long-term stability.

Next task: Let users run the new version of the machine to confirm the actual native YUY2 screen; do not automatically restore the canceled real card A/B. If you continue to optimize performance, first save the same input/output size, NR gear, FG backend/magnification stage and waiting time, and then decide on the next modification. Unmeasured reduction in GPU usage is not promised.

Current executable file:`out/build/x64-release/veyra.exe`. root directory `Veyra.cmd` Still pointing to it. There are no updates to the released v0.0.1 Release.

## Final short test summary

The actual command is `powershell.exe -NoProfile -ExecutionPolicy Bypass -File logs/baseline-repair-20260909/delivery-env.ps1 -Root 'C:\Users\123\Desktop\Veyra DLSS Video Player'`. The wrapper only imports the Utility module that comes with PowerShell, and then calls the original `scripts/gates/delivery.ps1`. 

Final exit 0, 23 items passed, 42.569 seconds. result:`logs/delivery/37bd4fedc5604642a2a2afeeca46c99e/result.json`. 1080p 60 times NR, 59 times NVOF, GPU validation errors 0, normal path readback 0; native4K 12 times NR; 4K input real-time playback 240 source frames/239 generated frames, observed absolute lateness P95=1.50ms (not physical delay); image native 4K save, H.264/HEVC 4K 2X CFR Each output of 24 frames while retaining the audio and canceling the export without promoting the complete file are passed.

Final production EXE SHA256:`61618AF18F7B985BD4C1FECA06EBE7A07C30EAA01B2CC0682A217E89EAD3C372`. NR SHA256 is still fixed in both the root directory and runtime_local `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`. 

### FRUC additional repairs and failure records

1. When the new live replay uses FRUC, the first initialization is due to the lack of the local development run directory. `NvOFFRUC.dll` reject. After the old release path was changed to relative runtime_local, the file was not put into the file synchronously on this machine.
2. From an installation with Optical Flow SDK 5.0.7 `NvOFFRUC/NvOFFRUCSample/bin/win64` Copy the fixed file and verify SHA256 first `5A0B6701D30709E25E7E5B92CA46B18AAB1459160CECD4F629872369D85C8B0A` and a valid NVIDIA signature. Then initialize the report `LoadLibrary error=126`. 
3. MSVC `dumpbin /dependents runtime_local/nvidia/NvOFFRUC.dll` Confirm direct dependencies `cudart64_110.dll`. The SHA256 of this file in the same SDK directory is `EDC35E7D0FA3F257BBEDFA7888911080C5696ACDD40B6187B6DD0173F20759AD`, signature Valid/NVIDIA; after copying locally to the same runtime directory, the actual Create/Register/Process result=0, seh=0. Both files were gitignore and the source code was not committed. The packaging whitelist is synchronized to complete the fixed cudart items. Only the syntax check is passed, and packaging is not performed. The old released packages are not changed because of this, and subsequent releases need to bring this dependency.
4. FRUC returns repeated=true under the general test_av_1080p material, which cannot satisfy the test assertion of "effective generation is greater than 0"; reserved `final-live-fruc3.log` Fails and does not count duplicate frames as generated. Replace with an existing one that clearly has translational motion `known-pan15.mp4`, all assertions of the same test pass. Here the test material matches the generated assertions, not lowers the assertions or hides product bugs.

FRUC three pre-failure logs `final-live-fruc.log`, `final-live-fruc2.log`, `final-live-fruc3.log` All are reserved. final `final-live-fruc-pan.log` exit 0, about 10 seconds; still does not represent the overall frame interpolation image quality acceptance of natural scenes.
