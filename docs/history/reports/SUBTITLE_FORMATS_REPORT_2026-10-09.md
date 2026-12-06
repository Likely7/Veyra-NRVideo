# Repair recording of PGS/SUP and other subtitle formats

baseline main `0e7018adab9b211d76dd05da40cfbaeb9d77cf2c`, implementation branch `codex/subtitle-formats-20261009`. The five items in the user confirmation screenshot that HDMV_PGS_SUBTITLE is unavailable are not just reported by one user. The source of the film is on another user's computer; this machine does not have these actual failed files or corresponding playback logs.

## Confirmed issue

Original package has `pgssub` decoder, cannot be attributed because there is no PGS decoder. The actual FFmpeg n9.0.1 configuration is `--disable-zlib`, the Matroska demuxer thus rejects zlib-compressed track data. Public sample [supsample.mkv](https://samples.ffmpeg.org/sub/PGS/supsample.mkv) On the original DLL the PGS track can be listed, but the log is `Unsupported encoding type`, 0 cues, usable=false.

Fixed the same old probe EXE, after replacing only the FFmpeg DLL, the same file became 1 bitmap cue, 1.001–9.009 seconds, usable=true; uncompressed [another PGS sample](https://samples.ffmpeg.org/sub/PGS/Girl_With_The_Dragon_Tattoo_2%3A23%3A56.mkv) Both front and back were normal. Two copies of raw output, EXE/DLL/sample SHA saved in `E:/项目/Veyra/logs/subtitle-formats-20261009/pgs-ab-20261009-134011/receipt.json`. This demonstrates a reproducible package support gap and cannot be used to conclude that the cause is the same for all responders.

There are also two code gaps: the plug-in SUP/PGS originally only read UTF text; when PGS only had Matroska BlockDuration and no subsequent clear set, the old subtitle cache did not end according to the duration. The latter is subject to the [Matroska Subtitle Contract](https://www.matroska.org/technical/subtitles.html) Fix and verify 3/7 seconds boundary with independently constructed files without clear set.

## Implementation results

- Rebuild the same patched FFmpeg n9.0.1 in a separate directory, enable only zlib, and retain PS5 H.264 slices256, dav1d 1.5.4 and LGPL configuration. Static zlib 1.3.2 using dynamic MSVC CRT `/MD`;No new zlib DLLs, no old prefixes overwritten or any proprietary runtime modified.
- Embedded and external bitmaps reuse the same FFmpeg subtitle decoding path. Supports multiple language tracks for SUP/PGS, VobSub IDX+SUB; binary `.sub` Redirect to same name `.idx`,text `.sub` Keep parsing by content. Preserves the original canvas, position, color and transparency.
- Connected and measured MicroDVD, SubViewer/SBV, SAMI, MPL2, Spruce STL. SRT, ASS/SSA, and WebVTT continue to use the original parsing and ASS scripts/styles. The filter of the selected file is automatically discovered and updated synchronously with the plug-in of the same name.
- Plug-in reads into a cancelable background loader; inserts VobSub multiple languages at once, retaining subtitles, independent delays and automatic alignment indexes. Bad files do not clear the current subtitles, and changing the source cancels the old request.
- The menu distinguishes between reading, no subtitle data, decoding failure, missing decoder and cache limit, and is no longer marked as unavailable during the scanning process. Logs packet/display/error/cue counts and actual FFmpeg return values per track.
- The 64 MiB decoded subtitle cache, 120,000 cues, and 16 MiB text file limits are retained; no text limits apply to VobSub binaries, and their IDX indexing remains limited. There is no addition of GPU pixel readback or frame-by-frame fence wait.
- QML packaging joint check zlib-enabled FFmpeg and actual DLL SHA, reject misuse of old cache; provide explicit `--ffmpeg-root`. Keep the zlib license, SPDX and corresponding source code simultaneously.

## verify

Final application EXE SHA256:`3be70422720f22272ff39eac6b79ddd837892b5923972ea0b4442ebe30d6f99b`. To build and use the current main, it is necessary to overwrite the object, perform source/object SHA verification, and retain the previous HDR switch and BMD changes; there is no direct use of the old static library to pretend to be the current main.

| verify | Results and evidence |
| --- | --- |
| FFmpeg build | 270.48 seconds, exit 0; original patched source tree, input library, and original DLL SHA retained.`logs/.../ffmpeg-build-20261009-131500/receipt.json` |
| Final application and 5 test programs built | All exit 0, original input unchanged.`logs/.../build-20261009-133206/receipt.json` |
| Native subtitles return | Format 322, actual subtitle layer pixels 28, original text 5, PGS 21, DVD 16, DVB 21, a total of **413 assertions passed**; asynchronous loading will pass separately.`logs/.../tests-20261009-133424/receipt.json` |
| Multi-track compression PGS | The 5 independently constructed compressed tracks and the uncompressed tracks are equal pixel by pixel, with a total of 10 cues; the first one is available and released promptly, and the loading prompt is cleared correctly |
| Bitmap display | The real decoded SUP enters the product SubtitleOverlay; verifies author coordinates/letterbox, translucent and transparent gaps, palette updates, clear screen, rollback seek, and window size changes. Not just counting the number of cues |
| Actual QML/bridge | In the end, the four groups of embedded / external / sidecar / english of the EXE all exit 0 and have no errors:`gui-embedded-20261009-133438`, `gui-external-20261009-133515`, `gui-sidecar-20261009-133543`, `gui-english-20261009-133622`. Pre-SUP with the same name, two VobSub languages, primary and secondary selection and respective delays, Unicode path, bad file retention, source change cancellation, menu selectability and English error description passed |
| Regular video playback short test | GTA6 original film H.264 4K D3D12 hardware decoding submits 350 original frames; HEVC 4K D3D11 hardware decoding 180/180 frames are played to EOS. Two sets of exit 0, no ERROR. It’s not performance or long-term stability acceptance of the entire film. |
| Publisher package check | The original zlib prefix was rejected, and the 6 DLL identity of the new prefix was passed.`reports/.../package-ffmpeg-audit.json` |

above `logs/...` / `reports/...` All with `E:/项目/Veyra/` is the root and the task directory is `subtitle-formats-20261009`. The QML screenshot only views the menu and interface, and does not include native video sub-window pixels; the subtitle layer pixel conclusion comes from native regression.

### Existing issues discovered during regression

AV1 4K test film `tests/stream-fix-20261001/av1_4k_150m.mkv` After falling back on libdav1d software decoding, 12 seconds of observation only submitted 4 original frames. The three groups of candidate EXE+new FFmpeg, candidate EXE+old FFmpeg, and original EXE+old FFmpeg all reappear, and there is no ERROR. This item cannot be recorded as passed. The log shows that after software fallback `prepareMs` About 11.9 seconds; this is not an identified root cause. The three sets of evidence are `video-20261009-133700`, `video-20261009-133833`, `video-20261009-133918`. The AV1 playback/scheduling link is not modified in this round; it is not a regression specific to this FFmpeg recompile.

### failure and correction

The first time FFmpeg configure failed due to MinGW pkg-config damaging the Chinese path; use instead `E:/veyra-subtitle-20261009` successful after junction (actually still in E:/项目/Veyra). The first format test exposed that short MPL2 was mistakenly detected as LRC, and the existing demuxer was selected according to the clear extension and passed; the loading fixture was actually two built-ins plus a plug-in with the same name, and the expected value was corrected to 3. The original failure receipt is retained and is not overwritten as passed.

## Current Delivery and Boundaries

The user clearly requested "**No need to print the test package**" at the end. Code repair and troubleshooting results will be delivered in this round, and packaging and test packages will not be continued. Product codes are archived at `a29243c1753ca75a63ad1d9e7051ff35178f9a11`;Thereafter only the documentation for this delivery decision will be updated, no changes will be made to the verified code or EXE.

Before receiving this command, the coverage package has been generated in `E:/项目/Veyra/test-packages/subtitle-formats-20261009/Veyra-2.0.6-subtitle-fix-overlay.zip`, only retained as internal intermediate evidence, **not a deliverable of this round**. Corresponding Veyra and FFmpeg/dav1d/zlib source code, license and file-by-file manifest have been checked. When integrating the official version in the future, zlib-enabled FFmpeg must be used. Simply changing the EXE will not repair the compressed PGS; the current old package and user configuration are not covered.

The actual original film of the affected user, a large number of PGS, AMD/Intel actual machine and HDR subtitle display of the entire video have not yet been verified; this machine is RTX5070. The cache upper limit has not been increased. When the upper limit is reached, a clear message will be displayed that subsequent content has not been loaded. The TTML decoder is not in the current FFmpeg and does not claim to support it; STL refers to the Spruce text format, not the EBU binary STL; TXT only recognizes content with time codes in supported formats and does not automatically generate subtitles. There are no changes to subtitle rendering order, NR, frame generation or export implementation.

In this round, only the local isolated branch is archived, main is not merged, push is not pushed, Release is not created, and the official version number is not changed. Started 39 existing working tree/495 dirty files with main fixed snapshot by `subtitle-formats-control.py` Item-by-item verification; final acceptance, status and preservation of undelivered packages and `reports/subtitle-formats-20261009/final.json` shall prevail.
