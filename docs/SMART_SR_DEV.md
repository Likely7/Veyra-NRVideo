# Smart SR development notes (feature/smart-sr)

Goal: a source that upscaled its own render (Switch 2 TV mode sends a 1080p
game as 4K) is reduced back to its render extent, and RTX Video SR enlarges
that to 4K instead of the console's scaler.

## Evidence before implementation

- Prototype detector `res-probe/resprobe.py` (outside this repo): synthetic
  ground truth 11/11; GC573 live capture of Rune Factory (Switch 2 Edition,
  TV mode) 87/89 frames 1080p, 14/15 on 3D-only tiles. The console's scaler
  matches bilinear: exact least-squares inverse re-upscaled with bilinear gives
  45.85 dB PSNR against the capture.
- Still-frame A/B (`res-probe/ab/game`): RTX VSR quality 4 from the exact
  1080p inverse is clearly sharper than the console 4K (mean gradient 4.95 vs
  3.09). DLSS SR on a single frame aliases edges and text; smart SR uses VSR.

## Current state on main (feature/smart-sr-main, from c663312 / 2.2.0)

Upstream ships the three-step SR (SR_STAGE_PLAN_2026-10-28): since 2.2.0 the
reduction ("再次降低到") belongs to double SR and shrinks the first AI result by
exact area in linear light; the plan leaves render-resolution detection and
descale out. An area shrink of a console's bilinear upscale blurs it again (on
the Switch 2 frame the 1080p SR input has gradient 5.14 against 7.71 for the
descale), and after a first SR pass there is no bilinear upscale left to invert.
Smart SR is therefore its own switch on the single SR pass.

- Setting: `EnhancementSettings::smartSr` (default off), "智能超分" switch in
  `SrStageEditor.qml` (list card and SR node). Active only with SR on, RTX Video
  SR standard (quality 1..4, NGX), high bitrate (16..19) or streaming (21/23),
  no double SR and no supersample shrink (`engine::smartSrVideoSr`;
  `activeVideoSettings` clears it otherwise, so inactive edits do not rebuild).
  High bitrate and streaming run only through native nvngx_vsr 1.8.3.0, which
  reads a rect per call; the Video Effects fallback does not, and the graph logs
  that smart SR is not running. The bridge refuses it for other SR algorithms.
- Graph description: live video on NVIDIA only (no still image, no export).
  `desc.smartSr` keeps the SR stage for raw capture at the target size;
  `desc.smartSrNativeCopy` marks that case, where a frame with no render extent
  is copied as before (nothing to enlarge: SR is skipped, for compressed video too).
  An enlarging SR (1080p signal to a 4K target) keeps enlarging the whole source
  until a render extent is found.
- EnhanceGraph: probes the linear source every 30 frames (96 rows; 22 candidate
  heights, bilinear and Lanczos-2, and the aligned 2x scaler: 45 probes); the
  45 x 96 stats are copied to a readback
  buffer and read at the start of a later frame once the ring fence has passed
  that frame, so nothing waits on the GPU and no pixels are read back. (Not when
  a ring slot comes round: optical flow, NR and the Video Effects SR split a
  frame over several slots, and the slot of the probe was then never a frame's
  first one, see the 2026-11-25 fixes.) An almost flat frame (coded luma
  deviation under 0.008: black, fade, loading screen) is no evidence and keeps
  the current extent; a weak fit at the height in use (dark picture) counts for
  it (`smartSrVote`). Three equal votes set a render extent, six votes for none
  drop it (`smartSrVotesNeeded`):
  SmartSrReduce descales rows (linear to coded) and columns (back to linear)
  into the top-left of the source-sized `srPrescaled_`, the
  encode blit and the VSR input rect follow it, and VSR writes the full output.
  Single-pass VSR is created without fixed dimensions, so the rect may change
  per evaluate; nothing is rebuilt when the render extent changes.
- HDR10 (PQ): the coded domain is chosen per frame (`smartSrCoding`,
  `shaders/SmartSrCoding.hlsli`): sRGB codes for SDR, PQ codes of BT.2020 with
  BT.2020 luma weights for an HDR10 source kept as HDR. HLG, linear float
  (scRGB) sources and HDR tone-mapped to SDR at ingest keep the ordinary path.
  Smart SR restores with SmartSrRestore, HDR10 and SDR; the extent and PQ inputs
  of HdrVideoSrRestore (root constants [5]/[6]) are left from its first version
  and no caller binds them. If smart SR cannot run on a raw frame
  at the work size, the frame is copied as without smart SR.
- Order: SR has to read the source's own scaled picture. In list mode without
  NR anti-aliasing normally runs at source size ahead of SR; with smart SR it
  runs behind SR (`ChainExecutionRequest::smartSr`; the SR step then also exists
  at the same size), and the 处理顺序 strip shows it there. A denoise or an
  NR-first order in list mode, and any anti-aliasing, beauty, denoise or NR node
  ahead of SR in a node chain, block smart SR (`smartSrBlocked`): the graph is
  built as without it and the row says why. A colour grade stays (it is fused
  into the input conversion) and only weakens the detection.
- Status: `PlayerSnapshot::smartSr*` -> `QmlPlayerBridge::smartSrStatus`
  ("超分前有 NR、降噪…" / "正在检测…" / "检测到渲染分辨率 WxH…" /
  "渲染分辨率 …p 超过上限…" / "没有检测到可还原的渲染分辨率…") under the switch.
- Field log: one `[smart-sr] probes N: in use=.. kept=.. none=.. other=.. flat=..`
  line per 40 probes (about 20 s at 60 fps).
- Storage (after merging upstream 2.2.1, which took presets v38/v39, library
  v23-v26 and session v18-v21): PresetStore v42, preset library v29 and mode session v24, each saved to a `.smart-sr` sidecar
  the way upstream saves `.video-denoise`, so the file it starts from keeps its
  bytes (version numbers as of that merge). Exports do not run smart SR.
- i18n: all strings in every catalogue language (`extract.py --check`:
  missing 0, placeholder problems 0).
- Tests: `veyra_effect_chain_tests` (math, verdict rules incl. unmeasured
  heights, normalization, rebuild, graph description),
  `veyra_repair_preset_tests` (v42 round trip, invalid value keeps the file,
  off stays v21), `veyra_preset_library_tests` (v29 / v24 sidecars).
- Build: main needs OpenSSL (portable update verification); libdovi is off in
  this reduced local build.
- Results on main with the switch (zh-TW UI, private data dir): turning it on
  rebuilds once (`smart-sr auto: 22 candidate heights ... whole-source SR`),
  the Switch 2 clip settles at `render 1920x1080 (knee x5.3 notch x3.4)` and the
  row under the switch reads "偵測到渲染解析度 1920x1080，依此還原後超解析".
  The session goes to `chain-session.v1.smart-sr` (v18 in the first test; v24 for integration) with the original file
  unchanged; after a restart the switch is on and the clip settles again.
  Synthetic 1440p -> `render 2560x1440 (knee x21.7 notch x14.4)`; native 4K
  (compressed) -> `whole-source SR (knee x1.6)`, i.e. the same-size repair.
- Earlier env-var build on main, same engine path: output on the Switch 2 clip
  gradient 4.933 / high-frequency 0.374%, as the 2.1.1 build (4.941 / 0.373%).
- HDR evidence (Switch 2 TV mode, HDR on, GC573 P010 4K60 with HDR-PQ input,
  Veyra HDR screenshots = lossless scRGB FP16 JXR, analysed with
  `res-probe/hdr/hdr_probe.py` outside this repo; synthetic check: the domain
  that was upscaled fits at 145 dB, the other one fails to detect):
  - PQ codes: `spatial 1440 knee x32.6-35.1 notch x20.4-21.2`, descale and
    re-upscale fit 51.1-52.8 dB PQ PSNR; linear light: no detection; sRGB of a
    203-nit reference: weak (x8.9) and 46 dB. The console scales PQ codes.
  - Live with this build: `coding=PQ (HDR10)`, `render 2560x1440 (knee x35.1
    notch x21.2)` 1.3 s after the graph; output (PQ luma mean gradient /
    high-frequency share) 22.3-23.4e-3 / 3.0% against 16.4e-3 / 1.3% for the
    console's 4K; 60.00 fps, GPU ready P95 12.3 ms (SR stage 11.8 ms, 34
    one-second samples, RTX 5070 Ti).
  - A dimmed, almost black picture (peak 2-15 nits) voted pass-through and 1440
    in turn (knee x2.8-3.1) before `smartSrVote`; the unit tests replay those
    verdicts. Not re-run live on a dimmed picture.
  - SDR after the HDR change: clips unchanged (`render 1920x1080 knee x5.3`,
    `render 2560x1440 knee x21.7`, `whole-source SR knee x1.6`); the Switch 2
    clip screenshot is byte-identical to the one before.
- Unit tests here: effect chain 516 PASS / 0 FAIL, preset library 646 PASS /
  0 FAIL, ui i18n 0 failures; repair presets: every itemized line (smart SR v38 in that build
  included) is 1, but the overall line is 0 - the same overall 0 as upstream
  c663312 built from its own sources in this environment.

## Fixes from the first play test (2026-11-25)

Field log: Switch 2, GC573 P010 4K60 HDR-PQ, 20 minutes with a build from before
these fixes, list mode with a DLAA card on. Two findings, three causes:

1. No verdict while DLAA is on. The probe was copied to the readback of the ring
   slot current at that point, but collected only for the slot a frame starts
   with. Optical flow (DLAA here; also NR and frame generation with flow) submits
   mid-frame and takes another slot, so the probe was collected only when the
   shared slot cursor happened to change parity: 76 s without a verdict with
   DLAA, 1.4 s without it. Now collected by fence.
2. DLAA ahead of SR also weakens what is measured (still clip, fixed
   collection, DLAA ahead of / behind SR: 1080p knee x3.4 / x5.4, 1440p x4.5 /
   x21.4) and the descale is no longer the exact inverse. Anti-aliasing runs
   behind SR now.
3. A false 2048x1152 (knee x992.6, notch x1.1) on a 3 s almost flat screen between
   two cuts, held for 3 min 26 s (cause 1 fits: no later verdict was logged). Cutting
   the inverse at 28 taps left every row with a sum off one by a different amount
   per scale ratio (7e-3 at 576, 5e-4 at 1080, 3e-5 at 1152); on an almost flat
   picture that gain error was all there was to measure. A float32 replay of the
   probe gives knee x991-994, notch x1.1. Now: each tap row sums to one, an
   almost flat picture is no evidence, and a knee alone is not enough (notch x2
   wherever the next height up was measured; every true detection so far has
   x2.1 or more).

Checks: offline replay (float32, 28 taps), 22 heights x 2 pictures x 8/10 bit:
same detections as before (540 has no lower candidate and is not found, as
before); 126 almost flat pictures (6 levels, 8 / 10 bit and float, ramps and
glows): 66 false heights before, 0 now; Switch 2 SDR and HDR captures unchanged.
App, 4K60 H.264 clip 1080p game / almost flat / native / 1440p / almost flat:
with DLAA on no verdict in 31 s before, now `render 1920x1080 (knee x5.4 notch
x3.5)` after 2 s and `render 2560x1440 (knee x21.4 notch x14.3)`, the same as with
DLAA off and with DLAA + frame generation. 10-bit HEVC clip: before `render
2048x1152 (knee x67.9 notch x0.9)` on the almost flat part, now none. DLAA +
smart SR keeps 60.0 fps without skips (RTX 5070 Ti, SDR file; processing 9.7 ms at
1080p and 13.0 ms at 1440p, against 4.9 / 8.3 ms without DLAA). Unit tests: effect
chain 556 PASS / 0 FAIL, preset library 674 / 0, repair presets exit 0, ui i18n 0
failures, QML quick 256 passed / 0 failed / 1 skipped.

Second play test with these fixes (2026-11-26, Switch 2, GC573 P010 4K60 HDR-PQ,
RTX 5070 Ti, SR quality 4, list mode, about 10 minutes of log): 14 settled verdicts,
all 1920x1080, 2560x1440 or pass-through (knee x13.4 to x26.9, notch x7.9 to x15.7
for the render extents); in 960 probes (33 almost flat) no other height settled;
1080p <-> 1440p followed in both directions. Pass-through for the first 100 s (knee
x1.8 to x2.4): part of it has the signature of the missed HOME screen in the next
section (1872, knee x2.4, notch x0.9). The NR switch, an anti-aliasing switch and a
stage ahead of SR (`not running` logged) each rebuilt as designed. GPU ready P95 per
second:

| Setup | GPU ready P95 | SR / flow P95 | Rate |
|---|---|---|---|
| 1080p, no DLAA | 7.8 ms | 7.3 / - | 60 fps |
| 1080p + DLAA | 11.2 ms | 6.1 / 3.8 | 60 fps |
| 1440p + DLAA | 16.2 ms (54 s) | 10.3 / 3.8 | 60 fps, no drops |
| 1440p + DLAA, other scene | up to 18.1 ms (45 s) | 12.2 / 3.9 | 57-58 fps for the last 20 s, 50 frames dropped |

So 1440p -> 4K HDR with DLAA sits at the 16.7 ms limit on this card. Not checked:
the text of the blocked status on screen (unit tests and the log line only).

## Second scaler (2026-11-26)

Report from the same play test: after switching games (the signal drops), HOME is
1080p but nothing is found any more. Not a stuck detector: a restarted capture gave
the same result, and a HOME screen without a game settled 4 s after a signal loss.

Two HDR10 screenshots of HOME (Veyra F7, SR off), The Witcher 3 open in the
background / no game open:

- No game: bilinear 1080p as known (knee x16.0, notch x9.5).
- Game open: best bilinear height 1728, knee x2.5, notch x0.5, as in the log. It is
  still exactly 1080p -> 4K, through another scaler: even samples sit on the render
  samples and odd ones half way (bilinear has both a quarter off). Odd samples follow
  from the even ones within 0.33 ten-bit codes on both axes with the same
  coefficients, i.e. at the rounding noise; the reverse does not hold (2.4 codes),
  and neither does a period of 3 (a 1440p signal).
- Kernel from the same icons in both screenshots, in PQ codes (other domains fit
  worse): 0, 1, 2, 3 render samples away 0.7856, 0.1121, -0.0126, 0.0077; 0.5, 1.5,
  2.5, 3.5 away 0.5362, -0.0599, 0.0214, 0.0023. Whether the console or the capture
  card (GC573) scales is not known; the signal loss suggests a change of the HDMI mode.

Added: `SmartSrScaler::Aligned2x`, one more probe (half the source height, 28-tap
inverse, the kernel above in `SmartSrProbeResidual.hlsl`) behind the 22 candidates.
It is taken when its residual is at least 3 times below the bilinear ones of its own
and of the next height; votes, hold rule and descale work as before, the descale just
gets the other taps (exact inverse, error 4e-5, noise gain 1.09).

Checks: offline, gain x61 and more on the screenshots; at most x2.2 on everything else
(HDR10 and SDR captures, native, bilinear from all 22 heights at 8 / 10 bit, 126
almost flat pictures). Synthetic aligned 1080p pictures: x77 to x171 at 10 bit, x6 to
x16 at 8 bit; a picture dimmed to 30 % at 8 bit can miss it (x1.7 to x3.7). The 1080p picture
recovered from the game-open screenshot matches the one behind the other screenshot at
39.6-42.7 dB on the same icons (area shrink 30.4-39.6 dB). App, HDR10 10-bit clip of
the screenshots: before `whole-source SR (knee x2.5 notch x0.5)`, now `render 1920x1080
aligned 2x (knee x51.3 notch x53.8)`, then bilinear 1080p (no game), 1440p (game),
none (native) and aligned 2x again, each within 3 probes of the cut. Unit tests: effect
chain 573 PASS / 0 FAIL, preset library 0 FAIL, repair presets exit 0, ui i18n 0 failures.
Not checked: a game's own picture in that mode, other ratios (a 1440p signal) and other
capture cards, whose filters will differ.

## Thin text in HDR (2026-11-26)

Report from the play test: text gets thin with smart SR. Not the AI: the HDR restore
(`HdrVideoSrRestore.hlsl`) adds the proxy's difference to the HDR base, and enlarged that
base bilinearly in linear light, the proxy in sRGB codes. The gap between the two
brightens every edge, and where the proxy is compressed (above about 150 nits) the
base alone is shown. Dark strokes on a bright page get thin, bright ones on black fat.

With smart SR the base is now enlarged in PQ codes and the proxy is the one of that
base; highlights then show the console's own 4K picture. Other HDR enlarging keeps the
old code (the same gap is there, not changed here).

Measured with real RTX Video SR (quality 4, RTX 5070 Ti) on the two HOME screenshots,
against the console 4K, area past half way from the page to the stroke in PQ codes: dark
text 78-86 % before, 100-106 % now; white text 107-108 % before, 99.5-100 % now; gradient
of the dark text x0.99-1.10 before, x1.23-1.31 now. Synthetic 1080p strokes (2-3 px), both
scalers: dark 0.50 and bright 1.49 of the render's strokes before, 0.96 and 1.05 now
(`veyra_sr_quality_tests OUT smart-hdr`, new; fails with the old shader). SR stage 5.3 ms
before and now. `supersample` and `dual-restore` still pass. SDR does not restore a base
and is not changed.

## Thin text in HDR again on nvngx_vsr 1.8.3.0 (2026-12-19)

Since the native 1.8.3.0 HDR path (2.2.3+, `hdrVideoSrPq10_`) smart SR text is thin
and soft again, and `VEYRA_TEST_HDR_SR_LEGACY` leaves almost no SR.
Measured on the two HOME screenshots (quality 4, against the console 4K; weight =
linear light the strokes take from the page, width = area past half way from page
to stroke in PQ codes, halo = 99.9th percentile above the median in boxes with dark
text, flat page = nits sd):

| path | dark text weight | width | gradient | halo (console 31-126) | flat page |
|---|---|---|---|---|---|
| PQ10 (2.2.6) | 73-87 % | 97-104 % | x1.4-2.0 | 120-265 nits | 0.21-0.71 |
| HDR_SR_LEGACY | 90-103 % | 99-104 % | x1.03-1.10 | 30-81 | 0 |
| first play-test build | 86-95 % | 99-110 % | x1.3-1.9 | 37-89 | 0.05 |
| now (bound on both sides) | 86-102 % | 98-110 % | x1.09-1.25 | 37-89 | 0.05 |

PQ10 runs SR on PQ codes: its symmetric edges are asymmetric in light, so dark
strokes on a bright page lose weight and bright ones on dark gain (114-136 %), and
it leaves bright rims and grain on the page. Legacy goes through HdrProxy, which
compresses from 152 nits, and HdrRestore's b*b/(b+d) and highlight gate then leave
almost nothing of SR on a 211-nit page (gradient x1.03-1.10: no visible SR).

Smart SR on HDR10 now uses its own proxy and restore, whatever the runtime:
`SmartSrProxy` (linear to 0.9 of `kSmartSrHdrWhite` = 280 nits), in R10G10B10A2 on
native 1.8.3.0 (8 bits left a 0.75-0.86 nit sd pattern on the flat page), and
`SmartRestore`: what SR changed against a bilinear enlargement of its own input,
added in light to the PQ-enlarged base, kept between the darkest and the brightest
of the four render pixels around it. (The first play-test build capped only above;
the floor was first dropped for lowering the gradient to x1.1-1.25, see the play
test below.) Tried and dropped: the proxy of the PQ base as the reference (dark
text 80-86 %), the change added as PQ codes (same weight, less gradient), whites
240/400/600 (400 and 600 raise the halo to 55-120 nits, 600 adds grain). High
bitrate 19 measures dark text 86-101 % at x1.19-1.36, streaming 23 85-99 % at
x1.08-1.17. Bright text on dark is not in these screenshots beyond the pill (108-122 %
weight, 100-104 % width).

### Play test: one-sided sharpening (2026-12-19)

Play test result: with smart SR on, text was thinner than with it off, with sharpened,
jagged edges instead of the smooth result VSR gives 2D pictures. Zoomed F7
shots of the accessibility settings page show grey strokes turned into thin dark
lines, a dark dot where strokes end or cross, and a dark outline round grey icons.

Cause: the restore capped the result above (brightest render pixel) but not below.
SR's own overshoot beside edges was cut away while its undershoot stayed, so every
edge got a dark rim: a one-sided unsharp mask. That page also showed a second
factor: rebuilt from the smart-SR-off F7 PNG (`res-probe/home/sdr2hdr.py` inverts
the BT.2390 screenshot, `refit.py` makes it an exact 2x enlargement so detection
fits), its paper is about 320 nits, above the 252-nit linear range of white 280.
There the highlight gate keeps the base on the bright side of each edge and only
the dark side gets SR, which made the same rim stronger.

Fix: the result stays between the darkest and the brightest of the four render
pixels. Measured on the settings page (console = 100; weight / width / gradient):

| | grey note | item / menu / bold labels | flat page |
|---|---|---|---|
| first play test | 74 % / 97 % / x1.64, dots | 84-86 % / 108-112 % / x1.84-1.87 | 0 |
| now | 74 % / 97 % / x1.25 | 84-86 % / 108-111 % / x1.20-1.27 | 0 |

The weight stays and the extra darkness is gone; on HOME the same bound gives
86-102 % weight at x1.09-1.25 (high bitrate x1.19-1.36, streaming x1.08-1.17).
Tried on that page and dropped: white 600 or 1000 (weight 61-87 %, grain on the
strokes), VSR's own output with the same bound (53-83 %), the proxy as PQ codes
(42-82 %), and VSR's place between the four pixels mixed in PQ codes as the console
mixes (61-86 %). The synthetic `smart-hdr` results are unchanged (q4 1.00/0.955,
q19 0.95/0.95, q23 bright 0.914-0.918 still under 0.92).

### A white that follows the picture (2026-12-19)

With the white fixed at 280, a console set to a brighter paper white (HDR players
with 1000-2000 nit screens often raise it) leaves everything above about 300 nits
with the console's own enlargement. Simulated by HOME at 2x and 3x its light
(`res-probe/home/scale.py` + `refit.py`, paper about 420 and 630 nits): dark text
there still gets SR on its dark side (weight 95-108 %, gradient x1.04-1.24), but
detail inside the bright areas (every pixel of a 5x5 neighbourhood above 300 nits,
`bright-detail.py`) stays at x1.00. Simply raising the white to match the paper
(560 / 840) gives that detail x1.13-1.20, but dark text on the page drops to
85-104 % and its rims grow by up to 28 %; on the settings page (paper 320, white
356-427) grey text falls to 61 %.

Now:

- `SmartSrWhite.hlsl` bins a 64x36 grid of the SR stage input by the PQ code of its
  brightest channel when a probe completes; the bins sit behind the probe
  statistics and come back with them. The white is that 98th percentile over 0.9,
  between 280 and 1000 nits, stepped half way per probe (about every half second)
  and held within 5 % (`smartSrHdrWhiteTarget` / `smartSrHdrWhiteStep` in
  `SmartSr.h`). HOME (98th percentile 247-254 nits) stays at 280.
  `VEYRA_TEST_SMART_SR_HDR_WHITE` still fixes it.
- That build also kept the base on the bright side of high-contrast edges (render
  pixels around differing by 1.3:1 to 2.5:1, pixel in the upper 0.1-0.4 of that range
  in light), to hold grey text's weight in light. The next play test dropped it, see
  below.

Measured through the harness with the white following the picture (it settled at
280 on both HOME shots and moved to about 360-380, 490-540 and 820 on the settings
page, HOME x2 and x3 within the 150 frames; quality 4; weight / gradient):

| | dark text, white 280 and no protection | dark text, with the protection | detail inside bright areas |
|---|---|---|---|
| HOME, both shots | 86-102 % / x1.09-1.21 | 95-109 % / x1.04-1.19 | - |
| settings page | 74-95 % / x1.13-1.27 | 90-98 % / x1.13-1.28 | - |
| HOME x2 | 95-108 % / x1.08-1.24 | 97-107 % / x1.10-1.26 | x1.00 -> x1.13 |
| HOME x3 | 96-103 % / x1.04-1.22 | 95-101 % / x1.10-1.27 | x1.00 -> x1.16 |

High bitrate 19: HOME 95-103 % at x1.12-1.25, settings 87-98 % (was 67-92 %);
streaming 23: HOME 94-99 % at x1.06-1.16, settings 87-96 % (was 83-95 %). On HOME
dark text gets a little less gradient than before (x1.04-1.19 against x1.09-1.21)
for weight at the console's. Rims beside dark text stay at the console's level
(within -9 to +4 %); flat pages 0-0.05 nit sd. Light text on dark (the pill) is
109-112 % (was 118 %). Synthetic `smart-hdr`: q4 1.00/0.955, q19 0.95/0.96, and q23
now passes (dark 1.01, bright 0.957, was 0.914-0.918); `supersample` passes. Tried: protection
from 1.5:1 to 3:1 over 0.35-0.65 of the range (settings grey text 79 %), 1.5:1 to
3:1 over 0.2-0.5 (85 %), 2:1 to 4:1 over 0.5-0.8 (66 %).

### Play test: no visible SR (2026-12-19)

Play test of the build above (HOME paper about 317 nits, white settled at 341-361):
with smart SR on, the HOME clock showed no visible SR, the same as off.
The F7 shots of that moment (JPEG XR, decoded to `res-probe/home/pt2-off.f32`
and `pt2-on.f32`) measure 97-100 % weight and x1.04-1.17 gradient against off.

Cause: the protection. Across a clock stroke the console's 4K has 436, 135, 13 nits from
page to ink; SR's change gives 425, 309, 2, the protection kept the base's 170 in the
middle pixel, so every edge stayed as wide as the console's. The white had moved the page
into the linear range, so the knee no longer held SR back; the protection did instead.

Two play-test builds, the same exe with another `HdrVideoSrRestore.dxil`, run on the
off shot (white 412) and the settings page (white 391), console = 100 (weight / width /
gradient in PQ codes):

| | HOME dark text | settings grey note | settings labels | thin grey rule (console 168 nits) |
|---|---|---|---|---|
| with the protection | 98-107 % / 98-105 % / x1.06-1.17 | 90 % / 95 % / x1.23 | 90-98 % / 98-104 % / x1.13-1.28 | 129-133 nits |
| A: no protection, bound to the four render pixels | 87-103 % / 104-107 % / x1.11-1.18 | 61 % / 100 % / x1.32 | 76-88 % / 104-115 % / x1.19-1.30 | 129 nits |
| B: RTX Video SR's output itself, back to light below the knee | 82-100 % / 102-106 % / x1.36-1.43 | 52 % / 98 % / x1.7 | 70-85 % / 102-111 % / x1.3-1.5 | 105 / 125 nits alternating |

A and B look alike on black text and the clock. B turns grey strokes into near-black
lines (darkest 1 % of the grey note 11 nits, console 60, A 48) and thin rules into a
dotted line, and leaves 0.27 nit sd of grain on flat pages (A 0.05); A keeps their
grey. The light riders logo on dark is 128 % with A (106 % with the protection, B
135 %). A was kept: `SmartRestore` adds SR's change on both sides of every edge,
within the darkest and the brightest of the four render pixels, and the knee gate is
the only gate. Grey text is lighter in light than the console's (61 %) at the same
width; the next section takes that back.

Synthetic `smart-hdr` with A: q4 1.00 / 0.955, q19 0.95 / 0.95, q23 dark 1.02 and
bright 0.914-0.918, under 0.92 again as before the protection (light strokes on black
in streaming mode); `veyra_effect_chain_tests` passes.

A with the white following the picture (no test switch; it settled at 280 on the two
11-26 HOME shots, 341 on the HOME shot of this play test, 357 on the settings page,
486 and 816 on HOME x2 and x3), console = 100, dark text unless named:

| | quality 4 | high bitrate 19 | streaming 23 |
|---|---|---|---|
| HOME 11-26 (paper 211) | 86-102 % / 104-110 % / x1.09-1.21 | - | - |
| HOME 12-19 (paper 317) | 87-103 % / 104-107 % / x1.10-1.17 | 87-103 % / 104-107 % / x1.21-1.30 | 83-101 % / 97-109 % / x1.08-1.13 |
| settings grey note | 61 % / 99 % / x1.31 | 59 % / 94 % / x1.38 | 59 % / 100 % / x1.28 |
| settings labels | 77-89 % / 103-114 % / x1.17-1.30 | 79-89 % / 100-111 % / x1.24-1.34 | 79-90 % / 90-116 % / x1.14-1.25 |
| HOME x2 / x3 | 86-104 % / 103-112 % / x1.17-1.30 | - | - |

Light text on dark: 107-108 % on the 11-26 shots, the pill 118 %, the riders logo
126-137 %. Rims beside dark text are 0.68-1.36 of the console's on HOME and the settings
page (the most, +13 nits on the blue title's 36); on HOME x2 and x3 the button labels' rims are 18-21 % above the console's (406
against 335 nits, 609 against 516). Detail inside bright areas (5x5 neighbourhood
above 300 nits): x1.13 on HOME x2, x1.17 on x3. Flat pages 0.02-0.05 nit sd.
`supersample` passes.

Gradient in PQ codes over-counts black: 3 nits to 0 nits is a large step in PQ and
nothing on a 317-nit page. Judge such variants on crops (`res-probe/home/crop.py`,
`ab-sheet.py`) and stroke profiles. Also tried: the bound over a 4x4 neighbourhood
(about as A: x1.10-1.25 against x1.08-1.21 in gradient relative to the page), half or
70 % of the protection (grey note 83 / 92 %, clock as with it), floors reaching below
the darkest render pixel (only lowers 2-4 nit ink to 0), and no bound (on the grey
note the output goes below the console's local darkest 3.6x as much as with A).

### Keeping the area's light (2026-12-19)

Asked about A's light grey text, ChatGPT (the user's "6.3atstra") suggested keeping
each stroke's total contrast in light while SR decides the shape, checking which
enlargement the residual should be taken against, and not locking each 2x2 block to
its render pixel (a low-passed difference against the base as a cheap check instead).
Measured on the same shots (white following the picture; console = 100):

- The bilinear reference in linear light instead of sRGB codes: grey note 61 -> 73 %,
  labels 80 -> 87 %, but the synthetic streaming 23 bright strokes fall to 0.82
  (A 0.914). Dropped.
- A's change against the PQ base, averaged over 5x5 output pixels, taken back off
  (times the knee gate, then the same bound): what is now in the repo. SR sharpens in
  sRGB codes, which keeps an edge's mean in codes and raises it in light; this puts
  the light the area had back, mostly into the edge pixels (stroke cores stay as dark
  as with A: darkest 1 % of the grey note 47 nits, A 48, console 60). 7x7 did not do
  better (grey note 84 %), and both together reach 92 % but fail streaming 23.

| | quality 4 | high bitrate 19 | streaming 23 |
|---|---|---|---|
| HOME 11-26 (paper 211) | 95-106 % / 106-111 % / x1.06-1.20 | - | - |
| HOME 12-19 (paper 317) | 97-106 % / 106-110 % / x1.09-1.17 | 96-105 % / 107-109 % / x1.16-1.23 | 97-106 % / 102-108 % / x1.05-1.16 |
| settings grey note | 87 % / 103 % / x1.27 | 85 % / 99 % / x1.33 | 90 % / 105 % / x1.24 |
| settings labels | 92-96 % / 105-119 % / x1.18-1.27 | 92-96 % / 103-116 % / x1.22-1.30 | 92-97 % / 97-121 % / x1.12-1.26 |
| HOME x2 / x3 | 95-108 % / 105-115 % / x1.16-1.36 | - | - |

Light text on dark comes closer too (pill 108-111 %, riders logo 108-111 %, RDR title
102-104 %). Rims beside dark text drop to or below the console's (HOME clock 108
against 140 nits, A 127; HOME x2 button labels 352 against 335, A 406); flat pages
0-0.04 nit sd. The cost: detail inside bright areas of HOME x2 / x3 gets x1.04 / x1.12
(A x1.13 / x1.17), and fine texture in game art is a little softer than A, still
sharper than off. Synthetic `smart-hdr`: q4 1.04 / 0.95, q19 0.96 / 0.95, q23 1.03 /
0.93, all passing. A 16x16 group computes the change over its tile and a 2-pixel apron
once in groupshared memory (the same result as recomputing each neighbour: 0 nit
difference); SR stage 4.85 ms against 4.40 ms with A (RTX 5070 Ti, 1080p -> 4K,
quality 4).

Play test (2026-12-19, play-test builds A and C side by side, C being this): C passed
on HOME, the settings page and The Witcher 3 (render found at 1920x1080 aligned 2x;
the white followed the scenes between 290 and 941 nits).

### Against a page drawn natively in 4K (2026-12-20)

A 1440-line game (Lanczos-2) showed uneven, stepped text with smart SR on. Until here the
console's own 4K picture was the measure. It is not the goal: it enlarges in PQ codes, which
thins light strokes and fattens dark ones. `res-probe/home/title/truth.py` draws one page of
text at 15360x8640 and reduces it to what a game draws natively in 4K and at 1440, 1080 and
720 lines (coverage mixed in sRGB codes; light, dark, grey, outlined and slanted strokes;
`ctruth.py`: coloured ones). Luma error against the native page, sRGB codes of 300 nits,
quality 4:

| | console | restore until now | RTX Video SR itself | now |
|---|---|---|---|---|
| 1440 lines | 25.9 | 24.7 | 14.6 | 15.3 |
| 1080 lines | 47.6 | 33.8 | 21.1 | 22.9 |
| 720 lines | 57.9 | 53.9 | 46.0 | 47.4 |
| light the strokes have, native = 100 % (1440) | 82-113 % | 63-121 % | 95-105 % | 90-107 % |
| stroke strength varies along a stroke (1440) | 1.2 % | 4.1 % | 2.7 % | 2.9 % |

The restore took most of SR's gain back. Three causes, all in `SmartRestore` (now `Restore` in
`SmartSrRestore.hlsl`, the shader smart SR has for itself since then):

- The base was mixed in PQ codes, SR's reference in sRGB codes. On an edge the difference of
  the two stayed behind, in step with the render's pixels. Both are now mixed in sRGB codes.
- The 5x5 mean put back the light of that PQ base, so also its wrong stroke weight. Dropped.
- The bound of the nearest four render pixels cut thin slanted strokes from pixel to pixel.
  It is the 4x4 render pixels around now, which still keeps SR's rims and dots out.

On the settings page and HOME dark text now has 66-84 % of the console's weight (grey note
51 %) at 97-109 % of its width. The native page has 72-79 % of the console's weight for dark
text at 1080 lines, the new restore 79-82 %, the old one 93-96 %. Grey text on white is the one
band that got worse against native at 1440 lines (RGB error 26 against 22). Flat pages stay at
0 nit sd.

Taking only SR's luma keeps neutral text neutral, but coloured text then has the colour error of
the capture's 4:2:0 chroma (42.5 against 33.0 with SR's colour, 39.1 before), so the colour is
taken too.

The mode matters as well: high bitrate 19 keeps the render's small steps on slanted strokes,
quality 4 smooths them (the game's text, rms off a straight line in 4K pixels: off 0.195,
quality 19 0.219, quality 4 0.177).

### The weight of dark text (2026-12-20)

Native or not, dark text at 66-84 % of the console's weight (the section above) looks faint on a
white page beside the picture without SR. On a settings page two thirds of the loss are thinner
strokes, one third is the page next to them, which SR makes brighter (bright rim 8 -> 16 % of the
ink). Adding the missing light back as a mean, as the old restore did, makes strokes uneven.

`SmartSrRestore.hlsl` moves the edges instead: each pixel goes towards the darkest of the 3x3
around it, by the share that brings the light of the neighbourhood (gaussian, sigma 2 px) back to
the source picture's. Only where the neighbourhood has no bright skew (third moment of the luma
in sRGB codes, window of 12 px), so light text on dark keeps what SR gives it. Quality 4, light
the strokes take, the source picture = 100 %:

| | before | now | native 4K |
|---|---|---|---|
| settings, labels and menu | 66-70 % | 94-96 % | |
| settings, grey note | 51 % | 92 % | |
| test page, dark text, 1440 / 1080 / 720 lines | 92-97 / 80-84 / 89-94 % | 101-103 / 100-101 / 102-103 % | 89-92 / 74-83 / 77-84 % |
| test page, light text, 1440 / 1080 / 720 lines | 104-108 / 127-153 / 110-115 % | 104-107 / 119-142 / 106-111 % | 109-117 / 135-169 / 132-163 % |
| strength varies along dark strokes, 1440 / 1080 lines | 4.6 / 3.7 % | 3.2 / 2.5 % | |

The price: dark text is further from a native page than SR's own (RGB error at 1080 lines, black on
white 13.1 -> 18.8, the restore before that 18.2). The steps on slanted strokes stay (0.177 -> 0.175).
Flat pages stay at 0 nit sd. SR stage 5.07 -> 5.75 ms (1080 -> 4K, quality 4, RTX 5070 Ti).

White shapes on black (the letters in the A and B buttons, the holes in the controller icon) are
larger than without SR: their size in the render is 100 %, the console's picture has 85-90 % of
it, this restore 96-99 %. The console's PQ enlargement shrinks them, so they are left as they are.
The same holds for thin light lines in pictures (gold ring of a user icon: contrast 84 % of the
render's without SR, 94 % with it). Game covers reduced back to 1080 lines differ from the render
by 7-11 codes rms without SR and by 4-6 with it.

Tried: the weight of a bilinear enlargement in PQ codes as the goal (111-114 % at 1440 lines, where
the console uses Lanczos-2), a brightness threshold in place of the skew (light text on a dark green
page lost 27 %), box means of 7 and 9 px (dark strokes less even).

### The same restore on SDR (2026-12-20)

SDR showed SR's output as it was. It had the same faults in a weaker form: dark text at 79-88 % of
the source picture's weight (the console enlarges sRGB codes there, which thickens dark strokes
less than PQ), grey strokes with near-black parts, rims beside edges and grain in smooth areas.

With a found render SDR now takes `SmartSrRestore.hlsl` too: root constant [7] is 0, the base is
the render's own sRGB codes and there is no knee. On native 1.8.3.0 SR reads and writes 10 bits,
which costs nothing (SR stage 0.2-0.5 ms shorter than with 8 bits). Without a found render SDR
keeps the ordinary pass.

No capture in SDR was at hand: the pictures are the HDR10 ones, descaled, coded as 8-bit sRGB and
enlarged in those codes (bilinear at 1080 lines, Lanczos-2 at 720 and 1440), read as 8-bit RGB
(`veyra_sr_quality_tests OUT smart-sdr RAW`). Quality 4, the source picture = 100 %:

| | before | now |
|---|---|---|
| settings, labels and menu | 79-88 % | 98-100 % |
| settings, grey note | 83 % | 98 % |
| settings at high bitrate (19) | | 98-101 % |
| test page, dark text, 1440 / 1080 / 720 lines | 89-92 / 83-89 / 91-93 % | 101 / 99-100 / 101-102 % |
| test page, light text, 1440 / 1080 / 720 lines | 105-109 / 119-136 / 106-109 % | 102-105 / 111-122 / 102-104 % |
| pixels over 4 codes past the render around them, test page 1080 / HOME | 5.8 / 1.2 % | 0.6 / 0.3 % |
| grain in smooth areas (luma codes rms), 1440p game / 720p game / HOME | 0.81 / 0.65 / 0.73 | 0.52 / 0.42 / 0.54 |
| SR stage 720 / 1080 / 1440 lines (RTX 5070 Ti) | 2.5 / 4.6 / 8.2 ms | 3.3 / 5.3 / 8.4 ms |

The price is the one of HDR10: black text on white is further from a native page than SR's own
(RGB error at 1080 lines 12.3 -> 16.3).

Played live in SDR on 2026-12-20: HOME (bilinear 1080) and a 1440p game (Lanczos-2).

### Rims behind the aligned 2x scaler (2026-12-20)

A game that switches the console to 1080p output (The Witcher 3) leaves HOME with the aligned 2x
scaler, after the signal loss. There red and green icons had dark rims on one side, and the
clock a heavier upper left and a brighter lower right. Two causes, both only with that scaler:

- Colour. The P010 chroma samples can be taken back out of a screenshot exactly (0.05 codes off).
  Fitted to the same icons on the HOME without a game: even columns hold the render's colour, odd
  ones repeat their left neighbour (0.7 codes apart), and rows lie on the even lines, not between
  two. So the scaler gets 4:2:2 and enlarges luma only. Colour lay 1.4 pixels right of luma and
  0.45 below (0.15 and 0 without a game), and the luma inverse sharpened it on top.
- Light. This scaler puts its samples half an output pixel up and left of where SR puts them. The
  weight of dark strokes compared the two at the same pixel and so went to one side.

`SmartSrReduce.hlsl` (coding bit 4) keeps its inverse for luma and takes colour from the even rows
and columns; an odd column that is a repeat is filled between its neighbours as far as luma went.
Chroma rows are read as top-sited meanwhile. `SmartSrRestore.hlsl` averages the source over that
half pixel ([4] = 1). Colour (computed offline) against the HOME without a game, rms in 10-bit codes (Cb / Cr): before
5.7 / 5.3, repeated columns as they are 4.8 / 4.3, plain average 3.4 / 2.7, with luma 1.4 / 1.0.

| HOME with a game, quality 4 | before | now |
| --- | --- | --- |
| clock: weight / rim | 93 % / 76 nits | 95 % / 68 nits |
| button labels: weight / rim | 94 % / 86 nits | 96 % / 79 nits |
| icon row: rim | 37 nits | 26 nits |

`smart-hdr` draws red shapes through both scalers and counts pixels darker than the red (%):

| quality 4 / 19 / 23 | before | now | bilinear scaler |
| --- | --- | --- | --- |
| HDR10 | 12.9 / 14.7 / 8.9 | 1.2 / 3.1 / 1.7 | 7.0 / 9.4 / 4.3 |
| SDR, colours with room for the halos | 8.7 / 11.9 / 8.1 | 1.6 / 3.8 / 2.3 | 2.8 / 5.1 / 4.0 |
| SDR, bright red on near-white | 11.8 / 14.4 / 10.3 | 5.9 / 8.2 / 7.0 | 3.9 / 5.2 / 3.6 |

What is left in the last row is not the colour (full-resolution colour leaves the same): the halos of
the scaler are cut off at 0 and 255, so luma beside such an edge is not recovered exactly and the
lower edge of the red is a little darker.

Played live in HDR10 with The Witcher 3. No SDR capture of this scaler was at hand: that its colour
is repeated there too is an assumption, and a sample that is no repeat is left alone.

## Losing the height in a blurred menu (2026-12-19)

A game rendered at 720p was found at once (knee x4.4, notch x2.1). Opening its menu, where
the whole game sits under frosted glass, ended in pass-through within seconds, and every
change of the SR mode after that ended in pass-through too. The log shows two causes:

1. The menu has nothing above 720p. Descaled to 720 and back, each probed row is within
   0.81 of 1023 codes of the source, so every candidate fits and noise picks the best one
   (live: 720 with knee x2.3-3.1 and notch x1.2-1.4, or 2016). Six such probes dropped the
   height.
2. A settings change builds a new graph, and detection started from nothing. No probe of
   this menu meets the start rules (knee x3, notch x2), so 720p did not come back.

What changed (`SmartSr.h` rules, `SmartSrMemory` in `EnhanceGraph.cpp`):

- **Quiet pictures hold the height in use** (`smartSrQuiet`): when the residual at that
  height is within 1.5 of 1023 codes rms on every probed row, descaling loses nothing and
  the probe is no vote against it. Per row, because a mean hides a little native text.
  It only holds; it never turns smart SR on.
- **A new graph of the same capture starts with the height in use** (same source size and
  SDR/HDR, voted for within 30 s). The probes go on as before and correct it.
- **A weak fit (knee x2) at the height last settled on counts for it**, for 10 minutes after
  a probe last met the start rules for it.

Residual per probed row at 720, in codes of 1023:

| Picture | largest row | rows over 1.5 |
| --- | --- | --- |
| the menu | 0.81 | 0 of 96 |
| 720p picture in 8 bits (rounding only) | 0.75 | 0 |
| the menu with one 24-pixel label drawn at 4K | 4.94 | 1 |
| native 4K picture, blurred | 5.43 | 84 |
| native 4K text | 58.77 | 89 |

Replayed through the engine (`smart-hdr "a.f32|b.f32"`, one graph per picture):

| Sequence | Second picture |
| --- | --- |
| 720p picture, menu | 1280x720 kept (pass-through before) |
| 720p picture, menu with one 4K label | pass-through |
| 720p picture, native 4K text | pass-through |
| menu alone | pass-through: nothing in it tells the height |

## Render heights that are not candidates (2026-12-20)

Dynamic resolution renders at any height. A picture enlarged from 600 or 684 lines has no
height at which the residual drops, so its error curve is as smooth as a native one and it
was passed through. Three lower heights were worse off: 360, 504 and 540 lines fit three
times their own height exactly (1080, 1512, 1620), so smart SR "found" that and had almost
nothing left to enlarge. 540 is the first candidate, and the knee is measured against the
candidate below, which it does not have.

Candidates for every height are not practical: a 1067-wide render has 1067 tap phases.

**Finding the height** (`SmartSrKnots.hlsl`, `smartSrFindKnots`). Between two render samples
a bilinear enlargement is straight, so the second differences along a row sit where the
render samples lie. They are squared and summed per column over the 96 probed rows, and the
cosine sum at every width up to half the source tells how well a render of that width
explains them (1: all of them). The sum at source width - w is the one at w with the
opposite sign, so a render above half the source shows up as a negative sum at the mirrored
width. It runs once per probe round, after the last candidate.

| Picture (simulated in 10 bits) | strength |
| --- | --- |
| HOME, settings, text, blurred text from 17 heights, 360-1200 (not 1080) | 0.49-1.00 (0.59 and more below 1080), always the right height |
| the blurred menu from the same heights | 0.28-0.70, always the right height |
| the same pictures as they are | 0.01-0.07 |
| bicubic / Lanczos-2 / Lanczos-3 | up to 0.52 / 0.50 / 0.29 |
| nearest neighbour | never at its own height (the phase is opposite) |
| 600 lines with native text on 5 % / 10 % of the rows | 0.17-0.46 / 0.08-0.24 |

The engine gives the same: HOME from 360, 504, 600, 684, 768 and 960 lines 0.83, 0.89, 0.84,
0.82, 0.79 and 0.67, taking 540, 540, 576, 720, 810 and 1008.

1080 to 2160 is an exact 2x, where both samples between two knots carry the same weight and
the sum is zero; the residuals find that one.

Above half the source the knots are closer than two source samples and the pattern fades
(same pictures, without the blurred menu; the height found is always right):

| Render height | bilinear | bicubic, Lanczos-2 |
| --- | --- | --- |
| 1130 | 0.46-0.55 | - |
| 1200 | 0.49-0.51 | 0.25-0.35 |
| 1320 | 0.39-0.45 | 0.15-0.33 |
| 1480 | 0.32-0.42 | 0.14-0.33 |
| 1700 | 0.26-0.41 | 0.15-0.33 |
| 1836 | 0.19-0.39 | 0.12-0.32 |

Native pictures and seven F7 screenshots have at most 0.09 below 2000 lines. Above that the
HOME pictures show a weak pattern of their own (0.15 at 2060), so the search ends at 2000.

**Using it** (`smartSrNearest`): the candidate nearest to that height. It starts from a
strength of 0.55 up to half the source height, and from 0.45 falling to 0.2 above it
(`smartSrKnotsStart`); a bit more than half of that keeps the candidate in use. The rules
around it:

- The residuals keep every candidate except the first. The knots overrule them only at 1.5
  times the height or more, which is the multiple.
- The candidate has to fit within 2 %, as for any other height, so stripes in a native
  picture are no enlargement.
- A render height moving around the middle of two candidates stays with the one in use
  (within 8 %).
- Nothing below a quarter of the output: RTX Video SR enlarges up to 4x. At 4K that is 540.

**Descaling to a height that is not the render's.** The least-squares inverse rings there:
600 lines to 576 overshot by 35 of 1023 codes (99.9th percentile), visible as white dashes
on the rim of the HOME icons. Ordinary reductions do not ring but blur. `SmartSrReduce` now
keeps such a result within the source samples up to one render sample away
(`SmartSrTarget::limited`). Error against the same picture rendered at the candidate height,
and overshoot, in codes:

| HOME | inverse | inverse, limited | Lanczos-3 | Lanczos-2 |
| --- | --- | --- | --- | --- |
| 600 to 576 | 5.35 / 35 | 5.33 / 0 | 8.23 / 7 | 9.25 / 3 |
| 684 to 720 | 6.37 / 21 | 6.68 / 0 | 9.03 / 5 | 9.95 / 2 |
| 960 to 1008 | 2.63 / 18 | 3.27 / 0 | 5.30 / 4 | 6.12 / 1 |

An exact height does not use the limit: the output for 540 and 720 lines is bit-identical
with and without this change to the shader.

Above half the source, a native 4K picture reduced to the render height, enlarged to 4K and
run through smart SR (HDR10, quality 4), against that native picture. Edge slope is the mean
step across its edges, 100 % = native:

| Render | taken | edge slope off / on | rms error off / on, codes |
| --- | --- | --- | --- |
| 1200 | 1152 | 41 / 47 % | 39.6 / 38.3 |
| 1320 | 1296 | 45 / 52 % | 36.8 / 34.9 |
| 1480 | 1512 | 50 / 59 % | 33.4 / 30.8 |
| 1700 | 1728 | 57 / 64 % | 29.4 / 26.9 |
| 1836 | 1872 | 60 / 67 % | 27.2 / 26.3 |

The settings page is sharper as well (1200: 75 to 85 %, 1480: 81 to 84 %), with a larger
error (6.5 to 9.3 and 5.0 to 6.8) because VSR draws its strokes darker and wider.

Limits: small dense characters get clear edges, but their inside can fill in (600 lines, and
the closest horizontal strokes at 1200). The knots do
not find sharp enlargements up to half the source (see the Lanczos-2 section for the ones
at a candidate height); above it sharp ones can pass for bilinear. Tested with
pictures enlarged on purpose, not with a game that renders at such a height.

## Pictures enlarged with Lanczos-2 (2026-12-20)

A Switch game's 720p title screen on Switch 2 (HDR10, F7 of play-test D) stayed passed
through: the bilinear fit of 720 lines had knee x2.8-3.1 and notch x1.3, below the rules, and
other scenes of the game were at the border (x4.4-4.7, x2.0-2.1) and dropped out again.

The picture is an exact pixel-centre 3x enlargement, but not a bilinear one. Weights estimated
from the capture, the same on both axes, against Lanczos-2:

| Distance in render samples | 1/3 | 2/3 | 4/3 | 5/3 |
| --- | --- | --- | --- | --- |
| capture | 0.784 | 0.340 | -0.090 | -0.029 |
| Lanczos-2 | 0.790 | 0.342 | -0.086 | -0.032 |

Whether the console or the game enlarges is not known.

**Detection.** Every candidate is also probed with Lanczos-2 (`SmartSrScaler::Lanczos2`,
"sharp" in the log). The same rules apply to both curves, and the better fit names the scaler
(`smartSrDecideSharp`). Two cases are settled by hand:

- 1080 lines in a 4K picture stay with the bilinear or aligned inverse, which explains a
  Lanczos-2 picture there too.
- A spatial fit below 1080 lines, or a Lanczos-2 one above, wins over the aligned 2x one when
  its error is smaller: detail at 720 lines and soft pictures above 1080 also gain from the
  aligned filter.

Simulated: native 4K text, as it is and blurred, reduced to 720-1728 lines, with three
degrees of softness, with and without grain, and enlarged again (143 pictures). Right height
and scaler:

| Enlarged with | without Lanczos-2 above 1080 | with it |
| --- | --- | --- |
| Lanczos-2, 1260-1728 lines | 0 of 44 | 38 of 44 |
| Lanczos-2, 720 and 900 lines | 22 of 22 | 22 of 22 |
| bilinear, 720-1728 lines | 64 of 66 | 64 of 66 |

Without it, sharp 1260-1728-line pictures were taken for bilinear ones of the same height
(edges 6-20 % too steep after descaling) and soft ones were passed through or taken for 1080
lines. The eight full-size F7 pictures at hand give the same verdict either way.

A probe round has 45 probes instead of 23 and takes 15 frames instead of 8, still three per
frame. In a simulation of random height changes every 20 to 300 frames the height in use was
too low, or smart SR off, for about 3 % more of the time at most.

**Descaling.** The inverse has 28 taps like the others (recovers an interior signal to 9e-6;
noise gain 0.57 at 540 lines to 1.33 at 2016, below the bilinear inverse at every height). The
capture has the halos cut off at black, where the inverse overshoots (up to 37 of 1023 codes).
So the result is kept within the source samples around it, as for a height that is not the
render's; above half the source only where halos were cut off (see the review of 2026-12-24).

| Title screen, saved frame | before | now |
| --- | --- | --- |
| knee / notch | x2.9 / x1.3 | x6.5 / x3.0 |
| smart SR | pass-through | 1280x720, Lanczos-2 |

Play test of build E (Lanczos-2 up to 1080 lines; the same game, live, HDR10): `render 1280x720
sharp (knee x6.3 notch x3.0)`, and the height was kept for the next 520 probes (knee x5.5 to
x18.3) with no vote against it. In SDR it was found as well (knee x3.9 to x6.3).

The thin light outlines around bright letters on a dark ground come from VSR: the same
720-line picture enlarged bilinearly, which takes the bilinear path, has them equally (a ring
around the letters: 2.21 and 2.24 nits, 1.62 in the capture).

Limits: above 1080 lines this is only tested on simulated pictures. A Lanczos-2 picture from a
height that is no candidate (600, 960, 1200 lines) is found by its knots or not at all, and one
from 540 lines counts as 1080, since no candidate below 540 gives it a knee. Dark 8-bit pictures
can stay below the rules (knee x2.9 at 35 % brightness).

## Dynamic resolution (2026-12-20)

Starting, or changing the height, takes three equal votes. A game whose render height keeps
moving may never give them, so it stayed passed through, or on a height it had left.

`SmartSrMovingVotes` keeps the last eight votes for a height. With three changes among them
the height is moving, and smart SR uses the highest of the last three votes instead of
waiting for equal ones:

- Highest, because too high a height only leaves SR less to do, while too low a one drops
  detail. It goes up with the next probe and down after three.
- One wrong vote makes two changes and a new scene one. Both keep the rule of equal votes.
- Before smart SR runs the votes have to follow each other: a probe without a height starts
  the count again. Afterwards such probes are skipped, and six of them still end it.
- A frame of soft detail can pass for an aligned 2x one. It counts as its height; when half
  of the votes or more are aligned the output has 1080 lines and does not move.
- A moving height is always descaled with the limit above, since most frames have another one.

There is a probe every 30 frames, so the frames in between use the last height. The log has
one line when it starts ("the render height keeps changing"); the probe summary counts the
changes ("moved N times").

Cost on an RTX 5070 Ti, 4K HDR10, median of 150 frames, each between two 1080p controls that
gave the same time (5.0-5.3 ms, 6.9-7.3 ms). "Frame" is the whole graph, waited for; 60 fps
allows 16.7 ms:

| Render | taken | quality 4: SR / frame | quality 19: SR / frame |
| --- | --- | --- | --- |
| 1080 | 1080 | 5.1 / 7.5 ms | 7.3 / 9.4 ms |
| 1200 | 1152 | 7.4 / 11.3 ms | 9.4 / 11.7 ms |
| 1320 | 1296 | 7.7 / 10.2 ms | 10.5 / 12.7 ms |
| 1440 | 1440 | 10.7 / 13.1 ms | 15.3 / 18.6 ms |
| 1480 | 1512 | 10.7 / 13.2 ms | 15.0 / 17.4 ms |
| 1700 | 1728 | 11.9 / 14.4 ms | 17.3 / 19.7 ms |
| 1800 | 1800 | 16.4 / 19.7 ms | 24.1 / 26.9 ms |
| 1836 | 1872 | 16.4 / 19.2 ms | 22.3 / 24.7 ms |

Measured again with `SmartSrRestore.hlsl` (frame, quality 4 / 19): 1080 lines 7.3 / 9.2 ms, 1200
8.8 / 11.0, 1320 9.5 / 12.1, 1440 10.5 / 13.9, 1800 15.0 / 20.4. SDR at quality 4: 720 lines 5.5 ms,
1080 7.5, 1440 10.7. The restore itself costs more than the one before it, so the lower times above
1080 lines come from the state of the card, not from the code.

A change of the height costs up to 5-6 ms once (900 / 1020 / 1200 lines in turn: 9.3 to
14.4 ms at quality 4, 12.1 to 17.7 ms at 19). The first frame smart SR runs on takes about 50 ms
more: RTX Video SR sets itself up there.

## The limit (2026-12-20)

Above about 1760 lines SR has the least to add (1836 lines: edge slope 60 to 67 %) and does
not fit 60 fps on that card any more. `EnhancementSettings::smartSrLimit` is the highest
render height smart SR takes: 1080, 1440, 1760 (default) or 0 for any. The UI has it under
the smart SR switch ("智能超分上限").

- It compares the candidate, so 1760 takes renders up to about 1764 lines (as 1728).
- Above it the source is handled as without smart SR (copied at the target size, enlarged as
  a whole below it), and the status line names the height found.
- It also applies to exact candidates. 1800, 1872, 1944 and 2016 lines were enlarged before
  and now need "不限制".
- With dynamic resolution the highest of the last three votes counts here too, so a picture
  that goes above the limit is passed through meanwhile instead of losing detail.
- It changes in the running graph: a height above the new limit stops at once, one it now
  allows is taken after three more votes.
- What a card keeps up with is no part of a look: it is saved in the shell preferences, and
  presets leave it alone.

High bitrate costs more: on the same card quality 19 goes over 16.7 ms from 1440 lines on,
so 1080 is the limit to pick there.

## Review of the whole path (2026-12-24)

Found by reading the code, by replaying the vote rules outside the app and on synthetic
pictures. "Test" names the check that covers it now.

| Fault | Now | Test |
| --- | --- | --- |
| Source widths with many tap phases (a captured window of 1283x757) wrote past the tap arrays and crashed | An axis with more than 32 phases is empty; `smartSrProbeWidth` probes the nearest width with few phases | unit, `smart-hdr` odd window |
| 3840x1608 and similar: up to 2860 dispatches in one probe frame, for heights the descale cannot take | Without a height it can take there are no probes | unit |
| After dynamic resolution the limit, or a wrong scaler, stayed for good | `SmartSrVotes`: equal votes settle the height again | unit |
| A height whose exact and near votes alternate never started | They count as equal; `limited` changes after three votes in a row | unit |
| The next source got the height of the one before for up to 30 s | `SmartSrMemory` belongs to one source name | `smart-hdr` kept |
| A graph built after a pause of more than 30 s started over; the HDR10 white always did | The graph that ends hands both on | not tested |
| A probe round every 45 frames, not every 30 | The interval counts frames; until the first verdict one round follows the other | `smart-hdr` kept |
| HLG and scRGB inputs took the path made for PQ | They keep the ordinary SR, and the UI says so | not tested |
| Pixel art drawn with whole blocks (3, 4, 5, 6, 8 times) was taken for a smooth enlargement from 1440-1800 lines | `smartSrPixelArt`: 90 % of the steps at every k-th column, k from 3. Pictures at hand have at most 69 % | unit, `smart-hdr` pixel art |

**Quality.**

- The weight of dark strokes took the least of each channel among the neighbours. Between two
  saturated colours (blue on yellow, red on green) that is a near-black of neither side. It
  now moves towards the darkest neighbour as a whole. Small on the GPU: samples darker than
  either colour go from 2.1 to 0.7 % (SDR, blue on yellow) and 1.6 to 0.3 % (HDR10, red on
  green), from 3.6 to 3.1 % on HDR10 blue on yellow. At quality 19 2.3 to 1.6 % (SDR), at 23 no
  change (2.0 %). The rest comes from RTX Video SR and from colour with half the columns.
  Test: `smart-hdr` rims.
- Where the output is no whole multiple of the source (1440 lines to 4K) the console's light
  was read beside the output pixel, so strokes gained weight on one side. On the
  GPU the middle of a stroke moved by 0.27-0.41 output samples, now by at most 0.03 (quality 4) and
  0.12 (19 and 23). Test: `smart-hdr` even.
- Lanczos-2 pictures were kept within the source samples everywhere. That is only needed where
  the console cut its halos off, at whatever level it did (HDR10 black arrives as code 64):
  there three samples in a row are alike (`CutOff` in `SmartSrReduce.hlsl`). Up to
  half the source the old rule stays, it costs nothing there. Simulated, a drawn page with
  text, lines and grain, enlarged and rounded to 10 bits; error in codes / edge slope against
  the render's:

| Render | cut off at | everywhere | nowhere | next to cut-off halos |
| --- | --- | --- | --- | --- |
| 1440 | nothing | 3.43 / 97.3 % | 0.44 / 100.0 % | 0.49 / 100.0 % |
| 1440 | black 64 | 4.84 / 95.3 % | 3.93 / 97.7 % | 3.68 / 97.7 % |
| 1440 | 0 and white | 6.94 / 96.3 % | 3.28 / 99.3 % | 3.18 / 99.3 % |
| 1620 | nothing | 6.43 / 96.2 % | 0.49 / 99.9 % | 0.56 / 99.9 % |
| 1620 | black 64 | 7.24 / 94.2 % | 4.08 / 97.7 % | 3.95 / 97.6 % |
| 1620 | 0 and white | 12.20 / 95.1 % | 3.47 / 99.3 % | 3.41 / 99.2 % |

On the GPU a sharp 1440 picture is now as close to its render as the bilinear one (error 1.02 and
1.01 of it, before 1.79 and 1.57; `smart-hdr` sharp). On four rebuilt HDR10 captures the output
differs from that of the build before by 1.6 ten-bit codes on average at 1440 lines and by 0.2-0.3
at 720 and 1080.

Played live in HDR10 on 2026-12-24 (Switch 2, 4K output, quality 4): renders of 1080 lines
(bilinear), 1440 and 720 lines (Lanczos-2) were recognised, without errors in the log. Not played
with these changes: SDR, qualities 19 and 23, the aligned 2x scaler, and the faults of the table.

**Second review (2026-12-25)**, by a reader without this file, after merging main 2.2.7:

| Fault | Now | Test |
| --- | --- | --- |
| With a 5K-8K target a render RTX Video SR cannot enlarge that far (720 lines for 8K) was found, then refused, though 600 lines were enlarged from 1080 | `smartSrVote` prefers the nearest height that is high enough | unit; not run at 5K-8K |
| "The picture is not an upscaled output" was also shown for renders that were found but cannot be restored; "the picture stays as it is" above the limit, though a 1440 signal is still enlarged to 4K | New texts | `extract.py --check` |
| A limit changed while running was lost when the graph was built again after a video memory recovery or a failed change of settings | `gd` gets it too | not tested |
| Paused, the status line kept the render found before the limit was lowered | Written when the paused frame is drawn again | not tested |
| `smart-hdr` read the height above the limit before lowering it | It reads it afterwards | `smart-hdr` limit |

Left as they are: a network stream that changes between PQ and HLG without a break keeps the
status line, or stays without smart SR, until the graph is built again; above the limit a few
dark scenes turn the status into "none found" until the next clear one; pixels repeated twice
can pass for a smooth 1080 render (one of five photos). `smartSrPixelArt` must not start at 2
for that: ten captures of real renders have at most 69 % of their steps at every second
column, but a smooth 1080 render with 1-pixel dithering has 99.8 %.

Played live in HDR10 with main 2.2.7 and these changes (4K output, quality 2): renders of 1080
lines (bilinear and aligned 2x) and 1440 lines (Lanczos-2) were recognised; the limit lowered
to 1080 and raised again took effect in the running graph. No errors in the log.

**Limits that stay.** Only rows are probed: a picture enlarged in width alone is reduced in height
as well. Native 4K text hides the render height of the game under it: in simulation one label on
3 of the 96 rows was enough at 720, 1080 and 1440 lines.

The sections below record the work on the 2.1.1 base (feature/smart-sr), where
`VEYRA_TEST_SMART_SR_HEIGHT` was the test switch.

## M1 (done, local only)

- `include/veyra/pipeline/SmartSr.h`: render extent helper and the test switch
  `VEYRA_TEST_SMART_SR_HEIGHT` (render height; unset keeps the existing path).
- `GraphDescription.h`: with the switch set, raw capture keeps same-size VSR.
- `EnhanceGraph.cpp`: same-size VSR (SDR only) reduces the source into the
  top-left render extent of `videoSrInput_` with the existing ScaleBlit, and
  `VideoSrBackend::evaluate` reads only that region (`Rect.W/H`).
- Verified with a 4K H.264 loop of the captured frame: log shows
  `[smart-sr] render=1920x1080 source=3840x2160`, VSR create/evaluate succeed.

Result: the path works, but the ScaleBlit reduction (2-tap box at 2x) throws
away the detail VSR needs. Output gradient 3.58 vs 4.95 for VSR from the exact
inverse. Measured on the 1080p input itself: exact inverse 7.71 / box 5.17.

## M1.5 exact reduction (done, local only)

- `SmartSr.h` `smartSrInverseAxis`: per axis, the pseudo-inverse rows of the
  pixel-centre bilinear upscale (U^T U is tridiagonal, one Thomas solve per
  phase). 28 taps over source samples centre-14 .. centre+13, one row per
  phase (render index mod q; 2x: q=1, 1.5x: q=2). `smartSrSelfCheck` recovers
  a synthetic render signal from its upscale and is logged at graph creation.
- `shaders/SmartSrReduce.hlsl`: one separable pass per dispatch and phase,
  taps in root constants (40 values), coded (sRGB) domain as the console scaled.
- `EnhanceGraph`: the encode blit stays 1:1; rows reduce into `smartSrMid_`
  (render width x source height, RGBA16F), columns into the VSR input's
  top-left render extent; VSR reads that rect.
- Run (4K H.264 loop of the captured frame, test height 1080): log
  `phases x=2:1 y=2:1 inverse error x=3.31e-04 y=3.31e-04`; output gradient
  4.941 / high-frequency 0.373% against 4.946 / 0.369% for VSR from the
  offline exact inverse; crops match visually (`res-probe/ab/game/compare-smartsr-m15.png`).
- Live GC573 capture (3840x2160 60 fps YUY2, Switch 2 menus, RTX 5070 Ti),
  same build and settings, from the per-second `[capture-timing]` /
  `[frame-rate]` log lines (median of 20 one-second P95 samples):

  | run | graph | GPU ready P95 | callback -> present return P95 | fps | VRAM |
  |---|---|---|---|---|---|
  | smart SR, test height 1080 | `sr=1`, render 1920x1080 | 5.15 ms | 6.82 ms | 60.00 (6021 frames) | 1520 MiB |
  | baseline, switch unset | `sr=0` | 0.30 ms | 1.86 ms | 60.00 | 740 MiB |

  Smart SR (reduction + VSR 1080p->4K + decode) costs about 4.9 ms GPU and
  780 MiB per stream here. Software timings are not scanout or optical latency.
  Live output was not screenshot-compared (still-frame quality is above).

## M2 render detection (done, local only)

- `VEYRA_TEST_SMART_SR_HEIGHT=auto` turns on detection (a number still fixes
  the height). The prototype's 2D tile projections (~13 GMAC per probe) were
  replaced by a row form validated first in `res-probe/m2_validate.py`: per
  probed row, reduce with the inverse taps, re-upscale bilinearly, sum the
  residual. Synthetic 9/9 heights, Switch 2 captures 13/13 at 1080p.
- `shaders/SmartSrProbeReduce.hlsl` (one dispatch per candidate phase, taps in
  root constants) and `SmartSrProbeResidual.hlsl` (one group per row) write a
  22 x 96 stats buffer every 30 frames, copied to the ring slot's readback
  buffer; `collectSmartSrProbe` reads it when the ring hands the slot out again
  (as FaceTracker does), so nothing waits on the GPU.
- `smartSrDecide` (SmartSr.h): knee/notch rules of the prototype. Only a
  spatial upscale is re-rendered; three equal verdicts change the render
  extent between frames (row pass sized for the widest, VSR rect per
  evaluate, no graph rebuild). Until then, and for native or reconstructed
  frames, the source passes through with a 1:1 copy and no VSR.
- Clips (10 s, 30 fps H.264), log lines ~3 s after graph creation:
  Switch 2 1080p frame -> `render 1920x1080 (knee x5.2 notch x3.3)`;
  synthetic 1440p bilinear -> `render 2560x1440 (knee x19.4 notch x12.9)`;
  native 4K -> `pass-through (knee x1.6 notch x1.0)`.
- Live GC573 4K60 YUY2, Switch 2 *Ocarina of Time* remake in play:
  `render 2560x1440 (knee x5.6 notch x3.8)` 1.3 s after capture start
  (offline detector on a frame of the same scene: 1440, x4.7 / x3.0); 60.00
  fps; GPU ready P95 ~12.6 ms, measured while the user's own Veyra 2.1.0 was
  also open, so it may include GPU contention. Probe cost not isolated.

## Video files (2026-12-27)

A file that was enlarged (720 lines to 4K, 360 to 1080) before or after a compression no longer
fits a scaler: on labelled clips the knee of `smartSrDecide` is lost from x264 crf 18 / x265 crf 20
on, except for captures at a high bitrate. Smart SR then copied the file unchanged. For files (`liveSource`
false) there are now two more ways to a height (`SmartSrFile.h`, setting `smartSrFile`):

- **Stated**: 360, 480, 540, 720, 900, 1080 or 1440 lines, as far as they are below the file's own.
  It belongs to this file (remembered for the last 40) and never goes on to the next one, where it
  would take detail away. The control is greyed out for a live source.
- **Left alone**: plain RTX Video SR, or the file as it is where it has the size of the output. Neither
  estimated nor compared with the scalers of a console.
- **Estimated** (default): `SmartSrDetail.hlsl` and `smartSrFileJudge`, for files of every size from
  321 lines up; below that there are too few windows to measure in. The heights it knows are fractions
  of the picture: 1/3, 5/12 and 1/2, so 720, 900, 1080 of 2160 and 360, 450, 540 of 1080.

Order: stated height, exact scaler fit, estimate, unchanged. The limit applies to the fit and the
estimate, not to a stated height. RTX Video SR enlarges four times at most in a pass: below a quarter of
the output a file takes two ("Two passes"), and a height those do not reach either is raised to the
lowest one they do (240 of a 720-line file: 270). Nothing above 5/6 of the file's own height is
reduced, and the page offers no such height for the file that is open. Live sources take none of it:
`smartSrFileSource_` is false, no extra buffer, no extra pass. HDR10 files are treated like HDR10 captures (PQ codes); HLG and
tone-mapped files stay as they were. Heights are of a 16:9 picture: other shapes keep their own
and are reduced by the same factor.

### What tells the height

Tried on 1843 labelled clips of 15 frames (29 public 4K excerpts, 1080-line game and broadcast
excerpts, two HDR10 captures, stills; enlarged with bilinear, bicubic or Lanczos from 480 to 1440
lines, most of the moving ones compressed at the low size first; x264 crf 18-33, x265 crf 8-35,
163 of them HDR10):

- The power above a height does not tell: compression noise and grain reach the finest
  frequencies in every file, and many real 4K shots are optically soft.
- The rhythm of the enlargement (`SmartSrKnots.hlsl`) is within 1-3 sigma after compression.
- What does: whether the fine part belongs to the edges. For each height the line is low-passed
  there, its edges are sharpened by pulling both sides to their extremes, and the share of the
  part above the height that the picture really has is measured by correlation. Noise is
  unrelated to it and drops out. Real detail gives 0.04-0.16 (hard edges up to 0.6), an enlargement 0-0.03.

A height counts when the share stays under 0.015 / 0.0175 / 0.015 / 0.015 above 720 / 900 / 1080 /
1440 lines, in rows and in columns. 1440 is never used as an estimate: too close to a real 4K
picture. Bars are left out. Four verdicts in a row for a lower height start it (the highest of them is
taken), two with finer detail end it, a file that
began with real detail and each return double what a new start needs, and it never goes down: a soft
scene changes nothing.

| clips | left as they are | reduced | no evidence |
|---|---|---|---|
| moving, real 4K | 225 | 23 | 2 |
| stills, real 4K (also softened, with grain) | 310 | 1 | 69 |
| moving, 480-1080 lines | 286 | 301 | 31 |
| stills, 480-1080 lines | 89 | 175 | 114 |
| moving, 1440 lines | 82 | 39 | 4 |

The 23 come from seven masters whose own detail ends lower (soft lens, shallow focus). What the
reduction costs them is under "Picture". The limits were chosen on the SDR clips of this set, the
HDR10 clips and most stills were not used for it. They lean to doing nothing: half of the enlarged
clips are left alone. A miss leaves the file as it was before, and the height can be stated by hand.

The table is for 4K files. A picture made for fewer lines uses them up to the last one more often: over
half its height real 1080p clips have a median share of 0.070, clips enlarged from 360, 480 and 540 lines
0.012, 0.013 and 0.021. So the limits widen to 0.015 / 0.020 / 0.025 / 0.025 at 1080 lines and below, in
between for the sizes between (`smartSrDetailLimit`). 777 moving clips of 15 frames, SDR, made like the ones above:

| file | clips | left as they are | reduced | no evidence |
|---|---|---|---|---|
| 1080, real | 165 | 157 | 8 | 0 |
| 1080, from 360 / 480 / 540 | 66 / 66 / 66 | 7 / 9 / 23 | 58 / 57 / 42 | 1 / 0 / 1 |
| 1080, from 720 | 66 | 43 | 23 | 0 |
| 1440, real | 75 | 65 | 10 | 0 |
| 1440, from 480 / 720 / 1080 | 25 / 25 / 25 | 5 / 9 / 17 | 19 / 16 / 8 | 1 / 0 / 0 |
| 720, real | 99 | 95 | 4 | 0 |
| 720, from 240 / 360 / 480 | 33 / 33 / 33 | 3 / 14 / 25 | 29 / 19 / 8 | 1 / 0 / 0 |

"Real" includes 33, 25 and 33 clips softened on purpose. The 22 real ones that are reduced come from six
masters with a soft lens or a shallow focus; reduced and enlarged again without SR, six of them lie more than 3 % further from
the master at the edges than the file does, 24 % at most. 720 in 1080 is mostly missed: too close.

Over cuts, three films of 20 shots of 2 s each, 960 frames: real 4K, never touched; drawn at 720 lines
and compressed once at 4K (x264 crf 20), 900 after 61 frames, 1080 from frame 451 on and then to the
end, no way back; the same at 5 Mbit/s, never reduced, a miss. The status line therefore does not
call an untouched file real 4K, it points to the stated height.

The shader and the C++ form of the measure agree on the software device (8832 windows, share
equal to five digits).

### Reduction

The inverse of a bilinear upscale (`smartSrInverseAxis`), whatever scaler was really used, then the
RTX Video SR. First tried was `recordLanczos2Reduce`: compared at
the small size it is within 0.2 dB of the inverse, but a smooth filter softens the edges once more,
and enlarged again the result was worse than the untouched file (VMAF -0.1 to -4.4 on 12 clips; the
inverse +3 to +14 on the same clips, without SR). The inverse also stayed ahead of the untouched file
at a wrong height (a 720-line clip taken for 540, 900 or 1080, or 3 % off).

- An estimated height keeps the result within the samples around it (flag 8 of `SmartSrReduce.hlsl`),
  which limits the edges when the estimate is wrong. A stated height is not limited.
- Compression moves the exact fit of a bilinear upscale towards Lanczos-2: of eight 720-line
  recordings (x264 crf 12 and 16) three were taken for sharp, with a knee of 2.7-4.1 (a real one: 12).
  For files a sharp fit below 6 counts as bilinear (`smartSrFileVerdict`); live sources keep the verdict as it is.
- Sizes are the nearest within 1 % that need at most 16 phases; without one, the size within 1.5 % that
  needs the fewest: 1920x792 for a 3840x1606 film at 1080, 2752x1440 for 4096x2160 at 1440. One dispatch
  per phase, below 90 a frame for the usual shapes; a side with no useful divisor (1366x768) still takes
  a few hundred.

### Two passes

360 lines shown in 4K or 5K are more than 4x away. One pass from 540 or 720 lines, as before, left most of
the gain behind. Now `finalVideoSr` runs RTX Video SR twice where the height is below a quarter of the
output (`smartSrFileTwice`): to 1080 lines (`smartSrFileFirst`: half of 4K, 3/8 of 5K, a quarter of 8K)
and from there to the output, both at the chosen quality and strength, the second one straight from the
codes the first one wrote. Exact fits and live sources keep to one pass.

The eight 360-line clips at 4K, change against plain RTX Video SR of the whole file (VMAF / NEG):

| stated 360 | 4K |
|---|---|
| one pass from 540 lines, with the console's restore | +2.7 / +2.9 |
| two passes, with the restore | +7.9 / +8.5 |
| two passes, without | +11.3 / +11.6 |
| the same by way of 1440 lines | +12.0 / +12.3 |

- For 5K the way over 1080 lines gave +11.0 / +11.4, over half the output +11.9 / +12.2 (six clips), at quality 19
  +9.5 / +10.1 and +9.5 / +10.0 (four clips), in half the time: 7.3 against 14.5 ms.
- One feature runs both passes. One of its own for the first took the same time.
- At 540 and 720 lines, where one pass reaches 4K, a second one gave +0.7 / +0.2 and +0.9 / +0.6 more, for 3.7 ms
  and more flicker. Those stay with one.

**No console restore on compressed files.** `SmartSrRestore.hlsl` keeps the strokes of a clean capture as
heavy as the console drew them and SR within the render pixels around. On compressed SDR files that costs detail.
Without it, all of one pass: 540 in 1080 +7.4 / +7.2 (with it +4.7 / +4.8), 720 in 1080 +5.5 / +5.6 (+3.2 / +3.5), 4K
files from 540 / 720 / 1080 lines +10.1 / +5.3 / +5.4 (+7.4 / +3.5 / +3.8), better on every one of 31 clips; drawn
pictures, game screens and text too. HDR10 needs it for its proxy and keeps it, exact fits keep it as well.

**In motion.** Fourteen frames in a row at 4K, the middle quarter, the mean step from frame to frame where the master
hardly moves (levels of 255): plain SR 1.91, two passes 2.18, with the restore 1.78 (four 360-line clips); one pass
from 540 lines 0.98 / 1.16 / 0.97, from 720 lines 1.15 / 1.15 / 0.68 (two clips each). A little more grain moves, by a
quarter of a level.

**An estimate stays limited** to the samples around it before two passes too. Without the limit it was 1.9 VMAF
better on the 360-line clips, but where the estimate is too high (540 for a heavily compressed 360) false
hairlines showed on skin and hair. Some remain with it; the stated height has the cleanest picture.

### Picture

VMAF (4K model / its NEG form, which gives nothing for mere sharpening) of one frame against the
picture before the first compression, change against the file shown as it is. All clips are compressed
after the enlargement, some at the low size as well.

| clips | number | plain 1:1 SR | estimated | stated |
|---|---|---|---|---|
| 480 lines (stated 540) | 10 | - | +1.6 / +1.7 | +5.5 / +5.4 |
| 540 lines | 10 | +0.7 / +0.6 | +1.2 / +1.3 | +8.2 / +7.8 |
| 720 lines | 10 | +1.1 / +1.3 | +2.8 / +3.3 | +5.5 / +6.2 |
| 1080 lines | 10 | +0.7 / +0.9 | +0.9 / +0.9 | +3.9 / +4.1 |
| 720-line game recordings | 8 | - | +10.1 / +12.4 | +8.8 / +10.8 (6) |
| real 4K that is reduced | 14 | +0.5 / +0.6 | +0.9 / +0.3 | - |

"estimated" is the default setting: the exact fit where there is one, otherwise the estimate, and
about half of the clips unchanged. A stated height was better than the file on all of the clips. Real 4K:
none worse by VMAF, by NEG from -0.8 to +1.7.

Files below 4K, the same measure in one frame per clip, change against plain RTX Video SR of the whole
file; "estimated" counts the clips it leaves alone as 0:

| clips | output | number | estimated | stated |
|---|---|---|---|---|
| 360 in 1080 | 4K | 8 | +8.5 / +9.1 | +11.3 / +11.6 |
| 480 in 1080 | 4K | 8 | - | +7.8 / +7.3 |
| 540 in 1080 | 4K | 8 | +2.5 / +2.7 | +7.4 / +7.2 |
| 720 in 1080 | 4K | 8 | +1.3 / +1.1 | +5.5 / +5.6 |
| 360 in 1080 | 5K, quality 19 | 4 | - | +9.5 / +10.1 |
| real 1080 and 720 taken for less | 5K | 6 | +4.8 / +3.5 | - |

No clip came out worse, the real ones included (lowest +2.4 / +0.0). The table before this one was measured with the
console's restore; without it the stated heights of 4K files gain 1.6 to 2.7 more ("Two passes").

The exact fit is wrong now and then on compressed files below 4K (a 1080-line one from 540 taken for 900,
three 720-line ones for 648). It comes before the estimate, which then has no effect.

HDR10, two captures, PSNR of the PQ codes: +0.4 dB for 540 lines stated as 720; a sharp 720-line
enlargement stated as 720 gives -0.7 dB, its edges come out steeper than in the source.

### Time

RTX 5070 Ti, median GPU time per frame of the SR stage, 3840x2160 to 3840x2160, one program on the
card, two runs within 0.05 ms:

| setting | ms |
|---|---|
| stated 720 | 3.2 |
| stated 1080 | 5.2 |
| estimated 1080, probes included | 5.4 |
| left as it is, probes included | 0.2-0.3, peak 1.1 |
| plain 1:1 RTX Video SR | 14.7-15.5 |

These are with the console's restore, about 1 ms of it at 4K.

| a 1080-line file | plain RTX Video SR | 540 lines | 360 lines |
|---|---|---|---|
| to 4K | 3.8 | 1.4 | 4.6-4.9, two passes |
| to 5K | 4.2 | 6.0, two passes | 5.1, two passes |
| to 5K at quality 19 | 6.1 | 8.0-8.6, two passes | 7.3-7.5, two passes |

4K output, other shapes, at 720 / 900 / 1080 / 1440: 3840x1606 1.8 / 3.1 / 3.7 / 5.5 ms, 4096x2160
2.7 / 3.9 / 5.0 / 9.5 ms. At 540: 4.2 ms (two passes) and 1.6 ms.

### At the real size (2026-12-28)

VMAF overstates what the eye gets. Looked at 1:1 on a 4K output and in a window:

- Heavily compressed film, 360 lines enlarged to 1080: file, plain SR and the restored picture look
  nearly the same, in spite of +8 to +11 VMAF.
- Drawn film at an ordinary bitrate, 360 lines enlarged to 1080: outlines are thinner and cleaner, painted
  backgrounds crisper. Stated 360 lines shows more than the estimate. In dark, heavily compressed
  areas stated 360 also draws fine dark strokes hardly present in the file.
- Estimates for six drawn clips of 165 frames, all truly 360: 540, 540, 450, 450, 450, and one undecided.

Not checked: two passes to 8K; HDR10 in two passes only for running, not for its picture; real 4K game
recordings (no openly licensed one at hand; rendered films stand in), interlaced 4K, HLG files.

## Open points

- Dynamic-resolution games change their render height from scene to scene; the
  three-probe streak (~1.5 s at 60 fps) followed settled changes only (since
  2026-12-19 `SmartSrMovingVotes` follows the others).
- HLG and scRGB sources, HDR shown on an SDR display (tone-mapped at ingest),
  high bitrate / streaming without native nvngx_vsr 1.8.3.0, deblur (1:1 only),
  DLSS SR and FSR are not covered; neither are exports and still images.
- Not measured: the probe's GPU cost alone; live SDR GC573 capture on main (the
  2.1.1-based build was measured live).

Build: reduced local configuration, see `deps/build-veyra.cmd` outside this
repo (MSVC 14.44, Qt 6.8.3, vcpkg FFmpeg 9.0.1, DLSS SDK 310.7, NVOF 5.0.7).
