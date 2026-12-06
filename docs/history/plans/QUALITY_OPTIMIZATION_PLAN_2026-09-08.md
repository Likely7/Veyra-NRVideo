# Veyra image quality, 4K super resolution and frame generation optimization solution

Date: 2026-09-08. Code baseline:`f79ef95deb2dc0375e7a2adb936e7d4d4298f93a`. This is a research and optimization plan, and the product implementation has not yet been modified.

## 1. Decision and Scope

**It is worth continuing to optimize, but we cannot promise to achieve the full effect of native access to the game by relying on video images alone. The priorities are: Correct input color and timing → Correct SR parameters → Reliable motion and UI protection → Comparative video-specific super resolution → FG quality tuning. The deep model is first verified for benefits and is not added as a default burden. **

This time the latest decision of the user is adopted: **Export integrity check maintains the status quo**. No additional full-film decoding, frame-by-frame inspection, track scanning or resident analysis tasks after each export. The tests below are all independent short tests in the development stage and do not enter the normal playback or export process.

The decision has been made to continue to retain:

- Windows / C++20 / Win32 / D3D12, direct NGX; three entries reuse existing `EnhanceGraph`, without replacing the entire engine.
- The default real-time file allows approximately 1080p NR internal processing and high-resolution residual backfill; native NR is optional, and video export maintains native processing requirements. The interface faithfully differentiates between "4K output" and "native 4K NR."
- Keep DLSS SR, actual DLSSG 2X/3X/4X, capture, playback and export; newly added candidates will be compared independently first without forced replacement.
- Each test lasts up to 300 seconds, and the cumulative test is not limited to 300 seconds; the actual card delay and experience are still subject to user acceptance.

This solution combines [Original Architecture Audit](../reports/ARCHITECTURE_AUDIT_2026-09-08.md),[takeover plan](ACTIVE_DELIVERY_PLAN.md), [repair plan](REPAIR_EXECUTION_PLAN_2026-09-07.md), [original construction manual](../../../VEYRA_AGENT_EXECUTION_PLAYBOOK_V1.md)with current public information. The suggestion in the architecture audit to "expand the integrity verification of each export" is replaced by this decision; deep access has also been adjusted to verify the benefits first.

## 2. Why are video post-processing different from in-game effects?

Three technologies need to be distinguished: NR changes the material and lighting performance of the picture; SR reconstructs a higher-resolution picture; FG generates the picture at the intermediate moment. NR output size is 4K, which alone cannot prove super resolution quality; FG shows increased frame rate, which alone cannot prove motion correct.

NVIDIA's September 1 research page lists the inference conditions for DLSS5 as the current rendered frame, engine motion vectors, continued timing states, and art control values; renderer scene properties are also used for training supervision. Therefore, "lack of depth maps" cannot be directly identified as the main reason for poor NR performance, nor can training data be confused with runtime required inputs. [NVIDIA Research Notes](https://research.nvidia.com/labs/adlr/DLSS5/)

The engineering judgment for Veyra is as follows, which is an inference based on the above mechanism and the current code:

| difference | impact on performance | What Veyra can do |
|---|---|---|
| Video / HDMI synthesis has been completed | UI, subtitles, anti-aliasing, motion blur, compression losses may have been written to pixels | Reduce subsequent color loss; protect known UI areas; cannot pretend to have separate original layers |
| Optical flow from image estimation | Occlusion, repeated textures, particles, and camera switching are prone to incorrect correspondences. | Bidirectional consistency, out-of-bounds and brightness residual checks, bad area fallback |
| No engine real jitter / depth / camera status | Part of the guidance information for SR/FG can only be approximated | Clarify interface units and fallback; compare algorithms more suitable for ordinary videos |
| The game has artistic controls and content-specific adaptations | The same global "maximum intensity" is not suitable for all materials | Separately adjust structure, shading, and overall variation; create controlled content presets |
| Currently using fixed experiment Feature 18 | Being callable and having output does not prove to be the same as the official game model, configuration and access location. | Fixed DLL identity, optimized for current output, no official game equivalence promised |

The value of in-game access can be seen more specifically from the Odyssey project: it obtains color, game motion vectors, depth and jitter in the TAA path, and then puts NR before subsequent game processing and UI. These conditions cannot be restored intact from the final frame of the capture card. [Odyssey DLAA/NR Access Instructions](https://github.com/SAOG0721/Assassins-Creed-Odyssey-DLAA/blob/e8e46e43e0bde6c47e60d80aaef78f7ea364b380/README.md)

The public main branches of NVIDIA/DLSS and NVIDIA-RTX/Streamline checked this time contain interface materials such as SR/FG. No public NR interface document that matches the native Feature 18 and can directly replace the existing private parameter path was found. This conclusion is limited to the public tree examined this time and does not mean that NVIDIA internal interfaces do not exist. [DLSS SDK Snapshot](https://github.com/NVIDIA/DLSS/tree/a291cc7d2cc642a51566f3dfd5376f635cd1b284), [Streamline snapshot](https://github.com/NVIDIA-RTX/Streamline/tree/e8aaa6eaac968711fb62473d4ae8256dde20919b)

## 3. The actual methods used in similar projects

The following distinguishes between "what the source code/author's experiments show" and "what has been verified on this machine". We did not run binaries of these projects, nor did we replicate their overall performance or image quality claims.

| Project and this fixed version | Practical methods and evidence | Value and Limitations for Veyra |
|---|---|---|
| [Magpie Experimental](https://github.com/SAOG0721/Magpie/tree/ac1cc8b0f2efc78323898395cc1336bcbecdc276), September 7 | Shared Guidance; NVOF forward and backward estimation and cost / backprojection error confidence; experiment SR, NR and FG. The current depth actually comes from ZeroDepth | Prioritize learning from motion verification, resolution adaptation and scheduling. **The latest source code does not run the DAV2 depth model** and cannot continue to use the old version to describe the current architecture. |
| [DLSS5-Reshade-AIO private interface experiment](https://github.com/kibblerz/DLSS5-Reshade-AIO/blob/5112b4f5ed5ed0865cb56709ece751ce53c039f1/lab/PRIVATE-CONTRACT-FINDINGS.md), September 7 | The author conducted pixel experiments on the 310.8 package and found that `ControlMask` and `UIAlpha + Backbuffer` NR action area and UI protection can be controlled separately | It is an important clue to the current UI problem; the resource format, polarity and effect must still be re-verified on the Veyra fixed hash, and you cannot just change the parameter name |
| [DLSS5-Feeder](https://github.com/jlrouzies-fr/DLSS5-Feeder/blob/d69d9174ef055f95a657750db814c93ac1ad6c1d/README.md), September 5 | ReShade scene depth and estimated motion, D3D12 same device path; synthesized DLAA/SR input. UI for normal Present paths is still handled along with the scene | Resource sharing can be studied. The SR of synthetic jitter is an experiment, not a restoration of the original sampling of the game; the README makes it clear that there are still gaps in UI separation |
| [video2dlssnr](https://github.com/DaniilSokolyuk/video2dlssnr/tree/55a4ceb588a419b9b56497aa0b563d0c9e2b6c77), September 3 | There are direct SR/NR and optical flow related implementations; the image SR path can perform multiple offset sampling and accumulation on the same source image | Comparable SR parameters and picture experiments. Repeated resampling does not produce new real video details; no explicit license was found this time, and the code is not reused |
| [2600th/dlss5-video-player](https://github.com/2600th/dlss5-video-player/tree/335ddc4523e3614e6dfc507c7d271b8fe0c71ebb), September 3 | FFmpeg/D3D12, estimated timing guidance and depth proxies, constructing DLSS-like resources for interception; architecture documentation indicates that FG is not available | Does not serve as evidence of "solved high-quality FG"; nor does proxy depth equal true geometry |
| [dlss5-infinity-studio](https://github.com/SamG-Coder/dlss5-infinity-studio/blob/4e936b4c3df4a448a86e197396913491354ba312/README.md), September 1 | DAV2 / DirectML depth, Streamline and offline export; README lists both zero motion and cut lens reset notch | **A deep model does not represent a complete timing quality chain**; it does not force Veyra to connect to Streamline or per-frame depth. |
| [dlss5-visual-enhancer](https://github.com/Merserk/dlss5-visual-enhancer/blob/3ad3da9c259636f80b5681088d711de470c895f7/README.md), September 7 | Gradio / native worker; README claims multiple FG targets and segmented real-time processing; real-time buffering configured for 2–30 seconds, default 6 seconds | You can refer to the offline workflow; second-level buffering is not suitable for Veyra capture card low-latency goals. Target FPS option does not prove a single native FG per frame |
| [mpv official video filter](https://github.com/mpv-player/mpv/blob/master/DOCS/man/vf.rst), accessed September 8 | `d3d11vpp` There is an NVIDIA RTX Super Resolution extension entrance, which is affected by device and driver conditions. | The video-specific SR already has an actual player access route; Veyra prioritizes studying the D3D12 path of the SDK to avoid rewriting it into a D3D11 player. |
| [Video2X](https://github.com/k4yt3x/video2x/tree/7db9c18d6278bbad9c3eda0e4e4ae210f9a688eb), [RIFE original author project](https://github.com/hzwer/ECCV2022-RIFE) | Super resolution and frame interpolation route for ordinary videos; Video2X optional Real-ESRGAN / Real-CUGAN / RIFE, etc. | Suitable as an offline quality reference; native 4K real-time performance cannot be inferred from low-resolution demos, nor can the entire model and Python environment be stuffed into the default software |

**Correction to old competitor documentation: **[September 3 Competitor Audit](../reports/COMPETITOR_AUDIT_2026-09-03.md)The DAV2 path in Magpie belongs to the historical version. Read this time `FrameGuidanceService::_Produce` What is bound is `zeroDepth.depth`;The historical depth provider will be removed in subsequent integration commits. This can only prove the architectural changes, and it cannot be inferred that the author has proved that "depth is useless". [Current Guidance source code](https://github.com/SAOG0721/Magpie/blob/ac1cc8b0f2efc78323898395cc1336bcbecdc276/src/Magpie.Core/FrameGuidanceService.cpp), [Integrate submission](https://github.com/SAOG0721/Magpie/commit/1cde1baedab4d15934720ece4513b6a3fcc7de57)

Also checked out the tutorials and community issues. The tutorial recommends turning on UI correction, and there is feedback from the community that the UI is still abnormal after turning it on; neither of which is enough to prove that the current Veyra switch is effective. Therefore the following conclusions are based on local wiring and pixel experiments. [Igor'sLAB usage tutorial](https://www.igorslab.de/en/install-dlss-5-reshade-compatible-games/),[UI exception feedback](https://github.com/rakanki911/DLSS5-Swapper/issues/27)

## 4. "Strip UI" inspection results

### 4.1 Wiring exists, but actual protection resources are missing

The corresponding item on the current panel is called "UI Correction · Unconfirmed". It goes through setup validation, controllers, shared enhancement graphs, and finally calls `DLSSNR.UICorrection` The integer parameter settings are not simply unconnected UI buttons.

But currently the NR graph is not provided `DLSSNR.UI`, `UIAlpha`, `Backbuffer` or `ControlMask` resource. The FG backend also explicitly marks that its standalone HUD-less/UI/UIAlpha resources are not provided. NR's UI correction and FG's UI synthesis are two different interfaces. Opening the former will not automatically complete the latter.

Source code positioning: [Panel reading and verification](../../../apps/veyra/SettingsWindow.cpp)Lines 32–39; [NR parameter submission](../../../src/pipeline/EnhanceGraph.cpp)Lines 876–893; [FG resource declaration](../../../src/ngx/DlssFgBackend.cpp)Lines 163–175.

### 4.2 Native pixel measurement

Call current products directly on RTX 5070 `EnhanceGraph`, using 1280×720 test images: one set each of static background and moving background, including fixed text, subtitles, numbers, and color HUD bars. Each configuration processes 16 frames, sampling at frames 0 / 3 / 7 / 15; each group of the same scene starts from reset. SR/FG is off, NR and NVOF are on, to isolate the effect of this parameter.

| control | static background | moving background | explain |
|---|---:|---:|---|
| Repeat the same baseline | RGB difference is 0 | RGB difference is 0 | The current experiment is repeatable |
| UI fix 0 → 1, auto mask off | RGB difference is 0 | RGB difference is 0 | No UI switch effect observed |
| UI correction 0 → 1, auto-masking is on | RGB difference is 0 | RGB difference is 0 | Automask does not enable this switch to take effect on the sample |
| Automask 0 → 1 | Full image MAE 0.538; HUD 0.566 | Full image MAE 0.576; HUD 0.543 | Positive control: Automasking changes pixels but is not proven to identify and protect the UI |
| Model strength dropped to 0 | Full image MAE 3.180; HUD 5.314 | Full image MAE 3.482; HUD 5.343 | Positive control: NR output and parameter chain actually work |

MAE is calculated as an 8-bit RGB channel value. The latest effective execution of exit 0 took **4.600 seconds**, including **192 times of NR Evaluate and 180 times of NVOF Execute**; Feature 18 Create returns `0x1 / NVSDK_NGX_Result_Success`, non-null handle, SEH 0. The comparison occurs in memory after the GPU results are read back, but before PNG encoding.

Conclusion: **The current version does not treat this option as a valid "auto-culling UI". It does not change the sampling output in the above two types of scenarios and auto mask on/off combinations. ** This is not proof that "this parameter is never valid in any version and under any content"; this time, instead of automatically clicking on the native control, we checked the control wiring and used the settings API to drive the same product image.

The AIO author's experiments further pointed out: UI correction requires matching protective masks and original image resources; `ControlMask` is 1 to apply NR, while `UIAlpha` Yes 1 means protection, reverse polarity. Combined with the local missing resources, this constitutes the most valuable verification direction for the next step. **It cannot be written that Veyra has completed the resource contract**. [AIO pixel experiment record](https://github.com/kibblerz/DLSS5-Reshade-AIO/blob/5112b4f5ed5ed0865cb56709ece751ce53c039f1/lab/PRIVATE-CONTRACT-FINDINGS.md)

### 4.3 Suggest how to make effective functions

First implement a predictable "protection area", and then discuss automatic identification:

1. Professional mode allows you to frame-select a small amount of UI/subtitle areas and save them as source presets; keep the original experimental parameters faithfully identified and cannot continue to package them into effective automatic elimination.
2. Use guard masks in existing GPU residual composition:`Result = basemap + (1 - protection mask) × NR change`. Completely protected area with no superimposed NR changes; edges slightly feathered. Try to incorporate existing passes as much as possible to avoid independent model and CPU pixel round-trips.
3. For text that has been processed by SR, simply taking the "post-SR base image" can only avoid further damage by NR. When it is necessary to preserve the SR itself, use a reference region scaled with the same geometry from the original source image and specify its sharpness trade-off.
4. Experiment with optional NR resources of all zeros, all ones, rectangle, and single channel with fixed runtime. Access will only be considered after the pixel performance in protected areas and non-protected areas meets expectations. `UIAlpha + Backbuffer` or `ControlMask`. Do not mix motion confidence, NR effect mask, and UI mask.
5. Veyra's own subtitles/OSD continue to be placed after the FG; the source video comes with a HUD that does not have a real transparent layer, and the frame selection may simultaneously retain the motion background in the area. Selecting adjacent real frame protection areas during FG, there will be compromises in update rhythm or edge seams, which cannot be called perfect HUD-less separation.

Automatic text/HUD detection does not enter the default route for the time being: there are not only false detection costs, but also model, video memory and inference costs. If it is done later, it must have time stabilization, source switching clearing, size coordinate transformation and user correction capabilities.

## 5. Execution sequence and specific changes

The recommended target structure is as follows; the dotted lines are guidance data. Use the sharing diagram to verify the module contracts separately, and do not mix the three functions into one enhancement switch. Protection originating from FG with HUD still needs to be dealt with separately as described in Section 4.3.

```mermaid
flowchart LR
    A[source frame and real time] --> B[unified color and reset]
    B --> C [a super resolution or full-size bypass]
    C --> D[NR real-time file or native file]
    C --> E[Residual backfill and NR protection area]
    D --> E
    E --> F[DLSSG and effective frame scheduling]
    F --> G[Own subtitles and OSD]
    G --> H[Display or existing export path]
    B --> M[source space optical flow and credibility]
    M -.-> C
    M -.-> D
    M -.-> F
```

### P0: Correct the input and existing interface, and the income does not depend on the new model

| Task | Current evidence and law changes | Cost and Verification |
|---|---|---|
| Time and reset | Capture packet duration is not filled in. By default, it is known that a zero value will enter the scheduling clamp of about 8.33ms; through the real PTS/duration, unify the historical failures of source switching, seek, cut, drop, resize, pause/resume | Necessary correctness fix, no additional future frames required; short test at 30/60fps with discontinuous PTS |
| Color metadata | The default interpretations of source and graph for missing range / matrix / transfer are inconsistent; unify one parsing to ensure that the actual input enters the correct linear domain | Check with grayscale, skin tones, and color bars; don't rely on NR shading parameters to mask color errors first |
| RGB input | Check image/RGB path for additional chroma loss by bypassing NV12 4:2:0, leaving direct RGB upload path viable | Can reduce text and color edge loss; retain the normal decoding route of the video’s native YUV |
| PNG red and blue channels | The original color block RGB without NR this time is 245/128/38, which is independently decoded into 38/128/245 after being saved in the current PNG.`SetPixelFormat` without checking the actual negotiated format after | Save path channel exchange confirmed; negotiated format mismatch is the specific cause to be confirmed. Modify the encoding format and byte arrangement, and do not expand the integrity check of each export |
| SR parameter contract | The current creation parameters are not explicitly set feature flags; Evaluate is not explicitly filled in `InExposureScale`, no exposure texture or clear automatic exposure; need to compare local NGX header files and official conventions item by item | It is a static risk, and it has not been proven which item caused the visible defect. Fix a single variable and measure the actual output. You cannot just look at the success of Evaluate. |

SR must also confirm input/output size, linear/HDR flag semantics, exposure, subrect, motion units and texture resolution. The motion given to SR by the current graph has been adapted to the output space. You cannot copy other projects without changing the resources. `MVLowRes` Logo**. The vector conventions of the Streamline example also do not mechanically translate to direct NGX. The rasterized video does not have the original jitter of the engine; artificially sampling the same image with offset is an experiment and does not restore the real sampling sequence. [Official DLSS access requirements](https://developer.nvidia.com/blog/how-to-integrate-nvidia-dlss-4-into-your-game-with-nvidia-streamline/)

Related documents: [CaptureCardSource](../../../src/source/CaptureCardSource.cpp), [MediaFileSource](../../../src/source/MediaFileSource.cpp), [EngineController](../../../src/engine/EngineController.cpp), [EnhanceGraph](../../../src/pipeline/EnhanceGraph.cpp),[SR backend](../../../src/ngx/DlssSrBackend.cpp),[Picture output](../../../src/sink/ImageExportSink.cpp). Do local data connection first, instead of reconstructing the entire player.

### P1: Improve the motion reliability of NR and integrate UI protection

The current source-space NVOF is retained, the motion estimation is shared, and then adapted to each consumer separately. The current cost threshold clearing can block some bad vectors, but there is no complete consistency check for out-of-bounds, occlusion and return projection.

It is recommended to verify in two levels: the basic level first adds out-of-bounds/cut lens rejection and low-cost brightness reprojection residuals; the quality level adds **forward and backward optical flow consistency of the same pair of A/B**. The opposite calculation direction does not mean that you have to wait for the next C frame, but it will increase the GPU work and must be measured in real time. NVOF cost cannot independently be regarded as an absolute confidence level. [NVOF Programming Guide](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvofa-programming-guide/index.html),[Bidirectional optical flow capability description](https://developer.nvidia.com/blog/whats-new-in-optical-flow-sdk-3-0/)

Attenuate/clear motion according to the existing contract in motion-untrusted areas, and limit NR changes or reduce historical dependence after independent verification passes. The clearing movement itself does not mean that history is safely eliminated; one cannot claim to have solved smear by simply shortening all vectors. The synthetic mask requires short-term stabilization and lens clearing to prevent the edges of the protected area from flickering on their own.

UI protection is implemented according to Section 4.3. It shares mask compositing facilities with motion reliability, but maintains independent semantics and switches.

Then compare Style 0 / 1 / 2, model strength, structure and light and dark preservation, and total change backfill. Prioritize two types of explainable presets, natural fidelity and strong reconstruction, and reserve fine adjustments by users; we do not claim that a certain untested parameter combination is the best for real people, animations, and games. Do not introduce the default multi-serial NR, nor apply the forum's paper-white value for HDR to the current SDR mainline.

### P2: 4K super resolution retains DLSS and compares to RTX Video SR

**The most worthy candidate for new verification is RTX Video Super Resolution. ** It targets video super resolution and compression artifact processing. The official SDK provides a DX12 interface and supports the RTX 50 series. The input conditions are closer to ordinary videos than game SR. But "better suited to the input type" is the reason for choosing the experiment, not that it has measured clearer or faster. [RTX Video SDK official description](https://developer.nvidia.com/rtx-video-sdk/getting-started)

Compare three paths:

| path | use | decision criteria |
|---|---|---|
| spatial scaling baseline | Determine whether the so-called improvement is just a size change or sharpening | Color, ringing, text and timing stability benchmarks |
| DLSS SR after amended contract | Retain existing capabilities to evaluate the timing details that estimation motion can bring | Actual textures, occlusion edges, motion smearing and GPU cost |
| RTX Video SR Standalone Prototype | Compare compressed videos, low-definition sources, and subtitled scenes | Only enter product options when it is clearly better than the baseline and the cost is acceptable. |

Implementation boundaries: Only choose one main super resolution device in front of NR, and do not superimpose DLSS SR and RTX Video SR by default; native 4K input does not refer to 1:1 output as "super resolution improvement". Preserves the correct aspect ratio, source crop and output dimensions without stretching to create "4K".

The RTX Video SR prototype first verifies the resource format, synchronization and life cycle of the current SDK and evaluates it in the existing D3D12 graph. If it incurs CPU readback, additional device bridging, or significant queuing costs, it is not directly included in the normal path. There is no download or access to the SDK this time; if it is used later, only the modules that are actually needed will be introduced and the HDR range will not be expanded.

### P3: Frame generation prioritizes resolution of error frames and scheduling

There is already DLSSG that actually generates frames, preserving 2X/3X/4X and bounded frame batches/resource leases. The next stage is to check the identity and PTS of each source frame, generated frame and tail occupancy; discard the invalid history during lens cutting, dropped frames, pause and recovery, and prevent old pictures from being inserted into new lenses.

The UI protection of the official FG documentation uses a separate HUD-less/UI resource contract; when only the final video screen is available, it cannot fake a transparent UI or clean background that does not exist originally. [Official DLSSG Access Guide](https://github.com/NVIDIA-RTX/Streamline/blob/e8aaa6eaac968711fb62473d4ae8256dde20919b/docs/ProgrammingGuideDLSS_G.md)

| optimization | Processing method | Promises that should not be made |
|---|---|---|
| Correct A/B timing | Prioritize completion of P0; generate intermediate PTS according to real frame interval, measured present rhythm | Generating FPS does not equal reducing input lag |
| Occlusion and bad motion | Reuse P1 verification results; skip failure generation when unreliable or cutting the lens, and clearly record fallback/placeholder | Duplicate frames do not count as successfully generated frames |
| UI and subtitles | Own OSD post-composite; sourced HUD uses proven protected areas or real exterior layers | Manual rectangular backfill does not equal perfect HUD removal |
| Magnification and budget | Measure GPU time, output rhythm and artifacts step by step; clearly prompt when the load is insufficient, and do not silently change the user's image quality profile | 4X Unable to remedy source frame processing has timed out |
| quality reference | Offline comparison of motion/occlusion processing ideas between RIFE and NVIDIA FRUC | FRUC/RIFE are not DLSSG and their output cannot be passed off as DLSSG |

The NVIDIA FRUC document explains that its frame interpolation involves forward and backward motion and occlusion processing, which can be used for algorithm comparison, but does not constitute Veyra's decision to switch backends. [FRUC Programming Guide](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvfruc-programming-guide/index.html)

Real-time capture generates frames between A/B that must wait until B; additional use of C will increase the source frame wait. The default route does not introduce second-level playback buffering like C or competing products. The offline future frame scheme can be compared separately, and the internal delay of the capture card cannot be regarded as a free lookahead.

### P4: Depth and major architectural changes postponed

The in-depth experiment first answers three separate questions: Is the current NR actually responsive to it? Are current SRs benefiting? Does the current FG reduce occlusion errors? Compare fixed depth, controlled variation and estimated depth, using the same input and motion to avoid changing multiple variables together.

The relative depth cannot be used as the engine's projection Z without adaptation; the units, near and far directions, spatial resolution and historical rules of different modules need to be independently verified. Enter DAV2 Small/DirectML, temporal stabilization, and GPU-resident resource designs only if they yield stable visual gains. Does not default to adding per-frame depth inference, OCR, or heavy model dependencies.

Hardware decoding is worthy of subsequent recovery, but it must also be supplemented with lens cut detection and reset of the hardware frame path. It cannot just be `preferHardwareDecode` Change to true. The unified Guidance interface can be extracted along with the actual functions, without rewriting the shared engine, adding three sets of backends, or tearing down more processes just to make the "architecture look complete".

## 6. Choice of matters in the original plan

| Original plan/audit matters | Optimization judgment of this round |
|---|---|
| Frame color, PTS/duration, unified history reset | Must do, highest priority |
| source-space flow, multi-signal confidence | Keep and enhance; start with cheap rejection conditions, then test A/B two-way costs |
| Depth Anything V2 | Keep optional research directions; prove the benefits first, and do not enter the default workload for the time being. |
| C-frame verification, offline bidirectional complete branch | Suspended; A/B bidirectional optical flow inspection does not need to wait for C, a small closed loop should be done first |
| Integrity scan for each export | **Maintain status quo as determined by users, no expansion** |
| PNG channel swap | Fix proven coding correctness issues without increasing inspection burden |
| SR/FG parameters, real state, effective UI protection | It must be replenished, it is a product quality problem that has been exposed. |
| RTX Video SR | Added independent control candidates; inclusion will be determined based on local image quality/cost |
| hardware decoding, video memory access | Subsequent processing will be based on actual bottlenecks; color/timing/UI repairs will not be preempted |
| MKV/AAC/Full Subtitles/Restore and other product range | Keep the existing range and gap records, do not mix them into this image quality optimization work package, and do not pretend to complete it. |
| Engine injection, Streamline migration, default multi-model, multiple NR | This plan does not use |

## 7. Verification methods and lightweight constraints

The following is a development experiment, not a check system attached to user playback/export.

| object | Samples and methods | What must see |
|---|---|---|
| basic correctness | SDR grayscale/color bar, RGB picture, 30/60fps, seek/cut lens/resize | Channels, color levels, real frame duration, all history reset |
| NR | Faces, games, animations, fine textures, dark fields; fixed parameters and the same history, original image/low intensity/candidate blind ratio | Naturalness, structure preservation, text damage, flickering after motion alignment; the reshaping effect cannot be evaluated only by the PSNR of the original image |
| UI | All zeros / all ones / rectangular mask, static HUD + moving background, subtitle replacement | Protected areas abide by the composite contract, non-protected areas are still enhanced, and edges do not flicker; both positive and negative comparisons must be |
| 4K SR | Downsampling and reconstruction of known 4K sources, as well as truly compressed low-definition footage | True details, text, ringing, motion stability, color; correct output size is just a must |
| FG | Fast panning, occlusion, emerging objects, particles, mirror cutting, HUD | Whether the intermediate frame is valid, time position, repetition/placeholder distinction, presentation rhythm |
| cost | The same GPU/input/parameters, record the GPU time and video memory of each pass after warm-up | Average sum P95, queuing/CPU waiting; no commitment to increase percentage before actual testing |

Each experimental process is set to have an exit limit of no more than 300 seconds, and logs are retained for failures. The same group changes only one factor, saving input, source/EXE/runtime identity, configuration, repeated baseline and positive control.

Resource principles: The default number of new models is zero; the normal path does not increase GPU → CPU pixel readback; does not increase unbounded history; masks that can be integrated into the existing residual/color pass do not open a new heavy processing chain. A/B two-way, RTX Video SR, depth and other overheads need to be measured, and the default file cannot be added silently before the benefits are proven.

The first closed-loop implementation recommendation: **P0 frame duration and color contract fix**. Then complete the existing SR parameter verification and UI protection. Neither backend selection nor in-depth experimentation should take precedence over getting these fundamentals right.

## 8. Evidence and boundaries of this execution

Actual execution: local source code/document reading, Git status and identity check, GitHub API and public data verification, isolation diagnostic program construction and RTX GPU short test. No new product EXE was built, all delivery gates were not run, real card acceptance was not performed, new SR/FG performance was not tested, and third-party projects were not confirmed for native speed or image quality.

This time, no changes have been made to the application source code, user configuration, SDK/runtime, or access protection; only this solution has been added, and the recommended instructions and WORKLOG for the architecture audit have been updated. The public data cache and temporary diagnostics are located in a directory ignored by Git `logs/research/20260908/`, not copied to the product source code or uploaded. The third-party reference mechanism does not mean automatically obtaining code/SDK/runtime distribution rights, and the existing project license boundaries are maintained.

Apply EXE SHA256 to keep:

```text
7EEA31511FFA649F3E6B0829F5D1D3A5D454010167A70137786D4430F71E9514
```

The actual NR file used is still the specified 310.8.0.0, 165840496 bytes, valid NVIDIA signature:

```text
E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E
```

The latest experimental command (in the project root directory):

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\logs\research\20260908\build-run-ui-probe.ps1
```

This script only borrows the compilation parameters and product libraries of the current build, and compiles a self-written probe in the ignored directory; it runs using a windowless process, and the internal test cutoff is 245 seconds, and the external watchdog is about 275 seconds.

The experimental process includes: the first program output is completed but the old runner does not obtain the ExitCode, the script fails and the inaction is passed; the short exit test is 0 / 4.230 seconds after the repair process results are read; the NR-off is added after discovering the PNG color block abnormality and compared with the original image, and the latest short exit test is 0 / 4.600 seconds. Failure records are retained, not only successful results are retained.

Latest evidence:

- Results and build time (historical product path:`../../../logs/research/20260908/ui-1f853a0238804d8db3b26e3f763d7033/ui-probe-result.json`, the original product is not retained with the current source code): diagnostic build 2.684 seconds; process 4.600 seconds.
- Actual Create/Evaluate, parameters and color patch logs (historical product path:`../../../logs/research/20260908/ui-1f853a0238804d8db3b26e3f763d7033/ui-probe.stdout.log`, the original product is not retained with the current source code): Create on line 33, summarized on line 1079.
- Group-by-group pixel comparison (historical product path:`../../../logs/research/20260908/ui-1f853a0238804d8db3b26e3f763d7033/ui-effect-results.csv`, the original product is not retained with the current source code):`changed_rgb` is the number of RGB channel samples that changed, not the number of individual pixels.
- Diagnostic source code (historical product path:`../../../logs/research/20260908/ui_effect_probe.cpp`, the original product is not retained with the current source code), build and run scripts (historical product path:`../../../logs/research/20260908/build-run-ui-probe.ps1`, the original product is not retained with the current source code).

Diagnosis EXE SHA256:`0B0674016A029EAA81A0C6111EF3F895DFA601377D76A20FD6E204F13C62C405`;Source code SHA256:`DBEE9D6D215ED37EC741CCE47515B75C154EB42E7877B953194EE6438C62DE35`. 

Standalone decoding of PNG using Windows `System.Drawing.Bitmap.GetPixel(1100,140)`: After the source image is saved, the RGB is 38/128/245; after NR-off is saved, it is 36/128/244, and the memory is 245/128/38 and 244/128/36 respectively. It locates the save path and cannot falsely report "NR changes the color to blue" accordingly. The GUID returned by WIC negotiation has not been recorded this time, so the specific encoding negotiation reason has not been fully proven. Independent pixel read record (history product path:`../../../logs/research/20260908/ui-1f853a0238804d8db3b26e3f763d7033/png-channel-check.json`, the original product is not retained with the current source code)

Document check: The local link between this plan, architecture audit and WORKLOG is valid, code fences are in pairs, and there are no trailing spaces;`git diff --check` pass. The Git status only contains these three documents, and the application EXE and diagnostic source code hashes are rechecked for consistency.

Overall status remains **Phase 7/needs_review**. The differences in the last frame count of the existing unified delivery gate, the gap between the real card and other original contracts were not replaced by this special project, and the access control was not modified to obtain approval. What is completed in this delivery is the optimization plan and UI parameter inspection.
