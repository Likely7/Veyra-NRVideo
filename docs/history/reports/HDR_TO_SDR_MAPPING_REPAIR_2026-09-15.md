# HDR→SDR hue and gamut mapping repair

Pre-commit aa40381; follow codex/user-issues-repair-20260915 local repair branch. The user is authorized to modify HDR→SDR without publishing or changing the system HDR. Native HDR, SDR code value preservation, NR HDR proxy/base reduction contract preservation.

## evidence and design

Old YuvToLinearRgb: Use 1000 nit peak shoulder for all inputs; first truncate the negative components after conversion to BT.709, then compress according to brightness and saturate channel by channel. This changes the original brightness and hue of wide gamut colors. The native PQ/HLG value round trip has been passed before, and the problem of converting to SDR cannot be expanded into all HDR path errors.

Using the PQ domain Hermite shoulder of the public BT.2390 EETF, the target ideal black is 0, and the SDR peak is 203 nits; the output is linear709 relative to the target peak, and the output has been encoded only once to sRGB. If the source peak value is the same as the target peak value, no compression will occur; darker material will not be pulled to full white. 203 is a clear mapping reference for the software. It does not measure the brightness of the user's display, nor does it guarantee that HDR diffuse white is mapped to SDR full white.

Peak priority is valid MaxCLL (0 is considered unknown, MaxFALL cannot be greater than MaxCLL); secondly, the valid master shows the peak value (only marked as fallback, and cannot be called actual content measurement); and then the explicit 1000 nits assumption is used. Out of range/NaN rejection, valid peaks lower than 203 are treated as 203 to prevent amplification. HLG maintains the existing 1000 nit reference OOTF without changing the HLG display definition with PQ static tags. The first HDR frame of each picture locks the peak value and does not follow the frame-by-frame brightness; dynamic peak scanning and dynamic metadata are not included in this round.

The color gamut mapping retains the signed linear709 component and compresses it to the same brightness gray axis with the same chromaticity magnification; the continuous shoulder starts at 90% of the target color gamut boundary, and the internal colors do not move. The three RGB channels are not cropped independently, and the linear RGB chromaticity direction and mapped Y are retained. The hue direction here is defined by linear RGB geometry and does not claim perfect isochromatic hue in perceptual space.

Reference: PQ normalization, knee and Hermite formulas in ITU-R BT.2390-3 §5, https://www.itu.int/dms_pub/itu-r/opb/rep/R-REP-BT.2390-3-2017-PDF-E.pdf. BT.2390-6 PDF reading timed out, no one pretended to read it; no third-party project source code was copied.

## Implementation Checklist

- FramePacket/ColorMetadata/MediaFileSource: Pass and read frame/stream static brightness metadata, record the source; HdrToneMap.h independently determines the effective peak value and fallback.
- EnhanceGraph: Lock the selection value for each graph, expand the YUV shader constant from 8 to 12, record the mapping route and peak source; end the clearing.
- HdrToSdr.hlsli/YuvToLinearRgb: Replaces the old shoulder and channel-by-channel cropping, shares the existing GPU pass, and does not add CPU readback/frame waiting/extra processing loops.
- VeyraShaders.cmake: Added include dependency to prevent incremental builds from using old shaders.
- HdrToneMapGpuCases: The standard reference is represented by an independent Bezier/de Casteljau to avoid duplicating the production Hermite expansion unchanged into a test. Covers PQ/HLG, limited/full range, 203/400/1000/4000/10000 peak, grayscale/high saturation color, as well as Y maintenance, chroma direction, limited range, and monotonicity.
- HdrColorTests: Keep native HDR, SDR and capture format checks, replacing old tone mapping expectations; file soft/hardware decoding and real enhancement continue to return.

## acceptance plan

Build→Independent GPU color/native HDR regression→Real metadata file software hardware decoding comparison→HDR to SDR under NR/SR/FG→Complete delivery. A single test shall not exceed 300 seconds. The reason for recording failure is that the user screen/original problem movie is not provided, and the subjective acceptance of all materials is not declared with a synthetic signal. Final results will be recorded later.

## Color and file verification performed

`scripts/run-short-test.ps1 -Exe out/build/audio-continuity-repair-20260915/veyra_hdr_color_tests.exe -Arguments @('out/hdr-audio-fixtures/pq-static-2000-20260915.mp4','2000') -TimeoutSeconds 150 -LogPrefix logs/hdr-tonemap-file-c-20260915` exit0. Including 20 sets of newly mapped GPU color blocks, metadata validity/inheritance, same-image reset stability, original 16 sets of native HDR round trip and its real rendering buffer, SDR/capture format/old HDR output combination; all passed.

The local synthesis PQ/HEVC fixture is 1280×720, 30 frames, content peak value MaxCLL=2000, MaxFALL=400, master display peak value 4000, using FFmpeg/libx265 independent encoding, command output `logs/hdr-tonemap-fixture-20260915.log`. Software/hardware decoding both read and select 2000, and the entire frame without enhanced RGB8 output has a maximum difference of 0 code values; not just the file can be opened.

Run 6 groups of real enhancements on the same file: soft/hardware decoding, each doing NR, SR→NR→FG, NR→SR→FG; each group has NR Evaluate=12, the last four groups have SR=12 and generated=11, and the logs all pass1. NGX Init/CreateFeature returns 0x1 Success, see the same log for NVOF execution. The test also includes 4K working output, which is not equal to the measured performance of 4070/all hardware.

Failure record: When expanding the constant for the first time, the descriptor slot parameter of ComputePass was mistakenly changed from 8 to 12. The actual root constant was still 8. The GPU test detection converted to SDR black output and exit1 (`hdr-tonemap-colors-a`). After correction to 8 descriptor slots and 12 root constants`hdr-tonemap-colors-b`And the final file-c test passed without changing the test threshold to cover up the black image. build-c/build-d LNK1104 due to user reopening Veyra locking the EXE, independent test target has been built, cannot mark these whole package builds as successful; wait for re-linking after closing. The old diagnostic media_probe synchronously expands the root constant to 12 to avoid ABI mismatch when using the new shader.

## known boundaries

It is impossible to know the true content peak when static metadata is wrong or missing; still explicitly falls back to 1000 rather than claiming to have measured it, and highlights beyond the selected peak will go to the output white point. There is no frame-by-frame dynamic luminance scanning, HDR10+/DV dynamic metadata, monitor metering or feedback back to the original film. What this round solves is the lack of metadata in fixed mapping and certain limitations of channel-by-channel cropping. It does not claim that HDR→SDR can preserve the entire brightness/color gamut of HDR without loss.

## Current resumable status

The maximum linear Y error of 20 new mapping groups is 0.000526118, and the chroma direction error is 0.000390535; 16 groups of native HDR round-trips maintain passability, and the actual rendering buffer is consistent. The Veyra PID11576 restarted by the user at 18:49 continues to play capture2 capture, and the standard EXE is locked and is not forced to close.

To continue independent verification, use the actual link command given by Ninja, and only replace the output EXE/LIB/PDB name with veyra-hdr-tonemap.`out/hdr-tonemap-link-alternate.cmd` Successful; all the latest application objects and libraries are linked normally, and no running components are copied or replaced. independent candidate `out/build/audio-continuity-repair-20260915/veyra-hdr-tonemap.exe` SHA256 `07FF8C78BB20724DE16EF4302AC56CF3E1267B7562C66F4C56B1774EDA68CE99`, separate entrance `out/start-hdr-tonemap-candidate.cmd`. The common entry points still point to veyra.exe which has not been finally replaced. media_probe synchronizes ABI after `out/hdr-tonemap-build-probe.cmd` The build passed and the historical probe was not run this round.

overall gate command `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/audio-continuity-repair-20260915 -PlayerExe out/build/audio-continuity-repair-20260915/veyra-hdr-tonemap.exe` **fail**,`logs/delivery/4579d1c0b0e3407d84b0f74c8fdf11ee/result.json`. The actual NR/NVOF and native 4K front items pass, but the player-sync time difference is P95=80.15ms, which exceeds 50ms, processed43FPS, generated1. Another Veyra running capture at the same time may compete for the GPU; this is only a factor to be ruled out and cannot be attributed without independent re-testing. The subsequent gate items are not run and the all-inclusive acceptance is not passed.

Next step: After receiving the user's reply to stop the existing capture, build the replacement veyra.exe normally and rerun the delivery when there is no parallel capture; if it still fails, compare the SDR branch timing and running load to reposition. The current color special item has been passed, the performance acceptance of the whole package and the replacement of common entrances have not been completed and will not be released.

### Subsequent standard candidate replacement completed

Users later reported that frame generation was limited but showing 180fps; Veyra had exited when checked. After retaining the HDR fix and correcting the main frame rate display caliber, the standard build `logs/fg-rate-display-build-20260915.log` exit0, complete delivery `logs/delivery/6bade0b84d8449d89198cffa37453a2d/result.json` PASS. There is no parallel user capture this time, and the previous player-sync failure did not occur again; a single pass does not constitute parallel load causality proof.

Common entrance `out/start-user-issues-candidate.cmd` Pointed to standard veyra.exe with all HDR changes for this round, SHA256 `888BC5E1ED098AD1E3A4C0188D58100452E31364DF45826267FAADB9C01C24E6`. The color special evidence continues to use this file file-c (the color algorithm has not been changed since then), and the full verification has been completed; the expiration of capture 3X after generation is a new unclosed loop problem, see FG_OUTPUT_RATE_AUDIT. Not published.
