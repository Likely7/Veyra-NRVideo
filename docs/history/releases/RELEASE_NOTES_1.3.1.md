# Veyra 1.3.1beta test package instructions (isolated branch build, not released)

**This is a beta package for users to test on actual machines, not an official release. ** Build source: branch
`codex/framegen-fsr-dolby-20260916`(2026-09-16 Merged into main, merge `24e7de7`; Release not pushed, not created).

## frame generation

- **DLSS 6X (50 series)**: Capability drives the magnification, and the UI only provides the upper limit that the GPU really supports (Ada=2X, Blackwell to 6X);
  Requests that exceed the upper limit are explicitly rejected and prompted, and the entire frame generation is no longer turned off. Measured 6X: 445 real frames / 2215 generated frames.
- **XeSS MFG unlocking (2X/3X/4X)**: transplant OptiScaler five byte patches, in-process modification, item-by-item verification, and exit rollback.
  Measured 4X: 563 real / 1677 generated, exited `rolled back 5/5`. 
- **XeSS rhythm correction (the focus of this article)**: When >2X, the provider pushes the generated frames of a burst back to back, and the look and feel is "squeezed + empty".
  Now hand off the intermediate frames to the provider's own scheduler. 4K/30fps material 4X measured same as burst inner spacing
  mean≈8.30ms (target 8.33ms, min 8.19 / max 8.39),`refused=0`. 
- **Fix XeSS 2X silent failure**: Previously, selecting 2X would fail due to "no need to unlock", and the entire XeSS session would return to native rendering.
  (Equal to no frame generation). Now 2X takes the Intel native path, with a measured 280 real/276 generated.
- **AMD FSR frame generation (2X, vendor independent)**: New `--fg-fsr` And the setting item "AMD FSR frame generation · 2X".
  Measured 1080p 226/222, 4K 559/555; generated frames verified at midpoint in time (square center 1041.5 vs theoretical 1040).
- **40 Series DLSS MFG Unlock**: Porting MFGAdaUnlock-RenoDx (MIT): Comparison of two architectures + PTX midpoint correction
  + 8 kernel descriptor redirections, all within the process; only effective in Ada (deviceId 0x2680-0x28FF),
  **50 series does not enter this code at all** (actually measured 6X is not affected).

## super resolution

- **AMD FSR super resolution (3.1.x)**: The new SR gear in the picture "AMD FSR super resolution · 3.1.x (N card available)",
  Supports non-NVIDIA shapes (AMD optical flow + FSR super resolution). Actual measurement: 205-226 dispatch 0 failures;
  Same-frame 4K comparison average absolute difference 0.31/255 (content correct).
  **Note**: It is slightly softer than pass-through scaling on this clip (gradient energy ratio 0.888) and does not claim to be sharper.

## Audio

- **Dolby/DTS bit stream decoding details**: When the capture card sends Dolby Atmos / Dolby Audio / DTS bit stream, it is decoded back to PCM.
  Integrate existing 5.1 pipelines (AC-3/E-AC-3/TrueHD/DTS/DTS-HD with IEC 61937 decoding).
  Locally verified 6-channel and amplitude mapping with real AC-3/E-AC-3 bitstream.
- **Manual selection of capture audio** (user requirement): Added "capture audio (change requires reconnection)" in the capture panel:
  Auto/force linear PCM/bitstream priority.

## other

- The capture card window title is fixed (the connection string is no longer displayed as the file name).
- Tool layer watchdog and memory gate: prevent the verification layer from hanging and exploding the machine memory.

## Test focus (by graphics card)

| graphics card | Suggested test items |
| --- | --- |
| RTX 50 | DLSS 6X, FSR frame generation 2X, FSR super resolution |
| RTX 40 | DLSS MFG unlocks 3X/4X (the focus of this article), XeSS 4X rhythm, and the entire FSR series |
| RTX 30 | FSR frame generation 2X (not verified on 30 series actual machines), FSR super resolution, NR compatible options |
| arbitrary | Dolby/DTS bit stream capture (requires a capture device that supports bit stream + PS5 with Dolby output) |

Department 40 acceptance command and expectation log:

```powershell
.\Veyra.exe --fg-multiplier 4 --smoke-seconds 15 <Video>
# Expect: [ada-mfg] ... unlock applied=1 gates=2 descriptors=8 kernel=1
#       [graph] FG capability available=true multiFrameMax=5
```

## known boundaries

- The upper limit of FSR frame generation is 2X (the 3.1.x provider only generates one real frame per real frame), and the UI only gives 2X.
- FSR super resolution: Not enabled under HDR output; the optical flow resolution must be consistent with the source, otherwise it will return to pass-through.
- Dolby: The native capture card does not provide bit stream, and the bit stream branch needs to be accepted on a device with Dolby output + bit stream support;
  TrueHD/DTS-HD only verifies that the codec exists, not the actual footage.
- The unlocking behavior of 40 series has not been verified on this machine (this machine only has 50 series); Ada lacks hardware flip metering. Whether it freezes needs to be determined by the actual machine.
- XeSS 4X has not migrated the upstream timestamp/deadline layer; if it is still uneven, that is the next layer of work.

## Package contents

- `Veyra.exe`, FFmpeg runtime library, VC runtime library,`shaders/`
- `runtime/experimental/`(NVIDIA components),`runtime_local/intel/experimental/` (XeSS), 
  `runtime_local/amd/fidelityfx/`(AMD FidelityFX SDK 2.3.0, MIT, AMD Signature)
- Licenses, third-party notices,`release-runtime-manifest.json`
