# HDR/Dolby Vision PR review and adaptation plans pending approval

## Recommend decision

Absorb #13's P5 input recognition, FFmpeg RPU metadata wiring and regression probes, and switch to maturely implemented complete color parameters and reshaping algorithms; absorb #14's brightness settings saving repair and closeable scene brightness entry, and redo its statistics and status contacts. **Neither PR will be merged directly. Currently, only static review, independent numerical counterexamples and solutions have been completed, and the HDR product code has not yet been constructed. **

This is not "he did it all badly": #13 is in the right direction, and also adds missing RPU rejection, frame-by-frame parameters, seek and reference decoding comparison; #14 fixes the problem of real settings rollback and long scene sliders not taking effect. But current integrity, colorimetric and timing issues will affect other material, and one film cannot be passed on just fine.

## Review objects and evidence boundaries

| PR | fixed head | latest actual range |
| --- | --- | --- |
| [#13](https://github.com/Likely7/Veyra-NRVideo/pull/13) | `f08934b8a535bb0ac085cd8f5689b9029b416726` | P5 IPT-PQ-C2 grassroots transfer to PQ/BT.2020, and then enter the existing HDR/SDR route; 12 files |
| [#14](https://github.com/Likely7/Veyra-NRVideo/pull/14) | `57f2541b3173b5285661ddf6c448ffb2722f6433` | Native HDR scene brightness management, parameter saving/UI, partial build repairs; 26 files |

Both merge-base and main are then `66cd3e50590766e5a654528ab61e491dc4d30c83`, are not mutually inclusive. 2026-10-04 Check the remote end again, the head has not changed, both are OPEN, and there is no status check. The PR creation date is 2026-10-03 (UTC). Fixed blob, diff, SHA list in `E:/项目/Veyra/downloads/minimal-edge-hdr-review-20261004/`;No checkout/execution of contributor code, no posting of comments.

#14 Title is out of date:`e7879e0` Withdraw HDR→SDR→TrueHDR,`57f2541` Undo the four custom parameters of HDR→SDR. The latest version of TrueHDR maintains SDR input and does not feature the old title design. The product range of the original SDK is also SDR→HDR: [NVIDIA RTX Video SDK](https://developer.nvidia.com/rtx-video-sdk). 

#13 Documentation reports RTX 5080, 1500 frame metadata scan of a P5 movie, single frame errors and short playback of PQ domain to libplacebo, and 249/236/204 local checks. It is useful, but is not proof of native acceptance, multi-movie acceptance, or native DV output; SDR on/off differences are not proof of SDR reference accuracy. This round did not run its GPU probe or reference footage.

## Confirmed source code issues

| Priority/Positioning | Problems and Consequences | Adaptation method |
| --- | --- | --- |
| P1 #14 `src/pipeline/EnhanceGraph.cpp:2,1419,2199` | Quote and use `DolbyVisionP5.h`, constant and `resolved.dolbyVisionP5`, but the fixed head does not have the header file, P5 parameter member and corresponding shader conversion. The commit tree for a single PR is incomplete. The author's local success does not prove a clean checkout buildable. | Remove half a set of P5 contacts first, or explicitly connect to the same interface after complete P5 adaptation; do not rely on local untracked files to fill holes. |
| P1 #13 `include/veyra/source/DolbyVisionRpu.h:164` / shader `DoviP5ToPqBt2020` | Only copy the RPU matrix, ignore `ycc_to_rgb_offset[3]`; The shader fixed color difference is reduced by 0.5, and the brightness is not reduced by offset. Color contracts are not representative of all RPUs. | Processed by RPU offset/normalization. FFmpeg provides these fields explicitly; libplacebo also consumes them explicitly, rather than fixing the center value. |
| P1 #13 `fitDolbyVisionP5Curve` | The 64 sample points are fitted as `{1,sqrt(x),x}`, loss of the original piecewise polynomial; MMR does not support this directly. The latest code rejects frames that do not describe all components and no longer silently renders green when normal YUV. | Pivots, segmented polynomial and MMR are completely retained; priority is given to porting libplacebo's mature algorithms, and commits and licenses are fixed. |
| P1 #13 `dolbyVisionP5CurveIsPlaceholder` | Just because the slope of the curve is close to zero changes the constant mapping to identity. Writing a sample's blackpoint guess into universal semantics destroys intentional blackpoint/fade-in. The frame-by-frame pure function has solved the inconsistency in sequential playback, but it does not prove that the replacement is correct. | Processed based on the decoded effective RPU and reference results, the placeholder cannot be guessed based on the coefficient; add comparison of real fade-in, black field, and repeated metadata. |
| P1 #14 `HdrSceneMapping.h` / `analyzeLuma` | The original high byte of P010/P016 is directly used as the full-range PQ bin; there is no legal range expansion, and the coding domain luma is not equal to the decoded linear brightness. After connecting to P5, the original IPT statistics cannot be used as PQ brightness. | Compute brightness statistics on HDR linear RGB after explicit color decoding and DV conversion. |
| P1 #14 `HdrSceneReduce.hlsl` / graph `reduceSrv` | shader is `Texture2D<float>`, hardware decoding array branch binding `TEXTURE2DARRAY`;The resource dimensions do not match. | Validate both 2D/array-slice contracts, or move to a unified non-array working texture to avoid both sources of statistics. |
| P1 #14 `EnhanceGraph.cpp:2032–2061` | Actual new 64×36 floating point grid GPU pass, 9216 B readback, and 8 slots. Mark the data of the last slot as the current PTS/frame and send it to the total cadence/scene detection. There is a risk of statistical delays, misaligned scene switches, and switch effects on frame generation reset. | GPU statistics only returns counts/parameters, does not read back the image grid; carries epoch/frame/PTS/fence. The original cadence contract is maintained, expired statistics are discarded, and frame-by-frame CPU wait is not introduced. |
| P1 #14 State Life Cycle | Added gain, peak, ramp, lastPTS, measured and readback-valid without the existing open/seek/source/reset cleanup. Old statistics may be mixed in across sources/cross seek. | Incorporated into a unified reset, the source epoch will be invalidated if it changes; repeated frames will not be advanced and will be aligned with fresh-open after seek. |
| P2 #14 `HdrSceneReduce.hlsl` | Hardware decoding is to average the PQ value of each grid before statistics, while software decoding is to collect statistics at random points. The quantile of the mean is not equal to the pixel quantile, and small highlights will be erased. | GPU histogram/reduction using the same domain and the same sampling strategy; comparing statistical errors of soft hardware decoding, and checking star points, subtitles, highlights and black edges separately. |
| P2 #14 `EnhanceGraph.cpp:1910` | The transition uses PTS, but the response is fixed alpha per frame, and the response at 24/60 fps is different. | Use PTS difference and millisecond time constant; pause, repeat, frame skip, seek have clear contracts. |
| P2 #14 Resources/Parameters | Create statistical resources and load new shaders even if the switch is turned off; use float channels to install gain/peak parameters bitwise, and annotations still have withdrawn EV/shoulders. | Create resources according to capabilities/switches, and only roll back the function if failed; explicit parameter buffer, update implementation documentation and diagnostics. |
| P2 #14 UI/Model | The same brightness group appears repeatedly in Pro "Display" and Settings, and Node has no corresponding editor; the default target=1000 and the range of 400..4000 have no actual display measurement basis. Darkfield Auto Lift may also change the intended exposure of your work. | Off by default, named optional "Scene Brightness Adjustment"; separates the display output parameters from the content effects, and the parameters have only one true source. |

Static review script `scripts/acceptance/hdr-pr-review.py` PR code is not run. Its independent ST2084 counterexample is in `logs/minimal-edge-hdr-review-20261004/hdr-pr-static-findings.json`: A neutral pixel of about 1000 nit in the legal range P010 will be read as about **655 nit** according to the 8-bit original proxy; the black level will be read as **0.102 nit**, just above its 0.1 nit black field exclusion line. The numerical value is used to prove the range error, not the image quality acceptance of the new tone mapper.

Color reference: [FFmpeg AVDOVIColorMetadata](https://ffmpeg.org/doxygen/9.0/structAVDOVIColorMetadata.html);[libplacebo fixed source colorspace](https://github.com/haasn/libplacebo/blob/92b5ac6db79f4d680eb656692f7bf51e9606f42a/src/colorspace.c#L1921);[Complete reshape algorithm](https://github.com/haasn/libplacebo/blob/92b5ac6db79f4d680eb656692f7bf51e9606f42a/src/shaders/colorspace.c). The latter, LGPL-2.1-or-later, is compatible with Veyra GPLv3 and can be transplanted. During construction, sources, fixed commits, changes and notices are marked on a file-by-file basis. It has not been moved into the product this round.

Root signature: [D3D12 upper limit](https://learn.microsoft.com/en-us/windows/win32/direct3d12/root-signature-limits)Is the entire signature 64 DWORD. The 60 constants plus descriptor tables in #13 are close to the upper limit, but the RPU accuracy cannot be sacrificed; use explicit CBV/SRV to pass complete parameters. Don't say that the remaining budget for this pass means that all D3D12 programs can only use 60 constants.

## Adaptation differences for current AMD NR/VFG branches

1. current `FrameGenerationBackend::Vfg`, `NrRuntime` AMD values and quality parameters are not in the PR baseline. All existing enumeration IDs, 2X–8X/three levels, AMD capability judgments, and actual prompts when not supported are retained; the current implementation cannot be overwritten with the original PR file.
2. current legacy `PresetStore` v28 saves VFG; #14 v28 reads the withdrawn HDR→SDR parameters, and the two have conflicting meanings. The current library v7 saves VFG quality, #14 legacy v7 reads the withdrawn HDR parameters; the current chain-session v5 saves VFG quality, #14 v5/v6 saves HDR brightness/transition. To assign a new version/identity to the unified format and back up, migrate, and verify the old text, you can't just `maxVersion` Take the larger one. Different forks of the library, v7/v5, cannot guess the layout based on the version number alone; it is unclear whether the file should be retained and an error will be reported clearly, and no silent overwriting will be performed.
3. `ExportJobManager.cpp` The Shared **Copy the entire EnhancementSettings**, so you can't say "PR lost the exported brightness parameter". The actual adaptation work is to update the layout version and frozen log of the current ABI8, and verify that the settings of the parent process do not change the started tasks; #14 Keep ABI7 and check sizeof to see if the handwritten field is not missing.
4. `YuvToLinearRgb` / EnhanceGraph also involves current HDR preservation, NR residual synthesis and VFG 10bit routes. P5 converts once at input color decoding; it cannot repeat RPU, range, or tone maps across backends. NR's SDR model inference still cannot be called native HDR inference.
5. VFG/HDR chroma and RX9000 NR/HDR real cards have not yet been accepted; scRGB and each frame generation backend are only displayed according to the current real capabilities, and "8X is supported" cannot be used to infer that all HDR modes have passed.

## Recommended interface layout (pending approval)

### Three types of status are separated

- **Input**: Auto-detection, read-only "SDR/HDR10/HLG/Dolby Vision P5/P7/P8", bit depth and metadata status. P5 successfully displays "DV P5 converted"; lack of valid RPU displays the specific reason and cannot just write a DV green logo.
- **HDR picture processing**: SDR displays the "RTX HDR: SDR→HDR" switch and the existing four parameters; native HDR displays "Scene Brightness Adjustment (default off)". P5 conversion is decoding and there is no conversion switch for the user to guess. Automatically adjust intensity as the main parameter; time response and transition are folded into advanced.
- **Actual Output**: Read only "SDR/HDR10/scRGB", Windows HDR, current monitor, actual fallback reason. Monitor peaking/calibration belongs here, you cannot put it into the NR version or use the film source peak as the monitor peak.

### Page placement

| page | Arrange |
| --- | --- |
| Major·List | The only HDR processing card is placed in the effect area, in front of the frame generation; the "Display" page only provides access to the output status and "Display Settings", without repeating the four scene sliders. |
| node | The input card shows the source format/DV conversion status; the only HDR processing node uses a list of source editing components and remains pre-frame generation; the output card shows the final format and links display settings. A second brightness configuration cannot be added. |
| Settings·Display | Windows HDR/Current Screen State, HDR10/scRGB Preference, Monitor Peaking (automatic readings marked as reported values, manual calibration allowed). Content effects stay in the chain/preset and are not placed here. The current 203 nit reference Bairuo has no adjustable backend and only displays true fixed values. |
| Minimalist/full screen | Only display the brief output logo; detailed "DV P5 → HDR10" on the source information/professional page to avoid cramming the control capsule into a parameter panel. |
| Export | Output SDR/HDR10 is listed by actual encoding capabilities, showing final format/bit depth/color markers. After converting P5 to HDR10, it does not copy the original RPU but claims to have exported DV; it does not provide unimplemented DV certified output options. |

User flow example:

```
SDR file → NR/SR/Color → [RTX HDR, optional] → FG → HDR10 display
HDR10/HLG → existing HDR color contract/enhancement → [brightness adjustment, optional] → FG → HDR10 or scRGB available
DV P5 + RPU → Accurate conversion to unified HDR working domain → Same as above → FG → HDR10/SDR
DV P7 compatible base layer → HDR10 base layer (clearly no enhancement layer used) → Same as above
```

Global device parameters, list/node content parameters, and output contracts for each export task each have a single source of truth. Presets can save creative effects and cannot change the current monitor calibration without prompting; migrating old global HDR output preferences must retain the user's current values. The above-mentioned new parameter/status interface gap will be filled in the functional branch after approval. Controls that can be clicked but do not take effect cannot be drawn first.

## Construction and acceptance sequence after approval

1. Then archive and open an independent HDR adaptation branch. First absorb small-scale build/save fixes to resolve missing P5 dependencies and version forks; current black edge fixes remain independent.
2. Adapt to the complete P5 color algorithm and parameter buffer. Strictly compare the multi-material, offset, segmentation, polynomial/MMR, blackfield/fade-in, seek/fresh-open, missing RPU, software decoding/2D/array hardware decoding referenced by libplacebo. PQ and SDR are compared separately for reference. Ordinary SDR/HDR10/HLG/P7/P8 will not degrade.
3. Independently connect to the native HDR brightness statistics and state machine, retaining the original results when turned off. Test legal/full range, narrow highlight, subtitles/black borders, 24/30/60fps, pause/repeat/skip/seek, cross-source/monitor, hist delay; see the actual GPU time consumption and queue retention, do not use "no full frame readback" to pretend to be "no new pass".
4. Use the same component to connect the list/node/output status, verify parameter saving, restart, old preset and two chain modes, worker freeze and export flag. When the capability is insufficient, the real fallback is displayed and HDR success is not faked.
5. HDR10/scRGB/each FG, NR switch, TrueHDR SDR input, DV to SDR conversion and export are accepted according to the actual capabilities of the machine. For RX9000/other models that cannot be verified locally, physical peaks and screen end-to-end effects are listed separately and cannot be extrapolated.
6. After submitting the complete build and targeted color/timing/UI evidence, it will be integrated according to the user's current approval scope. There is currently no implementation of HDR, merge, push or release.

Approval objects: **The above-mentioned split absorption, precise P5 conversion, scene brightness adjustment and three types of interface arrangement that are turned off by default. **
