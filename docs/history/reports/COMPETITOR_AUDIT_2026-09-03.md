# Veyra Competitive Products and Method Audit (2026-09-03)

> **2026-10-04 Historical facts and current usage**: The following external status is understood based on the audit date of 2026-09-03/06, and is not used as proof of today's latest SDK or competing product capabilities. User 2026-09-16 has allowed priority porting of mature open source implementations with clear licenses; the old "Magpie cannot be copied" policy below has been covered by this authorization, and the source/fixed submission/license/modification must still be marked. The original version of this round of Magpie NR performance research is in the E disk deps. The time domain model, PTS and resource ownership applicable to Veyra must be verified item by item before deciding to transplant it; the external benefit estimate is not native data. Veyra’s current capabilities/untested projects can be found in CURRENT_STATUS, and performance progress can be found in PERF_EXECUTION_NR_2026-10-04.

This document answers two questions: what is the current step for similar projects; what is the real inspiration for Veyra in the comment area "Decompile the entire rendering pipeline, the effect is no different from the original one". It is a routing basis, not a third-party code copy manifest.

## 1. Conclusion first

1. **Veyra still makes sense, but "yet another video tool that can run Feature 18" doesn't make sense anymore. ** Several image/video enhancers have appeared over the past few days. The only differences between Veyra are: real-time access to the physical capture card, low-latency native windows, the same engine for both playback and export, and Guidance that is more reliable than simple Zero Motion.
2. **Magpie already has NVOF motion, confidence, Depth Anything V2 Small and DLSSG. ** So just filling in a depth map will not automatically outperform Magpie.
3. **The so-called "native" equivalent in the comment area relies on internal game data. ** Game injection can obtain raw hardware depth, engine motion vectors, exposure/camera data, and HUD-less color at the correct rendering point. HDMI capture and compressed video only have final pixels, and this information is irreversibly lost; estimates cannot honestly be called "indistinguishable from native".
4. **What is transferable is not the decompilation behavior, but the complete input contract:** Correct color, current→previous motion, depth, exposure, reset, subrect, UI layering and resource timing. It is up to Veyra to fulfill this contract independently.
5. **The starter is not the smallest MVP. **Three portals, 4K SDR, real hardware encoding, recovery and diagnostics are all release thresholds. HDR, 3X/4X, VFR original output and manufacturer's private capture SDK are still independent capabilities. They cannot be sneaked in because of the word "4K", nor can they be used to delay the three main entrances.

### 1.1 2026-09-06 Official status supplement

- NVIDIA has officially released DLSS 5 to consumers, debuting in NBA 2K27:<https://www.nvidia.com/en-us/geforce/news/dlss-5-3d-guided-neural-rendering/>. 
- NVIDIA Research describes it as 3D-guided neural rendering that uses the current render frame, engine motion vectors, timing state, and artistic controls:<https://research.nvidia.com/labs/adlr/DLSS5/>. 
- As of this review, the public DLSS Developer page does not provide a DLSS 5 feature/header/API for download for any D3D12 video application:<https://developer.nvidia.com/rtx/dlss>;The public Streamline repository does not have a corresponding public feature:<https://github.com/NVIDIA-RTX/Streamline>. 
- So "official launch" proves that NVIDIA has delivered the product to partner games, but does not prove that Veyra has obtained the official SDK, Application ID, arbitrary video input contract or runtime distribution rights.
- The user decided not to wait for the public SDK and continue to use the current fixed hash experimental Feature 18 for native development. The conclusion of competing products remains unchanged: callability is not a barrier, Veyra’s value must still come from capture/playback/export, timing, Guidance, quality diagnostics and offline future frames.

## 2. The transferable part of the comment area method

The author in the screenshot claims that his project achieves "native DLSS + gear switching + DLSS 5" by reverse engineering the game rendering pipeline. In the absence of warehouse addresses, call logs, and reproducible experiments, this statement alone cannot be used as evidence. But it points to sound engineering principles.

### 2.1 Why native in-game paths are usually better

DLSS's temporal model doesn't just look at an RGB image. High-quality calls involve at least:

- The correct scene color for the insertion point, preferably without HUD/subtitles;
- Depth in the same frame and angle as color;
- motion vectors with correct units, orientations and scales;
- jitter, render/output subrect, exposure, camera constants;
- Unified reset when scene cut, resize, seek, drop, device lost;
- UI is composited after reconstruction/frame generation.

In-game injection can get this data from resource bindings or rendering passes. If the commenter's "decompiled rendering pipeline" does indeed work, the value lies there, not in some DLSS DLL switch.

### 2.2 What can and cannot be copied by Veyra

Can do:

- Unify the three inputs into strict `FramePacket` and `GuidanceFrame`; 
- Use NVOF to estimate motion, and use cost, forward and backward consistency, brightness residuals and depth residuals to generate confidence;
- Use Depth Anything V2 Small to estimate relative depth and reproject the old depth with motion;
- Smoothly attenuate motion to 0 in untrustworthy areas instead of blindly believing in the entire frame;
- Let SR/NR/FG/flow/depth reset at the same time when seeking, cutting, capture dropped frames or PTS transition;
- Place subtitles, playback controls, and diagnostic OSDs after the DLSSG;
- Offline export utilizes future frames for forward/backward consistency, which is a non-causal advantage that real-time Magpie cannot achieve.

Can't do it honestly:

- Restore the game's raw hardware depth from HDMI pixels;
- Restore perfect HUD-less color from the HUD burned into the screen;
- Recover accurate engine motion, camera matrices or exposure from compressed video;
- Claiming to be "natively equivalent" or "necessarily better than Magpie" without doing homologous A/B.

In the future, you can create a game-side sidecar to pass the native depth/motion to Veyra along with the capture screen; it is not the first gate for this three-entry gate, and it cannot be used to cover the boundaries of the pure HDMI mode.

## 3. Magpie current status

Audit warehouse:<https://github.com/SAOG0721/Magpie>

Audit commit:`289dc0f6d52075f5a06b47a3f70b35d438095bf5` (2026-09-03 14:14 +08:00). 

Confirmed in source code:

- NVOF motion, S10.5 `/32` processing, grid/densify, cost→confidence;
- Do forward/back consistency when available;
- Depth Anything V2 Small FP16, asynchronous execution, P02/P98 + EMA normalization;
- The depth is not recalculated every frame, the default interval is 4, and motion/confidence is used to reproject and filter;
- Guidance can be switched to Available / Force Zero / Motion Only / Depth Only;
- SR, Feature 18 and DLSSG share Guidance;
- DLSSG 2X/3X/4X, and explicitly register missing HUD-less/UI resources;
- The diagnostic view includes motion, depth, confidence, and depth residual.

Attackable points:

- Magpie is geared towards desktop/window capture, not a physical capture device workstation;
- It receives the final composite frame and cannot restore the true HUD-less color and engine buffers;
- The DAV2 path still involves staging/CPU participation, and the depth is causal and interval update;
- Player/export scenes can take advantage of file PTS, screenless secondary capture, offline future frames and independent subtitle layers, where Veyra has structural advantages.

Therefore, the goal is not to "exceed Magpie by adding depth", but to develop a more appropriate scheduling and quality strategy for the three scenarios.

## 4. Directly similar warehouses

### 4.1 Merserk/dlss5-visual-enhancer

storehouse:<https://github.com/Merserk/dlss5-visual-enhancer>

Audit commit:`f90f7319eb1321601c61db83498a53032f1f2934`. MIT only covers its original code; the running package still involves independent licenses such as NVIDIA, ReShade/RenoDX, FFmpeg, etc.

It already packages images, videos, batch exports, HDR options, and DLSSG into the Gradio product, so Veyra can no longer use "having an export button" as a differentiator. Source code layer observation:

- It can be seen that the Python layer uses OpenCV DIS optical flow, with a working width of about 640; the mirror cutting only uses the reduced grayscale average absolute difference threshold;
- It can be seen that the warehouse does not contain the key native worker binary source code, and Git checkout itself cannot prove all README functions;
- Image/video workflow, output non-coverage, job manifest, and audio/subtitle processing are worthy of being used as product checklists, but the README statement should not be regarded as Veyra's actual test conclusion.

### 4.2 DaniilSokolyuk/video2dlssnr

storehouse:<https://github.com/DaniilSokolyuk/video2dlssnr>

Audit commit:`e1946117699c4e6dcd531f5e042401d04268320e`. There is no LICENSE/COPYING in the warehouse during the audit, and **code may not be copied**.

The source code shows that the order is DLSS SR → optical flow → Feature 18 → composite; supports NVOF, falls back to compute Lucas–Kanade on failure, and has scene-cut reset. Behaviors worth imbibing:

- SR before NR;
- motion must have visual and known translation tests;
- NVOF cost should participate in confidence attenuation;
- The GPU main path should avoid intermediate readbacks.

However, its README claims that "FFmpeg does not return to the CPU from decode to encode" and the description of the raw stdin/stdout architecture are ambiguous and cannot be copied and promoted.

### 4.3 Zonnery/dlss5-nr-player

storehouse:<https://github.com/Zonnery/dlss5-nr-player>

There was no license at the time of the audit. The code contains direct Feature 18 Create/Evaluate, but mainly FFmpeg raw pipe, GPU upload/readback and Zero/placeholder guidance; there is a player, offline conversion and desktop copy, no physical capture card. Code cannot be copied.

### 4.4 SamG-Coder/dlss5-infinity-studio

storehouse:<https://github.com/SamG-Coder/dlss5-infinity-studio>

Audit commit:`4e936b4c3df4a448a86e197396913491354ba312`,MIT. It shows the offline workstation route of DirectML depth + Streamline feature 1004 + NVENC, but the README itself admits that motion is still zero, no scene-cut reset, and VFR/HDR is not completed. Veyra continues to NGX directly, not simultaneously plugging into Streamline for the sake of catch-up.

### 4.5 jlrouzies-fr/DLSS5-Feeder

storehouse:<https://github.com/jlrouzies-fr/DLSS5-Feeder>

Audit commit:`03da7d9ca36c92f462ed936f5a629116b6b8ee5b`. It creates a DLAA contract for DLSS-less games: ReShade backbuffer + raw hardware depth + estimated motion, and then triggers DLSS/Feature 18.

Ideas most worth incorporating into Veyra's own implementation:

- Motion validation not only looks at a flow cost, but also looks at static hypothesis, luma, depth and forward/back consistency;
- Use trust mask/gating for untrusted pixels;
- The E/F old CNN preset will have stronger restrictions on transparent particles, smoke, and flames. The J/K transformer has different tendencies; but Veyra can only be exposed after the official header is confirmed and A/B, and letters cannot be used as magic image quality files;
- Raw depth must be diagnosed with inverted/orientation;
- D3D12 zero copy of the same device and clear resource status are more important than "depth map";
- Synthetic jitter cannot create information out of thin air that does not exist in the source image, and its README also admits that this experiment may flicker and have no performance benefits.

Its motion provider, ReShade chain, and third-party bundles each have their own license; Veyra does not integrate this add-on directly.

## 5. Veyra’s launch competitive strategy

### 5.1 Unified quality core

Construction per frame:

```text
FramePacket
  color       RGBA16F linear scene/display proxy
  sourcePTS precise time
  duration frame duration
  sequence monotonic frame number
  colorInfo   range/matrix/transfer/primaries
  flags       discontinuity/drop/seek/cut/resize

GuidanceFrame
  motion RG16F current->previous, source pixel unit
  depth R32F relative depth
  confidence  R8_UNORM
  reset the single source of truth for the entire historical chain
  provenance  zero/nvof/dav2/offline-bidir
```

Unified processing order:

```text
source -> color normalize -> scene/cadence analysis
       -> optional DLSS SR (V1 Zero Guidance)
       -> post-SR NVOF + confidence -> optional depth
       -> Feature 18
       -> optional DLSSG 2X
       -> post mix/clamp -> OSD/subtitles -> display or encode
```

The order here is a hard constraint:`workingExtent` Determined by SR output; equal to source extent when SR bypassed. NVOF, depth/confidence, Feature 18 and FG all use the same working extent. It is prohibited for SR to rely on ungenerated NVOF in turn, forming a cyclic graph.

### 5.2 Three sets of scheduling, not three sets of algorithms

- **NR Low Latency**: latest-frame mailbox=1; process B when B arrives; FG off; allow dropping of expired video frames; reset the entire chain after detecting a drop; disable readback.
- **FG Low Latency**: Keep A/B, wait for B and then generate A½; a lookahead window is required, but the additional delay must be measured and cannot be written directly as `1/f`. Having a delayed capture card does not mean getting B for free.
- **Buffered Quality**: Reserve A/B/C; C is only used to verify A/B guidance, depth and cut/trust, and does not pretend to be the third frame input of DLSSG; relative to pair mode, it usually adds about one source frame period.
- **Player Balanced**: Scheduled according to PTS, without losing source frames; audio is the main clock; NVOF + optional depth; reset after seek; subtitles are synthesized after FG.
- **Export Quality**: No dropped frames; file-level lookahead is allowed for forward/back validation; depth can be frame-by-frame or using Video Depth Anything Small; 4K first release uses D3D12 NVENC, which only recycles compressed bitstream and does not read back raw pixels.

Based on: NVIDIA’s [NVOFA FRUC guide](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvfruc-programming-guide/index.html)Explicitly generate the intermediate frame from the previous/next two frames and do forward/back validation; this proves that "the latter frame is useful", but does not prove that the capture card delay can provide the latter frame for free. D3D12 NVENC resources and fence contract are listed in [Video Codec SDK 13.1 guide](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/nvenc-video-encoder-api-prog-guide/index.html)shall prevail.

### 5.3 First image quality file

- `NR Low Latency`: NVOF motion; depth automatically off or low frequency; NR on; zero active lookahead.
- `FG Low Latency`: A/B pairing, FG 2X,`lookaheadFrames=1`, showing the measured delay.
- `Buffered Quality`: A/B/C, NVOF + DAV2 interval 4 + confidence gate, `lookaheadFrames=2`. 
- `Export Quality`: File-level bidirectional validation + stable depth + no dropped frames + D3D12 NVENC 4K output.
- `Motion Only`, `Depth Only`, `Zero` Reserved for diagnostics and A/B only, not as a default promotional profile.

Estimated depth should not be forced on by default: animation, 2D UI, fast camera cuts, and AI-generated non-rigid body motion can make depth worse than zero.`Auto` Must be downgraded per pixel/frame based on depth residual, age and motion confidence.

## 6. Legal way to prove "better than Magpie"

You cannot claim victory based on architecture. The first gate fixes at least five types of homologous fragments:

1. Slow motion + thin lines;
2. Quick pan + cover/reveal;
3. smoke, fire, particles and translucency;
4. UI/subtitles/text;
5. Cutaways, repeating frames, and PTS discontinuity.

Compare each category `Zero / Motion / Motion+Depth / Auto`, save input hash, configuration, output, GPU timing, reset, flow/depth/confidence visualization. Indicators include at least temporal warp residual, flicker, duplicate/generated-frame hash, A/V drift and subjective blind evaluation. Only when a certain scenario truly wins, write "this scenario is better than Magpie's current default"; it is forbidden to generalize into an overall lead.

## 7. License Actions

- Magpie GPLv3: only for black box behavior and independent implementation reference; do not copy the source code.
- Unlicensed repository: No code, shaders, headers or resources are copied.
- MIT projects: Copy only when explicitly reused, and retain copyright/license notice; third-party binaries do not automatically become MIT due to outer MIT.
- Depth Anything / Video Depth Anything: Only Small is allowed and the specific model hash and license must be locked; non-commercial restrictions on Base/Large must not be mixed with intended commercial distribution.
- NVIDIA NVOF SDK, DLSS SDK, DLSSNR/DLSSG runtime: all `third_party_local`/`runtime_local`, is not distributed with Veyra by default.
