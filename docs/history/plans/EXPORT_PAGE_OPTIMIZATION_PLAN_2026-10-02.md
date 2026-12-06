# Veyra export page and batch export optimization solution

> This article retains the judgment made during the initial research; "not yet realized/next step" refers to the research stage. The user has subsequently authorized the implementation of the target schema and the final implementation, acceptance and limitations are provided in [Execution Record](../reports/EXPORT_PAGE_EXECUTION_2026-10-02.md). 

This solution is based on the screenshots of the export page provided by the user and four requirements: out-of-bounds control, organizeable multi-file queue, retention of multiple audio tracks and embedded subtitles, re-export after cancellation, and success notification sound. It is recommended to exit and retry the repair task first, then connect to the editable queue, and finally complete the encapsulation and track retention. Existing independent export workers and enhancement chains continue to be reused.

Study date: 2026-10-02. The current delivery is a research proposal and no product code modifications or Veyra export acceptance have been completed.

## Workspace and collaboration boundaries

- Already downloaded from local `main` fixed commit `09392c4d66b267cc75269b068aaffe3189830d37` Create a branch `codex/export-page-20261002`. 
- Independent source code directory:`E:/项目/Veyra/worktrees/export-page-20261002`. 
- In this round, only this plan will be added and the workspace will be updated. `docs/WORKLOG.md`;Research logs and samples at `E:/项目/Veyra/{logs,tests,tmp}/export-page-20261002/`. 
- Desktop checkout keeps old migration branches and their uncommitted contents. There is no switching, stash, reset, cleaning, or writing to Claude's workspace, and no existing branch pointers are modified.
- `codex/xbox-20261001`, `codex/moonlight-20261001` of submitted content involves `QmlPlayerBridge.cpp/.h` and `CMakeLists.txt`. Independent worktrees avoid overwriting each other at runtime, but do not guarantee that future merges will be conflict-free. During implementation, only relevant functions will be modified and exported, and new queues and encapsulation logic will be placed in files with clear responsibilities to avoid formatting the entire file; in the future, they will be checked and merged by function.
- This round does not launch Veyra, GPU exports, or shared builds, and does not occupy Claude's candidate directory, user configuration, or running programs. Subsequent builds, tests, TEMP/TMP, logs, and test configurations all use the E disk directory dedicated to this task.
- This is not about continuing the old desktop QML migration unattended task. old guard pinned desktop directory, old branches and `main=df41580`, cannot be used to prove the isolation of this task; it has not been run or modified this round. Before subsequent implementation, an independent file range and hash record will be established based on this branch without changing the old baseline. This solution explicitly lists backend dependencies and does not count them as pure UI modifications.
- No commit, merge, push or release; no modification of AGENTS, SDK, runtime library and user files.

## Current status of source code verification

The following line numbers correspond to the above fixed submissions, and subsequent changes should be based on the symbols.

| project | Source code evidence | judge |
|---|---|---|
| Resolution option out of bounds | `qml/Veyra/ExportPage.qml:226` Right column fixed 330;`:297` 8 resolution options crammed into one row.`VSeg.qml` Calculate the inherent width by adding 20 to the text width of each button;`VRow.qml` Allocate space to control slots based on child item width | Layout constraint violation consistent with screenshot. There are about 278 logical pixels left after the two-level margin in the right column, and labels and spacing still need to be placed; this cannot be solved by cropping or reducing the text. |
| Large queues and short windows | `ExportPage.qml:136` The left column is ColumnLayout + Repeater, the right column `:232` Also a fixed-height ColumnLayout | Missing list virtualization and vertical scrolling; adding file and track settings magnifies the problem |
| Video area is calculated separately | `qml/Veyra/Main.qml:190` Duplicate the two columns of 250/330 and the height of 120 at the bottom, the actual trim card is 92 | The layout change of the export page must be synchronized with the native video area and cannot only change the visible QML card. |
| Add and execute | `QmlPlayerBridge.cpp:4539` After selecting the file, immediately ask for the output directory, and then enqueue item by item;`ExportJobManager.cpp:108` enqueue starts immediately when idle | There is a basis for serial execution, but there is no to-be-processed list of "organize first, start later" |
| Queue cannot be edited | `ExportPage.qml:169` Queue rows are not clicked to preview, delete or drag and drop;`QmlPlayerBridge.cpp:5339` Only ended records can be cleared | Requires queue model and real task operation interface |
| State mapping is unreliable | `QmlPlayerBridge.cpp:3424` Match lines by output path and push running lines that are "no longer the current task" to done | The status may change during retries, duplicate names, and consecutive failures; success prompts cannot rely on this set of inferences. |
| Retry with the same name failed after cancellation | `VideoExportJob.cpp:287` retain partial;`ExportJobManager.cpp:81` and `VideoExportJob.cpp:26` Reject partial with the same name;`QmlPlayerBridge.cpp:4027` Hide specific reasons for startup failure | Failure path that can be directly confirmed by the code; there are no user error logs for this cycle, and it cannot be concluded that it is the only reason users encounter it |
| Exit the recycling race | worker is `ExportJobManager.cpp:166` Release the final state first and then exit; the parent process only `:126–134` Observe that the process exits before cleaning up shared; bridge's `:803` Only poll when active/queued, start `:74` and reject residual shared | Static confirmation window exists: the UI sees the final state in advance and stops polling, and remains busy thereafter. The probability of occurrence and whether this feedback is a hit have yet to be reproduced under control. |
| Packaging and track limitations | `VideoExportJob.cpp:136` Hard-coded mp4;`:154–172` Only copies one audio stream, no subtitle/attachment mapping; file picker and batch naming fixed mp4 | MKV, all audio tracks and embedded subtitles need to be encapsulated and transformed. Simply adding a drop-down box will not work. |
| Preview affects clip settings | `QmlPlayerBridge.cpp:3651` The openPath will clear the global trim | Each clip and track selection must be saved independently, and the previous settings cannot be lost by clicking on other files. |

Historical P4 tests have proven partial suspension, cancellation and sequential export, but have not proven "restarting with the same path after cancellation". This round does not take the passing of history as this issue has been resolved.

## Page and queue interaction

Retain the existing dark three-column structure: manage files on the left, preview and entry and exit points in the middle, and set up and start operations on the right.

| area | proposed behavior |
|---|---|
| top left | "File Queue N" and "Add File"; support multiple selection and drag-in files. Added only registration of files and asynchronous reading of information, no export, no ejection of the output directory, and no forced removal of files being previewed. |
| left list | Scrollable, virtualized ListView; displays drag handles, thumbnails, file name, duration, status, and delete button. Click the file to select it and preview it in the middle; the preview selection and the task being executed are identified separately. |
| List management | When you are free, you can remove individual items, clear the list, and drag and sort; these operations only remove records. The waiting items can be adjusted during operation; the current task is locked and needs to be canceled first and then removed. "Clear queue" is changed to "Clear waiting" at runtime |
| middle | Displays the selected file to which the in/out points belong. New files default to the entire file; the range is saved and restored when switching previews. Previewing another file does not change the submitted export input and parameters |
| right side | Present packaging, video encoding, output size, quality, enhancement presets, audio tracks, subtitles, and save directories separately. Resolution 8-segment button changed to existing style drop-down selection; multi-track options occupy separate rows |
| right bottom | The progress, current item number, current task status and "Start exporting N items" are fixed at the bottom; the upper setting area scrolls vertically. CQ displays constant quality to avoid simultaneously displaying invalid Mbps as the bitrate in use |

The normal window continues to use three columns. When the available width is less than three columns, it is recommended to switch to "File/Preview/Settings" inside the export page. The task status at the bottom is still accessible; do not cover up layout problems by modifying the global minimum window size. The existing main window allows 720×260, and acceptance must cover this lower limit and common windows, 100%/125%/150%/200% DPI. Control sizes use explicit layout constraints, according to [Qt Quick Layout Description](https://doc.qt.io/qt-6/qtquicklayouts-overview.html)Check implicit size, minimum size and allocable space.

export page and `Main.qml` The native video area uses the same exported layout size/breakpoint calculation, and provides a certain non-zero rectangle during initialization; when hiding the preview, the corresponding video area is hidden simultaneously. Keep a single videoHost. Validates page cuts, opening files first frame, and DPI switching to prevent video from covering buttons or 1×1 swap chains.

### Queue execution rules

1. Click Start to determine the output directory, preflight files and freeze this batch of settings. Enhancement presets, encoding/encapsulation/quality are batch defaults; each saves its own clip range and track selection. Modifying preview settings during export will not change this batch of tasks.
2. Only one export worker is run at a time, one at a time, in list order. Continue to reuse existing worker isolation and enhancement graphs without creating multiple sets of NGX or multiple parallel GPU exports.
3. Each item has a stable itemId, each attempt has an independent jobId, and the entire batch has a batchId. Results are attributed by ID; the model stores input, output, settings snapshots, status, errors, and progress, and does not guess status by file name.
4. Qt lists are just representations of the task model. Expand the queue management and events of the existing ExportJobManager to avoid QML maintaining one set of sequences and C++ deque maintaining another set of sequences. Use QAbstractListModel to adapt the task model, and drag and drop is completed by ID and insertion position.
5. The new pending list cannot continue to directly call the old "idle-start" enqueue. Provide clear add/startBatch/move/remove/clearWaiting/retry interface; the original caller-compatible wrapper only retains the existing semantics and does not change the old Win32 behavior.
6. File-level failures are marked as failures and the reasons are retained, and subsequent files are continued; batch-level issues such as the entire target directory being unwritable or the disk being full stop scheduling and the waiting items are retained. Failed items are reset from "Retry" to pending to avoid automatic infinite retries.
7. Click Cancel to stop the automatic scheduling of this batch, cancel the current item and keep the waiting items. If you click Start again after the recycling is completed, the canceled items will be recoded, and then the waiting items will be processed; the successful items will be skipped. Pause/resume only retains the current process and is not mixed with canceling and retrying from the beginning.
8. Freeze the current batch members at the beginning; add files during operation as the next batch of pending items and do not secretly add them to the current batch. It is allowed to adjust the order of unstarted items in this batch; the input/parameters of started items remain unchanged.
9. The default output uses `<original name>_veyra.<container>`; Files with the same name, sources with the same name in different directories, and paths with the same input are resolved and displayed before starting. The name is reserved and the final placement does not overwrite existing files; multi-instance competition must report real conflicts.

This round of video queue covers the complete process mentioned above. The picture mode retains the existing single frame/batch picture entry and completes the completion reminder; a set of execution queues for mixed videos and pictures is not included in this video queue transformation.

## Encapsulation and audio track subtitles

**MKV is encapsulation, not encoding. ** The interface should be "Encapsulation: MP4/MKV" and "Video Encoding: H.264/HEVC". MP4 can contain multiple audio tracks and compatible embedded subtitles; multi-track capabilities cannot be promoted as exclusive to MKV. MKV is preferred when you need to preserve the original audio track and complex subtitles of the movie. [FFmpeg stream mapping instructions](https://ffmpeg.org/ffmpeg.html#Stream-selection), [Matroska encoding mapping](https://www.matroska.org/technical/codec_specs.html). 

| Setting | plan |
|---|---|
| audio track | "Keep all / select track / do not keep", it is recommended to keep all for new tasks; the preview only plays the currently selected track, and the preview selection cannot be mistaken for export filtering |
| Embedded subtitles | "Keep All/Select Tracks/Don't Keep"; default keep suggestions presented with container-compatible preflight. Independently switchable subtitle track retention without adding to the subtitle burning process |
| MP4 | Compatible audio tracks can be copied multiple times; compatible text subtitles can be encapsulated, and some input needs to be converted to mov_text. Complex ASS styles, PGS/VobSub picture subtitles cannot be guaranteed to be lossless into MP4 |
| MKV | Prioritize copying compatible audio tracks, SRT, ASS/SSA, PGS, etc. tracks. Preserves ASS required font attachments, track language/titles, default/forced tags. The goal is to keep the compatible tracks intact and does not promise that any codec can be copied directly. |
| Not compatible | Before starting, "Copy/Need to Convert/Not Supported" is displayed track by track. It is explicitly recommended to switch MKV or exclude this track; it is not possible to silently drop tracks, downmix, burn or transcode. Users cannot secretly change extensions when explicitly selecting MP4 |

MKV may not support direct packet copy for some MP4 subtitles such as mov_text, and must be judged based on actual input. Subtitle conversion reuses the existing FFmpeg encoding and decoding capabilities and indicates the converted format; when complex styles cannot be retained, it is recommended to retain the original compatible container or provide a clear prompt. Font attachments are packaged as they are and are not installed into the system or executed. Matroska’s ASS, PGS and font attachment mappings can be found in [Official definition](https://www.matroska.org/technical/codec_specs.html#s_textass). 

### Backend implementation

- Add container, audioPolicy, subtitlePolicy and selected track description to the export job. Maps to FFmpeg's mp4/matroska muxer; you cannot just change the file suffix. The worker's Shared protocol upgrades the version and validates the fields. Container objects containing pointers cannot be copied directly across processes. "All" enumerates all applicable streams in the worker, without setting an implicit upper limit on the number of tracks to truncate.
- Changed single audioIndex/audioStream to explicit input stream to output stream mapping. Video still uses the existing GPU enhancement and NVENC/MF encoding; audio, subtitles, and attachments continue to use the compression package processing of the FFmpeg library. No raw video pipe is connected, no normal GPU pixel readback is added, and the container format is not re-implemented.
- The output retains the supported track codec parameters, channel layout, language, title and tags; whether AAC/AC3/EAC3/DTS/TrueHD/FLAC/PCM, etc. can be copied is pre-checked based on the actual muxer and native version, and "MKV supported" is not used instead of track-by-track compatibility judgment.
- When there is no editing, try to copy the attached tracks as they are; when editing, the video, all audio tracks, and subtitles share the same source time base and the pan timestamps are unified. The original sound offset is maintained, and each track cannot be forcibly reset to zero. Direct audio copying has packet boundary accuracy and does not claim to be precise cropping of arbitrary sample points.
- Text subtitles that cross the entry point need to be retained and trimmed for a valid period. They cannot be discarded entirely because the start time is earlier than the entry point; the end of the subtitle must not exceed the editing interval. PGS/VobSub, etc. also need to retain the decoding initialization/display status and verify the entry point screen. They cannot be treated as ordinary SRT packets minus the timestamp. In the absence of a reliable clipping path, the combination is explicitly rejected in the pre-inspection and the entire acceptance cannot be marked.
- Multiplex FFmpeg interleaved mux, set up bounded buffering; sparse subtitles cannot block audio output, and do not read the entire audio track or subtitles into an infinite queue in advance. Separate acceptance with short samples, long spaced subtitles and long audio tracks.
- Reuse existing HDR/color and enhancement contracts and do not expand Dolby Vision, frame generation backend or new video encoding support in this task; node chain offline export is still prompted according to the current actual support boundaries.

### Container verification actually done in this round

Using system FFmpeg `8.1.1-full_build-www.gyan.dev`, generating independent two-second samples of 64×64, 10 fps, two AAC audio tracks, and two subtitles. Only uses the CPU, no calls to Veyra or NVIDIA runtime, and no replacement of patched FFmpeg required by the project.

| document | ffprobe video frame number | Number of tracks | Number and format of subtitles |
|---|---:|---:|---|
| `E:/项目/Veyra/tests/export-page-20261002/container-probe/multi.mp4` | 20 | 2 | 2 × mov_text |
| `E:/项目/Veyra/tests/export-page-20261002/container-probe/multi.mkv` | 20 | 2 | 2 × subrip |

The complete parameters, tool paths and results of the generated command are saved in `E:/项目/Veyra/logs/export-page-20261002/container-probe/result.json`;Executed independently `ffprobe -v error -count_frames -show_streams -show_format -of json <sample>`, the original report is in the same directory `mp4-streams.json`, `mkv-streams.json`. Both builds and both probes exit 0.

This proves that the package itself can be multi-audio/multi-subtitled, does not prove that Veyra has implemented it, nor does it prove that ASS fonts, PGS, editing or audio/video synchronization have been accepted.

## Cancel and re-export

Do this part first, because unstable single task life cycle will destroy the batch queue.

1. Added "cancelling/waiting for recycling" status, during which new workers cannot be started. Stop new frame submission, stop encoding, close encapsulation, release files and GPU resources in the existing order; retain the current bounded exit timeout and cover only for this task Job Object.
2. Distinguish between "the worker reported the result" and "the process has exited and the parent process has been recycled". As long as the process or IPC handle still needs to be processed, the UI scheduler continues to poll; the shared final state cannot shut down polling alone. The final final state is released by the manager after exiting the collection, and start should also defensively collect the exited process.
3. Use a unique temporary output name for each attempt, such as `.filmtitle.veyra-<jobId>.partial`, and record the assigned tasks. After failure/cancellation, you can only clean up the files you created, and you must wait for the worker to exit and the file to be closed. Cleanup failures preserve the exact path and reason, but don't let historical partials permanently block new attempts.
4. Existing partials with the same name, other task partials, source files, and successful files are all retained; they are deleted without full directory scanning. Create a new temporary file the next time you start, and then safely change it to the official name after successfully closing the mux. If the target already exists, overwrite is refused.
5. If startup fails, the specific reasons are immediately read/returned and notified to the interface, such as target conflicts, setting errors, and device errors; they are no longer uniformly replaced with "See Diagnosis for details." The task line retains errors and corresponding log paths.
6. Retry creating new jobId, cancel/pause flag, timing and progress without reusing old communication state. Cancellation occurs when the official file is saved, and the final status is defined by the actual safe placement result. It cannot be deleted after success or the success sound is played after failure.

In this round, the original program was not run to reproduce this race condition, and no retry was performed to fix it. The above conclusion is divided into confirmed code paths and race condition triggers that need to be verified, and cannot be written as "fixed".

## Completion tone

- Suggestion is turned on by default, and the "completion sound" switch is provided. Use Windows ready-made system tones `MessageBeep(MB_OK)`, no new media playback library is introduced. [Microsoft Interface Description](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-messagebeep). 
- It will beep once when a single file is successfully exported; it will beep once when all batches are successfully exported, and it will not beep continuously at the end of each file. Existing image batch entries will use the same notification rules after confirming that all are completed.
- Based on the actual successful events after the manager has recycled them, use batchId/jobId to remove duplicates; you cannot monitor exportRunning and play it when it changes from true to false, because failure and cancellation will also produce the same changes.
- Partial failure displays the number of successes/failures, and does not play the full success prompt. Cancellation, failure, empty queue and cleared queue are not broadcast.
- The sound call is asynchronous and does not block the UI; whether it is audible or not is determined by the system sound setting, and the completion prompt is still visible. The sound must not be triggered when the switch is closed.

## Implement slicing and acceptance

| order | minimum delivery | Behavior that must be verified |
|---|---|---|
| 1 | Cancellation, recycling, temporary files and specific errors | The same path starts → cancels → starts again, multiple rounds are successful; canceled during preparation/encoding/pause/finishing; shared final state exits before the process; cleanup fails; existing formal files and other tasks are partially unchanged |
| 2 | Page layout and file queue | Add at least 20 files without starting the worker; click preview, single item removal, clear, drag and drop; change A/B/C to C/A/B and actually output in this order; the waiting item editing and the current task are not mutually exclusive; switching files retains their respective trims |
| 3 | MKV and accessory tracks | MP4/MKV × H.264/HEVC; no audio track, dual audio track, multi-channel, multiple subtitles; ASS font, PGS, language and default/forced; container incompatibility clear prompt; A/V and subtitle time before and after editing, and cross-in point subtitles are correct |
| 4 | Completion tips and merge regressions | There is only one success event for single/batch success; no success sound will be played for cancellation/failure/mixed results; turning off the prompt sound is effective; parallel playback and export will not change the current task configuration |

Page checking covers 720×260, 1280×720, 1366×768, 1920×1080 and different DPIs; in addition to static screenshots, it also checks for menu reachability, list scrolling, drag hits, video area occlusion and incorrect long text. You cannot use clip=true to hide the excess part and count it as passing.

Testing is divided into GPU-free queue/status testing, QML interaction testing, real clip export, and ffprobe/replay checks. Cancel the race condition and use the controlled worker to delay exit after releasing the final state to reappear stably; there is no need to try your luck again and again. Track integrity checks number, codec, language, tags, channels, content and timestamps, not just file existence or exit 0. Maximum 300 seconds per test; real NVIDIA Create/Evaluate, encoding errors, and untested hardware logged separately.

Expected files to be touched:

- `qml/Veyra/ExportPage.qml`, `qml/Veyra/Main.qml` Export layout branch and new export components as needed; public VRow/VSeg will not be globally revised yet.
- `src/ui/QmlPlayerBridge.cpp`, `include/veyra/ui/QmlPlayerBridge.h` Export interface, polling and notification, and add queue model adaptation files as needed.
- `src/engine/ExportJobManager.cpp`, `include/veyra/engine/ExportJobManager.h`, `src/engine/VideoExportJob.cpp` and export parameter header; multi-stream encapsulation can be split into independent export helpers.
- `include/veyra/engine/EngineController.h` Currently hosts PlayerOptions, which only expands exported fields as needed; does not expand the player, capture, or sound clock.
- Targeted unit/QML/integration testing; minimal modifications when adding new compilation units `CMakeLists.txt`. The actual document list is fixed before the start of each slice.

The above-mentioned contacts on the back end are necessary for this subsequent implementation, and currently only solutions are provided. Enhanced algorithms, shaders, runtime libraries, old Win32, Claude's streaming branch, and decoding/capture links unrelated to this time are not included in the transformation.

## Review conclusion and next steps

The solution reuses existing worker, FFmpeg and Qt components. The main task is to distinguish "file list, task execution, preview selection" and establish verifiable result attribution. The biggest risk is un-recycling race conditions and subtitle/multi-track timing processing with clipping, which requires more work than moving buttons or adding MKV drop-down boxes.

The source code has been reverse checked: MKV is not regarded as encoding; system FFmpeg samples are not passed as products; "process report completed" is not regarded as "resources have been recycled"; file names or list switches are not used to infer success; workspace isolation is not equated with no future merge conflicts.

The next step is to establish an independent range record for this branch, stably reproduce the same path retry and exit the race state after cancellation, and then connect to the batch queue after completing slice 1. This round of product construction, QML screenshot regression, real GPU export, and prompt sound audition have not been executed.

Study closing checks:`git diff --check` Passed; there is no change in the status list of the original desktop workspace, there is no change in the existing branch pointer, and the only new reference is this task branch. The evidence is `E:/项目/Veyra/logs/export-page-20261002/isolation-check.json`. Currently, only this scheme and the workspace WORKLOG are changed.
