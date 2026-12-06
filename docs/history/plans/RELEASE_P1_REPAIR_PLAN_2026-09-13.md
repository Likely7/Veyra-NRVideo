# Release review P1 fix - 2026-09-13

User Authorization: Repair Only `RELEASE_AUDIT_2026-09-13.md` of F1/F2/F3 (three P1s). The two P2s of F4/F5 are outside the scope of this project and will not be released or replace the NVIDIA/FFmpeg running components.

baseline `f037f49`;Retain the review report and WORKLOG at the start of the project without submitting changes, and archive the tag `checkpoint/release-p1-2026-09-13`, construction branch `codex/release-p1-repair`. 

## minimal repair closed loop

1. F1: Overload catch-up `read()` The candidate frame currently holds its own AVFrame reference; reuses the existing cache, does not add pixel copy, GPU readback or unbounded queue, and retains the last valid PTS and last frame.
2. F2: Shared images verify actual frame size and format before any pixel conversion/submission. Explicitly return error and stop when file source encounters size change, fixed size export rejects this input; preserve existing PS5 size change reconstruction path.
3. F3: Distinguish between decoding pending input, normal EOF, and hard errors; file source errors are kept until seek/reopen, and packet/frame damage is refused. Export preflight and execution phases propagate source errors, ending with frame-by-frame verification of encoded output quantity, size, CFR timeline, and retaining the ability to cancel; only promote official files on success. It is not assumed that the partial has been retained when preflight fails and the partial has not been created yet.

## Verification threshold

- Add persistent regression for the three P1s and verify with real files/actual product diagrams. You cannot just test simulated return values.
- Reuse review composite footage and add B-frames, bad tail frames/size changes later than the preflight window; normal file decoding/export remains intact.
- Normal/underspeed play to the end, pause seek and resume after the end; seek/reopen can restart after an error.
- Passing incorrect dimensions and empty formats directly to the graph must be rejected before accessing pixels and submitting GPU work, and processing of valid frames will still succeed.
- Standalone build, run applicable software/hardware decoding/capture/HDR regression and `scripts/gates/delivery.ps1`;Each test ≤300 seconds.
- Reserve patched FFmpeg avcodec SHA256 `0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F`. 

## Current status

Three P1s have been locally restored and returned. F4/F5 Two P2s are not fixed; have not been pushed, released or replaced existing portable packages. Old review builds and old logs are retained for comparison.

## actual modification

- `src/engine/EngineController.cpp`: Reuse the existing cache to hold cross-read candidate frame references, check clone failure, retain the last frame and original PTS; file errors display specific reasons. Audio scheduling and preview frame skipping policies have not been modified.
- `src/pipeline/EnhanceGraph.cpp`: All entries verify the actual extent/pixel format before CPU pixel reading, swscale and command slot acquisition; error input does not touch the texture.
- `include/veyra/media/FFmpegVideoDecoder.h`, `src/media/FFmpegVideoDecoder.cpp`: Exposes NeedInput/Frame/EndOfStream/Error four states, records receive hard errors, and open/seek/close clear states; the original borrowed-frame life contract remains unchanged.
- `include/veyra/source/MediaFileSource.h`, `src/source/MediaFileSource.cpp`: Corrupted packets, hardware decoding errors, marked frame corruption, and size changes all stop reading, and the error remains until a successful seek/reopen. Size changes no longer sneak in scaling or writing to old capacity.
- `src/engine/VideoExportJob.cpp`: Source errors cover preflight and encoding stages; audio demux hard errors are not treated as EOF; cancellation/boundary abort cannot be a short clip success. After the encoding is completed, fully decode the output, check the CFR PTS, size and total number of encoded frames frame by frame, and only improve the output after normal EOF; distinguish between partials that have not been created and partials that are retained.
- `src/engine/ExportJobManager.cpp`: Retain the specific failure description after the child process exits to avoid preflight failure from being overwritten as "partial reserved"; use the existing Finishing status message and cancel the monitoring thread to continue to be effective.
- `tests/integration/FileSafetyTests.cpp`, `scripts/gates/release-p1.py`, `CMakeLists.txt`: Added real product library/process regression and unique catalog material generator.

## This round of verification and real results

Final EXE:`out/release-p1-20260913/build/veyra.exe`. 

SHA256: `B116AB6855D69CDEB29927AB3AD80422D54051339FCE47D7EE5939CAA987519D`. 

| project | actual results | evidence |
| --- | --- | --- |
| Standalone Remote Play Release build | The first step 446 was successful; subsequent increments and the final build were successful. | `logs/release-p1-20260913/build.log`, `rebuild.log`, `final-build.log` |
| P1 dedicated return | 29 process calls and 12 file/duration assertions passed, 29 including material generation and ffprobe; internal C++ assertions are also saved in various logs | `logs/release-p1-20260913/verified/result.json` |
| F1 | Normal/150ms injection underspeed is Ended, the last frame position is ≥1.96 seconds; previewSkipped does appear; pause seek to the end and resume to EOF again; exit 0 | `verified/play-eof.stdout.log`, `play-overload-eof.stdout.log` |
| F2 | Large/small/zero sizes and empty formats are rejected without pixel buffering; subsequent valid frame output is readable and non-black; the source/export reports an error when the 151st frame is resized, retains partial, and does not generate a formal file | `verified/graph-contract.stdout.log`, `source-resize.stdout.log`, `export-resize.stdout.log` |
| F3 input is corrupted | The 2-second bad tail frame fails the preflight and no output is created; the 8-second file still fails after the 120th frame preflight and still fails with a bad tail frame, leaving only partial; exit 1, non-success/cancel | `verified/export-bad-early.*.log`, `export-bad-late.*.log` |
| F3 output is damaged | Deliberately destroy the last video packet after encoding, complete verification reads 59/60 frames, passed=false; the official file is not promoted | `verified/export-corrupt-output.stdout.log` |
| Cancel/Subprocess UI | The verification phase is canceled and the frame boundary aborts are partial and unsuccessful; the real independent worker preflight error is passed to the parent process and clearly "output file is not generated" | `verified/export-cancel-verify.stdout.log`, `export-abort-boundary.stdout.log`, `export-worker-failure.stdout.log` |
| normal data | 60 frames in 2 seconds, 240 frames in 8 seconds and the corresponding audio track/duration are complete; 4K 24 B-frames are consistent with the single-thread benchmark pixel-by-pixel/PTS, and also passed after seek | `verified/result.json`, `threaded-bframes-reference.stdout.log` |
| shared path | Hardware decoding import, Main10/HDR file combination, capture playback, NR→SR, file underspeed/FG recovery, image size, source fidelity all exit 0 | `logs/release-p1-20260913/cross/result.json` |
| Non-integer frame rate | 30000/1001 video complete verification 90/90 frames, CFR verification passed | `cross/export-ntsc.stdout.log`, `inspect-ntsc.stdout.log` |
| RTX underspeed tail | Actual NR 16 times, NVOF 2 times, 1 frame generated, failed=false, exit 0; not zero lateness proof | `cross/nr-fg-overloaded-tail.stdout.log` |
| Delivery | All 23 items passed, including native 4K H.264/HEVC NVENC, audio track, full clip decoding and cancellation | `logs/delivery/7490c0d852a04aadbe96eced2106524f/result.json` |

in table `verified/`, `cross/` All relative `logs/release-p1-20260913/`. A single call is ≤180 seconds, which meets the project requirement of ≤300 seconds for a single item.

RTX5070/driver 616.56 actual log:

```text
snippet CreateFeature id=18 result=0x1 (NVSDK_NGX_Result_Success) handle=non-null seh=0
fg-backend: Create DLSSG 640x360 ... result=0x1 ... seh=0
smoke frames=16 generated=1 failed=false ... nrEvaluated=16 nvofExecuted=2
fg-backend: ReleaseFeature result=0x1 ... evaluates=3 resets=2
HDR_MAIN10_NR mode=1 sr=12 generated=11 hardware=1 confirmed=1 frames=12 evaluate=12 pass=1
[export-verify] decoded=59 expected=60 eof=false cancelled=false passed=false
[export-verify] decoded=90 expected=90 eof=true cancelled=false passed=true
```

first round `regression/result.json` The overall result is false because the script mistakenly wrote the actual failure code 1 as a cancellation code 3. The product failed correctly and passed the file status assertion at that time; rerun after correcting expectations and passed. The original records are retained. second round `regression-final/` After passing, the self-check cleans up the repeated state initialization and adds the cancellation check before improving the output, and finally builds and runs again. `verified/` All passed. No modification of the gate threshold masks product failure.

## actual command

Execute in the project root directory:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release -BuildDirectory out/release-p1-20260913/build -RemotePlay -ChiakiCheckout C:/veyra-deps/chiaki-source -ChiakiStage out/remoteplay/chiaki-msvc-stage -RemotePlayPrefixPath C:/veyra-deps/remoteplay-installed/x64-windows-static -ProtocPath C:/veyra-deps/remoteplay-installed/x64-windows/tools/protobuf/protoc.exe -PkgConfigPath C:/veyra-deps/vcpkg/downloads/tools/msys2/3e71d1f8e22ab23f/mingw64/bin/pkg-config.exe
python scripts/gates/release-p1.py --root . --build-directory out/release-p1-20260913/build --output-directory logs/release-p1-20260913/verified
python out/release-p1-20260913/cross_checks.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/release-p1-20260913/build
git diff --check
```

The delivery command is called once by the cross runner; the complete command, time consumption and exit code are saved in two result.json. Rerunning P1 gate to select the new output-directory, the script refused to overwrite the old evidence.

## Boundaries and follow-up

Ordinary files will be explicitly stopped when changing their size midway. There is no automatic resolution playback/export function added this time. Adding full-chip CPU decoding verification at the end of export will extend the verification phase; this is not an enhanced path GPU→CPU pixel readback, and the verification can be cancelled.

patched FFmpeg hash is consistent with launch; no modifications have been made to the SDK, NVIDIA runtime, models, credentials, personal configuration, or legacy release assets. Live PS5/PSN, HDR monitor, long-term stability, 4K60 capture card, and multi-GPU acceptance are not performed; this round of HDR/capture playback does not replace them.

The only next step is to use this new build for user trial acceptance; the old build that has already been run will not be automatically replaced. The two P2s remain in the review report and are not automatically fixed or released.
