# 2026-09-16 Multi-vendor export encoder + adjustable code rate (isolated branch)

User instruction: "Can you change the encoding? Make everything support export? And add a function that can adjust the code rate."
branch `codex/framegen-fsr-dolby-20260916`;2026-09-16 has been merged into main (merge `24e7de7`); not pushed or published.

## 1. Previous status quo (facts)

- Export hard requirements NVIDIA:`VideoExportJob` On non-N cards, it directly reports "The current video export uses NVIDIA
  NVENC; AMD AMF or Intel encoding backends have not yet been implemented" and abandoned, AMD/Intel users cannot export a single file.
- Our FFmpeg is a custom build that only decodes, not compiles
   (`C:\veyra-deps\ffmpeg-ps5-dav1d-installed`: `CONFIG_LIBX264_ENCODER=no`, 
  `CONFIG_H264_AMF_ENCODER=no`, `CONFIG_H264_QSV_ENCODER=no`, `CONFIG_H264_MF_ENCODER=no`), 
  Therefore, "using FFmpeg's amf/qsv/mf/x264 encoder" must rebuild FFmpeg, which is more expensive and license-friendly.
- Native (RTX 5070)`ffmpeg -encoders` show `h264_mf`/`hevc_mf` available,`hevc_mf` Actual measurement failed
  (NVIDIA does not provide MF encoder for HEVC),`h264_mf` Tested exit 0 - MF is a **verifiable** universal path.

## 2. Implementation of this round

### 2.1 Encoder abstraction (`include/veyra/sink/VideoEncoder.h`)

`VideoEncoder` Interface + `openVideoEncoder()` Factory: **NVIDIA adapter goes NVENC (D3D12 zero copy),
Remaining adapters go Media Foundation Hardware MFT**; NVENC sessions rejected (old/promiscuous `nvEncodeAPI64.dll`, 
encoding format not supported by the card) automatically falls back to MF, rather than having the user throw away the entire export.

### 2.2 Media Foundation Encoder (`src/sink/MfVideoEncoder.cpp`)

Porting FFmpeg `mfenc.c`(LGPL-2.1+) MFT process, see `THIRD_PARTY_NOTICES.md`. Key points:

- `MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_HARDWARE|SORTANDFILTER)`; 
- **Preferred by graphics card manufacturer**: Native enumeration appears at the same time `AMDh264Encoder`(driven with) and `NVIDIA H.264 Encoder MFT`, 
  Taking the first one will be obtained on the A card driver `MF_E_HW_MFT_FAILED_START_STREAMING (0xC00D6D76)`. Now press
  Sort by vendor keyword and perform complete type negotiation on each candidate, taking the first one that succeeds;
- NV12 input comes from Veyra's own D3D12 graph:`RgbToNv12` Shaders → READBACK buffering → compact packing
  (MFT only accepts system memory NV12);
- Code rate passed `ICodecAPI`: `MeanBitRate`/`MaxBitRate`/`BufferSize`(0.5s CPB) +
  `PeakConstrainedVBR`; `LowLatencyMode`, `GOPSize`, `QualityVsSpeed` Sync settings;
- Output sample: Asynchronous MFT allocates itself `out.pSample`(This once caused all 300 frames to be discarded, which has been fixed);
- The first sample is used with the GOP boundary `CODECAPI_AVEncVideoForceKeyFrame` Force keyframes.

### 2.3 code rate (NVENC + MF)

- `EnhancementSettings.exportBitrateMbps`(0 = encoder constant quality level, upper limit 300);
  This field **does not participate** `sameVideoConfiguration`, changing the bitrate will not rebuild the preview pipeline;
- NVENC: `NV_ENC_PARAMS_RC_VBR`, `averageBitRate=maxBitRate=target`, 
  `vbvBufferSize = target/2`(half second); used at 0 `CONSTQP 20/22/22`; 
- MF: Above `PeakConstrainedVBR`; 
- Default format v14 → **v15** (the code rate field is appended at the end of the line; the parsing order must be consistent with the writing order, and it has been stepped on once in this round);
- UI: Added "Export bitrate" drop-down on the "Export" page of the settings panel (Auto/6/10/16/24/40/60/100/150/200 Mbps);
- CLI: `--bitrate-mbps N`. 

### 2.4 Non-N card feature gating

Export diagram `enableNr/enableSr/enableNvofStandalone/enableFg` Now the same rules as preview:
DLSS NR / DLSS SR / DLSS FG / NVOF NVIDIA only; AMD FSR super resolution (`--video-sr 5`)yes
The only vendor-neutral super resolution path. When non-N cards request DLSS system functions, they will be downgraded and written in the prompt/log, and the entire task will no longer fail.

## 3. Native Evidence (RTX 5070)

| scene | Command points | result |
| --- | --- | --- |
| NVENC code rate | `--bitrate-mbps 6` / `40` | Actual 6.11 / 32.8 Mbps (simple content below target is normal VBR) |
| MF hardware encoding | `VEYRA_TEST_FORCE_MF_ENCODER=1 --bitrate-mbps 10` | 300 frames are filled,`export-verify decoded=300 passed=true`, actual 10.16 Mbps |
| MF 30 Mbps | Same as above `--bitrate-mbps 30` | 26.1 Mbps, verified |
| NVENC rejects all → falls | `VEYRA_TEST_NVENC_FIRST_OPEN_FAILS=2` | Automatically select MF, 16 Mbps Actual 15.2 Mbps, exit 0 |
| MF + frame generation | `--fg-xess --fg-multiplier 2` | XeSS replaced by DLSS 2X, 600 frames @60fps, verified |
| HDR + MF | `pq-tagged-51.mp4 --hevc` | Explicitly rejected (8bit MFT does not support Main10), no partial/final |
| HDR + NVENC | Same material | 30 frames HEVC Main10, verified (no regression) |

Automatic check: Repair contract 169 items with 0 failures; default round trip (new code rate field) 66 groups of legacy migration + full field round trip PASS;
delivery short test PASS `logs/delivery/35f4f46808fb4236856701704e5a7f52/result.json`. 

## 4. Boundaries (truthfully)

- **MF path only supports 8bit 4:2:0**: HDR (HEVC Main10) export is still only NVENC; non-N card export HDR will
  Report errors explicitly instead of secretly outputting SDR. HEVC for non-N cards depends on whether the driver provides HEVC MFT (usually Intel/AMD does).
- **Performance**: MF input goes through "GPU rendering → readback → CPU packaging", 4K60 output will have considerable PCIe and memory copies
  Overhead (~12 MB per frame). In the future, it can be optimized to D3D12 shared texture + D3D11 interoperability, but this round has not been done.
- **Not verified on AMD/Intel real cards**: This machine only has N cards, and the MF path is run through NVIDIA's MFT;
  AMD/Intel use the same API, but driver differences (supported profiles/rate control/GOP settings) require users to retest on actual machines.
- **AMF/QSV native backend is not connected**: MF uses the encoder in these two drivers, and the native SDK only provides more detailed control.
  It is not a necessary condition for "whether it can be exported".
- Software encoding (x264/x265) is not connected: you need to rebuild FFmpeg with the encoder or introduce openh264/x264 dependency.
  And 4K software encoding speeds are unrealistic; the current strategy is "driver MFT for any modern graphics card".

## 5. Test package (merged main / not pushed / not released)

`C:\veyra-test-packages\final-encoders-r6\Veyra-1.3.1beta-win64-portable.zip`, 
469,804,907 bytes, SHA256
`B2D6BFE2FD62772E87DD3E17B60BC9DCA0B18CBFAFA952D7CAC786A1F6250E5A`;In the bag `Veyra.exe`
SHA256 `DE306CB03A81A8AD3904FF0CB331EB124EAF567B3640A5479C85ED55DDE414DB`(Consistent with the build tree).
Actual measurement of the EXE in the package: NVENC 20 Mbps exported 300 frames and passed the verification; forced MF 12 Mbps exported 300 frames and passed the verification.

## 6. Minimal reproduction steps for AMD/Intel testers

1. Open any local video → Professional mode → Export page → No need to select the encoder (automatic), select 20 Mbps for the bit rate →
   Select an output path to export;
2. log(`logs\export-worker-<pid>.log`) should appear
   `[export] encoder=MediaFoundation-MFT ...` and `[mf-encoder] selected MFT <driver encoder name>`; 
3. If it fails, compare the log with `[mf-encoder] candidate[...]` line is sent back: all candidates on the machine will be listed there
   The MFT name and negotiation result are enough to determine whether the driver does not have an encoder or the type negotiation was rejected.
