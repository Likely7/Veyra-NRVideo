# Review before official release - 2026-09-13

> Subsequent: The user subsequently authorized the repair of only three P1s. Local fixes and targeted/delivery regressions have been completed, see [P1 fix record](../plans/RELEASE_P1_REPAIR_PLAN_2026-09-13.md). Two P2s are unrepaired. The review evidence below retains the pre-fix baseline and does not imply that the three fixed P1s still exist on the new build.

Conclusion: The current release candidate is not recommended for release as an official release. Five issues were confirmed, of which 3 were P1 (should be fixed before release) and 2 were P2. This is a review, not a repair delivery; the product source code has not been changed, submitted, pushed or released.

## Review Baseline and Scope of Evidence

- Branch:`codex/ps5-sampling-repair`; HEAD: `f037f49` (`fix(remoteplay): add chroma-aware sampling and cubic presentation`). The work area is clean when work begins.
- Standalone build:`out/release-audit-20260913/build`, the actual backend of Remote Play is turned on, and step 444 is compiled/linked successfully.
- Build EXE SHA256:`F08F2C1E1296591CD3C2F2CDC3C1701195EAA37F51DC5F0147F2594A1E63C694`. 
- Native: Windows x64, RTX 5070, driver 616.56, MSVC 19.44.35226.0. The native FFmpeg 8.1.1 is used to construct the test material; the actual operation of the product uses the following patched FFmpeg 9.0.1.
- Review covers: file demux/decode, colors/uploads, shared enhancements, playback scheduling and cache lifetime, pause/seek/reset, audio, capture entry, image/video export, PS5 session/resume/configuration, UI settings and portable package dependencies. Focus on changes since v0.0.5, while also reviewing shared legacy code.
- All current round logs, composite footage and temporary diagnostic codes are located in the ignore directory `logs/release-audit-20260913/`, `out/release-audit-20260913/`. There is no historical pass to replace the results of this round, and there is no independent reviewer acceptance.

## Confirmed issues

### F1 · P1 · Crash when playback reaches end of file

Location:`src/engine/EngineController.cpp:555-568`, especially line 558; correlation `src/media/FFmpegVideoDecoder.cpp:209`. 

Overload catch-up loop continues to call `activeSource->read()`, only after encountering EOS `break`, the annotation claims to retain the last candidate frame. but `frame` It is the AVFrame reused internally by the decoder; next time `avcodec_receive_frame()` The object will be unref/cleared first, even if EOS is eventually returned. At this time, the saved pointer no longer represents the original valid frame. Subsequent clone/process receives a frame with format=-1 and the size is cleared, triggering the libswscale assertion.

This round of recurrence: 2 seconds, 640×360, 30fps, H.264/AAC composite file `repros/regular.mp4`, turn off NR/SR/FG, normal playback exits 0; only add existing load injection `VEYRA_TEST_VIDEO_WORK_MS=150`, the same file is exited at the end `3221226505 / 0xC0000409`. Load injection simulates underclocking on a frame-by-frame basis without modifying the decoder, EOF, or frame data.

Log evidence:

```text
[player-timing] ... previewSkipped=38 playbackSpeed=1.004 processed=14
Assertion desc failed at C:\veyra-deps\ffmpeg-ps5-slices-source\libswscale\swscale_internal.h:778
```

Full command and results:`logs/release-audit-20260913/repros/commands.json`, `play-normal.*.log`, `play-overload-tail.*.log`. Generate and reproduce code:`out/release-audit-20260913/reproduce.py`. 

Fix threshold: hold an independent reference to the last candidate frame before continuing to pull the next frame, or handle EOS separately from the candidate frame lifetime; cannot hand an empty AVFrame to the graph. The same load running to EOS should end normally, retaining the true tail timing, and cannot be masked by disabling catch-up or discarding sounds.

### F2 · P1 · Changing the resolution midway through the file will write out the original upload buffer range.

Location:`src/pipeline/EnhanceGraph.cpp:820-835`;The original buffer capacity is `104-110`, `146-149` OK; OK`src/engine/EngineController.cpp:520` Size change reconstruction only works with Remote Play.

The software YUV branch sets the swscale input and output sizes to the current `frame->width/height`, but the target address, row span and capacity are still as they were when the diagram was initialized. `srcW_/srcH_` distribute. There is no unified size verification or reconstruction of each frame in the file path, and the same image is directly reused for video export. This path can be accessed by switching the legal H.264 resolution.

Recurrence of this round: splicing 1 second 320×180 and 1 second 640×360 H.264, the initial size of the container is 320×180, ffprobe confirms 30 frames for each of the two sizes. Both playback and export return 0, still processing 60 frames according to the original 320×180 image, and no Resize reconstruction. This material was not observed to cause a process crash this round and cannot be reported as a reproduced crash.

Further adoption of security canary checks: using the same product `swscale-10.dll`, same size and stride, but actually allocates a larger diagnostic array to avoid the diagnostics themselves from destroying memory. The result is as follows:

| flat | Product initial declared capacity | The number of bytes written beyond this capacity |
| --- | ---: | ---: |
| Y | 92,160 | 92,288 |
| UV | 46,080 | 46,208 |

This is a verified out-of-bounds write condition; system/GPU allocation gaps may prevent a run from crashing immediately and do not constitute proof of safety.

Evidence:`repros/changing-inspect.stdout.log`, `repros/play-changing-size.*.log`, `repros/export-changing-size.*.log`, `resolution-canary.json`. safe canary in `out/release-audit-20260913/final_checks.py` middle.

Fix thresholds: verify actual frame size and format before any pixel reading/conversion; file preview reconstructs full history by contract or explicitly rejects; fixed-size video export should clearly define scaling/rejection policy. You cannot continue writing to the old capacity with the new frame size.

### F3 · P1 · After damaging the tail video frame, the export is still reported as successful and the audio is truncated.

Location:`src/source/MediaFileSource.cpp:173-175`;Association `src/media/FFmpegVideoDecoder.cpp:209-212`, `src/engine/VideoExportJob.cpp:85-124`. 

source read pair `sendPacket` Hard errors are only logged and skipped;`receiveFrame()` Also collapse EAGAIN, EOF, and true decoding failures into nullptr. Export therefore treats "exhausted after skipping bad frames" as normal EOF. After completing the verification, only the first frame was re-decoded, no tail missing was found, and then the partial was promoted to formal output.

This round of control experiment: the original file is 60 frames, 2 seconds, only the payload of the last 8 video packets is set to zero, and the container, timestamp and complete audio track are retained. The input is corrupted; the problem is not that the bad data needs to be fixed, but that the export should explicitly fail or report loss and not be declared a complete success.

| project | Input | Successful output is reported |
| --- | ---: | ---: |
| video | Container 60 frames; decodable 52 frames; 2.000 seconds | 52 frames; 1.733333 seconds |
| Audio | 2.000 seconds | 1.749333 seconds |
| Program results | decoding error `-1094995529` | exit 0;`export result=true` |

Logs appear simultaneously `send_packet failed ... Invalid data found when processing input`, `source=52 generated=0 hold=0 output=52` and ultimate success. The corrupted source file test uses intentionally constructed tail errors without modifying the user media.

Evidence:`repros/corrupt-source-inspect.stdout.log`, `repros/export-corrupt-tail.*.log`, `repros/corrupt-export-inspect.stdout.log`;For detailed commands, see `repros/commands.json`. 

Repair threshold: distinguish the decoder's pending input, normal EOF and hard errors, and export strictly propagate hard errors; check the source frame/output frame, tail timeline and audio track, instead of reading only the first frame. Failure should remain partial and clearly inform the user.

### F4 · P2 · Video export protection of partial files is not atomic

Location:`src/engine/VideoExportJob.cpp:23` and `84`. 

The entrance only checks once whether the target/partial exists, and then performs device, source scanning and enhancement map initialization; finally `avio_open(..., AVIO_FLAG_WRITE)` Existing files opened will be truncated. When another export process creates the same partial between checking and opening, both sides may pass the initial check, resulting in overwriting or interleaved writes.

In this round, after the first process completes preflight and before opening the output, the review script is used to exclusively create the partial sentinel file of the process target. The process proceeds to exit 0, the sentinel is overwritten, and the file is eventually promoted to official output. The experiment only involved the dedicated paths of this round and the sentinels created in this round, and did not cover user files.

Evidence:`partial-collision.json` (`inserted_after_preflight=true`, `sentinel_preserved=false`, `exit=0`), `partial-collision.*.log`;The command/control logic is located in `final_checks.py`. 

Repair threshold: use atomically exclusive created/held handles to access FFmpeg AVIO, or generate and hold unique temporary files for tasks, and then promote the target without overwriting; cannot rely on exists followed by ordinary write-open.

### F5 · P2 · Video export silently discards embedded subtitles

Location:`src/engine/VideoExportJob.cpp:58-68`, `124-125`. 

The export only creates the video and first audio stream, does not check subtitles, and has no missing prompts or results reports before exporting. This round of MP4 input includes three streams: H.264, AAC, and mov_text. Only H.264 and AAC are left in the successfully exported files; mov_text itself can be carried by the current MP4 muxer.

Line 315 of the product spec requires compatibility with subtitle copying/conversion and otherwise is explicitly reported before starting; this requirement is not lifted by the current implementation exception. Extra static check found player `AppShell.cpp:137` Only the external SRT with the same name is automatically read; it cannot be claimed that basic subtitles in the container have been implemented according to the "Subtitles" entry in the README. The lack of embedded subtitle playback is the conclusion of the code inspection, and no visual playback acceptance was carried out in this round.

Evidence:`subtitles-inspect.stdout.log`, `subtitles-export-inspect.stdout.log`, `export-subtitles.*.log`;Source file `repros/subtitles.mp4`, only the test text generated in this round.

Repair threshold: implement and verify compatible subtitle retention, or clearly inform not to retain and give checkable results before starting; simultaneously clarify the scope of player support.

## This round of actual verification

| examine | result | evidence |
| --- | --- | --- |
| Standalone x64 Release + PS5 backend complete build | 444 steps successful | `build.log` |
| current `scripts/gates/delivery.ps1` | 23 passes, 45.033 seconds | `logs/delivery/c992884d6d924d02a4cce0374a758094/result.json` |
| First set of unit/integrated/real GPU checks | 27 runs passed | `checks.json` |
| Extended capture /FG/image/HDR/scheduling check | Passed 16 times; if the seek material does not meet the conditions, it will be invalidated and another valid material will be used to pass. | `more-checks.json`, `final-checks.json` |
| Remote Play offline core | New build, 73/73 passed | `core.log` |
| Latest fine sampling numerical comparison | 30 sets passed: 2 ingress, 16 renders, 12 chroma positions | `sampling-result.log` |
| Local portable bag creation and content scanning | Passed, 7 approved run files, forbiddenFiles=0 | `out/release-audit-20260913/package/package-audit.json` |
| Carrying case starts independently | 5/5 passed | `portable-smoke/result.json` |
| Failure/Boundary Validation | Confirm F1–F5; these boundaries are not covered by regular gates | The above itemized evidence |

Except for the evidence that lists the complete path separately, the logs in the table are all relative `logs/release-audit-20260913/`. 

Delivery gate actually includes 1080p NR/NVOF/GBV, native 4K correctness, 4K input live file player, paused seek, PNG/JPEG, native 4K H.264/HEVC D3D12 NVENC export, full clip decoding/duration/audio track verification and partial unpreservation. It only demonstrates the short scenario measured.

Additional testing does perform DLSS 2X/3X/4X, SR/NR/FG, bi-directional optical flow, image size/orientation, software/hardware Main10 and HDR to SDR enhancement combination, runtime switching, NR→SR preview, file underspeed, audio endpoint failure, effective footage seek pressure, configuration corruption protection, and WASAPI timeline. XeSS records generated=43, debugErrors=0; AMD OF records dispatches=48, debugErrors=0; these are SDK executions on native RTX, not AMD/Intel graphics card acceptance or monitor scan output proof.

capture card `USB3 Video` Actual read frames: YUY2 and MJPEG 1920×1080@60 both received 19 frames. The expired 17 frames were discarded when the consumer paused, and the returned frames maintained ownership. The callback fps was about 60, and the latest frame age was 1.103/3.808ms respectively. There is no basis for judging screen content, end-to-end delay or completing 4K60 real card acceptance; the 3840×2160 mode of this device’s enumeration is 18fps.

New sample tests use standalone temporary diagnostics, explicitly enabled `highQualityPresentation`, comparing 720p downscaling, 1080p 1:1, 1440p/2160p upscaling, and two swap chain mode sampling comparisons; maximum code value error with CPU Catmull-Rom/local clipping reference 0.560/255, 1:1 error 0. The six chroma positions of YUV420P/NV12 have a maximum error of 0.588/255 from the CPU bilinear/color reference. This only verifies the synthesis of SDR data into the rendering buffer; no game image quality judgments are made or the PS5 real-time cost of this new path is measured. temporary files `SamplingAudit.cpp` The statistical mean denominator of is not adjusted for the sampling step, so the report only quotes the correct maximum error, not meanError.

The initial seek stress test used 60.016 seconds of material, but the harness was fixed to jump to 344.93/643.709/700 seconds, and required to continue rendering after exceeding the target; therefore, exiting 1 at that time cannot be considered a product failure. Using the newly generated 710-second footage instead, the same unmodified test program passed all assertions and ended in 22.156 seconds. The original failure log is retained, and there is no deletion of failures to create a pass.

Excerpts from real running logs:

```text
snippet CreateFeature id=18 result=0x1 (NVSDK_NGX_Result_Success) handle=non-null seh=0
sr-backend: Create DLSS 1920x1080 -> 3840x2160 result=0x1 ... seh=0
fg-backend: Create DLSSG 3840x2160 ... result=0x1 ... seh=0
RESULT source=12 generated=11 contentValid=11 display=unmeasured
fg-backend: ReleaseFeature result=0x1 ... evaluates=13 resets=2
nvOFDestroy status=0 executes=11
[video-sr] op=0 result=0x1 seh=0x0
smoke frames=150 generated=115 failed=false ... nrEvaluated=120 nvofExecuted=117
```

correspond `nr-flow.stdout.log`, `sr-nr-fg.stdout.log`, `portable-smoke/video-sr-nr-fg.stdout.log`. FrameLease test `still leased; refusing overwrite` The defense success triggered by deliberately retaining the old frame is not a new fault in this round.

## Actual command entry

The following are all executed in the project root directory, and the build dependency path uses the local controlled resources:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release -BuildDirectory out/release-audit-20260913/build -RemotePlay -ChiakiCheckout C:/veyra-deps/chiaki-source -ChiakiStage out/remoteplay/chiaki-msvc-stage -RemotePlayPrefixPath C:/veyra-deps/remoteplay-installed/x64-windows-static -ProtocPath C:/veyra-deps/remoteplay-installed/x64-windows/tools/protobuf/protoc.exe -PkgConfigPath C:/veyra-deps/vcpkg/downloads/tools/msys2/3e71d1f8e22ab23f/mingw64/bin/pkg-config.exe
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/release-audit-20260913/build
python out/release-audit-20260913/run_checks.py
python out/release-audit-20260913/more_checks.py
python out/release-audit-20260913/reproduce.py
python out/release-audit-20260913/final_checks.py
& out/release-audit-20260913/core.cmd
python out/release-audit-20260913/prepare_sampling.py
& out/release-audit-20260913/sampling.cmd
& out/release-audit-20260913/build/SamplingAudit.exe
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/package-portable.ps1 -Root . -Version 0.0.5 -OutputDirectory out/release-audit-20260913/package -BuildDirectory out/release-audit-20260913/build
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/portable-smoke.ps1 -PackageDirectory out/release-audit-20260913/package/Veyra-0.0.5-win64-portable -InputFile logs/ps5-p1-1080p30-long.mp4 -OutputDirectory logs/release-audit-20260913/portable-smoke
git diff --check
```

Detailed EXE parameters and exit codes in three copies `*-checks.json` / `checks.json` and `repros/commands.json`; Each run has stdout/stderr. The material/output generated by the diagnostic script uses a unique path, and a new review directory should be selected for reruns to preserve the original evidence.

## Runtime and source code isolation

- Original NR SHA256 `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`, 165840496 bytes, 310.8.0.0, Valid.
- Approved Community NR SHA256 `984BEE0F775C277D5829B8FD6775D53A7B0F75396C852B3AAF06A18375F81014`, same version/size, HashMismatch; not pretending to be a valid original signature.
- patched `avcodec-63.dll` SHA256 `0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F`, 19345920 bytes. The actual build dependencies and the previous repaired version are consistent with the new review version, and the H.264 slices 32→256 repair is retained.
- local belt `licenses/FFMPEG-VEYRA-BUILD.json`, verified by the current build source manifest; vcpkg SPDX is not regarded as the complete identity of the patched tree.
- The running components in the package verify the source/hash/signature/license according to the existing 7-file list; no running components are added or replaced. After testing the removal of the publisher manifest, the software can still independently load the original version/community runtime that meets the user's choice. The manifest is restored after the test is completed.
- Review ZIP SHA256 `4746BCCFCDEB789DB291E5A2A1130A14996EDD33EAC7F549BE1BF2EFE01CC2A1`;It is locally reviewed material with the known issues listed above and is not a new version approved for release.
- `git ls-files` Scans of the DLL/LIB/EXE/models/PDB/ZIP/addon and local runtime/SDK directories were empty; no credentials, personal configuration, test media, SDK, or runtime were included in Git.

## Unexecuted and subsequent thresholds

This round did not connect the actual PS5, did not operate PSN login/registration/wake up/real network reconnection, did not read or export the host key, and did not retest the software and hardware decoding consistency of the real PS5 AU. Main10/HDR composition/file inspection does not equal HDR monitor acceptance. Finely sampled P010 combined with actual PS5 HDR, game subjective image quality, scan output and end-to-end latency are still not implemented.

Several hours of stability, real device unplugging/graphics card device-lost, power sleep recovery, multi-GPU/driver matrix, AMD/Intel discrete graphics card, 4K60 capture card continuous enhancement and manual full UI acceptance have not been performed. This short test cannot prove that these projects have passed, nor can it guarantee that the projects do not have other bugs.

The next only task: first fix the EOF candidate frame life of F1, and add the return of normal/underspeed/pause seek to the tail; then press F2→F3→F4→F5 to process. Before the official release, clear at least P1 of this report, fix the export data retention problem or clarify the acceptable functional boundaries, and then run targeted regression and delivery gate.
