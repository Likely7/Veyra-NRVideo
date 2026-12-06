# P010 capture HDR identification and color troubleshooting

## Scope and Conclusion

User confirmed entering P010; capture card model, HDR/SDR monitor status, and problem log not yet provided.
exist `codex/5060-presets-subtitles-20260918` Existing quarantines continue, retaining XeSS rollback and testing.
No publishing, no merging, no changes to frame generation scheduling; P010 is a bit depth/storage format and cannot prove HDR alone.

Software defects that have been reproduced and fixed:

- `CaptureMediaType.h`: When PQ/HLG is clear and matrix/primaries are missing, the old code retains the SDR default and cannot meet the HDR contract of the shared graph. Now only for explicit HDR transfer, missing fields are filled with BT.2100 / BT.2020 NCL default values and the assumed flag is retained; explicit conflicting fields are not covered. Supplementary analysis of BT.709/BT.601 primaries.
- Chroma sitting where device declaration is missing. Now pass MPEG2 left, MPEG1 center, cosited top-left (with progressive bits possible), unspecified or unexpressable layouts are not guessed; color position changes require re-establishing the contract.
- `ColorGrade.hlsli`: For non-neutral color correction such as exposure, the legal negative components in the BT.709 working color gamut are first truncated to 0, and HSV reduction and function return are truncated again. BT.2020 Saturated colors will therefore change hue/brightness. Signed linear light, signed gamma, and extended saturation range are retained instead; the final mapping is still handled by the original HDR/SDR output. The pure neutral setting has been bypassed, and the old version of this test passed. It cannot be claimed that just turning on the neutral switch will inevitably change color.
- `CaptureCardSource.cpp`: Records original controlFlags, metadata presence bits, transfer/matrix/primaries/chroma, manual overrides, and HDR presumption fields; 10-bit input for undeclared HDR explicitly records the reason for retaining SDR.

## Actual measurement

Log directory:`E:/项目/Veyra/logs/capture-hdr-20260919/`. 
Temporary directory:`E:/项目/Veyra/tmp/capture-hdr-20260919/`. 

Prior to existing `E:/项目/Veyra/build/xess-view-reset-20260919` Build regression tests.
`unit-before.log` There are PQ/HLG missing fields that fail; explicit BT709 test initially incorrectly used reserved value 1,
Check the local SDK and change it to `DXVA2_VideoPrimaries_BT709`(2), this failure cannot be used as evidence of product defects.
`gpu-before.stdout.log`: +1 EV The four groups of PQ/HLG, full/limited failed, the negative component error reached 1; the neutral group of four passed.

After repair `unit-final.log` failures=0; `gpu-final.stdout.log` exit 0: 

- 8 sets of untagged AVFrame + DirectShow P010 partial HDR metadata, consistent pixel-by-pixel with full file metadata output; covering PQ/HLG, full/limited, scRGB/PQ output.
- 8 sets of HDR color grading neutral/+1 EV inspection passed, including pure BT.2020 red, green and blue and 0..10000 nit gray scale; +1 EV maximum normalized error 0.000625, neutral error 0.
- Native HDR round-trip, true rendering buffer consistency, HDR→SDR gamut/luminance mapping and SDR/capture format GPU regression passed.
- `grade-final.stdout.log` exit 0: SDR color correction off/neutral, exposure, curves, saturation, color blending, jitter, actual LUT and error LUT space rejection tests passed.

Incremental build found that the MSVC localized showIncludes prefix was garbled, and header-only changes did not reliably trigger consumer recompilation.
The test entry has been explicitly recompiled to obtain the above final results, and a new directory has been used to do a complete build to eliminate the influence of the old objects; earlier runs that lacked new test lines will not be counted as new test passes.

Command (PowerShell, the working directory is the existing isolated source code area):

```powershell
./scripts/build-isolated.ps1 -Root. -BuildDirectory E:/项目/Veyra/build/capture-hdr-20260919 -DependencyCache E:/项目/Veyra/build/frame-pacing-20260918/CMakeCache.txt -TempDirectory E:/项目/Veyra/tmp/capture-hdr-20260919 -DisplayVersion 1.4.2beta -Targets veyra_capture_color_tests,veyra_hdr_color_tests,veyra_color_grade_gpu_tests,veyra
```

Test use `scripts/run-short-test.ps1`, up to 150 seconds each; only test process TEMP/TMP points to the current round of tmp, PATH uses the existing portable package FFmpeg DLL. No proprietary runtime libraries have been added or modified.

Brand new directory build final exit 0 (`build-clean.log`); the three test programs in this directory are run again,
`unit-clean.log` failures=0, `gpu-clean.stdout.log` / `grade-clean.stdout.log` Both exit 0,
8 items `HDR_CAPTURE_PARTIAL_TAGS exact=1`, 8 items `HDR_GRADE_SIGNED pass=1` all actually appeared.
The main program has been constructed as `E:/项目/Veyra/build/capture-hdr-20260919/veyra.exe`, no new carrying case was made.

## Not verified and next step

This is regression evidence to determine the software defect, and it cannot be used to conclude that all the symptoms of the respondent have been cured.
P010 without metadata still cannot reliably distinguish SDR/PQ/HLG; reporting only BT.2020 is not enough to determine HDR transfer.
SDR/HDR switching in dynamic capture still requires reopening the input and processing graphs, and this life cycle has not been extended this time.
Subjective acceptance of real cards, physical HDR displays, NGX NR/SR/FG Create/Evaluate or LUT full-space HDR has not been performed.
The next step is to use this round of procedures to obtain feedback `capture-color` Log and card model, confirm whether metadata is not reported, partial metadata or dynamic switching, and then decide whether manufacturer signal query is required.
