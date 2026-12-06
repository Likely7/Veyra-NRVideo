# Issue 36/37 and BMD log 53 repair results

This cycle is in `codex/issues36-37-bmd-20261013` Two reproducible software fixes completed, and BMD input configuration capabilities completed; build, native window/rotation, and control logistic regression passed. **There is no recovery evidence of the affected BMD real card, so it cannot be claimed that the field black screen has been cured. ** Delayed work, sync/queue/XeLL strategies handed to Claude by users are not modified. There is no merging of main, push, release or production of deliverables.

## #37: Video occlusion operation area in node mode

[Issue 37](https://github.com/Likely7/Veyra-NRVideo/issues/37) The text/comment has been read and archived; the attachment link cannot be obtained, and it is not pretended to have been viewed. Directly use the original 2.0.7-r2 program and QML to reproduce: 9 fields are completed, 8 fields of video HWND are 24–77 DIP higher than the actual video area, and the full screen field is normal.

The reason is that Main has a fixed minus 40 height, while the node stats/status bar grows to 64–117 due to the narrow window and status text. The actual video subwindow therefore covers the lower operating area. NodePage now provides consistent layout with real `videoViewport`, Main uses the same result; when the separator bar is too high, space is also reserved for the lower operation area.

There is no new production timer, changing existing telemetry/UI refresh cadence, or forcing a full window redraw. The original EXE only replaced and repaired QML and passed 9/9; the final EXE was retested on D3D12/software UI × 100%/150% scaling, 9 fields per group, total **36/36**. Covers wide/narrow window, English/Japanese, dragging video height, shrinking window, full screen and back; QML video area is consistent with actual HWND boundary, occlusion is 0. The other two UIs in professional mode have 4 games each, **8/8**.

## #36: Vertical video with Display Matrix

[Issue 36](https://github.com/Likely7/Veyra-NRVideo/issues/36) The orientation metadata in was previously read, but the final rendering was not applied to the pixels. Fixed display motion mapping for clockwise access of containers to PreviewView, final blit, original image comparison, and XeSS. In-image decoding, NR, super resolution, optical flow and protected areas still use the original encoding coordinates; the mouse selection falls back to the source coordinates through reverse mapping. UI reset view retains source orientation.

The real playback also found an omission: there is no valid SAR file, and the window ratio still falls back to the original encoding width and height, causing the vertical screen image to be squeezed into the center of the horizontal screen window after the pixels are normalized. QML's source scale and native pixel scale now use the same direction mapping; it is known that DAR already contains directions and does not repeat inversions.

The verification uses 1920×1080, 30fps, four grayscale quadrant H.264 video, only changes the Display Matrix, and FFprobe records the metadata and SHA separately. Old version 90/180/270 does not rotate in any three directions. The repaired version plays continuously **0→90→180→270→0 in two sets of files without SAR and SAR=1:1, a total of 10/10**: the preview ratio of 90/270 is 0.5625, the native video window is 720×1280, and 0/180 is 1.7778, 720×405; the quadrant order of the actual window pixels is all correct.

GPU rendering test **18/18**, including rotation, original image comparison, stretching, native size, scaling/translation, preserving swap chain and invalid reference fallback; display motion test **8/8**, including three rotation directions and vertical screen contain. The same new test program with the old shader fails in rotate90/motion case4, proving that the regression can identify the old defect. HDR/DeckLink 10-bit GPU color regression passed separately.

These tests demonstrate that rendering and motion mapping are correct and do not equate to the vertical image quality of verified real NR/frame generation. Rotation is merged into the existing final sample, with no added independent rotation passes, production pixel readbacks, or frame-by-frame CPU waits. **The orientation processing of offline export/image output screenshots has not been changed or accepted in this round. **

## BMD: Software input configuration differences and fixes

Original log 53 fixed at `archives/issues36-37-bmd-20261013/log53.log`, the original input SHA is maintained. according to `decklink-negotiate` Re-checked, a total of **5 times** successfully entered the native negotiation (the initial WORKLOG record was 6 times, corrected), all of which were manual 4K25/23.976/30. EnableVideoInput, StartStreams succeeds, but status `locked=0`, detection mode unknown, callback `noInput=true`;All connection readings are `0x1`. This shows that the native capture did not obtain a valid input frame and cannot be blamed on the subsequent NR or display link.

Local SDK enumerations are well defined `0x1=SDI`, `0x2=HDMI`. Fixed source code of OBS [e7f0b0d/decklink-device-instance.cpp](https://github.com/obsproject/obs-studio/blob/e7f0b0d43c538f5d108aa4cbea473d57b3012a1a/plugins/decklink/decklink-device-instance.cpp) Explicitly set the selected `bmdDeckLinkConfigVideoInputConnection`;The old Veyra read-only driver is currently set up without an explicit user-selected entry. This is a confirmable difference in software capabilities. **The user's actual physical port and OBS specific source settings are still unknown. It cannot be concluded from the log that the user's wiring is wrong, nor can it be concluded that the input port is the only cause. ** Just because the driver supports automatic detection does not mean that the manual format in the log has enabled automatic detection.

Now the native device list retains the identity of the old driver, and lists independent HDMI, SDI and other inputs according to the support bits reported by the device, without guessing cards by name or blindly scanning ports:

- Explicit input has a stable device ID suffix and is preserved using the capture preference; the old path continues to follow the driver. True CapturePreferenceStore for HDMI/SDI vs. `decklink:auto` Round trip save tested.
- Query the mode support of the SDK according to the selected connection, and filter unavailable modes; unsupported combinations are not silently replaced with other formats.
- Before enabling SetInt and reading back the verification, record requested/actual/supported/verified; if SetInt is successful but the driver ignores it, readback fails, etc., the selection cannot be considered successful.
- When closing, the original input will only be restored if the driver still maintains the settings of this program; if the external program has been modified, the external changes will be retained. Do not write persistent driver preferences and do not change EDID.
- Errors involving no valid signal include the selected port, prompting you to check the software input selection or use automatic detection of the format. The presence and success of the COM interface is no longer considered to have been captured.

Port control only occurs in the configuration/start-stop phase, and no frame-by-frame switching, waiting or new capture buffering is added. The real card time consumption and real card input delay of device/mode enumeration have not been tested in this round. BMD unit/state machine tests **43 passes**, 16 of which cover new port paths, failed readbacks, retries retaining original ports, recovery, and external changes; 0 real BMD devices. Common capture device enumeration only includes WebcastMate/OBS virtual cameras, and they are not replaced by USB real cards for acceptance in this round.

Affected users should subsequently select the same HDMI/SDI input as OBS in native mode, and first select "Automatically detect input format" to retest; avoid continuing to manually guess 4K25/30 when unsure of the actual format. Acceptance should check valid frames, lock/detection mode, real picture and audio at the same time, not just the successful startup. The original Driver options are retained for compatibility with old configurations and may still follow the original default input of no signal.

## Build, evidence and failure records

All products are in `E:/项目/Veyra/`: build/tests/logs/tmp/reports/archives of this task, and window regression `issues36-37-bmd-20261013-ui`, `issues36-37-bmd-20261013-pro` Subtasks. Uses an existing external SDK with patched FFmpeg; source Git does not include SDKs, runtimes, models, or test media.

Actual entrance:

```text
python -X utf8 -B -I scripts/acceptance/test-2.0.7-build.py --task issues36-37-bmd-20261013 --label 2.0.7-issues-fix --extra-target veyra_preview_geometry_tests --extra-target veyra_experimental_backend_tests
python -X utf8 -B -I scripts/acceptance/pro-video-geometry-test.py after --page node --task issues36-37-bmd-20261013-ui --renderer d3d12 --scale 1 --donor-app <This round of product> --media <GTA VI 4K>
python -X utf8 -B -I scripts/acceptance/rotation-video-test.py after --task issues36-37-bmd-20261013 --stage-label d64d7af --donor-app <This round of product> --media-dir <Four Quadrant Video Catalog>
python -X utf8 -B -I E:/项目/Veyra/tmp/issues36-37-bmd-20261013/run-tests.py cpu-final
python -X utf8 -B -I E:/项目/Veyra/tmp/issues36-37-bmd-20261013/run-tests.py gpu
```

| evidence | Final result/position (corresponding task under logs) |
| --- | --- |
| First complete build | 552 steps, 29 goals, 126.5s,`build-20261013-224232/receipt.json` |
| final product build | d64d7af, 670 inputs, 29 targets, 29.0s,`build-20261013-231312/receipt.json` |
| CPU 11 group | `cpu-final-232222/receipt.json`, all passed, binding final test EXE |
| GPU vs old shader negative comparison | `gpu-232224/receipt.json`;18 rendering, 8 motion and color regression pass; two old shaders fail as expected |
| Old version actual rotation negative control | `rotation-before-231023/receipt.json`, three non-zero directions failed |
| True rotation after repair | `rotation-after-231453`, `rotation-after-232040`, 5 passes each, PNG actual inspection |
| Node 36 field | Final D3D12/software × 1/1.5 receipt for ui task; both passed |
| Professional mode 8 games | pro task D3D12/software receipt; all passed |
| Device enumeration | `usb-232352/receipt.json`, only two virtual cameras; no USB/BMD real card rate test was performed |

The failure is not masked: the first 160×96 lossless H.264 sample is High 4:4:4 Predictive/profile244, although the pixel format is yuv420p, FFmpeg software decoding is normal, and the native hardware decoding is blurry.`rotation-before-230431` The failure screenshots/logs and original files are retained; it does not count as spin test evidence, nor does it fix the profile's hardware decoding/rollback. Later, regular H.264 four-quadrant files will be used.`rotation-after-231059` The missing window proportions without SAR are exposed, and the QML mapping is added and then reconstructed and passed the two types of file tests.

Software UI first passes 9 field geometries, but acceptor incorrectly looks for `interface renderer=software`, the actual product log is `interface=software` Prompt with OBS software UI, causing receipt failure. The correction is to rerun after confirming the two actual logos together, both scalings pass, and the original failure receipt is retained. Also fixed is a test flaw in which the existing display motion test passes old zoom constants to the new version 16 constant shader; a new independent present-motion entry is added to avoid mixing SDK initialization into pure mapping tests. Guard rejects test when user player is found before starting, user confirms shutdown before continuing GPU/window regression.

The final audit validator mistook the catalog root object for an array and failed; corrected to read `entries` Afterwards, all the original 2245 entries (including duplicate keys) were confirmed and kept in their original order, with only 8 new entries added. This error did not change the translation data or product, the failure description is saved externally `audit-validation-failure.json`. 

Final private QA EXE SHA256:`7ce5f602b526c921a854bfbd3edce50443a8f8756713010af4dc9bbc2cb75258`. The private test stage is not a delivery package and cannot use the old package manifest it inherits to claim to have been repackaged. **1641 files** of the original r2 were reviewed based on all hashes/sizes of the original manifest; 73 HEAD/status and original log protection of the old working tree passed. Final commit, source code bundle, build and each receipt binding see `reports/issues36-37-bmd-20261013/final.json`. This round does not promise new full hardware performance, end-to-end latency, HDR/NR/frame generation vertical screen image quality or BMD field passing.
