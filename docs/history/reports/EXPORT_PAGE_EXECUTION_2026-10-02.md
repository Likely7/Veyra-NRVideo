# Veyra exports optimization execution and acceptance records

2026-10-02 User authorization target mode completes export optimization. branch `codex/export-page-20261002`, workspace `E:/项目/Veyra/worktrees/export-page-20261002`,starting point `09392c4d66b267cc75269b068aaffe3189830d37`. Product changes and native targeting acceptance are complete and there are no commits, merges, pushes, or releases.

## accomplish

- Adding on the left supports multi-selection and dragging, and adding only adds to the queue. Supports click preview, single item removal, clearing, and drag sorting. Click Start to serially export the current batch; files added later will be saved for the next batch. Waiting items can be reordered or removed, but current execution items cannot be removed. Each file retains clip/track selections independently; freezes batch settings when started.
- The right setting is scrollable, the bottom operation is fixed and accessible, and the resolution is changed to a bordered drop-down box. The small window switches the file/preview/settings tab; Main and ExportPage share the layout calculation, and the native video is hidden with the tab. Local dark controls do not change public controls.
- MP4/MKV and H.264/HEVC are selected separately. By default, all audio tracks and embedded subtitles can be selected or turned off on a file-by-file basis. Compatible track copy archive, retaining channel, language, title and default/forced. Text subtitles are converted when necessary and style loss noted; MKV retains ASS font attachments. "All" has no limit on the number of tracks; only the upper limit of 64 can be manually selected.
- Continuous polling is performed for the canceling/ending status, and the final status is released only after the worker process is recycled. Each time Atomic reserves its own temporary files, cancel only cleans its own files. Old partials do not block retries; formal files are not overwritten. Preserve the exact path on cleanup failure. Results that have been safely saved do not become failed due to late cancellation.
- Only one prompt will be given if the entire batch of videos is successful; no success sound will be played for cancellation, failure, and mixed results. The same rules apply to image batches. Windows MessageBeep is enabled by default and can be turned off and persisted; actual audibility is controlled by system volume and sound scheme.

Added ExportQueue, QmlExportQueueModel, and ExportStreams; reused the existing single worker, GPU enhancement chain, and D3D12 NVENC without creating a new playback/enhancement pipeline, video pixel readback, or modifying the media runtime.

## isolation and product

immutable baseline `E:/项目/Veyra/archives/export-page-20261002-start/scope-baseline.json`, SHA256 `d135f9ad55aacddc3ca5cf6f0771991b863306ebb5931d6e00c0a5aac9d4daae`,1109 file. every round `python -B scripts/acceptance/export-page-control.py` PASS. No other workspaces, old guard/baseline are written, no other checkouts, stash/reset or other task processes are switched. Changes made by other Agents themselves are not counted as changes to this task.

| use | absolute path |
|---|---|
| Final runnable version | `E:/项目/Veyra/test-packages/export-page-20261002/veyra_qml_ui.exe` |
| Build | `E:/项目/Veyra/build/export-page-20261002` |
| Media, output, screenshots, isolation configuration | `E:/项目/Veyra/tests/export-page-20261002` |
| Build/test log | `E:/项目/Veyra/logs/export-page-20261002` |
| Child process TEMP/TMP | `E:/项目/Veyra/tmp/export-page-20261002` |
| stage tool temporary directory | `E:/项目/Veyra/tmp/ui-migration-stage/{baseline-app,candidate-ui-001,export-page-20261002}` |
| Incremental source code archive | `E:/项目/Veyra/archives/export-page-20261002-final` |

MSVC 2022, Qt 6.8.3, the project already has patched FFmpeg (PS5 slice patch remains unchanged); system FFmpeg 8.1.1 only generates/checks media. SDK/runtime/media does not enter source code Git. The final package AMD/Intel directory is converted from a staging link to an independent copy with consistent file-by-file hash, without relying on intermediate staging, see `final-runtime-copy.json`. Keep the existing PreviewView integer to float compilation warning and do not declare zero warning.

Final package executable SHA256 `4fe74b404f7d577ff212ca20cdf0f8fb0b793904c8c9598325ee3650a3be0310`, the same as the build; the 52 QML source files are consistent one by one, and the test Loader in Main has been restored and removed. See `final-audit.json`. Intermediate staging delete commands are automatically approved for `blocked by policy` Denied, no deletion was performed;`baseline-app`, `candidate-ui-001`, `engine-app` All its logs are retained, see `cleanup-deferred.json`. There is no bypassing the denial via other tools.

Build:`python -B scripts/acceptance/export-page-build.py <unique log name> <target...>`, targets veyra_qml_ui, veyra_export_workflow_tests, veyra_export_queue_tests, veyra_export_worker_failure_tests, veyra_qml_quick_tests, veyra_qml_data_tests, veyra_qml_easing_tests. Final related logs `build-final-review-001.log`, `build-boundary-fix-001.log`, `build-boundary-test-001.log`, exit 0. 

## Evidence of acceptance

Log names are relative to the logs directory above. drive `python -B scripts/acceptance/export-page-tests.py <pattern> <unique identifier> [material]`;The upper limit of a single test sub-process is 290 seconds.

| scene | Local results and logs |
|---|---|
| Preparation/pause/encoding cancellation, retry with the same path, worker final state 1200ms earlier than exit | `lifecycle-final-001.log` PASS; foreign partial remains 24 bytes, and the final 20 frames are fully decoded |
| Cancel before saving, clean up if occupied, try again without blocking the residue, cancel after saving | `lifecycle-boundary-003.log` PASS; Error 32 and the temporary path are retained, and the safe disk placement result remains successful. |
| 20 files only add, stabilize ID, drag and drop, independent trim/track selection, freeze batch, clear | `queue-unit-003.log` PASS |
| Real C/A/B sequence, add D late and leave a batch. Failure to mix will not report all successes. | `queue-001.log` PASS; 4 copies of probe, 30 frames each, 2 audio tracks, 2 subtitles |
| Actual page/bridge/model/worker, preview switching does not interrupt export, file-by-file trim recovery | `production-ui-final-001.log` PASS; screenshots and profiles are in the directory with the same name under tests |
| Prompt sound, mute, cancel, fail, picture success/conflict/cancel | Same as above: the whole batch of videos is successful once, the sound request and mute are successful zero times; the whole batch of pictures is successful once; the rest are zero times; turn off preference saving |
| 720×260, 1280×720, 1366×768, 1920×1080, mouse drag/menu border | `qml-1-full-001-results.log` 29/29, including 8 items on this page; final 200% `qml-2-final-001-results.log` 8/8 |
| 100/125/150/200% DPI | `qml-1-002`, `qml-1.25-002`, `qml-1.5-002`, `qml-2-002` The results are 8/8 each; screenshot for review |
| MP4/MKV × H.264/HEVC, dual audio tracks, multiple subtitles | `mp4-001`, `mkv-001`, `mp4-hevc-001`, `mkv-hevc-001` Export /probe/decode passed |
| mov_text→ASS, SRT→mov_text | `mkv-convert-001`, `mp4-convert-001` PASS |
| 0.7–1.7s editing, text subtitles crossing the entry point and truncation at the exit point | `mkv-trim-001`, `mp4-trim-001`: 10 frames; subtitles 0–0.600s, 0.800–1.000s, text retained |
| AAC starting sample and compressed package integrity | `mkv-002`, `mp4-002`, `track-content-001.json`: 284 packets with the same content; input/output each 144384 decoded samples |
| ASS and font attachments | `mkv-font-001`: ASS package SHA256 is the same; TTF 1045720 bytes, SHA256 b3658eadae55e682b5f69eb64c439c1ecc8f196c0bb8d4756d145d13bc86476a is the same |
| 5.1 FLAC+multi-AAC, no audio track, 30s sparse subtitles | `mkv-six-001`, `mp4-silent-001`, `mkv-sparse-001` probe/video audio decoding passed |
| All 65 audio tracks retained | `mkv-sixty-five-001`: 65 items, codec/channel/language matching, video and all audio decoding passed |
| Select tracks individually, do not retain all | `mkv-selected-001`, `mp4-none-001` PASS; the content of the selected subtitle package is the same |
| PGS whole piece copy | `mkv-pgs-004-subtitle-packets.json`: Input/output 2 packets each of SHA256 are the same, 240-frame video decoding passes |
| PGS→MP4, PGS editing, compression PGS is not supported | `mp4-pgs-reject-001`, `mkv-pgs-trim-reject-001`, `mkv-pgs-reject-005` Clear failure, no false success official document |
| Color export chain, data isolation, QML curves | `color-chain-003.log` 11/11 (Direct export/worker decoded pixels are the same);`qml-data-003.log` PASS; `qml-easing-003.log` failures=0 |

Real video export uses RTX 5070, NVENC D3D12. The NR/SR/FG algorithms are unmodified and there are no full enhancement, AMD/Intel live or HDR passes inferred from no enhancement/color chain testing. Not artificially listened to. Qt contentItem screenshots do not contain independent HWND video pixels; the real preview and area (636×532 at 282,56) have production logs, and the black area of the screenshot is not regarded as screen verification. The overall QML suite retains the veyra stub warning from the old ProPage tests and there are no corresponding QML errors for this page's standalone/real tests.

## Failure logging and repair

1. MKV AAC original negative time priming packet is discarded, while CodecDelay is retained, and the header is repeatedly deducted. The complete export retains priming, and the clipping clears the original initial_padding; subsequent payload/decoded samples are consistent.
2. The official PGS small sample uses track compression which is not supported by the native patched library. Demultiplexing only prints Unsupported encoding type, and pgs_frame_merge automatically loses packets but returns success. Early mkv-pgs-001/002/003 only track header passed, **subtitle content failed, does not count as acceptance evidence**. Added PGS package structure check to explicitly reject; after using system FFmpeg to losslessly repackage into ordinary PGS, the contents of the two packages of the product are the same. There is no replacement media library.
3. Fault injection found that the general Canceled copy overwrote the temporary file deletion failure path; after removing the overwrite, lifecycle-boundary-003 passed.
4. The first QML assertion error requires that scrollable content be fully loaded into the viewport, and mistakenly assumes that screenshot save returns a Boolean value. Changed to border/reachability and PNG checks. Windows native style rejects custom selectors, this page uses Basic with dark scrollbars/checkboxes.
5. Boundary testing initially incorrectly waited for 100% of the process before recycling (the current upper limit is 99.9%), instead observing that the official file exists and the process is still alive. The initial test of the color chain lacks the data directory confirmation variable, and passes VEYRA_TEST_COLOR_CHAIN_DATA_ROOT=this task engine-app/runtime_local. Failure logs are retained and not overwritten.

PGS source [FFmpeg samples](https://samples.ffmpeg.org/sub/PGS/supsample.mkv), 23644 bytes, SHA256 e6c8f93f57d0371603704d7e7b16933e6c4c5df669da42b42a2a84de881e0f27; Native Arial fonts and samples are only used in local regressions and do not go into the delivery package.

## clear limits

- **Picture subtitles such as PGS/VobSub only support the retention of the entire film, and this track combination is explicitly rejected when editing is included. ** This subtitle track can be exported as a whole or excluded, with no pretense precision cropping support.
- Track compression that is not supported by the media library in old MKV requires lossless re-encapsulation or exclusion of the track; subtitles cannot be lost silently. Font attachments are only retained for output and are not installed.
- The audio track is directly copied with the packet as the boundary, and there is no guarantee of precise clipping at any sample point; text subtitles are explicitly clipped at the entry/exit points.
- Node chain offline export will continue to use the existing unsupported prompt, and its execution capabilities will not be expanded this time.
- This is an independent local test version. The source code remains in this branch of the working tree to be reviewed and integrated. There is no new Release.

## 2026-10-02 Claude Acceptance and Correction

Users requested to review the export changes of this round of Codex and merge main. Review conclusion: Cancel recycling, exclusive temporary files, queue freezing, MKV/multi-track/subtitle path design are correct, and all original acceptances have been rerun and passed. Found and fixed a default behavior issue:

- **"Keep All" will fail when encountering a track that cannot fit in the current package. ** The default audio tracks/subtitles in the queue are "all", and the default packaging is MP4; common MKV video sources with PGS picture subtitles (or any picture subtitles when editing) will directly fail in the pre-checking stage, and are more likely to fail to be exported than the old version (with only one audio track and no subtitles). Now it is changed to: "All" only means "all that can be accommodated in the current package". Tracks that cannot be accommodated are skipped and listed in the queue item description and completion message ("Some tracks cannot be accommodated in the current package and are not retained"). When all audio tracks are skipped, an additional prompt is "The exported video will have no sound"; if the track manually selected by the user cannot be installed, an error is still clearly reported. Switching from "All" to manual selection no longer brings skipped tracks into manual selection.
- The page track description is updated simultaneously.

Rerun (log in `E:/项目/Veyra/logs/export-page-20261002/*-claude1*`): mp4, mkv, mkv-trim, lifecycle, lifecycle-boundary, queue, regression, ui, qml (1x 8/8) all PASS; new `mp4-pgs-skip`, `mkv-pgs-trim-skip`(all policies: successful export, PGS skipped, result message containing "not retained") and changed to manual selection `mp4-pgs-reject`, `mkv-pgs-trim-reject`(Clear failure, no official documentation) PASS.
