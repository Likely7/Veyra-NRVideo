# XeSS frame generation and AMD optical flow access solution

> Current continuation: [Backend switching, real frame rate and audio/video synchronization repair solution](CONTINUATION_REPAIR_PLAN_2026-09-10.md). XeSS preview 2X and AMD optical flow already have code and RTX5070 short test; XeSS actual UI visibility/switching and real output caliber still need to be fixed, and AMD NR body is not connected. The "research only" and phase order in the early stages of this article only represent the current status and do not replace the current acceptance.

Date: 2026-09-10. Status: Research completed; narrow range products have been connected and are still in Phase 7 `in_progress`. This article does not change the stage thresholds or default processing routes.

The current implementation includes unified 2K/4K/8K SR targets, AMD FidelityFX optical flow provider, and Intel XeSS-FG proxy swap chain display backend. RTX 5070 narrow test records AMD OF Create/Dispatch/Destroy success (48 dispatches) and verifies canonical with aperiodic textures `current -> previous` Direction: Shift the source image 2 pixels to the right to obtain `(-2, 0)`, shifted 2 pixels to the left to get `(2, 0)`;XeSS initialization, resource tagging and Present successful (43 SDK generated counts, debugErrors=0); SR 2K/8K output non-black. They only certify the measured SDK call chain on that machine with the known translation direction of the AMD OF, **not ** AMD GPU compatibility, actual scan-out frame rates, image quality, 8K real-time performance, or long-term stability.

Latest expansion: [2K / 8K super resolution and AMD NR access solution](SR_TARGETS_AMD_NR_PLAN_2026-09-10.md). AMD Optical Flow and AMD Implementation NR are two different modules: AMD DLSS5/NR, DLSS SR, NVIDIA FRUC, DLSS Frame Generation, NVENC, or AMD AMF export are not currently available. This article retains the follow-up research route of AMD NR, and existing optical flow implementations cannot be written as AMD DLSS5.

The original user request is "DLSS5 + XeSS FG, providing motion information to the first two with AMD optical flow" mentioned by the author in the research screenshot. The following research, interface contract and acceptance conditions continue to serve as the basis for implementation; the "subsequent implementation" paragraph should be understood based on the current access scope, and the parts that have not yet been actually accepted still need to be completed based on evidence.

## 1. Conclusion and recommendations

This route has a public implementation and official interface, which is worth adding as an optional combination. Veyra continues to use existing NR and super resolution, and adds **AMD FidelityFX optical flow** and **Intel XeSS-FG display frame generation**. They can all target RTX 5070 and do not require the installation of additional AMD/Intel graphics cards; the actual initialization and output must still be verified locally.

It is recommended to verify separately: first add AMD optical flow and compare with NVOF under the same NR configuration; then add XeSS 2X and compare with existing DLSS 2X and FRUC 2X. Keep the existing backend and default values, and decide on recommended combinations only after measuring the benefits.

Boundaries that must be clear in advance:

- The current Intel official documentation clearly states: **Non-Intel GPUs generate at most 1 intermediate frame, which is a 2X total magnification**. Therefore, XeSS 3X/4X on RTX 5070 is not listed as an achievable promise this time. Determine options after applying query capabilities, and don't open up all magnifications just because Magpie has x2-x4 tagged files.
- The public interface of XeSS-FG is on the proxy exchange chain. `Present` There is no public "output intermediate frame texture to the caller" interface found this time. The first batch supports capture preview and video viewing; the DLSS/FRUC path for video export is retained, and the screen recording is not packaged into XeSS offline export.
- AMD Optical Flow runs on compute shaders and may compete with NR/SR for the GPU. It's not offloading NVIDIA work to another AMD card, and there's no proof it's necessarily faster than NVOF.
- Optical flow improves motion estimation, and XeSS changes frame generation and presentation methods; neither can directly eliminate the cost of NR inference itself at fixed resolution. The author's overall experience does not equate to pure NR time-consuming reduction.
- 15/30fps input can be used as an experimental scenario, but Intel documentation recommends a base input of at least 40fps and 60fps recommended. This suggestion is not evidence of an API hard rejection of 30fps, nor can it be ignored with the promise of perfect frame generation for all PS5 30fps scenes.

## 2. Verification of sources and verifiable scope

| source | Fixed identity/status | Confirmed content |
| --- | --- | --- |
| User screenshots | "067 Internal Beta"; no post URL or internal beta build identity | Author claims to be comparing DLSS5, XeSS FG, and AMD optical flow; cannot confirm all modifications to 067 or replicate measurements |
| Magpie `experimental` | `ac1cc8b0f2efc78323898395cc1336bcbecdc276`, Submission time 2026-09-07T20:00:14Z | Already `XeSSFGPresenter`, `AmdOpticalFlowProvider`, shared Guidance and AMD gear; no need to wait for 067 to find out how to access it |
| Magpie Releases | The latest API query for this time is `v0.6.6-experimental`, 2026-09-06 | No public 0.6.7 Release found; do not pass the public code off as the internal test build in the screenshots |
| Native Magpie | `E:/Ai/mg/Magpie-Experimental-x64`, manifest 0.6.6 / `9824d758b162ad3c5b5acc81e2e14c83f138e13d` | XeSS FG tag file actually exists,`libxess_fg.dll` 1.3.1.78, `libxell.dll` 1.3.0.5, `libxess.dll` 2.0.2.68; read-only version for this round, no DLL loaded or copied |
| Intel XeSS official `main` | `de0fb9c1c510661c571164e1418ceca8101dab69` | XeSS 3 SDK, FG guide 1.3, D3D12/C interface, SM6.4 non-Intel support, XeLL dependency, 2X upper limit |
| Intel Official Release | `v3.0.2`, commit `8fe81bdbbaf00b3c1b733fd0d830c333dc84e6f0` | XeLL is updated to 1.3.2.10, which fixes the memory leak of non-Intel GPU stopping Present and still displaying markers, and the frame limit unit error. |
| AMD current official SDK | `60f4ea81909200d8542eca14dccb2628b763a9a3`, the warehouse README is FSR SDK 2.3.0 | Independent Optical Flow context, D3D12 backend, GPU shader, 8x8 block output, SCD and corresponding file license |
| AMD official independent OF instructions | `v1.1.4` / `c6efa6bf7f2027b3ec94f28578bb5965eabb9e55` Optical Flow 1.1.2 documentation within | Input/output, SM6.2, wave, msad4, 7-level pyramid; old documents are used to explain algorithms and are not intended to be the true source of all ABIs in the current SDK |

Intel `main` The differences to v3.0.2 only involve some header files and `inc/MIT.txt`;There are no changes to FG DLL, FG header files and FG guide in this compare list. When implementing, priority is given to locking the official v3.0.2 set of dependencies, and the old XeLL of native Magpie cannot be used as the latest combination.

The public source code/documentation cache is located in the Git ignore directory `logs/xess-amd-research-20260910/{magpie,intel,amd}/`. See the end of the article for the permanent link; subsequent Agents must be checked according to the fixed submission, and the updated ones cannot be `main` Mixed with evidence from this article.

## 3. How to actually connect Magpie

### 3.1 The "effector" file is not the algorithm itself

`src/Effects/XeSSFG/XeSS_MultiFrameGeneration_ZeroMV.hlsl` Declare the magnification, optical flow mode, and gear. The shader itself just returns the input samples. What is actually implemented is `XeSSFGPresenter.cpp`, responsible for XeLL, XeSS context, swap chain, resource tagging and Present.

So putting this HLSL into Veyra will only get a pass-through shader and will not increase XeSS frame generation. Requires implementation of SDK backend and rendering lifecycle.

### 3.2 AMD Optical Flow

public `AmdOpticalFlowProvider.cpp` Call:

```text
ffxGetInterfaceDX12
  -> ffxOpticalflowContextCreate
  -> ffxOpticalflowGetSharedResourceDescriptions
  -> ffxOpticalflowContextDispatch per frame
  -> Sparse R16G16_SINT optical flow densification and scale conversion
  ->motion/confidence is handed over to Guidance consumer
```

The "Performance" setting reduces the input width and height by half, processing about a quarter of the number of pixels; the "Quality" setting is the full input size. Scaling the displacement according to the actual width and height ratio when returning to the consumer does not mean that the inference performance will necessarily increase by four times.

It is not the S10.5 format of NVIDIA NVOF: AMD’s current block displacement cannot be copied `/32`. 8x8 is the grid interval, and the vector cannot be multiplied directly by 8. The specific signs, integer displacements, and pixel centers must be confirmed with known translations.

Publicly implemented AMD `DenseConfidence` It is fixed at 0.65, cleared by first frame/reset, and the SDK itself does not return the NVOF cost surface. This constant is not an estimate of pixel-by-pixel reliability. Veyra should retain existing throwback brightness/out-of-bounds checks and construct confidence levels separately for AMD, without duplicating fixed constants as completion criteria.

### 3.3 XeSS frame generation

Public implementation creates XeLL and associates XeSS, queries `maxSupportedInterpolations`,by `xefgSwapChainD3D12InitFromSwapChainDesc` Establish a proxy exchange chain. Each real frame is marked with motion vector, plane depth, unit view/projection matrix, reset and Present ID, and then calls the agent `Present`. 

it uses `R32_FLOAT` Fixed plane depth and external optical flow, or explicit Zero-MV fallback, do not restore the game's true depth/camera. It can be used as a starting point for Veyra's video adaptation experiments and cannot be called an official video input solution or native game equivalent.

The Magpie host is D3D11, so D3D11/D3D12 shared textures, fences and copies are added. Veyra itself is D3D12, which can directly hand over the same device resources to the SDK, eliminating the need to create a new set of cross-API bridges. The SDK itself may still copy resources and cannot therefore promote zero-copy in the entire chain.

## 4. Compare Veyra’s current implementation

Baseline HEAD:`f6d24d3798e48328c1acc2e7af67b946eee7a7a5`. The working tree has undergone a round of UI flash fixes and is kept intact.

| Current location | status quo | Changes in access requirements this time |
| --- | --- | --- |
| `src/pipeline/EnhanceGraph.cpp` | Real product pictures; held directly `NvOfSession` And call NVOF, densification, confidence; optical flow takes the original source space color | Seal this piece as a real switchable motion provider, retain the original path and return; add AMD provider |
| `include/veyra/guidance/IGuidanceProvider.h` | There is a design interface through which the product diagram does not call the existing NVOF | You can’t just implement a new class and then let the UI switch fakely; complete the device, command context, and ready fence and then really switch it on in the product diagram. |
| `shaders/NvofDensify.hlsl`, `shaders/FlowAdapt.hlsl` | Existing NVOF cost, throwback residual, out-of-bounds processing and consumer scale conversion | Keep NVOF transcoding; add AMD-specific densification/reliability, reuse standard contracts |
| `include/veyra/pipeline/FrameBatch.h` | real/generated color texture lease; no motion/depth lease corresponding to each frame | XeSS must obtain the immutable guidance of the real frame and cannot read the global latest optical flow of the graph during rendering. |
| `src/engine/VideoPresenter.cpp`, `src/gfx/PresentSink.cpp` | Ordinary DXGI swap chain; presenter drawing scaling, black borders, scaling preview and comparison | Add independent XeSS swap chain implementation; reuse common blit/viewport logic |
| `src/engine/EngineController.cpp` | capture renders workers in two batches; files are scheduled by audio/PTS; processing FPS statistics are completed by GPU | XeSS mode only submits real frames, and the SDK is responsible for subframes; avoiding old subframe waiting and XeLL repeated rate limiting |
| `include/veyra/engine/EnhancementSettings.h` | FG is DLSS/FRUC, flow is NVOF third gear | Added two levels of back-end enumeration and independent AMD, keeping the old default meaning; query the actual capacity to determine the magnification |

Existing flow width and height are determined by the real-time/native ResolutionPlan, which is not always the full source resolution. The new UI/log must record the source, flow, SR, NR, FG interpolation area and swap chain size respectively, and different internal sizes cannot be classified into the same "4K" performance conclusion.

## 5. Target pipeline

```text
Video/capture -> Native color analysis -> Content rhythm processing
                         |
                         +-> NVOF or AMD OF -> Reliability check -> Guidance per frame
                         |                                   |
                         +-> SR (optional) -> NR (optional) ----------+
                                           |
                       +-------------------+--------------------+
                       |                                        |
                DLSS / FRUC frame generation XeSS display frame generation
                -> Bounded frame batches -> Real frames with Guidance lease
                -> Legacy Present/Export -> XeLL + proxy swap chain
                                                        -> SDK generates and renders
```

SR is still before NR, frame generation is still after NR; the same color and NR map is used for all sources. Adding a display sink is not equivalent to duplicating a second set of NR/SR engines. Pictures don't do frame generation.

### 5.1 AMD provider implementation contract

1. Adopt the minimum Optical Flow + D3D12 backend + required public shader subset in the current official SDK, locking the same submission; do not introduce FSR4, full sample engine or additional neural models.
2. Use Veyra's D3D12 device, queue and command slot to query shared resource descriptions by API, check SM/wave/format capabilities, shader compilation and each FFX return code. Preserves the SDK's hardware permutation selection and cannot hard force Wave64 on NVIDIA.
3. Provide color semantically explicit input to the optical flow branch. For example, reuse the explicit linear-to-sRGB OF input transformation and declare SRGB; if linear input is selected, set it according to the transfer value supported by that version. You cannot mark linear pixels as SRGB and then do gamma again. The main screen still follows the existing color conversion path.
4. `AMD Quality` The published flow dimensions of ResolutionPlan are used by default;`AMD Performance` The width and height are each halved in this dimension. Log/UI shows actual values. Create another same-size use case when comparing with Magpie's full source size file, and do not secretly treat the fast result of 4K→1080→540 as native 4K optical flow.
5. AMD sparse vectors first complete interpolation and reliability verification within the OF size, and output the same canonical `current -> previous` Pixel motion contract; then adapted to target NR/SR/XeSS scale. Use known +/-X, +/-Y, oblique and odd size experimental confirmation, do not use NVOF `/32`. 
6. When there is no cost surface, confidence is generated by projecting residuals, out-of-bounds, and local ambiguities. The two-way inspection first conducts independent quality experiments, and cannot default to the entire frame of optical flow just for the sake of nominal "better". SCD is one of the inputs of the existing mirror cutting logic and cannot be directly used as a global reset without misjudgment.
7. The same source frame pair, epoch, provider, gear and size are calculated only once, and NR/XeSS shares the results. Resources are retained until all consumer fences are completed; context reset supports first frame, jump, mirror cut, frame drop, reconfiguration and device loss.
8. First record the AMD compute work sequentially, and then study the independent compute queue after proving it is correct. Parallel execution should only be used if it really reduces the critical path, and "asynchronous" naming cannot be used in lieu of gains.

### 5.2 XeSS Display Backend Implementation Contract

**Dependencies and initialization:**

- Added XeSS runtime/swap chain adapter that can be turned off, using fixed official `libxess_fg.dll`, `libxell.dll` and matching header files. XeSS-SR `libxess.dll` Not a required prerequisite for XeSS-FG and does not replace existing DLSS/RTX Video SR.
- DLL external, absolute path loading; all dependencies are missing/unsupported only affect the corresponding backend, and cannot cause the basic player to fail to start. First create the XeLL context, then the XeSS context, associate latency reduction, query capability/properties, and then establish the exchange chain.
- Preferred to be called in the new backend life cycle `InitFromSwapChainDesc`, close and release the old swap chain for the same video HWND. Cannot directly wrap old objects still held by multiple COM references: Official `InitFromSwapChain` The incoming swap chain is released and the reference count is required to be 1.
- Initially only 2X will be opened. Query `maxSupportedInterpolations` And verify the request; return code >=0 may also be a warning/skip frame and cannot always be counted as a valid generation.

**Per-frame input and resource ownership:**

- SDR frame after color using NR, before player OSD. RG16F motion, equal-size depth, frame ID, view/projection, and reset are provided; the fixed plane depth and unit matrix must be clearly stated in the experiment record. No additional default depth model is introduced.
- remove `sourceFrameId / settingsRevision / epoch`, record the previous source ID corresponding to motion. The last real frame of the XeSS agent must be consistent with the previous frame of this optical flow; if the source frame is skipped, reset or the correct frame pair is re-established, the B→A optical flow cannot be used for C→A.
- Attach a guidance lease or secure snapshot texture to each real frame in transit and cannot directly borrow it for the next time `graph.process` will be covered `flowTex_`. Resource and descriptor reuse of color, motion, and depth are subject to consumer fence constraints.
- `RV_UNTIL_NEXT_PRESENT` The input can only be reused in queue order after the corresponding Present; the GPU signal after the Present is additionally recorded as the basis for pool recycling. Use GPU wait across queues; you cannot overwrite resources from other queues just by seeing the function return.`RV_ONLY_NOW` SDK record copying will be required and must be included in the cost.
- The first version adapts motion/depth dimensions to match the video interpolation area. The optical flow calculation resolution and the SDK guidance resolution are recorded separately. Intel guide recommends low-resolution motion, but the header file of the same version has `HIGH_RES_MV` Marked as deprecated/no effect; this flag cannot be relied upon to claim optimization success, and must be verified with actual resource size, results and time consumption.

**Scheduling and UI:**

- XeSS takes over the generation of subframes and subframe pacing. Veyra is still responsible for real video PTS, file backpressure, audio master clock, capture sampling and cancellation; do not construct fake `BatchFrame::Generated`. 
- The PTS/input ready wait for the real frame is placed in `xellSleep` Ex; provide accurate simulation, render-submit, Present markers for a real frame ID. The window does not require game input simulation. The marker only describes the real working range of the application and does not fake the capture delay.
- XeLL's optional frame limiting is managed by its own API; old `PresentationScheduler` The generated subframe deadline no longer stacks behind XeSS. The capture mailbox is still 1; the internal and external queues, source frame age and VSync/VRR need to be measured together, and beautiful FPS cannot be exchanged for deeper buffering.
- `frameRenderTime` Only fill in the real basic frame duration described in the document; 0 is allowed when there is no credible measurement, and cannot be replaced by a single NR GPU ms or the reciprocal of the magnification.
- Player button/frosted glass remains outside video area; existing independent subtitles/OSD layer remains after generation. If subtitles must enter the swap chain, use a public HUD-less/UI composition resource contract. The burned HUD still belongs to the source pixels, and NR's guard rectangle is not automatically equal to XeSS's UI guard.
- Black borders use explicit interpolation subrect; synchronize transition guidance or reset/bypass the transition when aspect ratio, wheel preview zoom/pan changes. If there is no same-frame matching guidance in comparison/split screen, the interpolation will be explicitly stopped temporarily, and two different color histories cannot be interpolated together.
- Pause, minimize, and stop flow to turn off interpolation; seek/cut lens use `resetHistory` Skip frame interpolation. When destroyed, first drain the work, release the backbuffer/proxy COM reference, destroy XeSS, and finally XeLL. Unbounded marker submission cannot continue while stopping Present.
- XeSS does not support DXGI exclusive fullscreen; existing player borderless video full screen can be retained, multi-screen, resize, mode expansion and closing must be verified. There is only one active XeSS agent swap chain per process.

**FPS & Export:**

- The bottom bar "Processing fps" continues to count real source frames GPU completed and cannot be multiplied by 2. Professional diagnostics additionally show proxy application Present rate, SDK `framesPresented` window count,`frameGenResult`, enabled status and discard/reset.
- Intel will `framesPresented` As a source of output frame rate estimates, this is not a physical scan measurement nor does it independently prove that each frame has correct intermediate motion. Must be combined with debug flag/output content observation.
- For video export, the capabilities table indicates that XeSS is currently only available for real-time display; retain the existing export settings and let the user explicitly select DLSS/FRUC/Off, and do not silently change the XeSS export to another algorithm. Existing export integrity checks remain current.

## 6. New options in professional mode

| Control | Options/Behaviors |
| --- | --- |
| motion estimation | `NVIDIA NVOF`, `AMD FidelityFX`;Keep NVOF default. Close only for explicit diagnostics/fallback |
| Optical flow gear | NVOF retains the original three levels; AMD is `performance` / `quality` Two-segment button with actual flow size displayed next to it |
| frame generation backend | reserve `DLSS` / `FRUC`,Increase `XeSS` |
| magnification | XeSS displays optional values according to native capabilities; 5070 is currently expected only `2X`, don't show clickable fake 3X/4X |
| state | requested/applied, rebuilding, rollback reason and actual processing size; do not regard selection success as enhancement success |

All the existing rules of taking effect in real time, rolling back on failure, restoring to default, and scrolling only the page will be used. New enum/default fields keep interpretation of old file values unchanged. The entire parameter panel is not added in daily mode.

## 7. Step-by-step construction and completion threshold

| order | deliver | Must see evidence |
| --- | --- | --- |
| R0 fixed dependency and baseline | Official SDK source, fixed version/file list, existing backend baseline for the same material; optional build targets | Git has no SDK/runtime; actual capability, source/internal/display size, input/EXE/runtime identity can be traced |
| R1 AMD OF minimum closed loop | `AmdOpticalFlowProvider` Called with the actual graph; NVOF original path retained; independent motion diagnosis | FFX Create/Dispatch is successful; positive and negative displacement, odd size, correct after reset; NR-only with the same configuration A/B and GPU time |
| R2 XeSS independent display closed loop | Reusable XeSS runtime/swap chain library, assembled by thin probe; uses real NVOF/AMD guidance | 5070 Actual capability, 2X Present status, visible correct intermediate motion; Zero-MV for diagnostic control only; pause/resume/resize safe |
| R3 product access | Per-frame guidance lease, graph/present backend selection, XeLL scheduling, subtitles/preview/diagnostics | No cross-frame/cross-epoch resource pollution; capture playback and files PTS/A/V; real processing FPS without doubling and fraud |
| R4 Pro Mode and Return | New options, persistence, error prompts, regression of existing UI and existing delivery | Software evidence of current code/EXE binding; original DLSS/FRUC and three-entry functions have no regression |
| R5 user real card comparison | Fixed PS5 30fps scene, captured 60→process 30, comparison backend | Experience, image quality, source frame age and actual frame rhythm; discuss the default recommended combination based on this |

The probe core cannot stay permanently `tools/*/main.cpp`. The recommended new implementation location is `include/veyra/guidance` / `src/guidance` AMD provider,`include/veyra/gfx` / `src/gfx` The XeSS runtime/swap chain; via existing `VideoPresenter` and `EnhanceGraph` use. The interface name is subject to minimal changes during implementation, and no additional general plug-in system is required.

If R1 has no speed gain but can improve motion/NR in specific scenes, it can be retained as a user-selectable quality file; if there is no gain in image quality or performance, stop expanding this candidate. R2 is independent and does not require AMD to win.

## 8. How to prove that the effect is getting better

### 8.1 Separating variables

The same material, GPU/driver, actual SR/NR/FG/swap chain size, SR gear, NR parameters, output refresh method, source processing frame rate and applied revision are compared in the following order:

1. Fixed SR/NR, FG off: NVOF on AMD performance/quality.
2. Fixed NR/SR/optical flow: DLSS 2X vs. XeSS 2X; FRUC 2X single column because its internal optical flow cannot be replaced by this selector.
3. relatively complete `SR + NR + XeSS 2X + AMD OF` with the current complete chain.
4. Native 4K NR and real-time internal NR are separated, without 1080p internal processing to pass off native 4K speeds.

The test input is grouped into 1080p30/60→4K, native 4K18, and native 4K30/60. Check the common scenarios of 30 and 60 first. 15fps is a stress and artifact sample; 30fps → XeSS2X target 60, 15fps → XeSS2X target 30. **You cannot directly compare the GPU usage of XeSS 2X to the old DLSS/FRUC 4X and declare the algorithm faster. **

Reuse the existing capture60→30 sampling option, first do it before graph. Do not send all the enhancements to the repeated 60 frames and then cut them in half in Present; do not fake "30fps content" by rewriting PTS.

### 8.2 Correctness and quality

- Optical flow: known whole/half pixel displacement, positive and negative directions, occlusion, out-of-bounds, thin lines, low texture, fixed text, brightness mutation; observe input, flow and warp residual at the same time.
- AMD must confirm reset first frame and next frame recovery, and cannot continue to use the old context pyramid. Fixed confidence=0.65 does not count as verification passing.
- XeSS: Use official `SHOW_ONLY_INTERPOLATION`, `TAG_INTERPOLATED_FRAMES`, `PRESENT_FAILED_INTERPOLATION` and Present status checks. These debug switches are only enabled for short tests.
- `SHOW_ONLY_INTERPOLATION` The original frame can be displayed on failure, so it alone does not prove success; the SDK count is also insufficient. Combined with debug markers, deterministic panned mid-positions and necessary test recordings/Inspector grabs to exclude duplicate frames, black frames and simple blends.
- Cannot use current `readPresentedFrameForTest` Direct reading of the application backbuffer demonstrates XeSS interpolation since the generated frames are internal to the agent. Diagnostic screen recording is only for verification and does not enter the normal capture or export path.
- When there is no real depth, focus on observing exposed areas, near and far shots, character limbs, subtitles and irregular movements. Sharper still screenshots do not prove temporal stability.

### 8.3 Performance and Cadence

- Record source arrival/processing/intentional sample discarding, valid generation, SDK output count, Present interval P95/maximum value, source frame age, A/V, reset/rebuild time, video memory and in-transit resource limit.
- AMD OF GPU query is separated from preparation/densification/confidence; XeSS Present CPU time consumption is separated from internal GPU interpolation cost. There is no pure kernel time scale that can be accurately obtained and has not been measured. The complete chain throughput, output rhythm and GPU trace are used for comparison without CPU call time.
- First do a 10-30 second narrow test, and then do three 60-120 second fixed configuration comparisons if there are actual benefits. **Independent external cap of 290 seconds per full test, not 5 minutes total for all tests. ** GPU scene serialization.
- Candidate recommendation conditions: The income is repeatable and greater than the fluctuation, the accuracy and natural image quality do not deteriorate, and the smoothness does not depend on increasing delay/queue depth. Do not write "less than 10ms", "GPU60%" or "faster than Magpie" without measurement.

## 9. Dependency and reuse methods

This round did not copy Magpie code into production or introduce new versioned DLLs. AMD OF and XeSS development dependencies still ignore the local directory, and the products are independently connected with their public interfaces, without copying Magpie's entire Renderer/UI.

- AMD's current large SDK is a hybrid license; checked OF `.h/.cpp` and related shaders are in the MIT file manifest, and the source file itself also has an MIT notice. This subset can be used, but file-by-file source, copyright, and complete notice must be retained. The entire Redstone SDK cannot be regarded as MIT.
- Intel `LICENSE.txt` Redistribution of binaries as-is is allowed and license/copyright is retained, modification and reversing is prohibited. Subsequent sets of DLLs, runtime libraries, notices and manifests are externally installed, and the header files are not affected by the `main` Adding some MIT files assumes all are open. This article does not change Veyra's GPLv3; compatibility/required link permissions must be checked when distributing an integrated version, and cannot be determined based on external DLLs alone.
- This project has open source reuse authorization and GPLv3, so it no longer blocks research due to the general "cannot copy competing products"; if Magpie original implementation is used in implementation, the GPL source and corresponding source code obligations shall be retained according to the actual reused files, and third-party binaries will also be checked, and attribution cannot be mechanically changed by name change.
- Official SDK development assets are saved in `third_party_local`, when running `runtime_local` or controlled staging; does not write to source code, Git LFS, or resource files. If a subset of AMD source code needs to be versioned in the future, it can only be introduced separately according to the verified license, and the entire SDK directory cannot be submitted.
- This round does not download/replace/execute the runtime, and does not update the Release or remote end. The machine already has XeLL 1.3.0.5 for observation only; the suspension-related fixes for official v3.0.2 should be included in the selection.

## 10. Results of this round and next step

Actual execution: Git status/log,`rg`and source code reading,`gh api` Query the fixed commits, trees, releases and compares of Magpie/Intel/AMD, and download the official raw documents/source code to the ignore directory; read the native Magpie version; apply and specify NR hash/signature verification. Release builds are then completed and contracts, presets, XeSS and AMD OF short tests are performed.

`veyra_repair_contract_tests.exe` Passed 36 inspections;`veyra_repair_preset_tests.exe` Use temporary default file path to pass;`veyra_motion_validation_tests.exe` The horizontal/vertical confidence verification and D3D12 debug check passed. on RTX 5070 `veyra_experimental_backend_tests.exe xess` Successful completion of XeSS initialization, resource tagging, and Present, logged `generated=43`, `debugErrors=0`; `... amd` Successful completion of AMD OF Create/Dispatch/Destroy, record `amdDispatches=48`, `debugErrors=0`, and the final canonical flow of aperiodic texture translation is right shift `(-2, 0)`, shift left `(2, 0)`; `... sr2k` and `... sr8k` Complete DLSS SR Evaluate three times each, and read back to confirm that it is not black `2560x1440` and `7680x4320` output. Each execution takes less than five seconds. These short tests only prove the native SDK call, resource submission, AMD OF measured direction and measured SR output, but do not prove the real scan output frame rate, image quality, AMD GPU compatibility, real card effect, 8K real-time performance or long-term stability.

This round of application EXE is generated by the current Release build; the specified NR hash is still `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`, signature Valid. There are no modifications to the control surface or original product solution, no push, release or runtime pack changes.

If the query fails, leave a real record: try the Intel Release name `v3.0` Get 404, then use the verified existence `v3.0.2`;once Windows `rg`Literal wildcard paths failed, and structured manifests and actual file enumerations were used instead. None of the effectiveness tests failed or succeeded.

The original next task of this article was AMD optical flow diagnosis for R0/R1, and now the narrow-range implementation and SDK submission testing have been completed. The next step is AMD real machine compatibility, real rendering rhythm and image quality comparison; the subsequent boundaries of AMD NR are still based on [Supplementary Plan](SR_TARGETS_AMD_NR_PLAN_2026-09-10.md) shall prevail. Experimental backends are not currently marked as shippable for AMD DLSS5.

## 11. Original Source

- [Magpie fixed commit for AMD optical flow implementation](https://github.com/SAOG0721/Magpie/blob/ac1cc8b0f2efc78323898395cc1336bcbecdc276/src/Magpie.Core/AmdOpticalFlowProvider.cpp)
- [Magpie fixed commit XeSS rendering implementation](https://github.com/SAOG0721/Magpie/blob/ac1cc8b0f2efc78323898395cc1336bcbecdc276/src/Magpie.Core/XeSSFGPresenter.cpp)
- [Magpie XeSS Effect Marker](https://github.com/SAOG0721/Magpie/blob/ac1cc8b0f2efc78323898395cc1336bcbecdc276/src/Effects/XeSSFG/XeSS_MultiFrameGeneration_ZeroMV.hlsl)
- [Intel XeSS-FG Official Guide and Hardware Limitations](https://github.com/intel/xess/blob/de0fb9c1c510661c571164e1418ceca8101dab69/doc/xess_fg_developer_guide_english.md#requirements)
- [Intel XeLL Official Scheduling Guide](https://github.com/intel/xess/blob/de0fb9c1c510661c571164e1418ceca8101dab69/doc/xell_developer_guide_english.md)
- [Intel FG header file: HIGH_RES_MV is deprecated](https://github.com/intel/xess/blob/de0fb9c1c510661c571164e1418ceca8101dab69/inc/xess_fg/xefg_swapchain.h)
- [Intel v3.0.2 release record](https://github.com/intel/xess/releases/tag/v3.0.2)
- [Intel SDK License](https://github.com/intel/xess/blob/de0fb9c1c510661c571164e1418ceca8101dab69/LICENSE.txt)
- [AMD official Optical Flow algorithm and input and output instructions, v1.1.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/c6efa6bf7f2027b3ec94f28578bb5965eabb9e55/docs/techniques/optical-flow.md)
- [AMD Current Optical Flow API](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/60f4ea81909200d8542eca14dccb2628b763a9a3/Kits/FidelityFX/framegeneration/fsr3/include/ffx_opticalflow.h)
- [AMD’s current Optical Flow implementation](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/60f4ea81909200d8542eca14dccb2628b763a9a3/Kits/FidelityFX/framegeneration/fsr3/internal/ffx_opticalflow.cpp)
- [AMD File-by-File License Checklist](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/60f4ea81909200d8542eca14dccb2628b763a9a3/Kits/FidelityFX/docs/license.md)
