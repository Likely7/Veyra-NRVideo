# GPU DIS experimental optical flow access and acceptance records

## Scope and Archive

The user confirmed that the resolution of the PS5 is basically equivalent to that of chiaki-ng. In this round, the previously discussed GPU DIS optical flow was accessed for switching and comparison. The PS5 bitrate/sampling will not be changed, nor will the official high-quality mode interface be invented. No audio buffer settings, no shutdown, no publishing.

Before work begins, another round of three P1 fixes that have been completed but have not yet been submitted is archived as `3ae4d5c`, tag `checkpoint/gpu-dis-preintegration-2026-09-13`. These fixes are not a GPU DIS job for this round. construction branch `codex/gpu-dis-integration`. 

Completion threshold: Original backend can be selected/restored in professional settings, presets can be saved, existing graphs and timings can be reused, and the build has passed; real GPU orientation, reset, and downstream NR/FG tests have passed; licensing and packaging dependencies are complete. No a priori promises are made regarding effectiveness and performance.

## accomplish

1. Optical flow selection increased `GPU DIS optical flow · FAST experiment`, the enumeration is appended to 2; the meaning of NVOF default, FidelityFX and original default remains unchanged. NVOF gear and AMD half resolution still only apply to their respective backends. Hover description explains computing resource competition and experiment boundaries.
2. Only introduce a subset of public DIS source code, fixed upstream `cb7523b5104fc914dc501767c3139b43c2067af7`. FAST, bidirectional, two slots; does not introduce the entire toolbox, SDK, model or GPU Block. Apache/BSD license and source preserved. The shader strictly uses the upstream macros and compilation parameters, and does not simplify the calculation to pretend to be the original algorithm.
3. Existing Source Space Encoding RGB → GPU BT.709 R8 Luminance → DIS Bidirectional Motion → Out-of-Bounds/Non-Finite Value Rejection, Luminance Matching/Round-trip Consistency Confidence → Raw Shared FlowAdapt → NR, SR, DLSSG/XeSS Consumer. The vector is current→previous, the unit is the optical flow input pixel, and the consumer scales once according to the target size.
4. No changes to display colors, PS5 decoding, audio, queue capacity, or playback loops. Optical flow timing follows GpuStage::Flow and enters the current time-consuming card and the total enhancement processing time-consuming. DIS records actual execution counts alone and does not impersonate NVOF calls.
5. The first frame of the shared image /seek/ dropped frames /cut source/size and setting switch reset. The reset frame does not reuse old motion. The provider does not accumulate motion history across frames and only receives adjacent A/B of the current graph. All descriptors are isolated by two parity slots and rewritten after the original upload fence is retired; provider completion points to the next ring submission and the queue is emptied before closing. No extra pass-by-pass CPU wait, regular GPU→CPU readback.
6. Generic D3D12 computation, but this public implementation requires DoublePrecisionFloatShaderOps; if not supported initialization fails explicitly and rolls back with existing settings. Input per-axis transient limit 32–4096 (this is the DIS optical flow input limit, not the imported image/video limit). AMD/Intel graphics cards have not been tested, and full card verification is not claimed to be completed.
7. The package script recursively copies shader subdirectories, preserving the license for this open source subset. Publish/upload not running; NVIDIA whitelist unchanged.

## Documents for this round

- rear end:`include/veyra/guidance/GpuDisOpticalFlow.h`, `src/guidance/GpuDisOpticalFlow.cpp`. 
- Picture connection method:`include/veyra/pipeline/EnhanceGraph.h`, `src/pipeline/EnhanceGraph.cpp`. 
- set up:`include/veyra/engine/EnhancementSettings.h`, `apps/veyra/SettingsWindow.cpp`, `apps/veyra/ui/SettingHelp.h`. 
- Build/Shader:`CMakeLists.txt`, `cmake/VeyraGpuDis.cmake`, `shaders/GpuDisLuma.hlsl`, `shaders/GpuDisValidate.hlsl`, `third_party/gpu-dis/`. 
- test:`ExperimentalBackendTests.cpp`, `RepairFgTests.cpp`, `RepairPresetTests.cpp`. 
- Documentation/packaging: this record, WORKLOG, bilingual README, BUILD, THIRD_PARTY_NOTICES,`scripts/package-portable.ps1`. 

## verification evidence

Build directory `out/remoteplay/product-repair`;Native RTX 5070/616.56. Log directory `logs/gpu-dis-20260913/`, build log `out/gpu-dis-*-build*.log`. Single test is limited to 240 seconds.

Run in vcvars64 environment:

```text
cmake --build out/remoteplay/product-repair --target veyra veyra_experimental_backend_tests veyra_repair_preset_tests veyra_repair_fg_tests --parallel 6
veyra_experimental_backend_tests.exe dis <logs>/dis
veyra_experimental_backend_tests.exe dis1080 <logs>/dis1080
veyra_experimental_backend_tests.exe dis-xess <logs>/dis-xess
veyra_experimental_backend_tests.exe nvof1080 <logs>/nvof1080
veyra_repair_fg_tests.exe dis
veyra_repair_fg_tests.exe dis-sr
veyra_repair_preset_tests.exe <logs>/preset-fixed.v1
```

- DIS 640×360 and 1920×1080: 48 source frames, 46 bidirectional calculations; first frame and direction switching reset do not run old frame optical flow, window resize is included in the test; D3D12 debug error=0. 640 The sample motion median shifts right=(-1.97559,-0.01671) and left shift=(1.90723,-0.00354), which is consistent with the current→previous direction.
- DIS+XeSS: 43 generated frames reported by SDK, 46 DIS, debug error=0. Not screen scan frame rate or visual quality acceptance.
- DIS+NR+DLSS FG: 12 source frames and 11 generated frames all pass non-duplication, non-linear mixing, position and PTS checks, and overwrite is refused when the lease is retained. NR/DLSSG Create/Release result=0x1, seh=0.
- Then add RTX Video SR to 3840×2160, NR 1920×1080: 12 source frames, 11 generated frames, all contentValid=11; the last frame position error is about 1.32 pixels. Non-real PS5 image quality acceptance.
- Default roundtrip ultimately passed (42 existing migration cases also passed). The initial failure was that the new test did not clean up after saving DIS, destroying the number of entries in the subsequent old assertions; the corrected test cleans up and confirms that the recovery read is still equal to the saved DIS setting. The original failure log is retained with results.json; the final additional-results.json contains preset-fixed=0.
- Same 1080p random texture panning, same device, 45 completed GPU optical flow timings each: DIS median 17.2824ms / mean 17.2826ms; NVOF median 1.15165ms / mean 1.21748ms. **This disclosed DIS implementation is significantly slower under this load, should not be changed to the default, and cannot be promoted as a performance improvement. **This is a single synthetic use case and cannot be extrapolated to all GPUs, game image quality, or overall machine latency.

Full incremental build `cmake --build out/remoteplay/product-repair --parallel 6` 115/115 completed.`powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/remoteplay/product-repair` 23/23 passed, 47.156 seconds, evidence `logs/delivery/ca204954e1e64ee4aeddf7a41cf5f1e6/result.json`. This gate mainly covers the existing default NVOF and media/export paths; the DIS evidence is subject to the above special tests.`git diff --check` Passes; package script PowerShell syntax check has no errors. final exe SHA256=`114E00EDD266182BD2556FD1150C487FE3C4B6348112A63AA7706BFCE554BCFA`. patched avcodec-63.dll SHA256=`0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F`, old FFmpeg was not returned. The desktop "Veyra PS5 Beta" shortcut points to this build. No independent Reviewer; code self-inspection. Not yet implemented: real PS5/capture card using new backend, game visual comparison, long-term stress, multi-GPU, HDR screen acceptance, official portable package installation and upload.

User Action: Close and restart desktop PS5 Beta → Pro Mode → Optical Flow and Frame Generation → Optical Flow·Motion Estimation → GPU DIS. Switching to the original image reconstruction and rollback may cause a brief pause; there is no need to re-pair the PS5. The NR/SR/FG parameters and scenes are fixed during comparison, and you can choose to return to NVIDIA NVOF at the end.
