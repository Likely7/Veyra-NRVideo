# Fixed ledger after Veyra 1.4.3

Date: 2026-09-21
Scope: public label `v1.4.3` (`3b4570e`), go to the current branch
`codex/fg-stability-20260921` of `0de0a1d`, and separately mark the uncommitted content in the workspace.

This document is a project ledger, not new release notes. It takes the repairs that really go into the product and only uses them
Separate changes in diagnostics, experiments that have been withdrawn, and questions that remain unresolved. The latest version of official GitHub is still
1.4.3; 1.4.4 currently only has local beta packages.

## in conclusion

1.The main work that has been completed and retained after 4.3 focuses on capturing color/HDR, subtitles and full-screen operations,
Output frame limiting, NR time domain anti-flicker, setup and interface regression, and frame generation diagnostics. The frame generation module is not
"Repaired until all loads are stable and full 4X/6X": true 1080p→4K super resolution when adding NR, DLSS 4X/6X
There are still long gaps, and XeSS 4X's heavy load continuity is worse than 1.4.3; both conclusions are based on actual measurements.
The core functionality of RTX Video HDR and the FSR4.1 rollback decision belong to an earlier stage; there is no rollback during this time.
The introduction of FSR4.1 did not rewrite the core algorithm of RTX Video HDR. The new ones are the capture card color contract and
Elgato private metadata path.

## Fixes have entered the current product branch

| scope | Main changes | status and boundaries | code/evidence |
| --- | --- | --- | --- |
| capture color | capture card adds input color space selection: automatic, PQ, HLG, Rec.709; adds automatic/limited/full range; saves by device path, compatible with old configurations; manual HDR coverage is only allowed for P010/P016; fixes the color wheel crossing the red hue zero point and partition response holes | Unit, GPU and UI contracts approved; real devices still need to be retested by model | `275f561`; `RELEASE_NOTES_1.4.4.md` |
| Elgato 4K60 Pro MK.2 | Read the driver's private HDR InfoFrame, turn off the in-card HDR→SDR mapping when native HDR is used; restore the original readable state when stopping capture; record the diagnosis when it fails, and do not change the global color formula | Only for MK.2 + P010; the code/simulation contract is passed, but the card is not received on the machine for final acceptance of the actual card. | `be3e2e6`; `ELGATO_MK2_HDR_PLAN_2026-09-20.md` |
| capture timeline | Filters "sticky" driver discontinuity flags for native uncompressed frames, but requires continuous timestamps and arrival cadence; orphan flags, compressed input, and true breakpoints are still retained | This solves a proven history reset issue and does not guarantee that drive time metadata will always be correct. | `ed00218`; `CAPTURE_STICKY_DISCONTINUITY_2026-09-20.md` |
| output rhythm | Added three types of output frame limiting: off/follow monitor/custom FPS; the final default is off; frame limiting only selects rendering candidates and does not change the media clock, frame generation ratio or source input | XeSS/FSR is held by the provider. The exchange chain is currently clearly displayed as "independent output frame limiting is not supported" and will not secretly lower the input frame rate. | `6404eda`, `dcf1d9e`, `dd69e1f`; `CORRECTIVE_AUDIT_2026-09-21.md` |
| Subtitles and full screen | The font size of subtitles is retained by default, and double lines are no longer automatically reduced; the number of lines/adaptation options can be saved; the full screen lock button and shortcut keys, the control bar will not pop up when the mouse is locked, and Esc/F11 can still exit | Text layout regression passed; bitmap subtitles retain original geometry; HDR floating window color issue not claimed to be resolved | `6404eda`, `dd69e1f` |
| Settings and NR page | The enhancement page is changed to a sequential layout, and the misalignment/blank block/scrolling redrawing problems after adding new controls are fixed; the "NR enhancement" terminology is restored; the existing three real model files of 0/1/2 are retained | 003/033 is only used as parameter mapping and reference, not a new model ID; fast scrolling, real multi-screen is still not a comprehensive visual acceptance | `dd69e1f`, `dcf1d9e`; `CORRECTIVE_AUDIT_2026-09-21.md` |
| NR time domain anti-flicker | Added time-domain residual stabilization that is turned off by default: dual history textures, optical flow reprojection, neighborhood consistency, protection zone/feathering, invalid time and lens cut reset; retain HDR signed components; reuse GPU neighborhood work to reduce duplication overhead | Synthetic GPU/fingerprint regression passed; natural sample stable source residual fluctuation dropped by about 71–76%; not independent input denoising, fast game ghosting/subjective image quality not fully accepted | `6404eda`, `ab7979c`; `NR_QUALITY_PERFORMANCE_ACCEPTANCE_2026-09-21.md` |
| NR default | Added save/overwrite, apply, and delete nameable presets; the presets only cover the NR model, residual, culling area, and time domain switches, and do not touch SR/FG/color/audio/capture | Default/UI regression passed | `73795ef`; `NR_FG_FOLLOWUP_ACCEPTANCE_2026-09-21.md` |
| frame generation switch and history | Remove the implicit gate of automatically suppressing/resume XeSS when media is late during file playback; retain the user-selected magnification and bounded preview skip; correct the rendering rhythm calculation when capture is not synchronized | This is a fix to cancel the "software secret downshift", which does not mean that XeSS under heavy load has stabilized; the true SR continuity under heavy load is still an open issue | `dd69e1f`; `CORRECTIVE_AUDIT_2026-09-21.md` |
| Statistics and Diagnostics | Present entry/return separate sampling, with decode/process/ready/queue/PTS lineage; avoid counting expired sampling or Present waiting repeatedly as GPU calculation; supplement FG/XeSS timeline, fence, deadline and provider output diagnostics | This data is for attribution purposes, not screen-to-eye latency, nor performance improvements per se | `f029707` and subsequent diagnostic submission;`NR_FG_FOLLOWUP_ACCEPTANCE_2026-09-21.md` |

## Delivery and testing level fixes

- Fixed the packaging error of FFmpeg/dav1d DLL in the early manual 1.4.4 beta package and reworked it
  Portable package startup, dependency isolation, manifest size/SHA-256 and disabling file scanning.
- The latest retained local packages are:
  `E:/项目/Veyra/test-packages/1.4.4beta-20260921-nr-followup/`, ZIP SHA-256
  for `A035A8C1956E1C539D39FEC917A273692A685B0A2184A026196700268B453ACB`, 
  Corresponding source code checkpoint `f029707`. Subsequent XeSS/Scheduling diagnostics are not repackaged into this ZIP;
  This is a local beta, not a GitHub release.
- The latest package of portable smoke 7/7, backend switching/failure fallback, UI contract, subtitles, time domain shader
  And the hash check for 124 payloads passed. The passing result of RTX 5070 cannot replace the 30/40 series, real
  Delayed acceptance of GC551/GC573, second monitor or physical screen.

## Used only for diagnosis or research, not considered "repaired"

These commits add evidence and analytical capabilities without disguising the results as product performance fixes:

- XeSS Source PTS → `frameRenderTime` Candidate entry for, only consists of
  `VEYRA_TEST_XESS_SOURCE_TIMING=1` Enabled, off by default; heavy load source throughput has improved, but there is still
  Short and long bursts, not yet passed uniform 4X and image correspondence acceptance.
- XeSS provider fence/deadline read-only tracing is used to distinguish between resource not ready, deadline waiting and
  Rendered internally by the SDK; it cannot be used to remove the fence or claim to have found the unique root cause.
- Magpie experimental is fixedly submitted for source code review, and the presenter owner, XeLL, and timestamp are recorded
  and swap chain boundaries; no Magpie binaries or runtime libraries are copied.
- 1.4.3 Identical matrix with the current version: native input DLSS is approximately equivalent, true SR DLSS 4X/6X
  Still failing even cadence; true SR XeSS 4X current source continuity is lower than 1.4.3, but older versions pass frequently
  suppress/resume steals the frame generation, and cannot regard the higher source rate of the older version as a success.

## Tried and withdrawn, do not repeat in the future

There are A/B counter-proofs in the following directions, which may damage the product contract, and have been deleted from the current plan; the original data remains in
`FG_EXPERIMENT_INDEX_2026-09-21.md` And in the corresponding experiment record:

- Same-group GPU cost estimator, remove Present screen clearing, optical flow history copy, native optical flow size direct transmission to DLSSG;
- Increase graphics queue priority, XeSS only retains a set of pending source frames, NVOF overlaps with Video SR;
- Global cancellation of DLSS admission, unconditional admission of late arrivals, fixed waiting and blind addition of queues;
- Simple CPU/presenter thread splitting, owner splitting, output-by-output release and not supported by new evidence
  `FG(B)`/`Enhance(C)` Parallel overlap.

Two other items were briefly added and later explicitly withdrawn:

- Use accepted Present interval as XeSS `frameRenderTime`: This interval is mixed with provider waits,
  Passed 0 when restored to unknown;
- capture sets a fixed 2-second timeout for the transaction to wait for the first frame: the slow device will be misjudged as an error, withdrawn, and retained.
  Original recovery path.

## It is still unresolved

1. True 1080p→4K super resolution + DLSS 4X/6X uniform rendering and long gaps in NR.
2. XeSS 4X continuity, power consumption fluctuations and what users call a jelly look at true SR + NR.
3. Independent input denoising; time domain anti-flicker is not equal to source picture denoising.
4. The final output frame limit of the XeSS/FSR provider switch chain.
5. Dolby Vision P5/RPU rebuild (on hold at user discretion).
6. GC551/GC573, Elgato real card and multi-monitor physical acceptance, and input-to-photon latency.
7. The NVIDIA FSR4.1 experiment still remains in rollback, and there is no reconnection during this period.

## Current Git status

The product code baseline on the current branch is still the commit mentioned above; the workspace also has a set of uncommitted experimental cleanups:
Delete the failed global admission A/B, Video SR overlap environment entry and overload-baseline
Test options and update experimental indexes and running plans simultaneously. They have not yet entered the beta package, have not been merged into main,
Not pushed or published yet. Do not treat workspace uncommits as published fixes.

## commit range index

Product code fix commits:`275f561`, `be3e2e6`, `ed00218`, `6404eda`, `73795ef`, 
`dcf1d9e`, `dd69e1f`, `ab7979c`, `f029707`. 

Release/packaging/regression record submission:`05998da`, `7618072`, `c84eb72`, `8285153`, 
`8bc4c0b`, `8006d21`, `8e25f6a`, `e71d715`. 

Frame generation diagnostics, experiment boundaries, and protocol submission:`d2ae8ee`, `0143baf`, `f049a13`, `d76577d`, 
`512de1c`, `a0e39ea`, `53490a6`, `38f00da`, `d5e7ed2`, `b69d22c`, 
`4eff0e8`, `0de0a1d`. Only those commits explicitly marked as product fixes make it into the "Entered" box above
Current product branches" list, the rest are evidence or withdrawn experiments.

## evidence entrance

- [1.4.3 Official version description](../releases/RELEASE_NOTES_1.4.3.md)
- [1.4.4beta description](../releases/RELEASE_NOTES_1.4.4.md)
- [NR/FG Local Acceptance](NR_FG_FOLLOWUP_ACCEPTANCE_2026-09-21.md)
- [frame generation experiment index](FG_EXPERIMENT_INDEX_2026-09-21.md)
- [Magpie Scheduling Source Code Review](MAGPIE_SCHEDULING_SOURCE_AUDIT_2026-09-21.md)
- [Current status](../../CURRENT_STATUS.md)
