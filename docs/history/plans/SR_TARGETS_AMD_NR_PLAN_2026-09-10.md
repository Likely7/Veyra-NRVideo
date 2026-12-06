# 2K / 8K super resolution and AMD NR access solution

> Current continuation: [Backend switching, real frame rate and audio/video synchronization repair solution](CONTINUATION_REPAIR_PLAN_2026-09-10.md). On the same day, the SR target, XeSS preview and AMD optical flow have been achieved, but the AMD NR ontology has not yet been connected. The "Not yet implemented", S0 next step and Phase tags in the research stages below belong to historical status and are no longer used as the current execution sequence; fixed sources and technical constraints continue to be used as research basis.

Date: 2026-09-10. Status: Plan and source verification completed, product not yet implemented. Phase 7 remains `in_progress`. 

This document supplements [XeSS frame generation and AMD optical flow solution](XESS_AMD_OPTICAL_FLOW_PLAN_2026-09-10.md). Users continue to request the addition of 2K / 8K super resolution options, and are looking for ways to allow AMD graphics cards to run DLSS5; this round follows the "find a method first, write a solution" scope of the previous request, and does not write the research results as supported by the application.

## 1. Conclusion

1. super resolution target increased `2K (2560x1440)`,reserve `4K (3840x2160)`,Increase `8K (7680x4320)`. 2K in this product specifically refers to QHD, not theatrical DCI 2048x1080. The target resolution and DLSS / RTX Video SR algorithm gear are independent, and the old preset defaults to 4K.
2. **AMD does have public projects running NR, and it can no longer be said that it is impossible. ** Three routes have been found: HIP network rewrite, ZLUDA CUDA compatible, and native D3D12/HLSL network rewrite. They didn't rename FSR to DLSS5, nor did they just use AMD optical flow.
3. It is recommended to use MIT's native D3D12/HLSL network rewrite as a candidate for RDNA4 access** and conduct independent correctness experiments first; ZLUDA is reserved as another offline compatibility experiment. The ready-made HIP game mod does not have a public stable SDK, and the current license prohibits packaging and distribution, and it is not a default dependency of Veyra.
4. AMD NR does not equate to AMD support for NVIDIA's SR, NVOF, FRUC, DLSSG, or NVENC. The complete AMD portfolio also has its own super resolution, motion estimation, frame generation and encoding capabilities. The original NVIDIA route continues to be retained, and existing calls cannot be directed to an "AMD DLL".
5. Promised AMD native 4K NR 60fps is not supported by available public data. The following speeds are recorded by the author and have not been reproduced this time; this machine does not have the RX 9070 XT that has been verified for these network transplants.

## 2. Found items and true boundaries

| project | Checked methods and author evidence | Value and Limitations for Veyra |
| --- | --- | --- |
| `danielblnc/DLSS-NR-on-AMD` | The author said that he wrote HIP kernels/memory layouts from scratch and used FSR game input to drive the network; RX 9070 XT is about 1080p 33fps; the latest public release is v0.2.17 | It's likely to be one of the items that users remember. It is proved that there is an AMD network execution route, but the warehouse only has instructions, licenses and notices, and no core source code or directly callable SDK |
| `RedDukeDev/dlss5-image-enhancer-zluda` | Custom NGX CUDA host + own ZLUDA/LLVM fork + HIP, load NVIDIA NR network; author targets RDNA4/RDNA3, RDNA3 involves precision simulation | MIT's compatibility layer code is reviewable. The author clearly stated that the performance is very poor, occasional blank images, and the first compilation takes a long time; currently it cannot be used as a real-time capture commitment |
| `lmxxf/dlss5-on-amd-9070xt-porting` | D3D12 / SM6.10 HLSL wave-matrix, FP8 E4M3, 71-block network; the author said RX 9070 XT, 1080p "Sword Star" 27-28fps, network about 30ms | The core code MIT is suitable for removing the game access layer and encapsulating it into its own NR backend. The current core is hard-coded 1920x1152 padded geometry, which is not yet an arbitrary size library. |
| `zmodelerlover/dlss5-neural-amd` | ReShade calls the third-party AMD runtime; the author only verified RX 9070 XT / PCSX2. 1920x1080 backbuffer, width and height 0.5 scale, 1 pass, about 15-16ms/job, 3932/3960 frames have new corrections | See color preparation, residual backfilling and success statistics. 0.5 means that the width and height are halved and cannot be recorded as 1080p network time consumption. Access dependency specific patched runtime and private offset, do not use its loading path |
| `eikkapine/DLSS5-AMD-Video` | Independent offline video, call the HIP runtime above; the author's 120-frame 1920x1080 sample totals 408.98 seconds, 3.41 seconds/frame, and outputs 24fps | Prove that offline video packaging exists. 3.41 seconds includes extraction, isolation of workers, inference, encoding and verification, and cannot be regarded as pure GPU inference time; 24fps is the file playback rate, not the processing speed |
| `MatheusGViana/dlss-5-amd-project` / `Vodkaman23/DLSS-NR-UE5-Opti-DLL` | The former announces the last experimental update; the latter a short description and four DLLs. Explicit project permission not found for root directory | Reserved as a community reference thread; there is no common SDK with direct reuse and clear identity/license. This round only checks trees and texts, no packages or DLLs are downloaded. |

Two types of propaganda that need correction:

- [issue #130 by danielblnc](https://github.com/danielblnc/DLSS-NR-on-AMD/issues/130) There is a "Native 4K 60+ FPS" title, but the text simultaneously enables FSR, frame generation and multiple configurations, and lacks per-frame NR internal size/completion count. Reviews also reported frame rate drops and weaker effects. It is a user post, not the author's benchmark, and cannot cover the README record of about 1080p33fps.
- The approximately 42dB PSNR of the HLSL rewrite project is the result of the author's fast chain on its own exact reference chain. It is not proof that Veyra's homology is equivalent to NVIDIA's official complete game chain, nor is it a subjective image quality improvement indicator.

## 3. Product contract for 2K / 4K / 8K

### 3.1 Dimensions and interface

The Professional Panel is divided into three adjacent controls:`super resolution resolution` switch,`target resolution` Three options,`super resolution algorithm/quality` Existing selector. Inherit the current theme, take effect in real time, scroll the wheel only and restore the default behavior; the SR shortcut switch on the bottom bar continues to use the saved target without resetting to 4K each time.

| choose | 16:9 output margin | Relative 4K pixel volume | Default policy |
| --- | --- | --- | --- |
| 2K | 2560x1440 | About 0.444 times | Commonly used lighter targets |
| 4K | 3840x2160 | 1x | Old Default/Built-in Default |
| 8K | 7680x4320 | 4 times | Optional experiment target; availability depends on actual backend and resources |

Use a proportional enlargement that contains the target rectangle, and follow the semantics of even output sizes and not actively reducing the original image. For example, from 1448x1086 to 2K, you get 1920x1440, and to 8K, you get 5760x4320. Vertical images will not be stretched into horizontal images. When the longer side of the original image is larger than the target frame, the original size is retained and SR is bypassed, and the large image is not rejected/truncated on the grounds that "2K is selected".

Target, actual SR output, NR internal, FG processing, window/swap chain size are recorded separately. The 8K texture displayed on a 2K screen is just a reduced preview; it cannot be called the screen's native 8K. Live NR is still internally processed at ~1080 and backfilled as clearly marked; native NR is an independent selection.

### 3.2 What should be changed in the existing code?

| document | Status confirmed | Implementation content |
| --- | --- | --- |
| `include/veyra/pipeline/ResolutionPlan.h` | `make` Hardcoded to 3840x2160; the effective upper limit of a single texture is 16384 | New enhanced type SR target and its boundary, default 4K; all sources share the same calculation function |
| `include/veyra/engine/EnhancementSettings.h` | Only SR switch and`videoSrQuality` | New`srTarget`, valid value checksum and complete comparison; do not reuse the quality field encoding size |
| `src/engine/PresetStore.cpp` | Current schema4, supports old schema1-4 | Upgrade schema5 and add targets; old files are interpreted as 4K, unknown values are rejected and the original files are retained. |
| `apps/veyra/SettingsWindow.cpp` | The switch says "super resolution · 4K" | Independent target selection; only the target field is changed for each notification; hidden pages/drafts cannot cover NR gear or FG magnification |
| `src/engine/EngineController.cpp` | Initialization, real-time reconfiguration, and metrics call ResolutionPlan respectively. | Pass the same target in three places; rebuild according to the final size; submit applied only after first frame Evaluate verification, if it fails, restore the old picture and parameters |
| `src/engine/VideoExportJob.cpp` | The ResolutionPlan is shared, but the entrance is still there`>3840/>2160`Leave early | Freeze the target and pass it to the output; remove the product hard-coded early exit, replace it with actual source/texture/backend capability check, and accurately explain the reasons for unsupported |
| `src/sink/NvencD3D12Encoder.cpp` | Currently, the selected codec is directly initialized without querying the maximum width and height. | Add a one-time capability query when opening a job; retain the existing CFR, audio track, partial and integrity check, and do not add frame-by-frame scanning |
| `src/engine/EngineControllerImage.cpp` / `TiledImageProcessor.cpp` | Large image tiles are only NR, retaining the source size; the tile implementation explicitly rejects SR | Connect the full-map SR output plan individually, or explicitly inform that the block input is not applicable to the selected SR; you cannot successfully check the SR but silently ignore the SR |

Even if the input image is originally less than 8K but exceeds the large image threshold after SR, it must be covered. The existing large image branch only branches based on the input area, so it cannot be inferred that 8K enhancement is safe based on "already having large image tiles".

### 3.3 8K backend verification and video memory

A 7680x4320 RGBA16F texture is about 253.1MiB, and RGBA8 is about 126.6MiB. current`EnhanceGraph::createResources`2 real outputs, 6 generated outputs, source/base references and multiple motion/depth/residual textures will also be created; generating textures will still be allocated if FG is turned off. They are not the entire video memory of the NR network, and the entire chain cannot be estimated with the size of one output texture.

It is necessary to check before and after construction:

1. To enumerate the real surviving resources and aliases, use`GetResourceAllocationInfo`Calculate this application allocation; combine`QueryVideoMemoryInfo`and network workspace measured peak values. Consider the coexistence of playback and export, whether old resources are still alive during reconfiguration, and do not rely on Windows video memory paging to maintain virtual availability.
2. Keep the bounded frame pool and the current 4-6 command slots; when you can save unused resources by function, synchronize the descriptor validity and real-time switch reconstruction. You cannot simply delete the texture and leave empty SRV/UAV.
3. The first test is SR-only 1080p to 2K, 1080p to 8K, and 4K to 8K. DLSS SR and RTX Video SR separately verify Create, Evaluate, actual texture size, non-black output and details; D3D12 supporting 16K textures does not prove that these SDKs support 8K.
4. The VSR interface of the official RTX Video SDK 1.1 accepts input/output rectangles; the guides and public pages found this time do not have a capability table that is sufficient to promise any 8K output. Backend support cannot be successfully launched from the UI settings, nor can it automatically pretend to be 8K SR with 4K enhancement and then normal scaling.
5. 8K NR and 8K FG are tried separately; the success of 8K SR cannot be deduced as the success of the whole combination. When resources are insufficient or rejected by the backend, the original session is retained and the actual reason is displayed. It does not silently change 4K, does not cut the wrong algorithm, and does not reduce the native NR selected by the user.
6. This time, keep the existing`FG=base/output`Semantics. In the future, XeSS can display size frame generation, which must be clearly marked as display frame generation, and record the real size such as "8K SR / 2K display FG"; the FG size of existing DLSS/FRUC must not be changed secretly.

8K export gives priority to verification of HEVC, but ultimately depends on GPU/codec.`NV_ENC_CAPS_WIDTH_MAX`, `HEIGHT_MAX`Determined by the initialization results. When H.264 is unavailable, you are explicitly required to select a supported codec, and the encoding format cannot be changed quietly. NR is executed according to the actual export target size; if 8K native NR does not meet the capacity/video memory, the combination will be rejected and replaced with real-time 1080NR output.

## 4. Architectural coupling must be decoupled first for AMD access

Currently it is not only the NR DLL that needs to be adapted:

- `D3D12DeviceContext::initialize`Automatic enumeration only selects NVIDIA;`readAdapterInfo`Also with`isNvidia`as a condition for success. AMD cannot properly build devices along this product path even if enhancements are turned off.
- `EnhanceGraph::initNgxFeatures`in africa`noFeatures/noNgx`The path is unified to create NGX core, query DLSSG and load/create NR objects; only`nr=false`Or FG closure is not enough to establish a pure cross-vendor graph.
- `initNvof`, DLSS SR, RTX Video SR, DLSSG, FRUC and NVENC respectively have NVIDIA dependencies. AMD OF can only replace motion estimation, and XeSS can only increase display frame generation and cannot resolve other dependencies.
- The current shared shader is`cs_6_0`; The native AMD network uses SM6.10 to preview DXC, Agility and FP8 matrix operations, and cannot globally replace all existing shader compilers and then release the version directly.

Recommended minimum bounds to increase:

```text
FrameSource -> Unified Color / PTS / Content Sampling
             -> SR backend
             -> NR backend + same frame Guidance
             -> FG backend / XeSS presenter
             -> Display / WIC / Encoder backend

NVIDIA: Existing SR + NGX NR + NVOF + DLSS/FRUC + NVENC
AMD: FSR1 candidate + D3D12 NR candidate + AMD OF + XeSS2X candidate + AMF candidate
```

This is a follow-up access target, not a list of existing capabilities. Devices are selected based on actual LUID and backend capabilities; all modules in the same session are prioritized for execution on the same physical GPU. You cannot use "AMD display, RTX background calculation" as AMD independent support, nor does it transfer large textures between the native core display and 5070 by default.

NR backend only has network resources, parameters and reset. Color specifications, SR→NR→FG order, residual intensity and protection zone, real FPS, and source/sink still belong to the shared engine. New`NrBackend`There is no requirement to create a universal plug-in market or duplicate players.

## 5. Choices among the three AMD NR routes

### A. Native D3D12 Network: Priority Technology Candidate

Use Kien's MIT network core as a reference/attributable reuse object, do not load its ReShade add-on, and do not intercept game FSR. MIT only covers the author's code and does not cover NVIDIA model weights; the existing Runtime Pack's approval of the specified DLL does not automatically include the extracted model files. First strip the network from the game host and make it optional`AmdNativeNrBackend`Or a standalone thin diagnostic worker, retaining the default behavior of the NVIDIA backend.

The first closed loop is fixed to the real 1920x1080 internal NR, and the top and bottom are filled to 1920x1152 according to the network contract reflection.`native_actual_network70.h`Have network`Create/Run/RecordUnsubmitted`, shared workspace and GPU resource input, indicating that there is no need to rely on game injection to organize calls. However, a large number of layer sizes/ViT token numbers and weight layouts are hard-coded, and you cannot claim to have completed a 2K/4K/8K network by passing in any width/height.

Specific steps:

1. Independently fix the source code, shader, tool chain and data layout versions of the network. Copyright/notice reserved; do not copy`Development`A large amount of dumps, game test data or binaries.
2. Use the official D3D12 capability query to verify linear algebra and specific FP8/FP16 shapes; the "tier10" corresponding to the upstream README`D3D12_LINEAR_ALGEBRA_TIER_1_0 = 0x10`, not the tenth level. The establishment of Tier1 cannot replace the E4M3, matrix shape, simulation mark and PSO creation checks.
3. SM6.10/DXC/Agility only enters candidate targets or processes, and the matching version is fixed. The official Microsoft documentation and actual PSO results shall prevail. Support cannot be assumed based on the name of the graphics card alone; RDNA3/core graphics do not inherit RDNA4 acceptance.
4. The first local weight preparation can only use the 310.8.0.0 DLL that the user already has and has a fixed hash. Just read it, don't change the file, don't get another version from the game/cache/network disk. The upstream README states that about 16GB of "weight and reference dump" is not the final required model package size; the minimum file set, shape, hash and peak memory must be listed from the actual load dependency, and 16GB cannot be packaged alone.
5. First, prove that the full 71-block chain is executed and the output changes with the input, and the upstream skip-block/fault injection/diagnosis shortcut is closed. Compare the self-repetition results, NGX NR same image and color grayscale to verify the motion history, lens cutting, and UI protection. Duplicate/normal sharpening/color shifts are not considered network correct.
6. There are network color encode/decode and temporal feed upstream; the back-end input and output semantics are checked item by item. The outer layer must not be unconditionally laminated again Veyra parity. It is guaranteed to return to a unified linear texture in the end, and use the same frame current→previous motion, actual padding scale and consistent epoch.
7. The buffer/descriptor/temporal resources in the middle of the network cannot be overwritten when the previous frame is not completed. The 64 upstream command-list slots are not 64-frame lookahead, but they cannot be used as Veyra's queuing strategy; they are remapped to bounded submissions based on dependencies, and actual GPU costs and resource peaks are recorded.
8. If the preview Agility must be isolated to workers, use shared GPU resources and fences with the same LUID, and two bounded request slots. If shared resources or synchronization cannot be completed reliably, only the offline diagnostic state is maintained without covering up the normal path CPU pixel readback.

The first stage could be labeled "AMD Experimental NR/1080 Internal Processing" and shows 2K/4K/8K after backfilling the native resolution basemap; this is still not native 4K/8K NR. Existing NVIDIA video exports maintain native policy. AMD's complete export requires native network size/block image quality and AMF acceptance. This 1080 candidate cannot be passed off as a full three-entry completion.

### B. ZLUDA: Offline compatible candidate

The advantage is that you can continue to consume the network in the original NR DLL without having to build a complete weight conversion and HLSL layer first. But it requires a separate NGX CUDA host, ZLUDA/LLVM/HIP, not`nvcuda.dll`Just put it into your existing D3D12 program.

Checked`dlss_cuda.cpp`Indeed create D3D12 shared texture and call`cuImportExternalMemory`, by customizing`ngx_runtime`Call CUDA Create/Evaluate. its frame by frame`evaluate`Execute at D3D12→CUDA boundary`flush_and_wait`, the source code description uses an interoperability path that lacks external semaphore import. The README clearly states that the performance is poor and the image may be black, and the low-latency main image cannot be moved directly.

Single image/small number of continuous frame diagnosis reserved as an independent process to avoid customization`nvngx.dll/nvcuda.dll/nvapi64.dll`Pollute existing NGX load namespace. Upstream includes process environment settings that turn off signature checking, fixed private offset reading, and relaxed loading; Veyra cannot copy these default behaviors and still verify the fixed original DLL. System32 files or global DLL search paths must not be replaced.

Only the original DLL with the same identity, correct output, ability to cancel first compilation, bounded cache/video memory and continuous frame stability will be considered for access as a "slow offline experiment". The first compilation must be observable/cancelable and not be advanced with more than a single 300 second black box test loop. This route currently does not promise real-time 30/60fps.

### C. Off-the-shelf HIP runtime: not integrated by default

The current license of danielblnc is not an open source license: personal, non-commercial use only, redistribution, modification, patching and repackaging is expressly prohibited. The warehouse does not have core source code and stable function interfaces. Although the Zmodeler packaging layer is MIT, its README still says that the runtime is "unlicensed", which has fallen behind the license added by the original author on 2026-09-06. This sentence cannot be used to replace the original license.

If the original author provides an independent texture API and integration license in the future, it can be added`AmdHipNrBackend`;Currently the most direct downstream method is the game FSR hook, private RVA or patched DLL, which conflicts with the boundary of Veyra without injecting or changing the binary. The NVIDIA Runtime Pack approved by the current user cannot automatically overwrite this author's runtime and new weight.

This round will not stop other routes, send messages to the author, download installers or third-party revisions. Both HLSL and ZLUDA code research can be continued independently.

## 6. AMD supporting modules

| module | Access options | unconfused boundaries |
| --- | --- | --- |
| Basic play/capture/picture | Win32/D3D12/WIC/existing decode and color pipelines are initialized according to GPU capabilities. | First verify that the media can be opened independently on AMD when all NVIDIA enhancements are turned off; whether the decoding is hardware accelerated is listed separately, and hardware decoding is not written because the GPU rendering is successful. |
| super resolution | The first candidate is the official MIT FSR1 EASU/RCAS, and XeSS-SR will be evaluated later. | FSR1 is a spatial algorithm and is not equivalent to DLSS SR, RTX Video SR or Neural Detail Recovery; turning off sharpening should also be available |
| optical flow | Add AMD FidelityFX OF according to the previous plan | Shared motion reliability check; do not regard constant confidence as true credibility |
| NR | In this article, route A is a fixed 1080 network experiment, and route B is offline verified. | AMD backend only displays the actual supported parameters and does not blindly insert NGX style/mask/UICorrection keys |
| real-time frame generation | XeSS-FG + XeLL, query by capability, AMD currently belongs to non-Intel, up to 2X | XeSS is a rendering backend; there is no public output texture interface for offline export, and screen recording cannot be used as a pretense. |
| video encoding | Official AMF D3D12 candidate | official`AMFContext2::InitDX12/CreateSurfaceFromDX12Native`and`D3D12AMF.h`The state/fence contract provides access methods; the actual codec/8K capabilities still need to be queried, encoded and decoded to verify |

AMF only replaces the compression encoder and continues to share color conversion, source PTS, CFR determination, audio track mux, task cancellation and existing integrity checks. Do not start a new raw-pipe to export the core. If FG for AMD video export needs to be implemented, a separate backend with an output frame interface is required, and NVIDIA FRUC or XeSS display output counts cannot be regarded as supported.

## 7. Construction sequence and acceptable results

| step | Delivery scope | Evidence that must be passed |
| --- | --- | --- |
| S0 | SR target model, unified size planning, old preset migration | 2K/4K/8K, SR off, source is large enough, 4:3/vertical image/extremely long image, even size, unknown enum, old schema test |
| S1 | Professional UI and engine real-time target switching | Only change the target without changing the NR/FG/algorithm; 2K→4K→8K→2K, pause/play/total enhancement off, failure rollback, layout/wheel check |
| S2 | New size actual GPU closure and export | The two SRs have real Create/Evaluate, size and pixel respectively; 8K resource peak; complete picture output; HEVC capability query/a small number of frames export, the old 4K path does not degrade |
| A0 | Cross-vendor infrastructure and on-demand dependency initialization | After specifying AMD LUID, you can watch videos, capture playback and pictures without NGX/NVOF/FRUC dependencies; the NVIDIA path will not regress. |
| A1 | AMD OF, optional FSR1 | The known displacement/color/size/reset is correct and the actual dispatch can be verified without NR weight. |
| X1 | Original solution XeSS-FG + XeLL | First, verify the agent rendering 2X, input guidance life cycle, real intermediate frames, audio/video and reset in 5070, and then re-verify with AMD |
| A2 | Native D3D12 NR independent 1080 closed loop | Suitable for the actual capabilities of RDNA4, complete network dispatch, non-black/non-original/non-pure color offset, color error and completion GPU time |
| A3 | AMD NR enters shared engine | The motion/current frame/epoch are consistent; the original residual protection does not repeat encoding; 60 transmission → 30 processing, NR-only, and XeSS2X are verified separately |
| A4 | AMD Complete Products and Release Preparation | Native size/blocking strategy, AMF video export, PTS/audio track/cancel, natural image quality, dependencies and package list; the external support list will be expanded after all are passed. |

These are incremental implementation steps and do not change the overall completion status of the old Phase7. S0-S2 does not rely on getting an AMD graphics card; part of the work of A0/A1 and XeSS does not rely on the AMD NR model. A2 encounters real hardware/weight interface issues and should not waste time by repeatedly retesting old RTX use cases.

The independent external upper limit of each test is 290 seconds. First, narrow test for 10-30 seconds, and then 60-120 seconds if necessary. No more than 5 minutes per session, not 5 minutes total for all research/construction. Real cards are still subject to user acceptance; software playback must indicate non-real cards.

## 8. Reverse review and stopping conditions

- The appearance of the control, capability=true, function return success, and screen color change cannot independently prove that NR is correct; complete network execution, valid pixels, same-frame output, and GPU completion must be bound.
- 4K/8K output and 1080 internal NR must be displayed simultaneously. GPU usage, source input fps, file output fps, FG magnification, and real NR completion fps are counted separately, and mixing is prohibited.
- Optical flow estimation quality cannot restore the game's native depth/exposure; it does not cover AMD network or color errors with additional depth models.
- Keep SR → NR → FG, and do not use the order in which third-party games execute NR before FSR as the default Veyra route; experiment in separate columns when comparison is necessary.
- If the candidate has no reproducible benefits, the experimental conclusions should be retained or the integration should be stopped. Multi-pass, sharpening, and temporal smoothing will not be added by default to create a "sense of enhancement."
- Wrong-device, out-of-bounds, TDR, black frames, residual pollution from the previous frame, request success without new network output, and related candidates remain failed. Do not change timeouts, disable validation, or add hidden queues to pretend to be a fix.
- Before a new NR model or runtime enters Release, it must still itemize the source/hash/license and comply with the user release authorization; the source code does not include SDK, model, runtime, dump or test media. This round only documents will be written and no release strategy will be modified.

## 9. Fixed sources

The following are the fixed submissions read in this round; the GitHub description is the author's statement, and the code verification and Veyra actual measurement are separated.

- [Daniel HIP original project](https://github.com/danielblnc/DLSS-NR-on-AMD/blob/057c87324bfd8131c45c6b7e7de7d22ab46844d5/README.md);[Original license](https://github.com/danielblnc/DLSS-NR-on-AMD/blob/057c87324bfd8131c45c6b7e7de7d22ab46844d5/LICENSE); [v0.2.17](https://github.com/danielblnc/DLSS-NR-on-AMD/releases/tag/v0.2.17). 
- [Kien's D3D12 Network](https://github.com/lmxxf/dlss5-on-amd-9070xt-porting/blob/628620a74f3fcd3b5081620bd86308f57fc210a3/README.md);[Core entry and fixed size](https://github.com/lmxxf/dlss5-on-amd-9070xt-porting/blob/628620a74f3fcd3b5081620bd86308f57fc210a3/src/native_actual_network70.h); [MIT](https://github.com/lmxxf/dlss5-on-amd-9070xt-porting/blob/628620a74f3fcd3b5081620bd86308f57fc210a3/LICENSE). 
- [ZLUDA IMAGE PROJECT](https://github.com/RedDukeDev/dlss5-image-enhancer-zluda/blob/7026d5115aa940727e31f6be37eb600c7fab1e9e/README.md);[Actual CUDA/D3D12 bridge](https://github.com/RedDukeDev/dlss5-image-enhancer-zluda/blob/7026d5115aa940727e31f6be37eb600c7fab1e9e/dlss_layer/dlss_cuda.cpp);[Custom NGX host](https://github.com/RedDukeDev/dlss5-image-enhancer-zluda/blob/7026d5115aa940727e31f6be37eb600c7fab1e9e/ngx_runtime/ngx_runtime.cpp);[Referenced by ZLUDA fork](https://github.com/RedDukeDev/ZLUDA/tree/c91676be79d15b57251a7d2fae81483c48409c53). 
- [PCSX2 access and limitation test](https://github.com/zmodelerlover/dlss5-neural-amd/blob/196165ae3a739266022eb0ecb3a78553b3c0434c/README.md). 
- [AMD offline video and 120 frame recording](https://github.com/eikkapine/DLSS5-AMD-Video/blob/9303dfaa14c2ca83e237ff18318bdfc0b767f6fb/README.md). 
- [Matheus last updated](https://github.com/MatheusGViana/dlss-5-amd-project/tree/7b9dcb9c3864fc82fd4e0f7473a6f27c459a0707);[Opti-DLL corresponding snapshot](https://github.com/Vodkaman23/DLSS-NR-UE5-Opti-DLL/tree/3eaa79be6e07331ebdaa5273e5a5df908cddb2e4). 
- [Microsoft linear-algebra competency specifications](https://github.com/microsoft/DirectX-Specs/blob/b7efb10d133a9b6dc0b00b82774cf799ba48a845/d3d/D3D12LinearAlgebraRuntimeFeatureSupport.md); [HLSL WaveMatrix](https://github.com/microsoft/DirectX-Specs/blob/b7efb10d133a9b6dc0b00b82774cf799ba48a845/d3d/HLSL_SM_6_x_WaveMatrix.md). 
- [AMD official FSR1](https://github.com/GPUOpen-Effects/FidelityFX-FSR/blob/a21ffb8f6c13233ba336352bdff293894c706575/readme.md); [AMF D3D12 Context](https://github.com/GPUOpen-LibrariesAndSDKs/AMF/blob/c35f613aea2e5057a688c979e75b1cf24253297e/amf/public/include/core/Context.h);[AMF resources/fence contract](https://github.com/GPUOpen-LibrariesAndSDKs/AMF/blob/c35f613aea2e5057a688c979e75b1cf24253297e/amf/public/include/core/D3D12AMF.h). 
- [NVIDIA RTX Video SDK public instructions](https://developer.nvidia.com/rtx-video-sdk);[Official Guide to NVENC Capability Query](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/nvenc-video-encoder-api-prog-guide/index.html#querying-encoder-capabilities). Section 5.2 of the native RTX Video SDK1.1 original guide has also been checked, and the development file is still ignoring the directory.

## 10. Actual execution and handover of this round

Executed`git status`, `rg`/Source code reading,`gh api search/repositories`And the submission/tree/Release/issues query of the above warehouse,`Invoke-WebRequest`Read fixed version text,`Get-CimInstance Win32_VideoController/Win32_Processor`, `Get-FileHash`and`Get-AuthenticodeSignature`. The research cache is located in gitignored `logs/amd-nr-research-20260910/`, without running third-party scripts, downloading or loading new runtimes.

The local device is the AMD Radeon core display of RTX5070 and Ryzen7 9700X, and there is also a virtual display adapter. The core display PCI device is`1002:13C0`, it is not the RX9070XT that has been verified by upstream; SM6.10/FP8 or AMD network has not been queried on it, so it cannot be accepted as a target card just because the name contains AMD.

The application EXE remains unchanged:`E97B716B99116BEC942262FFEF1612299CBB2F4B0BDA7C308A5BFF318B3B5157`. The original NR is still the designated SHA `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`, 165840496 bytes, 310.8.0.0, signature Valid.

The initial research phase of this article did not include construction, 2K/8K Create/Evaluate, AMD network execution, real card testing, stage gate or independent reviewer passing conclusions. Subsequent implementation on the same day has completed the Release build; on RTX 5070 `veyra_experimental_backend_tests.exe sr2k` and `sr8k` Complete DLSS SR Evaluate three times each, and read back to confirm that it is not black `2560x1440` and `7680x4320` Output; AMD OF independent short test successfully Create/Dispatch/Destroy 48 times, the source image using aperiodic texture is shifted to the right by 2 pixels to obtain canonical `current -> previous` flow `(-2, 0)`, shift 2 pixels to the left to get `(2, 0)`. This verifies AMD optical flow direction, not AMD NR network implementation. No AMD GPUs, AMD NR Networks, Real Cards, Stage Gates, or Independent Reviewers passed the verdict; no changes were committed, pushed, or released. The original working tree for UI flash repair is retained; historical unresolved issues such as native NR performance and FRUC reset pixels are not closed by this solution.

Document inspection passed: local link, code fence and end-of-line blank inspection of the two plans and the handover page;`loop/STATE.json`Parsing and Phase7 status check;`git diff --check`. Research on text caching`git check-ignore`Confirmation is still ignored. These checks only prove document consistency, not new backend or image quality acceptance.

Search error correction: The RTX Video webpage initially used the wrong URL to get 404, and has changed to use the valid link in this section; the README of FSR1 is in lowercase`readme.md`, read successfully after correcting the API directory; several guessed local file paths do not exist, and then press`rg --files`Find the actual location. Once the JOURNAL patch was not applied due to a mismatched title, the correct title was read and then written. They are not GPU test results.

**The next implementation task: S0, add 2K/4K/8K targets, preset compatibility and size testing to shared ResolutionPlan and EnhancementSettings. ** Complete independently verifiable target planning first, and then connect the UI and 8K actual GPU path, and do not block this item with AMD hardware gaps.
