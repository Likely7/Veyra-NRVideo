# Dolby Vision Support · Full Technical Profile

> ⚠️ **The "current status" of this article has expired, but the technical content is still valid**
>
> - The first section is a snapshot of **2026-10-17**, which was written as "not pushed" at that time - **now raised as PR #13 / #56**
> - What this article retains is **why this is done and how to technically verify it**. This part will not expire.

**Merge from**:`DOVI_WORK_HANDOFF.md`(370 lines) + `DOVI_P5_VERIFICATION.md`(230 lines) + `DOLBY_BL_EL_COMPOSITING.md`(250 lines)
**Compilation date**: 2026-10-25
**Note**: The content of the three documents has been reorganized according to theme, and **not a word of technical details has been deleted**.

---

> **Document Map** (My own 3 technical documents, the author’s original 600+ copies are in `docs/` not moving)
>
> | document | Positioning in one sentence | when to watch |
> |---|---|---|
> | **docs/DOLBY_VISION.md** | Dolby Vision P5/P7/L1 Technical File | Change Dolby Vision related code |
> | **docs/BILIBILI_MODULE_HISTORY.md** | Bilibili module development history + unresolved issues | When there is a problem with the Bilibili function |
> | **docs/HISTORY.md** | Technical troubleshooting chain for 13 topics | Encountered specific technical obstacles (AMD optical flow, capture card...)|
>
> Work notes (build/deployment/rollback, what you have done) are not in this repository.

## Table of contents

| What do you want to check? | Look which section |
|---|---|
| Technical facts and proven implementation details | 1. Work handover (**status expired, technically valid**)|
| Why does P5 show green and how to fix it? | 2. P5 verification |
| Mathematical algorithm for P7 enhancement layer | 3. P7 synthesis algorithm |
| Where is the relevant source code? | 4. Code location index |
| How to read HDR10+ metadata and three bugs | 5. HDR10+ |
| HDR Vivid recognition with P8.4 | 6. HDR Vivid |

---


## 1. Work handover and current status (original DOVI_WORK_HANDOFF.md)

> ⚠️ **This section was written on 2026-10-17, and the "current status" has expired. **
>
> - At that time, I wrote "All are only in the local custom branch, not pushed" - **Now it has been raised as PR #13 / #56**
> - The commit hash listed at that time (`e1d39c93` etc.) are historical nodes, see the latest status `git log`
>
> **The latest PR and merge status** are recorded in local work notes, not in this repository.
> This section retains **why this is done and how to technically verify it**. This part will not expire.

Start reading a new session here, don't start from scratch. All conclusions have been verified by actual testing or compilation.

### 1. Current status (2026-10-17 snapshot, expired)

> This section is only for historical records: the submission chain, current stall and conclusion all stop at 2026-10-17.
> **For the latest status, see the local work notes** (not in this repository); for the HDR part, see Sections 5 and 6 of this article.

Submitted (**all are only in the local custom branch, not pushed**, and will be pushed after the user requires acceptance):

- For submissions after P3-2/P3-3 see `git log --oneline` Top (this document is submitted with subsequent changes)
- e1d39c93 feat(dovi): let level-1 brightness drive the present curve (P3-2a..d)
- 6628626e feat(dovi): map level-1 brightness onto the static curve (first half of P3, pure function)
- d1f462d8 feat(ui): add a dedicated Dolby Vision card (P2b, user accepted)
- d05b2a7c feat(dovi): expose profile/RPU through the source snapshot (P2a)
- P1 series: 9e2514dc/9ea7961e/34683d4e/e2c4134c

Completeness:

| step | state | Notes |
|---|---|---|
| P3-2a..d | ✅ | VideoPresenter holds this frame L1, and sends the effective curve into blit when the setting is turned on. |
| P3-3 | ✅ | True settings: Dolby Vision card "Follow dynamic metadata" switch; Preferences + Per-film/Per-display memory; i18n Quad Language |
| P3-3 Correction | ✅ | 4f24d9bd: Following** only changes the starting point of the highlight and does not change the upper limit of the peak value** (the upper limit is the anchor point of the mid-gray gamma, and the whole picture is darkened after changing it) |
| P3-4 | ✅(Strategy Match) | Comparison with mpv v0.41 / libplacebo v7.376: When the panel capability is sufficient, professional implementation is **not stressful**, we -0.62%, consistent; the visual perception is determined by the user |
| P4 | ✅(Conclusion: No change) | The metadata is already "reported according to the actual output of the curve" (`clampMetadataToCurve`), followed by a 6.8% deviation at the noise level; frame-by-frame reporting introduces flicker risk. See details below |

#### P3-4 Photography evidence (2026-10-17)
Commands and products:`D:\DSH\.dsh-tmp\dovi-follow\mpv\dbg.log`

- mpv recognition:`Dolby Vision - version 1.0, profile 8, level 6, RPU 1, EL 0`; 
  decoding format `yuv420p10 dolbyvision/bt.2020/pq`
- Output:`\\.\DISPLAY2, 3840x2160 @ 10 bits, RGB_FULL_G2084_NONE_P2020`, 
  `swapchain format R10G10B10A2_UNORM`, flip-model – straight out of the same road as our HDR10
- Mapping: in the shader of libplacebo `#define tone_map(x) (a*x+b)`, the full text **cannot be found**
  `bt2390 / hermite / spline / mobius / reinhard / hable` → Content peak 336 nit is much lower than
  When the panel is capable, it **does not perform nonlinear compression**, and PQ is sent as it is.
- Our same frame: -0.62% at 336 nit, 0.00% from 1~320 nit (contract test lockup)
  → Conclusion: Our "0.85 coefficient + closing at content peak" is not a radical solution in the HDR straight-out scenario,
  Consistent with professional reference behavior; real compression is left to user static curve (it scales by displayPeakNits)

#### A pending existing issue (within the scope of P4)
The display peak reported by this machine’s DXGI reaches 10,000 nit level.`resolveHdrTuning` Will put it in the stall
start 450 / cap 1200 scale to clamp upper limit 2000 / 4000, for 336 nit content **the entire curve is idle**
(Users will feel "no response after selecting a gear"). Users can manually fill in "monitor peak" in the interface to bypass; do you want to give
This automatic value plus a reasonable upper limit requires P4 decision-making. Do not change existing behavior without authorization.

#### P4 Conclusion: HDR10 metadata **does not require code changes** (verified on 2026-10-17)
Checked `VideoPresenter::applyHdrMetadata` and `engine::clampMetadataToCurve`: 

- It's already "Describe output instead of source": Curves are enabled and `peakCapNits` When valid
  `cll = min(sourceCLL, cap)`, `fall = min(fall, cll)`, and use 2 seconds to throttle + the value remains unchanged without retransmission.
- Actual measured data (p8_30s.mkv): Source `maxCLL=359 / maxFALL=348`, user cap scaled to 4000,
  So the actual report is 359; then the maximum output of the frame is suppressed to 336, with a deviation of 6.8%, which belongs to the measurement noise level.
  Not enough to cause the display to do secondary mapping incorrectly.
- If it is changed to "report MaxCLL by frame peak when following is enabled", the metadata will change every 2 seconds or even faster.
  The monitor may repeatedly restart its own tone mapping (flickering), and the benefits (359 → 336) are far outweighed by the risks.
  → **Maintain status quo**. Only when there is a strong compression mode in the future that "follows the suppression of highlights by more than 30%" will it need to be re-examined.

#### An item that is truly worthy of follow-up on the product side (not within the scope of DV, users have been notified)
`displayPeakNits` Automatic value taken from DXGI `MaxLuminance`, the machine reports level 10000,`resolveHdrTuning`
Accordingly, the gear is proportionally enlarged to the upper limit of the clamp → the static curve is idle for the content of 336 nit.
Possible low-risk modifications (not yet implemented): add a reasonable upper limit to the automatic value, or mark the interface with "The system report value is suspicious,
Please fill in the real peak value by hand". Users can currently bypass it by hand filling.

Package status (current deployment directory `D:\Program\Veyra-2.1.1-NVIDIA-win64-portable`; 
old path `D:\项目\Veyra-NV\...` Deprecated):

Effective exe = .p5 = See the hash at the end of this reply (including P1+P2+P3)
.orig author version = 7ADD56B9651D6B62...(never move)
qml\Veyra and qml.p5\Veyra both contain Dolby Vision cards (including new switches)

### 2. Key facts that have been measured (including new additions in this round)

- FFmpeg's AV_FRAME_DATA_DOVI_METADATA does arrive at the frame;`VEYRA_DOVI_TRACE` Next log dovi-probe present=1
- L1 extraction is correct: p8_30s.mkv → maxPq=0.6339 (dovi_tool gold standard 2596/4095)
- PQ→nit: 0.6339 PQ = 336 nit; 0.85×336 = 286, measured highlightStartNits=286
- **Curves must be turned on** to have visible effects:`hdrCurve.enabled=0` When blit's curveFlag=0, dimensions are not involved.
- **`describeStages()` is the only authority**:`EnhanceGraph::initialize()` inside `desc_=desc` The description will be covered in its entirety,
  So any "newly added live fields" must be written into `include/veyra/engine/GraphDescription.h` of `describeStages`, 
  Otherwise, it will only be alive when applySettings is called, and will be lost as soon as the graph is rebuilt (slicing, backend recovery). The hdrCurve of the curve is right here.
- The tuning block of the session/preset library should not be used to persist this type of switch: bridge's `revalidate()` Will use runtime configuration
  Rewrite pending settings, and the values in the block will be reset to default (hdrCurve used to rely on `commitHdrTuning()` Live only by rewriting after the fact).
  This round I tried putting doviFollow into ChainGlobalSettings and library→v14 / session→v9, but the actual test session was rejected.
   (`[ERROR] [ui-session] Mode session is corrupted, unreadable, or version is not supported`), all have been rolled back and preference persistence is used instead.
- Available persistence channels (valid in actual testing):`qml-preferences.v1.json` of `doviFollow`(Global coverage)
  + `hdrTitles[].doviFollow` / `hdrProfiles[].doviFollow`(Each slice/per display, the same memory as the curve)
- Handwritten chain-session.v1 When the fixture is unreliable: v1 session only has 9 fields/configuration, additional fields must be completely changed to the new version.
  If you make a mistake, you will be rejected and **keep the original file without overwriting**. The phenomenon is "the settings have not taken effect but the file has not changed"
- **`peakCapNits` At the same time, it is the anchor point of the medium gray gamma** (`hdrCurveLuminance`: g=log(mid/peak)/log(203/peak)), 
  So follow ** and you must not ** change it. Actual measurement using real gears (mid 175 / start 450 / cap 1200): follow cap
  The frame peak value is changed to 304, 1 nit is dropped by 78%, 100 nit is dropped by 18%, and 1000 nit is clipped by 61% - the entire picture becomes darker.
  And frame-by-frame cap fluctuations make the picture breathe. The current implementation only changes `highlightStartNits`, and **unilateral downward adjustment**
  (Retained when the user starting point is lower than the frame peak, without weakening the compression set by the user).
- The roll-off interval (dims[12]) is closed with "content self-peak" when following, but `dims[13]`(hard cap) is still a user value:
  Otherwise, a high display peak value (for example, the system reports 10,000 nit) will pull the slope very slowly, which is equal to no pressure.
- Actual measurement caliber (local log): p8_30s.mkv content peak 336 nit, user gear after display peak scaling
  start=2000 / cap=4000; after the follow-up takes effect, start=286 (n=0), 273 (n=200, peak frame 321), cap is always 4000

### 2.5 Proven implementation facts of P5 (P7 double layer) (2026-10-17)

use `D:\share\Dolby Vision\[Dolby] ... Full Enhancement Layer Test`(Dolby official FEL test piece) Actual measurement:

- container:`profile 7, level 6, RPU 1, EL 1, BL 1`;dovi_tool demux out BL 67.2 MB / EL 44.7 MB
  (EL = 66% of BL → FEL, not MEL)
- **FFmpeg cannot see EL at all**:`demuxer: opened streams=1`, packet `layer=0` of NAL,
  `sideDataElems=0`. so `AV_FRAME_DATA_DOVI_METADATA` Only RPU, no EL.
- **But EL is always in the packet we got**, interleaved with BL with **NAL type 63** (Dolby private, unspecified type):
  ```
  7e 01 + full standard NAL ← This is the packaging rule
  7e01 4001... = inner type 32 (VPS)
  7e01 4201... = inner type 33 (SPS)
  7e01 4401... = inner type 34 (PPS)
  7e01 4e01... = inner type 39 (SEI)
  7e01 2601... = inner type 19 (IDR slice)
  7e01 0001... = inner type 0 (TRAIL_N)
  ```
  RPU is **type 62**(`7c 01` wrapper, one per AU, approximately 376 bytes).
- **EL's parameter sets are not in hvcC**, but in TrackEntry's `0x41E4 BlockAdditionMapping`: 
  `0x41E7`=Name("hvcE" / "dvcC"),`0x41ED`=data. hvcE is hvcC format (795 bytes, including VPS/SPS/PPS).
- Peel off `7e 01` Post EL can be decoded directly: **1920x1080 yuv420p10 pq** (BL is 3840x2160).
- Decoding EL alone will report a reference frame warning (`Could not find ref with POC n` / `First slice in a frame missing`), 
  However, frames can be output continuously; using EL.hevc removed by dovi_tool for comparison, the number of errors is exactly the same (12060).
  Proving that our extraction is equivalent to it, these caveats are inherent to the residual layer.
- Extractor prototype:`D:\DSH\.dsh-tmp\dovi-follow\{make_el_test,extract_el_full,probe_el_subtype,naldump}.py`
- Circumstantial evidence for mpv: it has `Dolby Vision Profile 7 splitter` + `enhancement_pair`, but the actual measurement is on the same file
  Pairing failed (`el_newer; el head 1.752000`), only BL is sent throughout the whole process → **even mpv is not really used EL**;
  The dolbyvision.c comment of libplacebo also clearly states that P7 only uses L1 metadata.

Remaining work (P5.3/P5.4):
1. Extract type 63 on demand in MediaFileSource (stripping `7e01`) + tear out hvcE as EL decoder extradata,
   Build a second decoding path (1080p → requires 2× upsampling aligned BL)
2. GPU merging: Use RPU’s reshaping parameter (FFmpeg’s `AVDOVIRpuDataHeader` Parsed:
   `coef_log2_denom` / `bl_video_full_range_flag` / `el_bit_depth` / piece-wise curve / MMR)
   Do inverse reshape + EL residual sum → 12bit
3. If any step fails/insufficient performance, fall back to the existing BL+RPU path and verify it with FEL Test/Control.


### 2.6 P5 final status (ending on 2026-10-17)

P7 double-layer enhancement layer** has been implemented and run through**, it is turned off by default, and the interface switch is on
Professional Page → Dolby Vision Settings → "Merge Enhancement Layers (Profile 7 Dual Layer)".

| child | state | evidence |
|---|---|---|
| P5.1 Where is EL / How to package it | ✅ | EL in NAL type 63,`7E 01` + Standard NAL; parameter set in TrackEntry's `hvcE`(not in hvcC) |
| P5.2 EL independent decoding | ✅ | 1920×1080 yuv420p10le; 1200 frames/1238 packets; 0.07 ms/packet; measured residual −13...+17 |
| P5.3 GPU merge | ✅ | When the switch is turned on, the picture changes frame by frame by 0.23~0.29 (overall 1.2%). When it is turned off, it remains the same bit by bit** |
| P5.4 Fallback | ✅ | Profile 8/Control sheet:`bound=0`, zero EL activity, plays normally |

#### implementation position

- `src/source/MediaFileSource.cpp`: `extractEnhancementNals` + `feedEnhancementLayer`
  (Article 2 software decoding decoder, fault-tolerant mode),`out.doviEl` / `out.doviP7`
- `include/veyra/pipeline/DolbyVisionP7.h` + `DoviP7Constants.h`: Parameters are packed into
  `dv0..dv6` (`dv6.w=2` means reconstruction,`=3` Represent reconstruction and plot the residual into grayscale)
- `include/veyra/engine/DoviBlElCompose.h`:CPU reference implementation (7 single test locks)
- `shaders/YuvToLinearRgb.hlsl`: `ReconstructLumaP7` (t12 = EL luma, R16_UINT)
- `src/pipeline/EnhanceGraph.cpp`: `uploadElLuma` + Bind slot 12 + parameter writing

#### Three pitfalls to deceive people (all disguised as "the function does not take effect")

1. **`dv6.w` Written `params[24]`**(That's dv6.x). The shader always reads 0 and compositing is never performed;
   The single test assertion writes in the same error slot, so it is always green. **Lesson: Assertions should be written for semantics, not for implementation. **
2. **shader never deployed**: just copied the exe,`.dxil` Still the same old one (20596 vs 21808 bytes).
   **Lesson: The deployment manifest must contain `shaders/*.dxil`. **
3. **Playback position memory**: The second run continues from the last position. The two pictures are completely out of sync, making the comparison meaningless.
   **Lesson: Automated comparison must use new data-dir (clear `positions`). **


#### The final conclusion of P5 (ending on 2026-10-17)

The pairing mechanism has been established and verified:`read()` will hold down up to 3 base frames, waiting for their respective enhancement layer frames to be pressed
Once the timestamp arrives, it will be delivered together; it will be synthesized as soon as it is matched, and returned to the base layer if it cannot wait. Log evidence:

```
PAIRED held pts=542 el=1
[dovi-el-gpu] bound=1 frames=3 ready=1 el=1
```

**But the pairing rate is stuck by the frame rate of the enhancement layer. ** The timestamp actually spit out by the decoder jumps:

```
83 → 250 → 292 → 334 → 501 → 542... missing 125, 167, 209, 375, 417, 459
```

The base layer exists in every frame, and the enhancement layer can only solve part of it (less than 20% measured), and increases the cache/waiting window.
(8→32, 3→8) **No improvement in matching rate at all** - the missing frames just don’t exist.

It can be concluded from this:

| plan | can it be solved |
|---|---|
| Enlarge pairing window | ❌ Tested and invalid |
| B′ (packet queue + read ahead) | ❌ What is changed is the rhythm of feeding packets, not dropped frames. |
| B (independent decoding thread) | ❌ Same as above |

The root cause of dropped frames lies in the decoding of the enhanced layer stream itself (the reference frame chain is broken, FFmpeg skips the entire frame of the incomplete reference structure),
Not in the stream architecture. **Unless the decoding path is changed, the upper limit of image quality income is here. **

Therefore: functions are retained (mechanism, code, and documentation are complete), and the **switch is off by default**. FFmpeg’s EL decoding in the future
Improvement, this matching mechanism can directly benefit and does not need to be redone.

This round also fixed two bugs that disguised functions as "not taking effect", both of which are worth remembering:

1. **`doviP7Compose` The preference recovery is embedded in `doviFollow` In the conditional branch** - not in the preference file
   `doviFollow` , this switch always reads back false. All test directories are therefore invalid.
2. **Parameter packaging is hung on the condition of "this frame has EL"** - after the pairing is moved to the upper layer, there will never be any in the packet when packaging.
   EL, `ready` It is always 0 and will not be synthesized even if it is paired.


#### 2026-10-28 Fixed: Crash root cause and pairing rate (P0 + P1)

The conclusion on 2026-10-17 is that "the pairing rate is stuck by the EL frame rate". This judgment is **wrong**. There are two real reasons,
All in our own code.

**P0: d3d11va surface pool exhausted by paired frame leak (crash,`code=-12`)**

`read()` For example, EL puts the base frame `av_frame_clone` put in later `baseWaiting_`, hand over the raw pointer to
The caller never released it. Each clone refs a d3d11va surface, and the decoder's surface array is
**Fixed size** (Log actual measurement `array=20`), Veyra has never set `extra_hw_frames`: 

```
[media] decoder: d3d11va decoded surface 3840x2176 ... array=20 slice=19
[engine-stall] frame=12 ...
[media] decoder: send_packet failed code=-12 text=Cannot allocate memory
```

Of the 20 slices, the DPB has about 8 resident slices and can turn over 12 slices, which is exactly equal to the 12 frames before the crash. upstream mpv in
`video/decode/vd_lavc.c` The story is written very straightforwardly ("every frame... pins a surface from
the fixed pool") and reserve 6+8 slices for the BL decoder; we do not.

Fix: The clone handed to the caller is **next time `read()` Entry** release (the caller originally only borrowed it for the next read,
`EngineController::retainCandidate()` I will make a copy myself first); seek, hardware → software rollback, close
When P7 is enabled, 10 slices are reserved for hardware decoding (the measured pool is from `array=20` become `array=30`). 

**P1: Pairing is always one frame off, and the wrong benchmark is used for expiration judgment**

The EL decoder is designed to be **one frame** slower than the basic decoder (when sending packet N, it decodes N-1 frames):

```
attempt base_pts=42 cached=[0] ← BL 42 Waiting, there is only EL 0 in the cache
attempt base_pts=83  cached=[42]
attempt base_pts=125 cached=[] ← 0 and 42 are both deleted as "expired"
```

The new "Discard expired EL" uses the BL frame currently being detected as a benchmark, so the older BL frame in the queue is
The one frame that was still needed was deleted, and no one deserved it. Change to press `baseWaiting_.front()`(Oldest waiting frame) judgment,
And change the pairing tolerance from exact equal to 2 ticks.

**P1: Use the one that comes with FFmpeg instead `dovi_split` Separation**

Handwritten walk only works when "the parameter set happens to appear in the stream" and cannot be recovered after seek. FFmpeg 9.0
`dovi_split` BSF does the same thing, and additionally: from the container `hvcE` Record the EL parameter set
 (Matroska BlockAdditionMapping → `AV_PKT_DATA_HEVC_CONF`, libavformat has been installed for us),
Calculate the EL size by half according to the profile, and return the AU without EL `EAGAIN`. Automatically fall back to handwritten walk when the container does not have hvcE.
Also: RPU's `disable_residual_flag` When 24 consecutive frames are 1, it is determined to be MEL, and EL decoding is turned off directly.

**Actual measurement (4K P7 FEL test piece, 120.036 seconds)**

| project | before repair | After repair |
|---|---|---|
| play | 12 frames later `-12` collapse | Completed the movie, 0 times `-12`, 0 rollbacks |
| EL split | Handwritten NAL walk | `dovi_split filter ready mode=el EL 1920x1080 extradata=795 bytes` |
| pair | Most are not worthy | `PAIRED held pts=…` normal,`bound=1 frames=800` |
| seek | Not verified | 8 precise jumps, re-matched within 2 frames each time |

Still not done: FEL reconstruction only has brightness channel (upstream libplacebo is three channels + pivot polynomial + 12bit),
`DoviBlElCompose.h` The CPU reference implementation in has full MMR and has not yet been ported to HLSL.


#### 2026-10-28 P2: Three-channel residual and MMR inverse mapping

It can be broadcast after P0/P1, but only the **brightness** residual is added to the synthesis, and the chroma is transparently transmitted as it is. Grab a frame of RPU and see that this is not true:

```
curve 0 (Y) : numPivots=9  mapping=poly(1)  coef=(0, 1<<23, 0)   → identity
curve 1 (Cb): numPivots=2  mapping=MMR     mmrOrder=3
curve 2 (Cr): numPivots=2  mapping=MMR     mmrOrder=3
nlq: offset=512 slope=2048 threshold=0 inMax=1048576 (the three components are the same)
```

Two facts:
1. **Each of the three components has its own LINEAR_DZ quantizer**, and the residuals must be inversely quantized by component;
2. **The inverse mapping of chroma is an MMR polynomial**, not an identity. Taking Cb as an example, the weight is
   `0.762·c + 0.381·c² + 0.1905·c³` (`coef_log2_denom = 23` after normalization),
   It is almost constant near 0.5, and deviates from the identity further away from the center.

accomplish:
- The parameter layout is changed to a set of NLQ per component (`dv0..dv2`), `dv3` Placement depth/denominator,`dv4/dv5/dv6` Put the MMR constant,
  Modes and Orders;
- The MMR weight cannot fit in the constant pool (60 have been used up), so it is changed to **18×1 RGBA32F coefficient texture (t14)**,
  Upload 288 bytes per frame;
- The chroma plane is uploaded to **t13 (R16G16, 960×540)**, and bilinear upsampling is performed consistent with luma sampling and then rounded;
- Additional SRV for pass ranges from `t8..t12` Expand to **`t8..t14`**(If this article is not changed, it will lead to
  `CreateComputePipelineState failed constants=60 extra=5`, a register outside the scope is referenced in the shader).

`ReconstructP7` Now: component-level NLQ inverse quantization → component-level inverse mapping (identity or MMR) →
Add the three → 12bit quantization. with libplacebo `sh_dovi_compose_nlq` + `sh_dovi_reshape`
Isomorphic, the only difference is that we require "single segment MMR" or "identity", other curves still fall back to BL.

**Actual test**:`reconstruction parameters packed nlqOffset=512 slope=2048 coefDenom=23 modes=0/1/1 mmrOrders=0/3/3`
Corresponds exactly to RPU; residual plot (`VEYRA_DOVI_P7_DUMP=1`) can see the high-frequency details of the city night scene,
It is not full-screen overexposed, indicating that the magnitude of NLQ is correct.

Still not done: multi-segment curves (>2 pivots per component with different segments) vs. `ext_mapping_idc != 0` The source of the film still falls back to BL.

#### 2026-10-28 Recheck: Packaging is correct, reading is wrong

P2's "actual test pass" was overturned by half. When rechecking the changes to line 1013, two flaws were discovered.

**Flaw 1: MMR inverse mapping of Cb is never performed**

The shader uses **luma's mode flag** to determine whether to process Cb, and writes the result into the slot of Cb:

```hlsl
// Wrong
if (dv5.y > 0.5) base.y = MmrEvaluate(1, sig, dv4.z, int(dv6.y + 0.5));
if (dv5.z > 0.5) base.z = MmrEvaluate(2, sig, dv4.w, int(dv6.z + 0.5));
```

`dv5.y` is mode[0] (of Y). The source of this film Y is an identity map → `dv5.y == 0` → **The entire branch is not entered**,
Cb is always treated as constant; Cr enters, but the constant is taken from Cb. The correct way to write it is to read its own triplet for each component:

| weight | mode | constant | order |
|---|---|---|---|
| Y | `dv5.y` | `dv4.z` | `dv6.x` |
| Cb | `dv5.z` | `dv4.w` | `dv6.y` |
| Cr | `dv5.w` | `dv5.x` | `dv6.z` |

**Why didn’t I find it at the time**: What the log says is `modes=0/1/1 mmrOrders=0/3/3`--**The packaging side is completely correct**;
After the consumer side is dislocated, the picture is still normal because
(a) The source of this film is three components `mmr_constant` are all 0,
(b) Mapping of Cb `0.762c + 0.381c² + 0.1905c³` Approximately identical around 0.5, only deviating at the ends.

**Lesson: Parameter logs can only prove "packaging pair", not "consumption pair". ** To prove the latter, let the parameters be at
The position where the error will show up - such as comparing a frame with a non-zero three-channel constant outside of mid-grey.

**Flaw 2: The engine caches borrowed EL frames**

`out.doviEl = elFrame_` is a lending pointer, while `elFrame_` Will be paired next time, MEL is turned off, or decoding fails.
quilt `av_frame_free`. engine `retainCandidate()` But put the whole `pkt`(including the pointer) is stored in
`cachedPacket`, then pass it to when replaying later `graph->process(...)` → May read freed memory.

The trigger window is very narrow (requires `initialFileFramePending`, and P7 content is usually HDR and cannot go
`pausedEligible` that replay path), but it does exist. Fix: When caching `doviEl` Leave blank to replay that frame
Returning to the base layer is visually a matter of one frame.

**Lesson: Once the borrowed pointer is cached by the upper layer, the life cycle is no longer controlled by the lender. ** Either narrow at the junction
(Here it is left vacant), or the ownership is actually transferred.

#### Multi-segment curve: Decided not to do it after measuring (2026-10-28)

P2 only supports the inverse mapping of "Identity" and "Single-segment MMR", and multi-segment curves will all fall back to the base layer. At that time, it was judged that
"I don't have multiple clips at hand, so I can't verify it." Later, frame-by-frame statistics were added (`P7 mapping frames`), 
Results from three sources:

| Source | type | rejected frame | Proportion |
|---|---|---|---|
| `FEL TEST ST DL P7 CMV4.0 4000nits V4` | Test piece | 0 / 600 | **0.0%** |
| `FEL RPU_EL test` | Test piece | 4 / 300 | **1.3%** |
| `Despicable Me 2010` UHD remux | **real movie** | 9 / 600 | **1.5%** |

**The conclusion between the test film and the real disk is consistent: about 1.5% of multi-segment frames, that is, one frame every 60–70 frames, about once every 3 seconds. **
1.5% of the frames are not synthesized, which is a very slight visual jump and does not constitute "picture inconsistency".

So: **No multi-segment support** (cost 300–400 lines, gain 1.5% frames). This is not laziness, this is after measuring it
choice. If you encounter a video source that uses multi-segment curves in the future (`refused` ratio is very high), the counter will be exposed immediately,
We’ll do it at that time, and we’ll have ready-made verification materials.

Incidentally, to correct a misjudgment: in the log `identity ↔ multi-piece` Brush the screen back and forth, it looks like "whole paragraph alternation",
That's because it only prints when the state changes. The actual count is only 1–2%, and "looking half" is an illusion caused by the log pattern.

#### L5 effective area: found, but not moving (2026-10-28)

DV's L5 extension block describes the "valid picture rectangle" that mpv uses `dovi-level5-mode` expose it (`mask` blackened /
`crop` cut off). Two film sources were tested:

| Source | L5 active area | valid screen |
|---|---|---|
| `[Dolby] FEL Test` | top=275 bottom=276 | 3840×1609 (2.39:1) |
| `Despicable Me 2010` | top=42 bottom=42 | 3840×2076 (1.85:1, almost no black borders) |

in conclusion:
- **`mask` No gain**: Veyra is HDR/PQ output, the black border is 0 in the PQ domain, and the original display is pure black.
  Unlike SDR mapping which is lifted to dust.
- **`crop` Just show preference**: Cropping the 2.39:1 picture to fill the window will change the composition, and most players will not crop it by default.
  It really takes ~50 lines to do (pass L5 to presenter,`videoRect` Calculated according to the proportion of the effective area), turned off by default.

So now it is only recorded and not applied. The data remains in the log and will be reported when needed.

#### Profile 5 actual measurement (2026-10-29)

P5 has always been the only main path in this project that only has code review and no real data. I added this after finding the source:

Source `Wednesday S02E01 2022 2160p NF WEB-DL DDP5.1 Atmos DV H.265` (Netflix, 8.2 GB). 

```
[source-dovi] profile=5 level=6 compatibility=0 bl=true el=false rpuDeclared=true route=2
[source-dovi] base layer pinned to PQ for profile 5
[source-dovi] profile 5 base layer converted as IPT-PQ-C2: RPU reshaping (per-frame,
              projected on {1,sqrt(x),x}) -> RPU ycc_to_rgb -> PQ EOTF
              -> RPU rgb_to_lms x fixed HPE LMS->BT.2020 -> PQ OETF
[source-dovi] profile 5 constants ycc_to_rgb=[1.000, 0.0975, 0.2052 | ...]
              lms_to_rgb=[3.2388, -2.3256, 0.0867 | ...]
```

The picture color is normal (if the IPT-PQ-C2 mapping error occurs, an obvious green screen or purple screen will appear), and the log contains 0 errors.

By the way, two log defects have been fixed:

| question | as a result of |
|---|---|
| Unconditionally print "8.1 is PQ" when nailing the base | The profile 5 logs are talking about 8.1 |
| profile 5 also prints P7 curve diagnostics "supported" | The packer is short-circuited and report is the default construction value, which is equivalent to asserting "curve available" for a stream without enhancement layer. |

How to construct a pseudo P5 (change the container DoVi configuration record to verify the gatekeeping logic of P5 and not verify the conversion):
Put MKV in `dvcC` Starting from 7 bytes after `DOVIDecoderConfigurationRecord` Change to
`profile=5, el=0, bl=1, compatibility=0`. Veyra will then enter the P5 path, and because
The RPU is still P7 and correctly rejected without color blocking - which just proves the "no hard transfer" defense logic.

#### The substrate type of Profile 8 is determined by the compatibility ID, not the profile number (2026-10-29)

A common confusion is to swap 8.2 and 8.4. According to Dolby's bitstream profiles documentation Table 2:

| CCID | Label | base |
|---|---|---|
| 0 | Dolby Vision proprietary | P5 |
| 1 | HDR10 | P8.1 |
| 2 | **SDR** (BT.1886 / BT.709) | **P8.2** |
| 4 | **HLG** | **P8.4** |
| 6 | Blu-ray | P7 |

so:

- **Dolby Vision recorded on iPhone is based on HLG, which is Profile 8.4**
- **SDR compatible substrate is Profile 8.2**

The code is judged by CCID instead of profile number (`source/DolbyVision.h` of `route()`),and
Pin the color labels accordingly:`matches()` Required HLG is `transfer==HLG && BT2020`, SDR is
`!isHdrPath() && BT709`. 

Actual testing confirms: Which Bilibili Galaxy is `profile=8 compatibility=4`, the log is
`base layer pinned to HLG`. 

One detail: the CCID of Profile 8 in the official Table 1 is only listed as "1 or 4", and the CCID 2 in the official Table 1 is only listed as "1 or 4".
Profile 9 (AVC 8-bit). But in practice it does exist `profile=8 compatibility=2` files
(Jellyfin also accepts 1/2/4), so "P8.2" is the practical name. According to CCID, both situations can be judged.
Handle it correctly.

**Forgery method to verify routing** (when there is no P8.2 source at hand): put any DV file `dvcC` inside
`DOVIDecoderConfigurationRecord` Change to `profile=8, el=0, bl=1, compatibility=2`, 
Veyra will enter the SDR branch. The judgment only looks at two lines of logs:

```
[source-dovi] profile=8 ... compatibility=2 ... route=3     ← 3 = DolbyBaseLayer::Sdr
(And there is no "base layer pinned to" line: the SDR base does not pin the HDR label)
```

The picture will be wrong because the base of the forged document is actually PQ, which is interpreted according to BT.709. So this can only verify routing with
Color nailing cannot verify the true value of P8.2 - its RPU will upgrade the SDR base into HDR.

**This part is not implemented. ** P8.2 is currently positioned as "compatible playback": displaying SDR as a non-DV device
Base, no RPU applied. It is the same type of trade-off as P8.1, but the loss is greater (the base of P8.1 itself is close to DV
effect, the base of P8.2 is only SDR). To do the improvement, you need a set of SDR→HDR reshaping, scale and P7
The three-channel reconstruction is equivalent, and there is also no film source to verify.

#### Profile 10 (Dolby Vision in AV1): It can be played, but FFmpeg still lacks two points (2026-10-29)

The P10 is Dolby Vision in an AV1 package (`dav1.10.xx`), the metadata is in the T.35/EMDF OBU** of **AV1,
Not HEVC NAL. The sample entry in MP4 is `dav1`, the internal structure is `av1C` + `dvvC`. 

**Test material**: P10 test stream from Dolby's official online delivery suite (AV1 10-bit, 47 seconds, 25fps,
480p/720p/1080p/4K four levels, direct connection available in China, no DRM):

```
https://ott.dolby.com/OnDelKits/Dolby_Vision_Online_Delivery_Kit/v1/test_signals/clear/P10_25/master.m3u8
```

### Fixed bug: CCID 0 was treated as "not supported"

This test flow `dv_bl_signal_compatibility_id = 0`(Dolby is defined as "Dolby Vision
"proprietary"), and the route only mapped 1/2/4 at that time, falling into the default branch and directly refusing to play.

But Dolby's Table 2 shows that the VUI of Profile 10 at CCID 0 is `1, 9, 16, 15, 1` ——
**16 = PQ, 9 = BT.2020**, which is the PQ base, but does not declare compatibility. Now routed to HDR10
And nail the PQ.

### Two FFmpeg upstream notches

| gap | Performance | status quo |
|---|---|---|
| `dav1` sample entry has not been `isom_tags` mapping | demuxer newspaper `codecId=0`, completely unable to decode | **Repackaging bypass**: put the init `dav1` Change to `av01`, can be played immediately (the payload is av01 + dvvC) |

**There is only one gap. ** `av01` The packaged P10 is fully usable:`dvvC` The configuration can be read,
**The RPU in the AV1 OBU can also be read** (actual measurement `extension blocks=5 levels=[6,1,2,4,5]`, 
That is, L1/L2/L4/L5/L6 are all present), and L1 can also run after following (`source=DV10`). 

> Correction: The file that was rewritten earlier from a 480p, fourcc only saw the configuration, not the RPU, and wrote accordingly
> "FFmpeg does not parse AV1's DV RPU", that's wrong. Used in 1080p original `av01` Document retest,
> RPU is fully readable.

### Actual measurement

```
opened 854x480 dur=47.36s avgFps=25.000 codec=av1 pixelFmt=yuv420p10le transfer=5
decoder: d3d12va decoder opened codec=libdav1d
[source-dovi] profile=10 level=1 compatibility=0 bl=true el=false rpuDeclared=true route=2
[source-dovi] base layer pinned to PQ for profile 10
```

1080p `av01` A more complete version:`extension blocks=5 levels=[6,1,2,4,5]`, 
`decoded RPU observed`, following the log as `source=DV10`. 

So the actual status of P10 is: **`av01` The package is fully usable;`dav1` The encapsulation needs to be completed by FFmpeg.
`isom_tags` That mapping. ** The latter can be bypassed by repackaging yourself without changing the code of this project.

The nominal L1 value for this test stream is close to 10,000 nits (`maxPq=0.9995`), will be followed logically
"Suspicious metadata" clamping (>4000 nits not followed) blocks - this is expected behavior and not a P10 issue.

#### Log trap: P7 diagnostic count only makes sense for profile 7 (2026-10-29)

`P7 mapping frames supported=/refused=` This counter measures "how many frames of P7 reconstruction
Curves can be calculated." It originally has no profile guard, so Bilibili's Dolby Vision file (P8.4) will print:

```
[source-dovi-el] P7 mapping frames supported=0 refused=300 (100.0% base-layer-only)
```

**P8 has no enhancement layer, there is no such thing as "rejection"** - the playback is completely normal, it is this line of log that is lying.

Fixed: only in `profile == 7` Time statistics and printing. This line disappears after verification, P8.4's
`route=4`(HLG) with `hdr-route input=HLG` The output remains unchanged.

**Same lesson as the EMA bug**: When you see a "100% failure" number, first confirm that it applies to the current situation
Check whether the format is applicable and then determine whether it is really broken.

#### L2/L8 trim metadata: The data is there, but no one is doing it and no one should guess (2026-10-29)

I did some research and the conclusion was not to do it. Write it down here to avoid looking it up again later.

First, let’s correct a common misunderstanding: **L2 is not "local tone mapping"**. Rated by Dolby's metadata, L2 is
**trim pass** - Pre-made tone curves for different target displays (100 / 600 / 1000 nits, etc.)
Color gamut fine-tuning is a global adjustment on a scene-by-scene basis, not a spatial partition mapping. L8 is the trim of CM 4.0 version,
Is a superset of L2, multi-band `target_mid_contrast`, `clip_trim`, `style_id` fields.

The actual measurement of the film source does contain these data (`extension blocks` can be seen in the levels list of `2` and `8`): 

| Source | L2 | L8 |
|---|---|---|
| "Wednesday" S02E01 (Netflix P5) | 3 | 1 |
| `FEL TEST ST DL P7 CMV4.0` | 1 | 1 |

But no one in the open source implementation reads them:

| project | Condition |
|---|---|
| libplacebo | Only reshaping + using L1 driver `st2094` tone mapping |
| mpv | Follow libplacebo |
| dovi_tool | RPU processing tools (info/convert/export), no rendering |

**The root cause is not that it is difficult, but that the target device is unknown. ** Each trim of L2/L8 is bound to one
`target_display_index`("For 600 nits TVs"). In TV-Led mode, the TV knows itself
Which gear it belongs to; the player-led player can only guess the display peak value from the EDID. **Guessing the wrong gear will make the picture worse than
It's worse if you don't do it**.

The real order is: do L2 first (fewer parameters, clear gear semantics), then L8 when there are more CM 4.0 film sources.
The premise is that there is a verification method first - there is currently no Dolby reference player that can compare frame by frame, and there is no way to prove it.
It's "right".

#### "Complete application of dynamic metadata" is not a to-do, but a capability boundary (2026-10-29)

This item is often listed as "not done," but it is not something that can be "done."

Dolby calls frame-by-frame display management Display Management (DM), which is a licensed technology and has no public specifications.
All the open source world can do is approximate:

| accomplish | actual things done |
|---|---|
| libplacebo / mpv | Reading L1 `max_pq` / `avg_pq`, calculate a knee according to the idea of ST 2094, and apply it to your own tone mapping |
| Veyra | Read L1, only move the roll-off starting point (press earlier than the user curve, not raise it), the default is off |

Both are "using the L1 signal to drive a universal mapping", and neither is DM. The only difference lies in how L1 is used.

To be "complete", three things are missing, and they are not a matter of project quantity:

| What is missing | Why can't I get it? |
|---|---|
| DM mapping algorithm | Dolby Unlisted, requires authorization |
| Target device binding for L2/L8 | The player does not know which bracket the monitor belongs to (see previous section) |
| Verification means | There is no Dolby reference player to compare frame by frame, and there is no way to prove that it is "right". |

Even the "Dolby Vision support" of commercial players (PowerDVD, JRiver) is TV-Led - using RPU
If you send it to a supported display device as it is, you will not be considered a DM yourself.

So when evaluating this, the correct question to ask is not "when?" but "should the approximation be made more severe?":

- Complete L1 following (not just pressing down, following the entire curve): about 200 lines, will animate the screen more frequently
- Supplement L2 trim (select + apply): about 150-200 lines, select the file by guessing

Both are icing on the cake, and neither can prove to be more "right" than it is now.

#### Review (2026-10-17): 4 defects fixed

After a thorough reading of the entire Dolby Vision path, there are 3 defects in this part of P7 and 1 out of bounds in the reference implementation:

| # | Location | question | as a result of |
|---|---|---|---|
| 1 | `takeElForPts` | The frame is taken out of the timestamp table and handed over to the local pointer, with no members holding it. | One frame leaks approximately 3MB per successful pairing (1080p AVFrame) |
| 2 | seek path | Only the base layer decoder is flushed | After the jump, the enhancement layer follows the old reference chain, and the first frame may produce garbage. |
| 3 | `feedEnhancementLayer` | Remaining one that is never filled `elFrame_` distribute | dead code |
| 4 | `doviInverseMap` | `pivots[num_pivots - 1]` Not checked `num_pivots` | Read when RPU parsing fails `pivots[-1]` |

Items 1 and 2 are most worth remembering: they will not make the function "look bad", they will only quietly eat up memory, or occasionally cause a strange screen after a jump.

#### Still unverified: MMR (Inverse Chroma Mapping)

`include/veyra/engine/DoviBlElCompose.h` inside `doviMmrMapping`(5.4.2.3.3, third-order MMR feature expansion)
**Never performed on real data**. The reason is that the chromaticity curve of this batch of film sources follows the same path as other components, which is actually effective
There is only the brightness branch of the polynomial.

- The structure is written according to the specification (`tt[]` 21 features + step-by-step coefficient accumulation), but **no sample can prove that it is calculated correctly**
- If you encounter Profile 7 video sources that really require MMR in the future, this section must be verified separately before talking about image quality.
- Verification method: Find a paragraph `mapping_idc == 1` RPU, using ffmpeg `dovi_split` Facing after dismantling
  Standardize item-by-item reconciliation; or use `VEYRA_DOVI_MAPPING_DUMP` Export parameter confirmation `mappingIdc` Really appear 1

By the way, I found a useful tool:`deps/ffmpeg/bin/ffmpeg.exe` exists and comes with it `dovi_split` bitstream
filter (`-mode bl|bl_rpu|el|el_rpu`). Any questions about "Is my implementation correct?" can be used as an independent reference--
This time it is used to prove that "the manual extraction is completely consistent with the official splitting results (only 87/2877 frames are decoded)".


### 2.7 HDR curve is diluted by false peaks (fixed on 2026-10-17)

**Symptoms**: Adjusting the HDR curve (highlight protection, overall look and feel) feels no change.

**Root cause**:`DisplayPeakInfo::plausible` yes `valid` A copy of the "10000 nit configuration" described in the comments
0.The 000 black level is the EDID upper limit and not the measured value. This check was never written. So:

```
DXGI reports 10000 nit -> plausible is still true -> presenter injects 10000
                   -> resolveHdrTuning scales the curve by 10000/1000
                   -> The 450/1200 set by the user actually becomes 2000/4000
                   -> Content peaks at only a few hundred nits and the curve never triggers
```

**repair**:
- `PresentSink`: `plausible = valid && !(peakNits >= 4000 && minNits < 0.01)`
- `VideoPresenter`:only `valid && plausible` before injecting `displayPeakNits`
- No scaling when judged as untrustworthy (`displayPeakNits` Keep 0), the curve takes effect according to the user’s original value
- The interface clearly states "This value is the upper limit statement of the display, not actual measurement, so the curve is not scaled according to it."

**Actual test on this machine**:`dxgi output: peak=10000 black=0.0000 valid=1 plausible=0`, 
`curveDisplayPeakNits=0`(Previously it was 10000).

#### Interface improvements made by the way

- Dolby Vision card summary:`Profile 7 · RPU Yes` → `Profile 7 (double layer)·Brightest 1000 nit`
- Added a new row of "Recommendations for the current film source" in the card (reusing the curve card's `applyRecommendedHdrTuning`), 
  And add gate control: **Do not click when the source is not Dolby Vision** (HDR10 also has brightness metadata, this judgment was missed at first)
- The user profile's 5 video memories are unified into a common set of benchmarks: Reference White 203 (BT.2408), Highlight Starting Point 450,
  Upper limit and display peak 800, roll-off 110, intensity 100; original file has been backed up

#### Decide not to do it after an assessment

"Following effect feedback" (displays on the interface how many nits the current frame is following). It's an observability not a function,
It needs to span four layers of presenter / snapshot / bridge, and the value that changes every frame cannot be directly pushed to QML.
It has no value for ordinary use, and the switch comparison is more intuitive.


#### Upper limit of enhancement layer coverage: actual measurement verification (2026-10-17)

The "about 3%" previously recorded was calculated based on the base layer's 2877 frames as the denominator, and the denominator was wrong. Do to the EL stream itself
NAL statistics (`ffmpeg -f hevc` After extracting the naked stream + parsing the nal_unit_type of Annex B):

| index | numerical value |
|---|---|
| EL Total number of stream access units (frames) | **1472** |
| IRAP (independently decodable I-frame) | **85** (IDR 30 + CRA 55) |
| actual solution | **87** |
| Number of slices per frame | 8 |

- **8 slices per frame**. When counting NAL, you will get 240 "IDR", 440 "CRA", that is the number of **slices**
  30 frames and 55 frames after dividing by 8 - in the early days, slices were regarded as frames, which was why they mistakenly thought that the "theoretical upper limit is 240 frames".
- Calculated based on EL's own 1472 frames, I frames account for **5.8%**; the actual solution is 87 frames ≈ 85 I frames (the extra 2 frames are
  CRA occasionally succeeds), i.e. **100% of I-frames are solved**.
- The remaining 1387 frames are P/B and require reference frames from the base layer, which the single-stream decoder cannot physically satisfy.

**Conclusion: 5.9% is the upper limit, not an implementation defect. ** This can also be a direct answer to "Why are there only a little more pictures?"
question.

#### Performance optimization that failed once (don’t redo it)

Motivation: 94% of EL frames are destined to be unresolved, but are still sent to the decoder, wasting CPU.

Method: in `extractEnhancementNals` Only IRAP slices (16–21) and parameter sets (32–35) are reserved.
SEI (39/40), discard P/B (0–9).

Result: **Decoder `decoded=0`, not a single frame comes out**, and the number of pairs drops from 8 to 1. Presumably it is the parameter set order
Or the inter-slice context is scrambled (PPS one per frame, 1556 in total). Return to normal immediately after rolling back.

**Don't try this direction again in the future**: The benefit is "saving CPU" rather than "more screens", and complete verification requires parsing
slice header, the cost far exceeds the benefit.

#### Two items that are still undecided (don’t count them as finished)

- **EL coverage contradiction**: Offline statistics mkv block got 51% (`111000` rhythm), runtime
  `decoded/packets` ≈97%. There is a high probability that BlockGroup was missed in the original block statistics.
  But there is no re-statistical confirmation. The current implementation is based on "whether this packet decodes the EL frame".
- **Screen direction**: The CPU prototype predicts +6% brightening, and the actual measurement of a certain segment is −1.2% darker. Residuals are symmetric about zero
  (−13...+17), different fragments have different directions, which makes sense in principle, but there is no second independent implementation of cross-validation.

#### Diagnostic switch (all off by default)

```
VEYRA_DOVI_P7_DUMP=1 The shader draws the EL residual into grayscale (black = no residual in this frame)
VEYRA_DOVI_TRACE=1 frame-by-frame RPU + synthetic binding count
Interface switch Professional page → Dolby Vision settings → Merge enhancement layer
```

### 3. Next step (in order, each step must be compiled + run for verification)

#### P3-4 and mpv (gpu-next) shot in the same film
    D:\DSH\.dsh-tmp\dovi-test\tools\mpv (v0.41.0 / libplacebo v7.376)
    Suggestion: Compare the highlight transition with screenshots of the same section of the film; use p8_30s.mkv on Veyra + turn on HDR curve + turn on following

#### P4 HDR10 metadata consistency
    applyHdrMetadata still uses static hdrCurve as clamp (deliberately so to avoid changing the display end element data every frame);
    P4 needs to decide: when following DV, whether to display end element data should be changed to report by segment/per slice peak value

### 4. Never step on this trap again (I have really stepped on every one of them)

1. Don't use "find the right curly brace as the end of the block" to delete code - I accidentally deleted 23 lines of DV parsing code because of this. Deletions must be complete and multiple lines must be matched exactly, and git diff will be used to check after deletion.
2. PowerShell's Out-File -Encoding utf8 will write BOM - if the BOM is inserted into the middle of the file, it will become an illegal token, and the entire QML component will fail to load. Write files using Python / WriteAllText(UTF8Encoding(false)).
3. qmllint 0 error does not mean that it can be loaded - the only reliable level is the startup exit code 0, and the log has no Unexpected token / no root object / Type unavailable.
4. hdr_tuning and preset_library tests stateful persistence: %TEMP%\pr19-hdr-persistence and %TEMP%\veyra-preset-library-tests
   The side files in will not be cleared, and the second run will falsely fail. **Remove** these two directories before running (do not delete them directly, put them in the recycle bin/place them separately as agreed):
   After removal, it passed 100%, and the actual measurement of hdr_tuning / preset_library in this round was the same.
5. In MediaFileSource.cpp `auto& dv=info_.dolbyVision;` Appears twice - positioning must use multiple rows of unique anchors.
6. **`out.dovi = doviFrameInfo;` It was written before extraction**, causing each frame to bring the L1 of the previous frame (the curve is one frame slower, first frame has no value).
   This round has been changed to after extraction; when changing this kind of order, please note that the P5 branch will also recalculate the same member (the same value, no side effects).
7. The exe (exe + .p5) must be deployed together with qml/qml.p5 before acceptance.
8. Never push on your own initiative.
9. **Following can never be changed. `peakCapNits`** (This is the anchor point for the mid-gray gamma). The first version has been changed, users can see it at a glance
   "The whole picture is changing"; calculated using his real gear, the dark part dropped by 78%. There are currently 3 contracts testing the lock:
   The upper limit remains unchanged, the output from 1 to 203 nit is completely consistent, and does not weaken the starting point set lower by the user.
10. The roll-off judgment occurs after mid-gray gamma ** (sequence lift → mid → rolloff → cap). The user's mid=175 will
   The content of 336 nit is first pressed to ~297, so "Follow" can only achieve -0.6% level in its gear - this is not ineffective,
   It is determined by the existing shape of the curve; if you want to verify "moving only the highlights" to see if the shadows/midtones remain unchanged, don't expect the highlights to change drastically.
11. The local system reports the display peak value as 10000 nit level, and the start 450 / cap 1200 in the gear will be `resolveHdrTuning`
   Scaled to the upper limit of the clamp (2000 / 4000), the static curve is originally idling for 336 nit content - look first when troubleshooting "Following No Response"
   in the log `(user=…)`, do not use the original value stored in the profile as the runtime value.

Confirmed noise that is not relevant to this work but will appear in the log:
- `[ERROR] [qml] DialogHost.qml:767 / 1219 Unable to assign [undefined] to bool` --It existed before the change (already appeared in the log at 04:59)
- `veyra_settings_transaction_tests`(Directory parameters need to be passed) All 8 rounds of HDR comparison on this machine are installed (`SETTINGS_RESULT passed=0`); 
  Used `git stash` Retest on the baseline without DV changes, the same passed=0 → has nothing to do with DV, not a regression of this function

### 5. User Preferences

- All output is in Chinese
- The conclusion must have evidence (log/hash/table), do not make judgments based on memory.
- All deleted items will be placed in the Recycle Bin; temporary products will be placed in D:\DSH\.dsh-tmp\
- Full deployment (exe + qml + shaders) before acceptance, and hash reported
- Don’t push anything until acceptance is passed



---


## 2. Profile 5 verification record (original DOVI_P5_VERIFICATION.md)

This file is the evidence behind the profile-5 base-layer conversion: what was
run, against which sample and reference decoder, and what came out. It exists so
the reported comparison can be re-checked without re-deriving the method.

Everything below was produced with `tools/dovi_p5_probe`, which runs the
**shipped** `YuvToLinearRgb.dxil` over a decoded frame with the same root
constants `EnhanceGraph::convertInput` packs, plus its `--scan` / `--history`
modes, which report the RPU-derived conversion parameters without touching the
GPU.

### Reproduce

This repository has no CI configuration, so every number below is a local run.
They are reproducible with the committed tooling — the probe, the comparison
helper and the test target:

```
cmake --build <build> --target veyra_dovi_p5_probe veyra_repair_contract_tests
<build>/veyra_repair_contract_tests.exe                                 # 249 checks, 0 failures

PROBE=<build>/veyra_dovi_p5_probe.exe
SAMPLE="<the profile-5 file, see below>"
$PROBE --input "$SAMPLE" --time 0   --scan 1500 --sequential            # 1.
$PROBE --input "$SAMPLE" --time 0.5 --later 600  --history              # 2.
$PROBE --input "$SAMPLE" --time 95  --later 1200 --history
$PROBE --input "$SAMPLE" --time 95  --out p5-on.raw                     # 3.
$PROBE --input "$SAMPLE" --time 95  --out p5-off.raw --no-dovi
ffmpeg -ss 95 -i "$SAMPLE" -frames:v 1 \
  -vf "libplacebo=apply_dolbyvision=1:color_trc=smpte2084:format=rgb48" \
  -f rawvideo -pix_fmt rgb48le ref95.raw
python tools/dovi_p5_probe/compare_raw.py pq p5-on.raw  ref95.raw       # conversion
python tools/dovi_p5_probe/compare_raw.py pq p5-off.raw ref95.raw       # control
$PROBE --input "$SAMPLE" --time 95 --out p5-sdr-on.raw  --sdr           # 4.
$PROBE --input "$SAMPLE" --time 95 --out p5-sdr-off.raw --sdr --no-dovi
$PROBE --input "<HDR10-only file>" --time 95 --out hdr10-new.raw        # 5.
$PROBE --input "<HDR10-only file>" --time 95 --out hdr10-old.raw --shader <pre-change shader dir>
python tools/dovi_p5_probe/compare_raw.py f2 hdr10-new.raw hdr10-old.raw
```

`compare_raw.py`'s `pq` mode does the domain conversion the comparison needs: it
takes the probe's linear scRGB output (1.0 = 80 nits), goes back to BT.2020 with
the player's matrix and re-encodes PQ, so both sides live in one domain.

### Tests

| suite | result |
| --- | --- |
| `veyra_repair_contract_tests` | **249 checks, 0 failures** |
| `veyra_preset_library_tests` | 236 checks, 0 failures (untouched by this PR) |
| `veyra_effect_chain_tests` | 204 checks, 0 failures (untouched by this PR) |

The profile-5 checks this PR adds or updates:

```
PASS DV P5 base layer is pinned to the routed HDR10 container so the RPU conversion can run
PASS DV P5 does not report an RPU conversion before its parameters are actually in effect
PASS DV P5 reports the IPT-PQ-C2 conversion once the RPU parameters are in effect
PASS DV P5 conversion uses the RPU matrices and the per-frame reshaping curve
PASS DV P5 refuses an RPU whose colour block is empty
PASS DV P5 refuses a reshaping method it cannot reproduce instead of converting with the identity
PASS DV P5 flat mappings convert to the identity regardless of playback history
```

The first of those replaces the assertion that expected profile 5 to stay
`Unsupported`, which the new route made false.



### Sample

| | |
| --- | --- |
| File | `Wednesday S02E01 2022 2160p NF WEB-DL DDP5 1 Atmos DV H 265-HHWEB.mkv` (7.66 GiB) |
| Video | HEVC Main10, 3840x2160, yuv420p10le, full range, 23.976 fps |
| Dolby Vision | profile 5, level 6, `bl=1 el=0 rpuDeclared=1 compatibility=0` (no HDR10/SDR base layer) |
| Colour tags | matrix/transfer/primaries carry no usable VUI colour; the file is routed to the PQ/BT.2020 container and the colour comes from the RPU |

Second sample used for the non-P5 regression: `Spider-Man No Way Home.2021.2160p.BluRay.Remux.HEVC.HDR10…mkv`
(HEVC Main10 HDR10, **no** Dolby Vision metadata at all).

### Reference decoder

```
ffmpeg version n9.0.1-11-ge47273f4d9-20260831 (deps/ffmpeg/ffmpeg-n9.0.1-11-ge47273f4d9-win64-lgpl-shared-9.0)
libplacebo filter present; the reference command is
  ffmpeg -ss <t> -i <file> -frames:v 1 \
    -vf "libplacebo=apply_dolbyvision=1:color_trc=smpte2084:format=rgb48" \
    -f rawvideo -pix_fmt rgb48le ref.raw
```

`--no-dovi` on the probe is the control: it clears the enable flag in the
constant block, so the shader takes the ordinary BT.2020 YCbCr path — the
"play it as HDR10" behaviour that renders profile 5 green.

### 1. Every frame carries usable parameters

```
veyra_dovi_p5_probe --input <file> --time 0 --scan 1500 --sequential
```

```
scan summary frames=1500 usable=1500 noSideData=0 missingColour=0 unsupported=0 placeholder=119
```

* 1500 consecutive frames (about 62 s) — **no frame without parameters, none
  unusable**, so the new refusal path never fires on this stream.
* 119 frames carry a *flat* (placeholder) reshaping: 0.0–1.0 s (the fade-in),
  9.3–12.3 s, 43.3–44.0 s and 48.3–48.4 s (genuinely black stretches). Those are
  converted with the identity for the affected components rather than with a
  mapping that would blank the frame.

### 2. The conversion does not depend on playback history

`--history` reaches the same frame three ways — a fresh seek, sequential
decoding from the start, and a backward seek after playing a later part — and
compares every matrix and curve value:

```
veyra_dovi_p5_probe --input <file> --time 0.5  --later 600  --history
veyra_dovi_p5_probe --input <file> --time 95   --later 1200 --history
```

```
# a flat frame
fresh-seek  pts=0.500 side=1 usable=1 active=1 placeholder=1 curve0=[0.000000,0.000000,1.000000] curve1=[0.000000,0.000000,1.000000] curve2=[0.000000,0.000000,1.000000]
sequential  pts=0.500 side=1 usable=1 active=1 placeholder=1 curve0=[0.000000,0.000000,1.000000] curve1=[0.000000,0.000000,1.000000] curve2=[0.000000,0.000000,1.000000]
seek-back   pts=0.500 side=1 usable=1 active=1 placeholder=1 curve0=[0.000000,0.000000,1.000000] curve1=[0.000000,0.000000,1.000000] curve2=[0.000000,0.000000,1.000000]
history independent=1 target=0.500 later=600.000

# a shaped frame
fresh-seek  pts=95.012 curve0=[0.015062,0.088975,0.534110] curve1=[-0.137397,-0.000000,1.291761] curve2=[-0.092896,-0.000000,1.293561]
sequential  pts=95.012 curve0=[0.015062,0.088975,0.534110] curve1=[-0.137397,-0.000000,1.291761] curve2=[-0.092896,-0.000000,1.293561]
seek-back   pts=95.012 curve0=[0.015062,0.088975,0.534110] curve1=[-0.137397,-0.000000,1.291761] curve2=[-0.092896,-0.000000,1.293561]
history independent=1 target=95.000 later=1200.000
```

The playback state is now cleared per frame (and on `open`/`seek`), so a
backward seek into the opening produces exactly what a fresh open produces.
`RepairContractTests` asserts the same property at the builder level
(`DV P5 flat mappings convert to the identity regardless of playback history`).

### 3. HDR10 output vs the reference decode

```
veyra_dovi_p5_probe --input <file> --time 95 --out p5-95-on.raw
veyra_dovi_p5_probe --input <file> --time 95 --out p5-95-off.raw --no-dovi
ffmpeg -ss 95 -i <file> -frames:v 1 -vf "libplacebo=apply_dolbyvision=1:color_trc=smpte2084:format=rgb48" \
       -f rawvideo -pix_fmt rgb48le ref95.raw
```

The probe writes RGBA16F linear BT.709 scRGB (1.0 = 80 nits); the comparison
multiplies by 80, goes to BT.2020 with the player's own inverse matrix and
re-encodes PQ, then compares against the reference's 16-bit PQ values:

| run | mean abs | p50 | p95 | bright-area PQ RGB (probe / reference) |
| --- | --- | --- | --- | --- |
| conversion **on** | **0.00354** | 0.00255 | 0.01501 | 0.5210/0.5322/0.5308 vs 0.5210/0.5324/0.5311 |
| control (`--no-dovi`) | 0.05410 | 0.03779 | 0.15231 | 0.7482/0.8377/0.7822 vs 0.5210/0.5324/0.5311 |

The control is 15x worse and its bright area is the washed-out green picture,
so the comparison is measuring the conversion and not noise. The residual 0.0035
is the difference between libplacebo's exact piecewise reshaping polynomials and
the three-term `{1, sqrt(x), x}` projection the shader can afford (the exact
curves score 0.0007 on the same metric, applying no reshaping at all scores
0.041, and skipping the matrices entirely — the control above — 0.054).

### 4. SDR output route

The same conversion feeds the pre-existing BT.2390 SDR tone map when the display
is SDR (`--sdr` clears the scRGB bit):

| run | mean | max | clipped at 1.0 | near black |
| --- | --- | --- | --- | --- |
| conversion on | 0.0209 | 0.9893 | **0.000 %** | 26.6 % |
| control | 0.0630 | 1.0000 | 0.81 % | 40.8 % |

Mean absolute difference between the two: 0.0339. So the conversion is applied on
that route as well, and the tone-mapped output stays inside range where the
control clips. (This is a range/consistency check; the colour accuracy claim
above is the PQ-domain reference comparison, which is where the two decoders can
be compared in the same domain.)

### 5. Non-P5 regression

An HDR10-only file (no Dolby Vision metadata, so the profile-5 block stays
disabled) decoded at t=95 with the shipped shader and with the shader from
before this change:

```
veyra_dovi_p5_probe --input <HDR10 file> --time 95 --out hdr10-new.raw
veyra_dovi_p5_probe --input <HDR10 file> --time 95 --out hdr10-old.raw --shader <pre-change shader dir>
```

```
samples=33177600 meanAbs=2.151e-09 max=4.883e-04 frac_equal=0.999972 frac_le_1step=1.000000
```

99.9972 % of samples are bit-identical and every sample is within one FP16 step
(max 4.9e-04, mean 2.2e-09): the added constant block and branch do not disturb
any path that is not profile 5.

### 6. Hardware versus software decoding

`veyra_dovi_p5_probe` decodes in software on purpose: the comparison needs the
frame in system memory next to an independent reference decode. The hardware
(D3D11VA) path was verified in the player itself, on the same file, with the
same shader:

```
[source-dovi] profile=5 level=6 compatibility=0 bl=true el=false rpuDeclared=true route=2 nativeOutput=0 rpuApplied=0
[source-dovi] profile 5 base layer converted as IPT-PQ-C2: RPU reshaping (per-frame, projected on {1,sqrt(x),x}) -> …
[source-dovi] profile 5 constants ycc_to_rgb=[1.000000,0.097534,0.205200|1.000000,-0.113892,0.133179|1.000000,0.032593,-0.676880] lms_to_rgb=[3.238759,-2.325560,0.086741|…]
[source-dovi] profile 5 RPU carries a flat (placeholder) reshaping on this frame; the affected components use the identity
[resolution]  source=3840x2160 base=3840x2160 nr=1920x1080 flow=1920x1080 fg=3840x2160 output=3840x2160
```

The matrices the player packed on the hardware path are the same values the
probe reports for the same frame, playback ran for the full 20 s window with no
refusal message, and frames were presented throughout.

### What this record does not establish

* The exact-piecewise-polynomial accuracy (0.0007) is not what ships: the shader
  uses the three-term projection described above.
* Non-polynomial (MMR) reshaping is not implemented; such a frame is now refused
  instead of being converted with the identity.
* The probe has no hardware-decode mode, and the libplacebo comparison is a
  software-decode comparison.



---


## 3. P7 double-layer synthesis algorithm (formerly DOLBY_BL_EL_COMPOSITING.md)

Source: **ETSI GS CCM 001 V1.1.1 (2017-02)** Section 5.4 (Public specification, local copy
`D:\DSH\.dsh-tmp\dovi-follow\etsi\gs_ccm001.pdf`, extract text `etsi\alg.txt`). 
FFmpeg `AVDOVIRpuDataHeader` / `AVDOVIDataMapping` The RPU has been parsed into these parameters
 (`coef_data_type` Note: "lavc always converts to fixed").

### 0. input

- BL: base layer image, three components `S0` (luma)/`S1`,`S2` (chroma), `BL_bit_depth` Bit
- EL: Enhancement layer image, the same three components,`EL_bit_depth` bits; EL resolution is typically half horizontal/vertical of BL
- RPU parameters (per frame):`curves[3]` (piece-wise), `nlq[3]`, `coef_log2_denom`, 
  `bl_video_full_range_flag`, `disable_residual_flag`, `ext_mapping_idc_0_4`

### 1. BL inverse mapping (5.4.2)

#### 1.1 pivot index (5.4.2.2)

for each sample `s`,turn up `pivot_value[cmp][i] <= s < pivot_value[cmp][i+1]` of `i`, 
Right now `pivot_idx`. `s` When out of range, clip to the first/last pivot.

#### 1.2 Polynomial (luma, cmp=0) (5.4.2.3.2)

```
if (s <  pivot_value[cmp][0])                        s =  pivot_value[cmp][0];
if (s >  pivot_value[cmp][num_pivots_minus2[cmp]+1]) s =  pivot_value[cmp][num_pivots_minus2[cmp]+1];

ss = 1; shift = 20;                 // 2*(maximum BL_bit_depth)
vv = 0;
for (i = 0; i <= poly_order_minus1 + 1; i++) {
    vv += poly_coef[i] * (ss << shift);
    ss *= s;
    shift -= BL_bit_depth;
}
vv = (vv < 0) ? 0 : vv;
v  = vv >> (4 + coefficient_log2_denom);
v  = (v > 0xffff) ? 0xffff : v;
```

#### 1.3 MMR (chroma, cmp=1,2) (5.4.2.3.3)

You need to downsample BL luma to chroma resolution first (borders are copied by pixels). eigenvector `tt[]`
(20-bit fixed point, order 1~3):

```
tt[0] = 1<<20;
// order>=1
tt[1]=s0<<(20-BL_bit_depth); tt[2]=s1<<...; tt[3]=s2<<...;
tt[4]=(s0*s1)<<(20-2*BL_bit_depth); tt[5]=(s0*s2)<<...; tt[6]=(s1*s2)<<...;
tt[7]=(tt[4]*tt[3])>>20;
// order>=2
tt[8]=(s0*s0)<<(20-2*BL_bit_depth); tt[9]=(s1*s1)<<...; tt[10]=(s2*s2)<<...;
tt[11]=(tt[4]*tt[4])>>20; tt[12]=(tt[5]*tt[5])>>20; tt[13]=(tt[6]*tt[6])>>20;
tt[14]=(tt[7]*tt[7])>>20;
// order>=3
tt[15]=(tt[1]*tt[8])>>20; ... tt[21]=(tt[7]*tt[14])>>20;

rr = mmr_constant*tt[0];  cnt=1;
for (i=1; i<=MMR_order; i++)
    for (j=0; j<7; j++) { rr += mmr_coeff[i][j]*tt[cnt]; cnt++; }
rr = rr < 0 ? 0 : rr;
v  = rr >> (4 + coefficient_log2_denom);
v  = v > 0xffff ? 0xffff : v;
```

### 2. EL inverse quantization NLQ_LINEAR_DZ (5.4.3.2)

output `r` Yes **17-bit signed**:

```
T = fp_linear_deadzone_threshold[cmp];
S = fp_linear_deadzone_slope[cmp];
R = fp_hdr_in_max[cmp];

rr = e - nlq_offset[cmp];
if (rr == 0) { r = 0; }
else {
    sign = rr < 0 ? -1 : 1;
    rr <<= 1;  rr -= sign;  rr <<= (10 - EL_bit_depth);
    dq = rr * S;
    TT = (T << (10 - EL_bit_depth + 1)) * sign;
    dq += TT;
    RR = R << (10 - EL_bit_depth + 1);
    if (dq >  RR) dq =  RR;
    if (dq < -RR) dq = -RR;
    r = dq >> (coefficient_log2_denom - 5 - EL_bit_depth);
}
```

### 3. HDR signal reconstruction (5.4.3.3)

`out_bit_depth`: The transmission characteristics of BL is BT.1886 → 14; otherwise (ST 2084) → `hdr_bit_depth`
(Typical 12). **Our P7 source BL is PQ, so we take the 12-bit branch. **

```
MAXOUT = (1 << out_bit_depth) - 1;
h = v;
if (!disable_residual_flag) h += r;
h += (1 << (15 - out_bit_depth));
h >>= (16 - out_bit_depth);
h = h < 0 ? 0 : h;
h = h > MAXOUT ? MAXOUT : h;
```

### 4. Conversion to ST 2084 (5.5)

**When BL is already ST 2084, the entire paragraph is skipped** (Original text of the specification: "this conversion process shall be
omitted"). Our P7/HDR10 source falls into this situation - eliminating RGB round-trip and BT.1886 reverse
EOTF is the most economical part of this link.

### 5. Implications for our implementation

- All parameters required for each frame can be obtained from FFmpeg's `AVDOVIMetadata` Pick:
  `rpu_data_header` (bit depth / coef_log2_denom / disable_residual_flag / ext_mapping_idc)
  + `vdr_dm_data.mapping` (curves[3] / nlq[3])
- Both polynomial and MMR are 20-bit fixed-point, **suitable to be directly moved into compute shader** (int64 needs to be reduced to 32-bit or
  Use dual 32-bit emulation;`tt[]` 20-bit fixed-point multiplication must prevent overflow)
- luma uses polynomial, chroma uses MMR and needs to downsample luma - which means that the synthesis pass is not independent pixel by pixel.
  chroma requires a 2×2 neighborhood of luma
- EL is 1080p, BL is 4K: EL requires 2× upsampling, and Dolby's EL is "half-resolution residual"

### 6. Unobtained details (to be completed in the next step)

- `pivot_value[]` The specific derivation (pivot encoding bit width and alignment) is mentioned at the beginning of page 17 but the extraction is incomplete.
- `fp_hdr_in_max` Correspondence to EL (in the syntax definition of 5.3.4)
- `ext_mapping_idc` Does the non-zero branch (extended mapping) of appear in our sample?

(Updated on 2026-10-17:`pivot_value` In this sample, it is RPU. `pivots[]` For the original value, see actual measurement in the next section. )

### 7. Measured parameters and prototype results of this sample (2026-10-17)

sample:`D:\share\Dolby Vision\[Dolby] ... Full Enhancement Layer Test`(1471 AU).

**parameter**(`VEYRA_DOVI_MAPPING_DUMP=<path>` The first 12 frames of the export, which vary from frame to frame):

```
coefLog2Denom=23  blBitDepth=10  elBitDepth=10  vdrBitDepth=12
disableResidual=0  extMappingIdc=0  blFullRange=0  nlqMethod=0 (LINEAR_DZ)
curve[0] luma: 9 pivots [0,128,256,...,1023], all 8 segments polyOrder=1, polyCoef=[0, 8388608, 0]
                 → Slope 1.0, inverse mapping identity (all frames 12/12)
curve[1] Cb: 2 pivots, single segment MMR order 3, mmrCoef=[0,6391320,0,0,0,0,0 | 3195660,0,...]
curve[2] Cr: Same as above, the main coefficient falls at the tt[2] position
nlq[0..2]      : offset=512, inMax=1048576, slope=2048, threshold=0
```

**Key conclusion**: P7's BL is standard HDR10, **luma inverse mapping is identical**, so the synthesis can be simplified to
`h12 = (s_bl << 6 + r_el + 8) >> 4`, the contribution of EL all comes from the one after NLQ.

**Prototype Verification** (Python, luma-only; script left in `D:\DSH\.dsh-tmp\dovi-follow\compose_luma.py`): 

| | value |
|---|---|
| EL luma non-zero scale (frame 3) | 74.7% (504..589, zero point is 512) |
| BL-only mean | 267.32 (12bit) |
| mean after synthesis | 283.60 (**+6.0%**) |
| difference | max +77 / min −7, 74.5% of pixels have changed |
| differential distribution | Overall brightening of smooth areas + high-frequency supplementation of detailed areas + upper and lower black edges completely unchanged |

**A problem that must be dealt with in product implementation**: The first two AU decoding outputs of EL are **all 512** (zero residual), starting from frame 3
Only then can there be real residuals; it is exactly the same as the EL flow error number of dovi_tool, indicating that this is a reference structure problem of the EL flow itself.
(not an extraction error). Therefore, the implementation needs to "fall back to zero residual when the EL frame is unavailable" instead of discarding the entire frame.

**Not done yet**: chroma's MMR synthesis, EL's 2× upsampling using bilinear (nearest neighbor used in the prototype will cause blocking effects),
Use the Control film to check for accuracy.

### 8. Actual measurement: EL coverage and decoding strategy (2026-10-17)

Dolby FEL test film full film statistics (`D:\DSH\.dsh-tmp\dovi-follow\stats_el.py`): 

```
blocks=2878 (=number of BL frames, 1 VCL NAL per block)
withEl=1471  (51.1%)
elFirstSlices=1471 Each block with EL is exactly one frame
Number of EL slices per block: {0: 1407, 8: 1471}
Rhythm: 111000 111000... The first 3 frames have EL, the last 3 frames do not
```

**Conclusion: EL is not available frame by frame**. so:

1. "EL The first two frames are all 512" is not a failure in decoding, but that there is no EL in those two frames**
2. The decoder will see **discontinuous reference chains**, and the default strategy is to discard all subsequent frames → must be error-tolerant decoding:
   `err_recognition = 0` + `AV_CODEC_FLAG_OUTPUT_CORRUPT`
3. "Empty packets" are the norm (no EL for 3 consecutive frames is the design), EL decoding cannot be disabled just because of empty packets
4. When compositing: Frames without EL are treated as zero residuals (equivalent to `r = 0`)

Actual measurement (`VEYRA_DOVI_EL_DECODE=1`, 12 seconds playback): the decoder is opened with EL's own SPS
(722 bytes extradata, 1920x1080),`decoded` Continues to grow to 100+ without crashing,
Default path (without switch) behavior is completely unchanged.

Corresponding code:`MediaFileSource::feedEnhancementLayer`(extract type 63 → peel `7E 01` →
Send only VCL NAL → fault-tolerant software decoding), switch `VEYRA_DOVI_EL_DECODE`. 

### 9. Performance and fallback (2026-10-17)

**Performance** (4K FEL slice, 12 seconds, EL software decoding 2 threads):

```
[source-dovi-el] decoded=2 avgCost=5.54ms over 4 packets ← Decoder warm-up
[source-dovi-el] decoded=100 avgCost=0.47ms over 104 packets ← After stabilization
```

At 24 fps with a per-frame budget of 41.7 ms, EL only accounts for **about 1%** on average, and only half of the frames have EL.
On the GPU side there is just one more 1080p R16 texture and one line copy upload per frame. Conclusion: Performance is not an issue.

**Fallback** (switch is on but source/parameters are not applicable):

| Condition | Behavior | verify |
|---|---|---|
| Profile 8 source (no EL) | condition `profile==7 && el && switch` This is not true. The second decoder is not enabled at all. | Turn on the switch to play p8_30s: **0 EL logs**, exit=0 |
| RPU cannot express (non-identity luma curve / extended mapping / non-linear NLQ) | `doviP7ConstantsSupported` Return false,`dv6.w` Keep 0 and take the original path | Single test `DV P7 constants refuse a non-identity luma curve` |
| The frame has no EL (EL sparse, 51%) | No textures are uploaded,`dv6.w` Keep 0 and take the original path | Numerically equivalent to "Zero Residual Synthesis", difference <0.1% |
| EL decoder cannot be opened/packet delivery is rejected | After accumulation, the entire EL path is disabled without affecting BL | code path |
| Switch off (default) | Don't take this path at all | Default smoke exit=0 |

**Conclusion**: The performance is negligible. The fallback is hierarchical (source level/parameter level/frame level/decoder level). If there is a problem at any layer, it will fall back.
Accepted BL+RPU playback will not leave only a black screen or error screen.

### 10. Screen verification (2026-10-17)

Made two run-aligned brightness comparisons (each continuous shooting of 10 frames, the playback position has been cleared to avoid "continue playing" misalignment):

```
Turn off the enhancement layer: 17.8 18.3 18.7 19.1 19.5 19.8 20.1 20.6 20.9 21.2
Turn on the enhancement layer: 17.6 18.0 18.5 18.8 19.2 19.6 20.0 20.3 20.7 21.0
frame by frame |difference| = 0.23~0.29, overall −1.2%
```

**Conclusion**: The enhancement layer is really changing the picture (it should be exactly the same frame by frame when turned off). The direction is darker because this section
The EL residual is negative; the residual itself is symmetrical around the zero point (measured −13...+17), and the directions of different segments are different.

#### Three pitfalls encountered during the verification process (all disguised as "the function does not take effect")

1. **`dv6.w` Wrote `params[24]`(dv6.x)**, the shader reads always 0 → compositing is never performed;
   The single test assertion writes in the same wrong slot, so the test is always green.
2. **shader never deployed**: only the exe was copied,`.dxil` Still the same old one (20596 vs 21808 bytes).
3. **Playback position memory**: The second time you run it twice, it will continue from the last position. The picture is not synchronized at all, and the comparison is meaningless.

#### an undecided judgment

Offline statistics mkv block obtained EL coverage 51% (`111000` rhythm), but the runtime
`decoded=1200 / 1238 packets` ≈ 97%, and there is EL in almost every frame when sampling. The two are contradictory,
This shows that there was something wrong with the original block statistical caliber (BlockGroup was probably missed). **Current implementation press
"Whether this packet decodes the EL frame" is judged**, which performs normally in the residual diagnosis, but the coverage number still needs to be re-calculated.

#### Diagnostic switch (all turned off by default)

- `VEYRA_DOVI_P7_DUMP=1`: The shader draws the EL residual directly into grayscale (black = no residual in this frame),
  Cooperate `shaders/YuvToLinearRgb.hlsl` inside `p7Dump` Branch usage
- `VEYRA_DOVI_TRACE=1`: Frame-by-frame RPU vs. composite binding count
- Interface switch: Professional page → Dolby Vision settings → Merge enhancement layers (default off)



---


### 11. End-to-end retest: 2.1.2 Merged P7 synthesis (2026-11-02)

After merging to the 2.1.2 baseline (split bridge), turn on P7 synthesis (`doviP7Compose=true`) ran again
Four P7 samples confirm that the reconstruction chain still holds on the actual playback path, not just the parity in the unit test.

| sample | configuration record | EL extraction | L5 | RPU mapping |
|---|---|---|---|---|
| `FEL RPU_EL test.mkv` | 748 B | `dovi_split mode=el` | top=275 bottom=276 | `Y=identity Cb=mmr(1,3) Cr=mmr(1,3) → supported` |
| `FEL TEST ST DL P7 CMV4.0 4000nits V4.mkv` | 23 B | `dovi_split mode=el` | top=0 bottom=0 | Same as above |
| `[Dolby] … Full Enhancement Layer Test {4K DoVi}` | 795 B | `dovi_split mode=el` | top=275 bottom=276 | Same as above |
| `Despicable Me … Dolby Vision …` (MEL) | 722 B | **Container without hvcE, use built-in NAL traversal** | top=42 bottom=42 | Same as above |

Both EL extraction paths are covered: the first three containers `dovi_split` Directly to the enhancement layer, the fourth one only
The NAL sandwiched in the base layer is `MediaFileSource` Traversing all the details inside. All four
`el=true route=2`, EL decoder 1920x1080 is opened normally (`avgCost` 3.3–7.1 ms/packet).

The third sample also prints the reconstruction parameters packaged for the shader. This line is evidence that the P7 reconstruction really takes effect:

```
[source-dovi-el] reconstruction parameters packed nlqOffset=512 slope=2048
                 coefDenom=23 modes=0/1/1 mmrOrders=0/3/3
```

**Control sample** (same round, behavior when P7 synthesis is not enabled):
- P8 (`Spider-Man … DV.HDR`): `profile=8 compatibility=1 bl=true el=false`, base layer nailed PQ, no composition, as expected
- P10 (`Dolby Vision P10_AV1_1080p`): `profile=10 level=4`, the RPU reads but does not apply by design (compatible playback);
  The sample's AV1 10bit goes to D3D12VA and falls back to libdav1d software decoding after failure,
  This is a driver/FFmpeg AV1 10bit hardware decoding support issue and has nothing to do with this link.

After synthesis is turned on, there is one more 1920x1080 EL decoding and full-screen reconstruction on the GPU. The overhead of 4K FEL slices is significantly higher than
Only the base layer is played - which is why it remains off by default as a separate preference.



## 4. Code location index

| Function | document |
|---|---|
| P5 conversion | `include/veyra/pipeline/DolbyVisionP5.h` |
| P7 enhancement layer | `include/veyra/pipeline/DolbyVisionP7.h` |
| BL+EL synthesis | `include/veyra/engine/DoviBlElCompose.h` |
| Curve adaptation (L1 following)| `include/veyra/engine/DoviCurveAdapter.h` |
| Source side routing | `include/veyra/source/DolbyVision.h` |
| color conversion shader | `shaders/YuvToLinearRgb.hlsl` |
| Verification tool | `tools/dovi_p5_probe/` |

**Current routing behavior** (`src/source/MediaFileSource.cpp`): 

```
[source-dovi] profile=8 level=7 compatibility=4 bl=true el=false rpuDeclared=true route=4 nativeOutput=0 rpuApplied=0
```

- `route=4` = HLG base layer (when P8 + compatibility=4)
- `nativeOutput=0` / `rpuApplied=0` = No native DV output, no RPU applied
- This is the author's existing design, P8 press HLG HDR playback

---

---

## 5. HDR10+ dynamic metadata (2026-10-29)

HDR10+ is the only one among the three dynamic metadata routes (Dolby Vision / HDR10+ / HDR Vivid) that has an open standard and an open source reference implementation: it is **SMPTE ST 2094-40**, called in libplacebo `st2094-40`. 

### what did

#### read

The source layer reads each frame `AV_FRAME_DATA_DYNAMIC_HDR_PLUS`, take the first processing window:

```cpp
const auto& win = plus.params[0];
peakLinear = max(maxscl[0], maxscl[1], maxscl[2]); // Linear, 0..1
avgLinear = average_maxrgb; // Linear, 0..1
```

Both fields are **linear brightness, normalized to 10000 nits** (specified in the FFmpeg header file), so:

```cpp
maxPq = nitsToPq(peakLinear * 10000.0);
avgPq = nitsToPq(avgLinear  * 10000.0);
```

PQ conversion is placed in `pipeline/PqTransfer.h`,and `pqToNits` In the same place - use the forward direction for the source layer and the reverse direction for the curve adapter. If it is divided into two parts, it will drift sooner or later.

#### transmission

The result is loaded into `DoviFrameInfo` (`valid / profile / minPq / maxPq / avgPq`), **`profile` Fill in the sentinel value `kHdr10PlusProfile = 100`**Indicate source. Dolby's profile only reaches 10, so there is no conflict.

In this way, there is no need to transmit an extra structure on the entire link: the following logic only requires "a peak value + an average value", which is exactly the same shape as Dolby L1.

**Mutual Exclusion Guarantee**:`if (!out.dovi.valid)` --Never override when Dolby RPU is present.

#### application

Reuse `engine::doviCurveFromLevel1`: Move the roll-off starting point of the HDR curve, and other parameters (shadow boost, mid-grey, roll-off intensity) remain user-set.

The effective conditions are still the two switches:

```
HDR brightness curve (hdrCurve) + follow dynamic metadata (doviFollow)
```

Logs now have the source:

```
dovi-follow n=200 follow=1 applied=1 source=HDR10+ peakNits=980.5 highlightStartNits=833
dovi-follow n=200 follow=1 applied=1 source=DV7     peakNits=442.8 highlightStartNits=376
```

### Three bugs (all only in `applied=1` can only be seen later)

These three are only exposed after "the switch is turned on and it really takes effect". Previously, they could not be seen when only verifying the data flow - the lesson is: to verify a follow function, you must make it really work on the screen**.

#### ① Arithmetic bug of moving average

It turns out that a 12-frame sliding window is used to smooth the peak, and when overflow occurs:

```cpp
peakSum_ *= 0.5; peakSumCount_ /= 2; // 25/2 = 12, throw away 0.5
```

**The ratio is amplified when counting odd numbers**, and every time it overflows, it is amplified a little more and never falls back. Actual measurement:

```
maxPq=1.0000  smoothedMaxPq=1.1111  →  peakNits=52469
```

The average value is greater than the maximum value of all inputs. There is no cumulative error after changing to EMA (exponential smoothing).

The same bug exists in the average brightness window (`avgSum_`), but the value is small and not exposed.

#### ② Followed by impossible metadata

There are in the test film `maxscl = 1.0` frames (**10000 nits**). No movie master is 10,000 nits. The code still follows → the knee reaches the upper limit, and falls back in the next frame → it flashes.

Now such frames are simply ignored and the last reasonable value is kept.

#### ③ `AVRational` divide by zero

`maxscl` / `average_maxrgb` yes `AVRational`, `av_q2d` Calculate directly `num/den`. **These streams exist `{num, 0}`**, divide by zero to get `+inf`,through `nitsToPq` Clamped to 1.0 PQ (=10000 nits).

The performance is: a fake "10000 nits frame" appears every 10 seconds.

Fix: Use straps `den != 0` checked `ratio()` substitute `av_q2d`. 

### verify

#### ff.de’s 1-minute HDR10+ system test

Source: [ff.de/hdr10plus-metadata-test](https://ff.de/hdr10plus-metadata-test/)(FF Pictures/Florian Friedrich, free download).

**Design**: The same scene loops, **changing a set of extreme metadata every 10 seconds**. Original words:

> Identical signal levels, looped sequence. Picture changes indicated by metadata only. No picture change if metadata is not processed.

**Judgment criteria**:

| player | Phenomenon |
|---|---|
| Does not support HDR10+ | Each scene is **exactly the same** |
| Support HDR10+ | **The picture changes obviously every 10 seconds**, the sky appears cropped and darkened |

**Actual data** (local `hdr10+test_lake_2021_02_01.mp4`, 3840×2160 60fps): 

| Time | metadata peak | curve `start` | Corresponding design |
|---|---|---|---|
| 0-10 s | 395.6 nits | 336 | ideal |
| 10-20 s | 980.5 nits | 833 | contrast boost |
| 20-30 s | 175.5 nits | 149 | brightness reduction |
| 30-40 s | 175.5 nits | 149 | (Fix ③ before here is a fake 10000 nits) |
| 40-50 s | 977.9 nits | 785 | contrast boost |

**Metadata switches every 10 seconds**, no more jumps within rows - this is the desired behavior after fixes ①②③.

#### Google's VP9 codec test stream

`HDR10+_Sample_Video.webm`(6.4 MB): Able to decode and read metadata (`peak=1000 nits`), but the **metadata does not match the picture** - it says R/G 1000 nits each, B only 2 nits, but the picture is a cyan sky. That stream is used to test SEI analysis, not the effect.

Incidentally confirmed: **Veyra can play VP9 encapsulated HDR10+** (`codec=vp9 pixelfmt=yuv420p10le transfer=5`). 

#### Boundaries (important)

**Only tested test films, not real HDR10+ movies. **

The test piece's metadata is **deliberately extreme** (that's the purpose of it testing the player). Real movie metadata is **scene-by-scene smoothing**, and the performance may be completely different - maybe smoother, or maybe slower due to longer scenes.

To truly verify "it's correct", you need a real HDR10+ source (Amazon Prime drama, or a UHD disc with both HDR10+ and DV).

### Not done

| item | reason |
|---|---|
| multiprocessing window | read only `params[0]`;Currently, all video sources on hand are in one window (same as Vivid) |
| Complete HDR10+ tone mapping | Only peak/average driving curve, does not implement the full EETF of ST 2094-40 |
| Frame-by-frame comparison with libplacebo | There is no mpv output from the same source to compare with |

### Relevant conclusions are elsewhere

- Dolby's L2/L8 trim, DV full DM: Section 1 of this article
- HDR Vivid: Section 6 of this article (no reference implementation, film source often does not have parameters)

---


## 6. HDR Vivid and Profile 8.4 (2026-10-28)

> This article is named after HDR Vivid and actually covers four things done on the same day. Check P8.4 or find the format tag here:
>
> 1. HDR Vivid dynamic metadata recognition
> 2. Unified format label + start-up badge
> 3. Identification and color routing of Profile 8.4 (HLG base)
> 4. Why "Graphic Subtitle HDR Color Separation" is not applicable in Veyra

### why do

One of the promotional points of mpv-Yaozhi is "HDR Vivid metadata recognition". Veyra previously regarded this type of film source as ordinary HDR10**
Processing - No difference can be seen in the screen and logs. This round only does recognition, not Vivid’s dynamic tone mapping.

### FFmpeg has been parsed

FFmpeg n9.0.1 has built-in CUVA 005.1:2021 support, no need to solve SEI yourself:

- `libavutil/hdr_dynamic_vivid_metadata.h`: `AVDynamicHDRVivid`, `AVHDRVividColorTransformParams`
- `libavutil/frame.h:211`: `AV_FRAME_DATA_DYNAMIC_HDR_VIVID`

The HEVC parser attaches each SEI to the side data of the corresponding frame and accesses it only once. `av_frame_get_side_data`. 

### accomplish

| document | change |
|---|---|
| `include/veyra/source/IFrameSource.h` | New `HdrVividInfo`(present/startCode/numWindows/framesWithMetadata), hangs to `SourceInfo` |
| `src/source/MediaFileSource.cpp` | `readBase()` Detect side data: first frame prints complete parameters, and then prints window brightness every 600 frames |
| `src/engine/EngineController.cpp` | `snapshot_.colorStatus` The input side of Vivid is written when `HDR Vivid` instead of `HDR`, the play bar and information dialog box directly benefit from |

Key Points: **The brightness field is `AVRational`, the denominator may be 0**, which must be judged before taking the value, otherwise inf/nan will be obtained.

### Actual measurement (2160p60 HDR Vivid WEB-DL, 3850×1608, 2.7 GB)

```
[source-hdr] HDR Vivid dynamic metadata observed startCode=1 windows=1
             minMaxRgb=0.0330 averageMaxRgb=0.0354 maxMaxRgb=0.0381
             toneMapping=0 toneMapParams=0 saturation=0 satParams=0
[source-hdr] HDR Vivid frames=600  window0 minMaxRgb=0.0283 averageMaxRgb=0.2703 maxMaxRgb=0.6212
[source-hdr] HDR Vivid frames=1200 window0 minMaxRgb=0.0357 averageMaxRgb=0.5368 maxMaxRgb=0.7258
[source-hdr] HDR Vivid frames=1800 window0 minMaxRgb=0.0274 averageMaxRgb=0.5006 maxMaxRgb=0.6867
[source-hdr] HDR Vivid frames=2400 window0 minMaxRgb=0.0388 averageMaxRgb=0.4730 maxMaxRgb=0.6261
```

`averageMaxRgb` As the screen jumps between 0.27 / 0.54 / 0.50 / 0.47 - **This is evidence of "dynamics"**,
Static markup does not change like this. The first frame value is small because the beginning of the film is a black field.

Interface: play bar reading `2160p60 · HDR Vivid`;The same code still reads when encountering the Profile 7 FEL test piece `HDR`, 
No mislabeling.

### Start broadcast format tag

On the same day, another feature of mpv-Yaozhi was added: a unified format name + starting badge.

- `PlayerSnapshot::sourceHdrLabel` Give the format name of a sentence:`Dolby Vision P5/P7/P8`, 
  `HDR Vivid`, `HDR10+`, `HDR10`, `HLG`, `SDR`. Both the playback bar and the information dialog box read it,
  So that general sentence before `HDR` Now it will be clear which one it is.
- The broadcasting badge is drawn in the safe area in the upper left corner of the screen. **The video is a native child window and cannot be covered by the QML floating layer**,
  So the same structure as barrage/subtitles is used:`WS_EX_LAYERED | WS_EX_TRANSPARENT` child window +
  `UpdateLayeredWindow` (`src/media/FormatBadgeWindow.cpp`). Draw once and hide after 3.2 seconds.
  There is no frame-by-frame overhead.
- The trigger condition is "Playing **and** has processed the first frame". It is only judged that Playing will be triggered when the source is first opened.
  At that time, the dynamic metadata of the first frame has not yet arrived, and the Vivid source will be marked as `SDR`--This was stepped on during actual testing.

Actual measurement:`[format-badge] shown title=HDR Vivid detail=1608p60 · 3840×1608`, 
Play simultaneously `1608p60 · HDR Vivid`. 

### Profile 8.4 (HLG base)

P8.4 = Profile 8 + compatibility id 4, base is **HLG encoding** (8.1 is PQ).

`DolbyVisionInfo::route()` Already put `compatibility==4` mapped to `DolbyBaseLayer::Hlg`, 
The problem is `open()` The color pinning is only handled by `Hdr10` Branch: When the base VUI does not have a transfer function marked,
`transfer` Stopped at Unknown, ended up on the SDR path - wrong transfer function twice.

Amendment:`Hdr10` and `Hlg` Both routes are pinned (matrix/primary color is still BT.2020), and which one is pinned is written clearly in the log.
8.4's source code is now impossible to pin to PQ.

The format tags are also broken down:`Dolby Vision P8.1` / `P8.2` / `P8.4`, both the badge and the playbar will show the specific variant.

**RPU still not used** - Compatible playback does not use DV dynamic metadata natively, so 8.4 shows its HLG base,
Same thing as 8.1 shows PQ substrate.

#### Actual measurement (Bilibili "Galaxy" official demo video, 3840×2160 60fps, 109 seconds)

The film source comes from Bilibili Dolby Vision definition file (image quality id 126), and the DV configuration streamed is P8.4:

```
[bili-quality] cid=41859091139 ids=[126 120 116 80 64 32 16]
[source-dovi] profile=8 level=9 compatibility=4 bl=true el=false rpuDeclared=true route=4
[source-dovi] base layer pinned to HLG (profile 8.4 is an HLG base, 8.1 is PQ)
[source-file] opened 3840x2160 dur=109.23s avgFps=60.000 ... transfer=6
[hdr-route] input=HLG ... decode=inverse-OETF+OOTF-gamma1.2 ... output=PQ-BT2020-RGB10
[format-badge] shown title=Dolby Vision P8.4 detail=2160p60 · 3840×2160
```

The key is to start with `compatibility=4` arrive `route=4`(Hlg) again `input=HLG` +
`decode=inverse-OETF+OOTF-gamma1.2`(HLG dedicated decoding, not PQ’s ST2084) The entire chain is open.
Picture OK: If the base was nailed to PQ, this section of the backlit forest would be noticeably grayer.

**Correcting a judgment by the way**: Bilibili does not "all peel off DV". The only other video preloaded in the list is
`ids=[125 …]`(Highest HDR), and what you get after clicking on Galaxy is `ids=[126 …]`--126 is the Dolby Vision file,
And Bilibili’s DV transcoding is P8.4 (HLG base). Therefore, Bilibili is the most trouble-free P8.4 testing source.

### Clearly not done

1. **Dynamic Tone Mapping**: Vivid `tone_mapping_param_num` / Three spline curves do not participate in mapping, color chain
   Still following a static curve. After research, the conclusion is that the priority is very low. The reasons are as follows.
2. **Processing Window**:`num_windows` Read and logged, but read-only `params[0]`;The source of this film is a window.

#### Why is there no ready-made solution for Vivid dynamic mapping?

| project | What was done to Vivid? |
|---|---|
| FFmpeg | **Only parse**(`AVDynamicHDRVividMetadata`), do not apply |
| libplacebo / mpv | No support for Vivid at all |
| VLC | No Vivid tone mapping |
| CUVA official | There is "coding side reference code" (how to generate metadata), which is not in the open source warehouse |

**The application layer is blank. ** in FFmpeg `AVHDRVividColorTransformParams` Just a structure definition,
No algorithm.

#### More importantly: the video source does not necessarily have usable parameters

Actual measurement of the source of this film:

```
windows=1 minMaxRgb=0.0330 averageMaxRgb=0.0354 maxMaxRgb=0.0381
toneMapping=0 toneMapParams=0 saturation=0 satParams=0
```

`toneMapping=0` Right now `tone_mapping_param_num = 0`--This scene** does not carry any tone
Mapping curve**, only brightness statistics.

#### The essential difference from Dolby Vision

| | DV RPU | HDR Vivid |
|---|---|---|
| metadata type | **Command**: Specify how this frame is mapped | **Reference**: Give brightness statistics, the mapping method is determined by the player |
| what does the player do | Execute by RPU | Decide for yourself whether to use it and how to use it |

Therefore, there is no standard answer for Vivid’s "dynamic mapping". Each manufacturer (Hisense/TCL/Huawei) has different adjustment methods.
This is also the reason why there is no unified open source implementation.

**The only real thing to do**: Use Vivid's brightness statistics (`averageMaxRgb` /
`maxMaxRgb`) drives the existing HDR curve and replicates the L1 follow of DV, just changing the data source. Small changes,
It does not depend on whether the tone mapping parameter exists, but the effect is also only approximate.

### Functions that have not been tested (the code is there, but real data has not been run)

These two items are easily misread as "verified" during handover and should be listed separately:

| Function | implementation position | What is missing |
|---|---|---|
| **HDR10+ recognition** | `MediaFileSource::readBase` (`AV_FRAME_DATA_DYNAMIC_HDR_PLUS`) | Not a single HDR10+ source |
| **MEL skip** | `readBase` of `elMelStrikes_` Judgment + `read()` Close EL | There is no MEL source (the P7 I have is all FEL,`disable_residual_flag=0`) |

Both of them only contain code and logic, with no actual test evidence. If you really want to use it, check the source first.

### Relevant conclusions are elsewhere

The selection of multi-segment curves of P7 and the processing decision of L5 effective area are written in the first section of this article.
"Multi-segment curve: Decide not to do it after measuring" and "L5 effective area: found, but not moving" - there are actual measured data there.

### Not applicable (architectural decision): Graphic subtitles HDR color separation

mpv-Yaozhi maintains a core patch that allows PGS graphic subtitles in UHD HDR/DV sources to "enter HDR with the video"
Mapping Chain", simultaneously giving external/SDR subtitles separate color and 150–400 nits brightness steps.

**Veyra doesn't need this feature, and there's no point in doing it. **The reason is that the synthesis positions of the subtitles on both sides are different:

| | mpv-Yaozhi | Veyra |
|---|---|---|
| Where are the subtitles synthesized? | Within the video rendering pipeline (`gpu-next`) | **Independent native child window** |
| how to draw | Primitive synthesis into GPU output | GDI+ draws 32-bit DIB → `UpdateLayeredWindow` |
| color space | Inherited video will be processed jointly by transfer function/tone mapping | **always sRGB**, never enters the video color chain |

In other words, the "subtitles incorrectly colored by HDR chain" that the patch is supposed to fix cannot happen in Veyra:
`SubtitleView` (`apps/veyra/ui/SubtitleOverlay.h`)only
`scale / outline / background / bottomMargin / blockGap / targetLines / fitToLines`, 
`engine::SubtitleStyle` There are only ARGB colors defined by ASS - **without any and transfer functions,
nits, color space related parameters**, because it does not participate in color calculations at all.

The only observable phenomenon during HDR playback is that the brightness of sRGB white subtitles is determined by Windows' "**SDR Content Brightness**"
(usually 200–300 nits), may appear brighter or darker than the picture. That's normal behavior for SDR overlays.

If it really feels dazzling in the future, the correct form is a "subtitle brightness/opacity" preference (default 100%, in
`updateSubtitleOverlay` Do an alpha scaling on DIB), which is a comfort adjustment, not a functional complement.
**Don't** merge subtitles into the video HDR chain: you need to rewrite the subtitle synthesis, libass path and bitmap subtitles, which is a high risk
And there is no profit.

### Follow-up to-do

- Dual-track P7 (BL/EL divided into two tracks): requires film source, relatively rare
- Dynamic tone mapping of Vivid / HDR10+: a large amount of work, and mpv-Yaozhi also only does recognition
