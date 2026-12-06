# NVENC export keyframe review and repair

Users are required to first review the third-party diagnosis and then repair it, and not blindly modify it. branch`codex/nvenc-export-keyframes-20261103`, baseline`edad6e9`; Inherit RTX30 VFG test compatibility and full-screen progress bar repair, not compatible with main and push/release. No changes to user configuration, drivers, SDK, runtime libraries, models or real-time recording.

## Evidence before modification

current`NvencD3D12Encoder`After obtaining the complete configuration from the P4 low-latency preset, only the GOP is 120, IPPP, lookahead is turned off, and the IDR cycle of the codec is not synchronously covered.`VideoExportJob`Directly write the key of the encoder callback`AV_PKT_FLAG_KEY`, the code stream is not parsed. The recording path also has an explicit IDR period, which is not the object of this modification.

Real RTX5070 production`veyra_export_probe`Export 640×360, 30fps, 270 frames (9 seconds), all effects turned off:

| Export | MP4 stss (starting from 1) | Number of IDRs | other |
|---|---|---|---|
| H.264 | [1] | 1 | 269 non-IDR slices |
| HEVC | [1] | 1 | 2 CRA, 267 TRAIL_R |

Return receipt/original document:`E:/项目/Veyra/reports/nvenc-export-keyframes-20261103/before.json`, `E:/项目/Veyra/tests/nvenc-export-keyframes-20261103/before-{h264,hevc}.mp4`. This supports the defect mechanism, but is not an independent verification of the user's share of the original video.

## review of recommendations

- SDK13.0 header file description:`idrPeriod`When it is 0, it follows the GOP by default; however, the configuration obtained by calling GetPreset cannot be regarded as an all-zero configuration and must override the inherited period. Fix logging preset and final cycles.
- Explicitly set for the current codec`idrPeriod=gopLength`;Maintain the original 120-frame GOP, encoding quality, bit rate, D3D12 slot/fence, HDR configuration and timing. Don’t say that 120 frames is 2 seconds at any frame rate: 30fps is 4 seconds, and 60fps is 2 seconds.
- **Do not use the I-frame full standard key frame guarantee. ** H.264 non-IDR I do not clear the DPB and cannot unconditionally promise random access; NVENC of FFmpeg n8.0 also only sets KEY for IDR, and I only sets the picture type. This fix produces true period IDRs and maintains strict labeling without falsifying indexes.
- No commitment to being ordinary`ffmpeg -c copy`Historical files must be repaired: re-encapsulation may use source key frame markers, and non-IDRs cannot be turned into IDRs out of thin air; old videos need to be independently checked for code streams and re-indexing plans.
- Not only use ffprobe flags to prove the repair: check MP4 original stss, actual AnnexB NAL type, production export frame number, timestamp, full decoding and middle/end random jump pixel consistency; cover H.264/HEVC, MP4/MKV, 30/60fps and code rate mode. HDR additional verification HEVC Main10.

Main basis (only check primary sources, do not copy third-party implementation):

- [NVENC13.0.19 header file](https://github.com/FFmpeg/nv-codec-headers/blob/n13.0.19.0/include/ffnvcodec/nvEncodeAPI.h): IDR cycle, I/IDR semantics.
- [FFmpeg n8.0 NVENC](https://github.com/FFmpeg/FFmpeg/blob/n8.0/libavcodec/nvenc.c): Codec cycle and output key frame determination.

## Execution and final verification

Actual log confirms H.264/HEVC`presetIdrPeriod=4294967295`(infinite), finally explicitly set to 120. The product modification adds 9 lines (5 lines of comments, 4 lines of parameters and logs), and does not expand the I-frame key frame determination. ordinary`ffmpeg -c copy`According to actual measurements, stss is still [1] after re-encapsulating two old MP4s, which cannot be used as a reliable remedy in this case; see remux.json.

Build command:`python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-nvenc-export-keyframes-20261103 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.2-test --jobs 2 veyra_export_probe veyra_qml_ui`. Before the modification, the probe was built in 3.1 seconds; after the modification, the probe and the main program exited 0 in 6.5 seconds, and the receipt was logs/codex-nvenc-export-keyframes-20261103/build-20261103-030555/receipt.json. The log timestamp is UTC, and the client’s current day is 2026-11-03.

Acceptance command entry:`python -X utf8 -B scripts/acceptance/verify-export-keyframes.py --probe <exe> --runtime-dir <read-only DLL directory> --shader-dir <shaders directory> --output-root <new evidence directory>`;Default 14 groups, available`--cases`Scale down and retest. Call the real VideoExportJob without creating a separate encoder; native FFmpeg/ffprobe 8.1.1, the sub-process upper limit is 240 seconds, TEMP and all products are in the test directory.

- The new acceptance script failed to run H.264/HEVC MP4 on the saved probe before modification: key=[0], stss=[1]. Old code failure evidence remains in matrix-old/RESULTS.json.
- After repair, all 12 groups of SDR passed: two codecs × two containers × eight groups of 30/60fps CQ, plus two codecs × CBR/VBR four groups of 30fps MP4. 270 frames each, no PTS/DTS rearrangement; key number 0/120/240, MP4 original stss=[1,121,241]; code stream has 3 real IDRs, HEVC has no CRA. Complete decoding of 270 frames; the input jump pixel hash of frame 150/255 is the same as decoding from the beginning, and the index positioning does fall on frame 120/240, without stealing decoding from the first frame.
- Both sets of HDR10 HEVC Main10 MP4/MKV pass the same inspection and output yuv420p10le/PQ. The first time I synthesized HDR material, because libx265 did not write transfer/primaries, it was actually only 10-bit material without HDR declared, and two HDR assertions failed. Only the explicit x265 VUI of the test material was corrected and a new input metadata a priori check was added. The two HDR use cases were retested and passed; the product color logic was not modified and the original failure directory was retained.
- The final 14 passing use cases totaled 3780 frames, 28 indexes and consistent pixel jumps. This machine's RTX5070, 640×360 synthetic samples do not replace the user's original film or other GPU actual measurements.

The results are located in tests/nvenc-export-keyframes-20261103: matrix-fixed/RESULTS.json (12 passed, 2 material failed), matrix-hdr-fixed/RESULTS.json (correct HDR two passed), matrix-old/RESULTS.json (old code failed two expected). Total receipt reports/nvenc-export-keyframes-20261103/FINAL.json, retaining all commands/return values and failures.

Local coverage package: test-packages/codex-nvenc-export-keyframes-20261103/Veyra-2.1.2-export-keyframes-update.zip, with new EXE, inherited full-screen repair and previous RTX30 VFG experimental entrance, corresponding GPL source code differences. The boundaries of 30 real cards that have not been verified are maintained, no new SDK/DLL/models are added, and the official archive is not changed. After exiting the software, overwrite the 2.1.2 NVIDIA version EXE directory. See the FINAL receipt for space, summary and source code patch replayability verification. Not merged with main, not pushed/released.
