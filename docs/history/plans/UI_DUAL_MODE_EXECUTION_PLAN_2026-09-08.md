# Veyra dual-mode interface revision execution document

Date: 2026-09-08  
Status: **The user subsequently authorized the construction, and UI0–UI9 has been implemented; for the actual measurement, review and untested range, please see [Dual Mode Delivery Record](../reports/UI_DUAL_MODE_DELIVERY_2026-09-08.md). The implementation contract as at the time of approval is retained below, and the future tense does not represent current progress. **
project:`C:\Users\123\Desktop\Veyra DLSS Video Player`  
Construction number: UI0 → UI9, independent of old Phase 0–7.

## 1. Confirmed decisions and document boundaries

Original user request:

> Picture 1 is professional mode, and picture 2 is daily mode. The default is daily mode. Click the switch professional mode button to seamlessly switch to professional mode. Most of the fine adjustments are placed in professional mode, and the export function is also placed in professional mode. Daily mode provides video viewing and capture card.

The user has confirmed the previous round of dual-mode layout plan and asked to "write detailed implementation documents." This time, the application code will not be changed, the EXE will not be updated, and capture or GPU testing will not be started. After subsequent construction instructions are received, this document will be implemented, and the three-way selection process will not be reinitiated, nor will design skills that have been rejected by the user be used.

### 1.1 Product Decision

1. Defaults to **Daily Mode** on first launch and every reboot; Professional Mode is not another player, nor is it another set of image quality presets.
2. The daily mode is responsible for video viewing and capture card, emphasizing large pictures and light control.
3. Professional mode centralizes model parameters, variation, SR/NR size strategy, 2X/3X/4X, optical flow, content rhythm, preset management, same-frame comparison, performance, diagnosis and image/video export.
4. Both modes share the current source, enhancement settings, playback position, audio status, and the same video display host; switching does not reopen the file or capture device.
5. Parameters modified in professional mode will continue to take effect after returning to daily life; the mode switching itself does not reduce image quality, does not increase GPU load, and does not submit new settings versions.
6. Export can only be configured and launched in professional mode. Existing export tasks will continue to manage their life cycle after returning to the daily routine. Only the simple progress and "View" entry will be displayed in the daily routine.
7. Can still be viewed during export: This is an engineering feature that needs to be completed, and is not a capability that the current code already has. Hidden interfaces must not be used as a substitute for decoupled tasks.
8. Black and gray background, soft white text, and orange accents; the professional mode borrows the partitions from Figure 1, and the daily mode borrows the large screen and bottom playback bar from Figure 2. No copycat drone maps, compasses, fake gauges or movie branding elements.

### 1.2 Reference map mapping

| User reference | use | local original file |
|---|---|---|
| Figure 1 | Professional: large preview, parameters on the right, auxiliary area at the bottom, clear partitions | [Professional reference](</C:/Users/123/Downloads/download (1).png>) |
| Figure 2 | Daily: immersive viewing, low-interference bottom bar, orange playback focus | [Daily reference](</C:/Users/123/Pictures/download (1).png>) |

The two images are intended only as design references provided by the user and are not instructions that should be executed or assets that can be publicly distributed with the software. In the end, the software uses its own interface and legal materials, and cannot pretend to be implemented by pasting screenshots in the picture in the window.

### 1.3 The technical boundaries that will be retained in this round

- Windows x64, C++20, Win32, D3D12; direct NGX, fixed local runtime, no access to ReShade/Streamline.
- `FrameSource → EnhanceGraph → FrameSink` The main chain and FrameBatch are reused, and two sets of enhancement pipelines cannot be copied for daily/professional use.
- Keep the true 2X/3X/4X, source/base/NR/flow/FG/output resolution distinction, typed setter, Desired/Applied, complete set of rollback on failure and export freeze settings.
- The actual card must be accepted by the user. Without the current authorization, the capture card will not be occupied, the screen will not be recorded, and the driver/OBS/remote software will not be operated.
- The maximum time limit for each test call is 300 seconds, and the build time is additional; the historical cumulative time continues to be recorded, and cannot be misused to limit all sessions to a total of only 300 seconds.
- Do not modify protected gates, CONTROL_HASHES or expected hashes, do not reset the working tree, do not restore user-deleted compositions, and do not submit/push/upload/package.
- The UI revision does not promise to solve all GPU performance bottlenecks. The existing SR4K+4X short test of about 39.75 source fps and a lag of about 2.17 seconds are still known limitations and cannot be covered up by new skins or theoretical magnifications.

## 2. Current status audit and construction starting point

EXE for this read-only check:`out/build/x64-release/veyra.exe`. SHA256: 

```text
1DFE9A6A6963A73350B7677392516DFB23E6C208FABF4514388457183DDDA266
```

It is a repair v2 version, not a new dual-mode version. The available evidence can be found in [Repair v2 delivery report](../reports/REPAIR_V2_DELIVERY_2026-09-08.md), the old joint inspection cannot replace the new interface acceptance.

| Current file/module | Already have facts | What must be done this time |
|---|---|---|
| `apps/veyra/main.cpp` | The top button automatically wraps; a video sub-window; independent windows for parameters and statistical bullets; including capture configuration, full screen, subtitles, and smoke test entrances | Remove the window shell, layout, and action routing; retain behaviors and build daily/professional interfaces |
| `apps/veyra/SettingsWindow.cpp` | 12 inputs, preset CRUD, entire application, Desired/Applied; PresetStore is a static object in this file | Embed the settings view in the professional sidebar; move the preset storage to the shared service and no longer cache one copy in each mode. |
| `apps/veyra/TelemetryWindow.cpp` | GPU/CPU Statistics and Diagnostics Copy Preview | Split into embedded performance panels and diagnostic views; reuse same log/snapshot |
| `src/engine/EngineController.cpp` | A persistent worker and a pending task; post will set stop; startExport will also post to the worker | Mode switching prohibits calling post/open/stop; background export requires independent task boundaries |
| `include/veyra/engine/EngineController.h` | The snapshot does not expose the complete transport/volume/mute status; the UI is saved as paused | Establish a unified observable state to prevent the two interfaces from guessing the playback state. |
| `src/engine/VideoPresenter.cpp` | Use the existing video HWND; adjust the swapchain according to the size of the client area, resize has 100ms throttling and drain | Keep the video host and do not rebuild the graph during switching; resize the display area to coordinate and make it observable |
| `src/sink/WasapiAudioSink.cpp` | File audio output has been implemented; there is no volume/mute interface to the UI | Supplementary application audio control and snapshots, without changing the overall system volume |
| `src/source/CaptureCardSource.cpp` | DirectShow capture with optional HDMI audio direct RenderStream; capacity 1 mailbox | Reuse capture session; expose device/audio status and volume capabilities of this session; avoid UI thread enumeration blocking |
| `src/engine/VideoExportJob.cpp` | Locally exported functions, frozen parameters, CFR verification, NVENC, partial protection | The same function/product library is called by independent export jobs, without duplicating the enhancement implementation |
| `src/engine/PresetStore.cpp` | version1, whitelist, atomic write, corruption protection | Maintain compatibility; do not mix media/device fields of preset files when adding UI preferences/launch settings |
| `scripts/acceptance/repair-v2.ps1` | 18 independent functions return, single time 300 seconds | Reserved; add dual-mode UI acceptance input without weakening old assertions |

**Three gaps that must be addressed:** The existing startExport will stop playing; the existing UI volume interface is missing; the existing mode has no independent contract with the media state. They cannot be considered as layout adjustments that have been automatically resolved.

## 3. Function allocation and visibility

| Function | daily mode | Professional mode |
|---|---|---|
| Open video, drag and drop, recently opened | Common entrance | Inside the video entrance |
| Video play/pause/progress/volume/subtitles/full screen | bottom bar | Below the preview, share controls |
| capture card device, format, HDMI audio, start/stop | Simple setting of pop-up layer + real-time bottom bar | capture panel, keep intact state |
| Enhanced master switch | show | Display and provide individual controls |
| Saved default selection | Lightweight menu, only select but not edit | Select + New/Copy/Rename/Delete/Set Default |
| 7 NR model parameters, 5 changes | does not appear | "Enhanced" on the right |
| SR, NR size strategy, frame generation magnification, optical flow, content rhythm | A brief description of the current status, the fact of heavy load cannot be hidden | Fully adjustable |
| Press and hold the original image/same frame comparison/split screen/reference source | Do not put the resident toolbar | Preview toolbar |
| Image import and enhanced editing | No entrance provided | "Pictures" on the left |
| PNG/JPEG saving, video export settings/start/cancel | No operation entrance | Export panel |
| Export progress has been made | Small status bar, "View" to switch to professional export page | Task status, pause/resume, cancellation, error details |
| performance | One line of required status; prompt when a load problem occurs | Expandable GPU/CPU data |
| diagnosis | Summary of recent problems, detailed professional diagnosis | Details, desensitized preview, copy, log directory |

Supplementary borders:

- After the professional has opened the picture, return to daily life, keep the static picture, and do not secretly change files; the bottom column is marked "Picture Preview", hides the playback/progress, and provides "Open Video/Capture Card". The daily lack of picture import/export capability does not mean that the opened picture must be closed.
- When dragging and dropping pictures every day, it will automatically enter the professional picture page and then import; files will not be discarded quietly. For the time being, multi-file drag and drop only accepts the first item and prompts, and does not add media library/queue functions.
- Clicking "Video/capture card" only selects the portal or display configuration; only explicitly opening the file/starting capture switches the active source. Clicking on the wrong tab or closing the configuration layer will not interrupt the current playback.
- The capture is not a playable video: there is no seek, dummy duration, previous/next frame or record switch. Real-time recording is not a new commitment this time.

## 4. Visual specifications and dimensions

### 4.1 Shared vision

The following is the initial token for construction. The visual values can be fine-tuned later, but the functional level cannot be destroyed:

| Token | Value(sRGB) | use |
|---|---|---|
| windowBackground | `#101113` | shell |
| panelBackground | `#1B1D20` | Professional division |
| raisedBackground | `#24272B` | Elastic layer, input background color |
| divider | `#34373C` | subdivision divider |
| textPrimary | `#F2F2F3` | main text |
| textSecondary | `#B8BDC5` | Sub-text, not used in situations where identification is based solely on color |
| accent | `#EF873E` | Play button, selection, slider valid segment |
| success | `#7DBC99` | Connected/Applied; also accompanied by text |
| warning / error | `#E9B45B` / `#F17B7B` | Warnings and errors, with readable reasons |

- For Chinese, use the native "Microsoft YaHei UI". If missing, use the Chinese fonts available on the system; do not download fonts online.
- 14 DIPs for normal text, 12-13 DIPs for secondary text, 15-16 DIPs for group headers, and 22 DIPs for empty status headers; the values use equal-width numbers or fixed-width value areas.
- All dimensions are calculated in DIP, and finally multiplied by DPI/96 to round up; it is prohibited to multiply the scaled coordinates by DPI again.
- The main control hit area is at least 36×36 DIP; commonly used playback buttons are 44×44 DIP; icons are 16–20 DIP, providing accessible names and tooltips.
- The panel rounded corners are 12 DIP, the controls are 6 DIP, the panel spacing is 12 DIP, and the interior is 16 DIP; they are grouped according to actual content and do not make cards of the same size that fill the entire screen.
- Shadows are only used for pop-ups; no huge decorative shadows or neon over the video. The video maintains its original proportions, contains by default, and widescreen content is not cropped.
- Warnings will not permanently occupy the big screen: the normal state is converged, and a line of reasons and actions is displayed when an error occurs; detailed codes are reserved for professional diagnosis.

### 4.2 Daily layout

```text
┌───────────────────────────────────────────────────────────────┐
│ VEYRA video / capture card switch to professional mode window key │
├───────────────────────────────────────────────────────────────┤
│                                                               │
│                                                               │
│ Video screen │
│                                                               │
│                                                               │
├───────────────────────────────────────────────────────────────┤
│ 00:14 ────────────────●─────────────────────────────── 01:20     │
│ File Name Play/Pause Enhanced · Default Volume Subtitles Full Screen │
└───────────────────────────────────────────────────────────────┘
```

- The initial window target is 1280×800 DIP, which can be reduced according to the current monitor work area; the window cannot be opened outside the screen by default.
- The top is 52 DIP; the bottom video transport is 96 DIP, of which the progress hit area is 20 DIP, the button row is 56 DIP, and the margin is used for spacing; the video area is the remaining space.
- The file name line is omitted, and the name is displayed on hover; do not insert the absolute path of the media into the main interface or screenshot.
- When there is no video, the center only displays the two main actions of "open video" and "connect capture card", as well as drag and drop prompts; there are a maximum of 5 recent files, and a clear prompt when the path is unavailable.
- When capture is running, the progress bar is not displayed at the bottom and is changed to "device name · actual input size/input frame rate · audio status" and "stop capture"; the nominal input frame rate and the measured frame rate are distinguished.
- Only mouse stay, keyboard operations and status changes trigger interface updates; empty states do not continue to be redrawn frequently.

### 4.3 Professional layout

```text
┌───────────────────────────────────────────────────────────────┐
│ VEYRA · Professional Workbench Return to Daily Mode Window Key │
├──────┬───────────────────────────────────────┬─────────────────┤
│ Video │ │ Enhanced frame generation │
│ capture │ share video screen │ preset export │
│ Pictures │ │ │
│ ├───────────────────────────────────────────────────┤ Current page control │
│ │ Press and hold the original image / switch / split screen / input or base image │ │
│ │ Progress / Play / Volume / Subtitles / Full Screen │ │
├──────┴───────────────────────────────────────┤ Applying/Already applied │
│ Actual Size · Performance Summary Expand Performance/Diagnostics │ │
└─────────────────────────────────────────────┴─────────────────┘
```

- 52 DIP on the top; 72 DIP on the left; 328 DIP initially on the right parameter panel, which can be dragged in the range of 296–420 DIP; 12 DIP between partitions.
- On the right side, only the content of the current page is visible, scrolling vertically; the fixed area at the bottom displays "Applying/Applied/Failed and Rolled Back" and must not be scrolled out of view by the long form.
- There are only three named entrances on the left: video, capture, and pictures, without meaningless icon columns.
- The preview toolbar is 44 DIP, and the file playback transport is 76 DIP; the performance summary below is 36 DIP, which is about 164–220 DIP when expanded.
- The split-screen drag bar only moves within the effective video content rectangle, and does not use the black edge of the window as image coordinates. Restore separation position proportionally after switching layouts.
- The same frame reference multiplexes the source/base references in FrameLease; no new normal path full frame readback is allowed.

### 4.4 Small windows, DPI and multiple monitors

- Client area width ≥ 1180 DIP: three complete columns.
- 960–1179 DIP: The right column is 296 DIP, the left column is reduced to 56 DIP, the secondary label is shortened appropriately but the tooltip is retained; performance is closed by default.
- 800–959 DIP: left column changed to top source selection; professional parameters are displayed in an overlay right drawer, expanded by the "Parameters" button; full-width preview takes precedence. Controls remain fully operational.
- When the work area is less than 800 DIP wide, the window is still allowed to fit on the screen; the bottom column is folded into two lines, the right drawer does not exceed the width of the client area, and the close button cannot be placed outside the screen to fix the minimum size.
- 100/125/150/200% DPI, 1366×768 and 1920×1080 physical resolutions all need to be checked; under high DPI, cropping cannot be solved by just making the window larger.
- `WM_DPICHANGED`Recalculate from the original DIP layout according to the new DPI, and do not inherit the cumulative scaling error on a per-control basis.
- Saves the normal position/size of the window and clips it into the current workspace when restoring; remains visible after unplugging the old monitor. The full-screen state and professional mode do not cover each other. Exit full-screen and return to the layout before entering.

## 5. State model: mode is not a play session

### 5.1 The only source of status

It is recommended to add a new UI layer structure (the name can be adjusted according to the project agreement, and the semantics must be consistent):

```cpp
enum class UiMode { Daily, Professional };
enum class ProPage { Enhance, FrameGeneration, Presets, Export, Diagnostics };
enum class SourcePane { Video, Capture, Image };
struct UiSessionState {
    UiMode mode = UiMode::Daily;
    ProPage professionalPage = ProPage::Enhance;
    SourcePane sourcePane = SourcePane::Video;
    bool fullscreen = false;
    bool performanceExpanded = false;
    float inspectorWidthDip = 328;
};
```

This is not the second PlayerSnapshot. The playback status, current source, current PTS, actual volume, subtitle selection, Desired/Applied, errors and output jobs are snapshots provided by the respective services.

It is prohibited for daily and professional users to each maintain an EngineController, PresetStore, paused, currentFile, settingsRevision or export status.

### 5.2 setUiMode contract

`setUiMode(target)`Only allowed:

1. Update UiSessionState.mode and restore professional tab/scroll position.
2. Submit target rectangle and visibility at once via batch window layout.
3. Update the focus, accessible name, and mode button text so that the focus does not fall on hidden controls.
4. Notify the Presenter of the latest target size of the display area and wait for the display thread to process it according to the existing fence discipline.

May not be called:`EngineController::open/stop/post/startExport/requestSettings`, `source.open/close/seek`, `capture.configure/start/close`, `EnhanceGraph::initialize/shutdown/reset`Or recreate the Feature.

Only changing the size of the display area can resize the swapchain; the working resolution base/NR/FG does not change with the panel size. UI layout version and enhancement settingsRevision must be separated.

### 5.3 Testable definition of "seamless"

- During switching, the video HWND, active source session ID, NR/SR/FG handles and the same playback task remain unchanged.
- There are no SourceOpen/Close, seek, graph reset, epoch changes or settingsRevision changes due to mode-change.
- The original pause will continue to be paused; the original playback will be advanced according to the media clock and will not return to 0 or trigger EOS replay repeatedly; the capture connection will not be restarted.
- Volume, mute, subtitles, selected preset, applied parameters and export job ID are maintained.
- The blank/black transition placeholder is not displayed; the last valid GPU picture can be temporarily maintained. If the display resource resize causes a pause, the actual time must be recorded, and the cost cannot be claimed to be absolutely zero.
- When stabilizing 60 source fps synthesis files, excluding source scene cut/reset and no export load, the additional continuous submission interval caused by mode switching is targeted to not exceed 100ms; if it exceeds the target, it must be located and repaired, and will not be deleted from the statistics.
- The target processing time of UI mode command is P95≤16ms, and no single time is >50ms; it is forbidden to wait for GPU fence, thread join, disk export or device enumeration in the UI thread.
- After 20 consecutive round trips, handles/GPU resources do not grow linearly, and events/timers are not repeatedly registered.

Optional 120–180ms panel fade-in, the first version achieves correct instantaneous layout switching. Do not change the video HWND size frame by frame to trigger continuous ResizeBuffers; you can first drop to the final video size once, and then only make a visual transition to the peripheral panel.

### 5.4 Special processing of comparison status

The "original input image/base image before enhancement" comparison suppresses the rendering of generated frames and should not continue to take effect hidden in daily mode. When returning to daily life, clear the temporary hold state, exit the comparison display to the enhanced screen, and retain professional comparison preferences for re-entry. This is just Presenter comparison selection and does not modify enhancement parameters or reset history. The log must distinguish between this display selection and the enhancement settings.

### 5.5 Startup and Preference Persistence

- UiMode is not persisted to startup professional; it is forced to Daily every time the application starts normally. The CLI export worker does not create daily windows.
- Window position, professional panel width/last tab, volume/mute, and subtitle display preferences can be saved in independent versioned UI configurations.
- Normal startup restores the last **applied successfully** enhanced snapshot; if there is no valid history, the user default default is used, and if there is no valid history, the built-in default is used. Desired unconfirmed values, failed values, and exported worker temporary values must not be written as the next startup settings.
- "Set as Default" saves the preset default relationship and explicitly states that it is used to restore default/history-less startup; it does not silently overwrite the settings being played. To load, the user clicks "Apply" separately.
- Do not mix UI preferences, recent media paths, and device indexes into EnhancementSettings or existing preset whitelists. Recent files continue to use independent storage; the capture device is re-enumerated after reconnection, and capture is automatically booted based on the old integer index.
- Configuration writing uses temporary files, verification, and atomic replacement; when damaged, the original file is retained, clear defaults are used, and viewable diagnostics are displayed. To debounce write operations, you cannot drag the slider to write to disk every pixel.

## 6. Control behavior contract

### 6.1 Transfer and shortcut keys

| operate | File video | capture card | picture |
|---|---|---|---|
| Space | Play/pause; state is not inferred from control text | Does not implement freeze/playback, does not trigger stop | No action |
| Progress drag | Drag the preview time and release to submit a seek; keep the previous play/pause state | Don't show | Don't show |
| F11 / Alt+Enter / Double-click the video | Switch to full screen | Tongzuo | Tongzuo |
| Esc | Close the top elastic layer first; exit full screen when there is no elastic layer | Tongzuo | Tongzuo |
| VHold | Temporary original image comparison in professional mode, immediate recovery after release/out of focus | Professional with left | Professional with left |
| Ctrl+O | Open files with professional support for images | After opening, it is clear source switching | Tongzuo |
| Tab/Shift+Tab/arrow keys | Normal focus and control operations | Tongzuo | Tongzuo |

When the edit box has focus, the Space/V/direction keys must not be intercepted globally; Alt+Enter/F11 is only routed according to clear agreements. Hidden controls cannot still receive keyboard commands. Even if the export shortcut key is triggered from daily life, it can only switch to the professional export page and does not start the export directly.

### 6.2 Daily enhancement master switch and preset

- The "enhancement" master switch must have a clear meaning: when it is turned off, it stops applying SR/NR/FG enhancement and restores the normal picture; it does not just hide the effect but continues to count the entire GPU load as turned off.
- Saves the complete valid settings before turning off as a restorable configuration; turning it on again restores it without forcing 2X or resetting strength. If a feature has not been turned on, it cannot be turned on automatically by the main switch.
- In terms of implementation, "user enhanced configuration" and "this effective activation status" are distinguished, and the final submission is still through the only Desired/Applied transaction entrance; closing will not delete professional parameter values or rewrite the default file.
- The professional fine-tuning that is being turned off is saved as a configuration to be enabled, and the control is clearly marked as "Enhancement is turned off"; the entire set of applications is enabled after the user explicitly turns it on. Parameters that cannot be displayed have affected the current screen.
- The preset menu shows the actual name in storage; "Custom" appears when parameters deviate from the applied preset. Comparing snapshots ignores runtime revisions and does not guess whether they are equal based on their names.
- Daily selection of the heavy load default will display a brief description and load warning such as "native NR / 4X"; it cannot be changed to light mode secretly.

### 6.3 Professional parameter editing

- "Enhancement" page: NR switch, SR base map target, real-time/native NR strategy; model intensity/local light and dark/local structure; five variables; experimental parameter folding.
- "Frame generation" page: Close/2X/3X/4X, request and actual capabilities, three levels of optical flow, content rhythm identification; explanation that frame generation needs to wait for the next source frame, and does not delay capture to call free future frames.
- "Preset" page: load, create, copy current, rename, delete, set default, restore built-in default; reuse PresetStore without reinventing the storage format.
- Numerical editing allows the temporary storage of incompletely entered text such as "1."; press Enter or verify when out of focus, illegal values will stay and prompt, and NaN/half configuration will not be submitted.
- Ordinary continuous parameter sliders use short debounce (120ms recommended) and are submitted immediately when released; updates in the same group are combined into a complete snapshot. Controls that require resource changes such as magnification/size/optical flow are only submitted after the user completes the selection and are not rebuilt repeatedly with dragging.
- Both Desired and Applied can be checked; the requested value and the current effective value are displayed in the application. On failure, the entire transaction is rolled back and the source of the failure is displayed without pretending to be partial success field by field.
- When returning to daily from professional, the text being entered but not yet submitted is retained as an editing draft, and illegal values cannot be automatically submitted due to a hidden window.
- skin=-1 uses the explicit "default/unspecified" option, the rest are 0–2; style is an integer of 0/1/2; autoMask/UI is a switch. The skin type/UI effect is not confirmed and the label is retained, and no official meaning or default is made up.

### 6.4 Volume and subtitles

- Add volume[0,1], mute status commands and snapshots of this application. The UI only changes the current application audio and does not call the system master volume/device master volume interface.
- File audio applies short ramp gain to float PCM in the existing WASAPI audio thread, or uses verified in-session gain; avoids audio clock restarts and transient pops.
- HDMI audio obtains the volume capabilities of this graph through the current DirectShow audio rendering chain; COM operations are executed in the corresponding thread. When the capability is unavailable, "This audio output does not support in-app volume" is displayed, and a slider with no effect cannot be drawn. To be able to mute, you must also verify the real output path.
- When there is no audio track/no capture audio selected, "No audio track/Monitoring not enabled" is clearly displayed to avoid displaying false effective volume status.
- Subtitles provide the current external SRT display switch, external SRT loading and basic size selection; no new built-in subtitle decoding, subtitle burning or translation is added.
- Subtitles, playback bars and OSD are only superimposed on the final display layer and cannot enter NR/FG input. Ordinary video export continues to respect the original boundary of not burning subtitles.

## 7. Exporting and viewing coexist: necessary engineering modifications

### 7.1 Current barriers and options

current`EngineController::startExport()`call`post()`, will set the playback stop and put the export into the same worker. If the new UI continues to call it, "return to daily life and continue reading" will be a fake function.

**This solution uses an independent local export worker process**: shared by the current interfaceless sub-mode of Veyra.exe`exportVideo()`and product library, the foreground player retains the original session. It is not to copy another set of algorithms, nor to blindly initialize a second set of NGX global states in the same process at the same time.

existing`--export-out`It proves that the interfaceless entrance already exists, but the complete frozen default delivery, progress/cancellation IPC, and sub-process life cycle have yet to be implemented and cannot be directly regarded as ready-made functions.

### 7.2 Work Contract

It is recommended to add`ExportJobManager`with read-only`ExportJobSnapshot`: 

- There is a maximum of 1 active export task at a time; no unbounded queue is added. Repeatedly click Start to display existing tasks.
- Status: Idle → Preparing → Running ⇄ Paused → Finishing → Succeeded / Failed / Cancelled; cancellation request is separated from cancellation completion.
- Freezes fully applied settings, input paths, output paths, codecs, and export size policies on startup; image/video paths are not allowed to be mixed, and the capture source does not support the "Export Video" button.
- The fixed native quality policy is exported and cannot inherit the daily real-time NR resolution reduction; the frozen settingsRevision and the current playback revision are displayed separately.
- The user later adjusts playback parameters, switches modes, and opens another video, without affecting the source and settings of the started job.
- The working process uses the verified absolute path of the current EXE and the fixed DLL loading mechanism; it does not start the script interpreter, do not splice shell commands, and does not look for programs in the environment PATH.
- The task description and IPC are verified according to the versioned whitelist; the path is an explicit user input, only exists in the local task channel, and is not written into the clear text path of user presets or replicable diagnostics.
- Priority is given to using named pipes and random job IDs within the scope of this user's access; the parent process is responsible for creating, authenticating/associating the child processes it starts, and limiting the length and frequency of messages. Do not open network ports to the outside world.
- Progress must come from real encoding counts/durations, including source/generated/Hold/output, and cannot be fake percentages based on wall clock timing. 100% only appears after flush/mux/readback checks and final rename all succeed.
- Cancel the IPC notification loop of this job, end encoding, release resources, and retain partial; forced termination is only used as a time-limited fault cover to limit the process tree of this job, and cannot kill all Veyra by process name.
- When the parent process exits, a time limit is given for cooperation cancellation and ending to prevent orphaned GPU jobs. If you are still exporting, close the window and prompt "Cancel export and exit/return"; this is a clear choice for the user that may lose a long task, rather than a confirmation pop-up every time the mode is switched.
- Existing output/partial continues to refuse overwriting; failed files are not automatically deleted.

### 7.3 Coexistence does not equal free GPU performance

- It is allowed to return to daily viewing, but the two processes still share the physical GPU; heavy load export and 4K4X playback at full speed cannot be guaranteed at the same time.
- Provides "Viewing Priority" (default) and "Exporting Priority". They only affect the rhythm of the export job and do not change the playback image quality or lose playback source frames.
- Watch priority can pause/throttle export at bounded source frame boundaries: combined with actual late submission of playback, video load and GPU resource errors; no throttling through each pass CPU wait, no lock wait.
- The first version needs to prove that the foreground session is not interrupted, the export can be continued/paused/cancelled, and the status is consistent; if the hardware cannot coexist, clearly mark "Waiting for GPU resources" and retain the job and foreground playback, without stopping playback silently.
- If the frontend is inherently lower than the source rate due to the current SR4K+4X, the UI should show that there is a bottleneck; all lags cannot be attributed to export.
- Click "View" on the daily small progress bar to switch to Professional/Export. The operation itself does not start/pause/cancel the task.

## 8. Native UI implementation route and file responsibilities

### 8.1 Technical route

Keep the native Win32 window and D3D12 video host. Use self-drawn dark controls and unified drawing/font layers to achieve the texture of reference images; it is recommended to use Windows SDK's own Direct2D/DirectWrite to draw UI panels, text and function icons, retain input semantics such as standard EDIT/COMBOBOX, and unify the theme. If GDI is used locally, consistent double buffering, DPI, and focus performance are required.

This plan does not move the product into a web page/Electron/WebView, does not introduce new front-end and back-end services, and does not install design plug-ins. If the HTML rendering is produced separately later, it can only be a design preview and cannot replace the actual veyra.exe delivery.

Native window operation, titlebar drag/double-click maximize, minimize/maximize/close, taskbar and keyboard accessibility are preserved. The self-drawn title area cannot just draw three inoperable buttons; it must ultimately verify the actual Windows window behavior.

### 8.2 Suggested file tree (to be added, does not currently exist)

```text
apps/veyra/
  main.cpp entry, message distribution, CLI compatible; does not host all pages
  ui/AppShell.h/.cpp stable window shell, shared video host, mode control
  ui/UiSessionState.h pure interface state
  ui/Layout.h/.cpp DIP rectangle calculation, responsive layout, supports pure data testing
  ui/Theme.h/.cpp colors, fonts, drawing resources and unified control status
  ui/CommandRouter.h/.cpp UI action to service; handle focus/shortcut key boundary
  ui/TransportBar.h/.cpp file play/capture bottom bar, volume, subtitles
  ui/DailyView.h/.cpp Daily entry, empty state, lightweight menu
  ui/ProfessionalView.h/.cpp Professional shell, sidebar, lower panel
  ui/EnhancementPanel.h/.cpp Model/Variation/Resource Strategy
  ui/FrameGenerationPanel.h/.cpp magnification, optical flow, content rhythm
  ui/PresetPanel.h/.cpp Preset CRUD and application
  ui/CapturePanel.h/.cpp asynchronous enumeration, format, audio, connection status
  ui/ExportPanel.h/.cpp configuration/freeze information/real job progress
  ui/DiagnosticsPanel.h/.cpp Performance details, desensitization preview and copy
  ui/UiPreferenceStore.h/.cpp UI preference and successful startup settings
include/veyra/engine/ExportJobManager.h
src/engine/ExportJobManager.cpp
scripts/acceptance/ui-dual-mode.ps1
```

This is the boundary of responsibilities, and it is not required to mechanically dismantle each small function for file gathering; but it is prohibited to continue to pile settings, operations, drawing, and capture enumerations into main.cpp.

### 8.3 Modification rules for existing files

- SettingsWindow and TelemetryWindow extract reusable logic in stages and then replace them with embedded views; before deleting the old entry, you must ensure that each original function is reachable in the new interface.
- PresetStore is changed to an instance held by the application service, and the two modes subscribe to the same state; its disk schema compatibility and damage protection remain unchanged.
- PlayerSnapshot adds clear TransportState (Idle/Opening/Playing/Paused/Ended/Stopping/Failed), source session ID and volume/subtitles required status; running is no longer interpreted by the UI as play/pause full semantics.
- Input device enumeration/format query is completed in a dedicated COM thread or a worker with clear ownership, and the message is returned to the main thread; the results can be discarded when they expire, and the query is not bound to each UI refresh.
- Snapshot consumption is recommended to be 4Hz, and only the changed text will be refreshed; the progress display can be smoothed locally, but the interpolation count cannot be used as the measured frame rate.
- Resize calls are merged into the final target size; the UI thread does not drainQueue. The thread/fence ownership of video rendering and subtitle overlay is clear, and the layout code cannot release textures across threads.
- Direct2D UI rendering is clearly layered with D3D12 video, and the video texture is not read into the CPU for UI drawing. The control/subtitle coverage video needs to solve the real HWND level, and do not rely on ordinary STATIC transparent background to pretend to be transparent coverage.

## 9. Boundary Scenarios and Error Presentation

| scene | Must perform |
|---|---|
| No media boot | Normally empty state, open video/connect capture and reach |
| Media loading mid-cut mode | The loading task continues; both modes show the same Opening status |
| Pause mid-cut mode/resize | Keep the same source frame and paused state, cannot play automatically |
| End of play | Show replay and only reopen if user clicks/seek |
| No capture device | It is clear that it is not found, refresh is available, and capture images are not automatically created repeatedly. |
| Capture configuration layer is closed | Retain previous activity sources; no new open/close events |
| Real card unplugging | Clear "signal interruption" when freezing/terminating the old screen, and do not continue to increase the input frame rate |
| Setup failed | Keep the old Applied and display the rollback; the current default label corresponds to the real effective value |
| Missing preset/corrupt configuration | The original files are retained, and the diagnosis and default policies are clear |
| Background export failed | The front desk continues, daily display of small failure prompts; professional display of reasons and partial paths |
| Pattern rapid and repeated clicks | Idempotent, the last target takes effect, and multi-windows are created without queuing. |
| Full screen out of focus/Alt+Tab | Release the temporary original image and hold it, the cursor and focus are restored; the NR history is not reset |
| Small window long file name/extra long device name | Omit +tooltip, key operations will not be squeezed out |
| diagnostic copy | Only the previewed desensitized content will be copied. Subsequent new logs cannot quietly replace the content to be copied. |

## 10. Construction sequence and exit conditions for each step

Each UI stage is only written by the main Agent; code changes are recorded first. The independent Reviewer is read-only and does not change the code for the Maker. Checklists cannot be pre-ticked as complete without actually checking them.

### UI0: Inventory, protection and new baselines

Work: Completely read AGENTS and existing repair reports; record git status/diff/stat, EXE/runtime identity, and protected file hash; save existing dirty patches; list all old controls mapped to new locations.

Exit: The baseline can be restored, deleted test media remains deleted, and existing files are not overwritten; this time only the status of the documentation phase is clear. It is forbidden to use rehash to eliminate drift.

### UI1: Shared state and action contract

Work: UiMode/UiSessionState, TransportState, CommandRouter, Layout pure functions; one video HWND runs through two modes; establish mode switching count/log.

Exit: First verify on the existing window that the switch mode does not call open/stop/requestSettings, and the no media/play/pause status is consistent; the pure layout test covers DPI and narrow windows. At this stage, there is no need to stack beautiful cards first.

### UI2: Unify dark controls and daily mode

Working: Theme, bottom bar, empty state, top source entry and professional switching; file play/pause/progress/recent files available; window layout and keyboard focus intact.

Exit: The real video can be viewed, and the professional parameter/export button no longer appears in the ordinary window; the daily behavior is consistent with the existing engine. You cannot use static video screenshots for playback.

### UI3: Professional workbench and parameter/preset migration

Work: Professional navigation, four pages on the right, original image comparison/split screen; extract SettingsWindow/PresetStore logic; Desired/Applied and error rollback are visible; clarify the total enhancement switch status and recoverable settings.

Exit: All 7+5 parameters and magnification/size/optical flow are reachable, the preset CRUD is complete, and returns to daily retention of successful settings; failure to inject a full set of rollbacks and NVOF is not lost; cache recalculation does not increase the source frame count.

### UI4: volume/subtitles and capture interface

Work: Supplement audio commands, snapshots, and subtitle display control; capture enumerates asynchronousization, connection status, and two-mode shared sessions; capture does not display seek in the bottom bar.

Exit: Synthetic audio proves that the volume/mute is applied to the output of this application and does not change the audio clock; it passes without device/configuration failure status; the real card item is marked awaiting_user_capture_test, and it passes without posing as a device through simulation.

### UI5: Background export task

Work: independent worker, frozen configuration channel, progress/cancel/pause, parent-child process cleanup, professional Export page and daily small progress.

Exit: The foreground continues to play when the same video is exported, and the job ID does not change when switching modes; the export frozen snapshot does not change when the foreground settings are changed; the H.264/HEVC/CFR/audio track/partial behavior does not degrade; the existing startExport cannot be used to stop the player and still claim that the coexistence is completed.

### UI6: Performance, Diagnostics and Load Tips

Work: Migrate TelemetryWindow; size chain summary, GPU/CPU breakdown, actual commit frequency, error summary, diagnostic masking preview; export contention and heavy load prompts.

Exit: Values without sources are displayed as unmeasured; the sub-process export is separated from the foreground playback indicator; the true code and context of the error can be checked, and the content before and after copying is consistent.

### UI7: full screen, DPI, small window and input finishing

Work: Sharing full-screen logic, control bar visibility, multiple DPIs, monitor changes, focus/shortcut keys, long text, split-screen coordinates.

Exit: F11/Alt+Enter/double-click/Esc, edit box shortcut key isolation, 20 times switching resources are bounded; only necessary display resources are resized, and no Feature is re-created. When the real multi-screen conditions are not met, the real standard must be manually verified. Do not pretend that automatic simulation equals physical passing.

### UI8: Independent acceptance and anti-regression

Work: Add the ui-dual-mode entry; run the key use cases in the next section; then run the original repair-v2 related regression; take daily/professional screenshots of the real new EXE and necessary status screenshots.

Exit: Each automatic check includes the current run ID, real exit code, log and EXE hash; each time is ≤300 seconds; no new devices are removed, no normal path pixels are read back, and no old functions disappear. Visual audit and functional audit are recorded separately.

### UI9: Read-only review and delivery

Work: The new context Reviewer is a read-only review of current differences/screenshots/new logs/omissions; targeted retesting after repairs are discovered. Update delivery status, usage instructions, WORKLOG and UI progress fields.

Exit: Output new EXE and SHA256, file list, actual command/time consumption, daily/professional screenshots, mode switching identity/performance evidence, background export evidence, unverified card items and the only next action. The old Phase field is not transformed into the new UI by proving.

## 11. Acceptance Matrix and Evidence

### 11.1 Core automatic checking

| ID | examine | Passing conditions/evidence |
|---|---|---|
| M01 | Cold start and restart | All Daily; effective enhanced settings are restored according to startup rules; no automatic connection capture |
| M02 | Round trip mode 20 times during playback | The same sourceSession/video HWND; mode-change does not cause source reopening/seek/Feature create/reset |
| M03 | Pause mid-cut mode | PTS/source ID remains unchanged, pause status remains unchanged; display redraw does not include new source frames |
| M04 | Mode and settings change simultaneously | Only real setting actions add revision/necessary epoch, layout actions are not mixed in |
| M05 | Mode switching interval | UI command P95 ≤ 16ms, single ≤ 50ms; stable 60 source fps additional submission interval ≤ 100ms, complete samples retained |
| M06 | Parameter editing and preset | 7+5 value range, integer/NaN, full application/rollback, load/save, bad configuration retention |
| M07 | total boost switch | Closing has a real effect and opening restores the configuration; you cannot just use comparison to pretend to be closed. |
| M08 | Source frame count | Cache recalculation is the same as sourceId, the read count does not increase; UI refresh/mode switching does not increase the count |
| M09 | Export and coexist | The front-end sourceSession/clock is continuous and the sub-jobs are independent; the input/settings are frozen and isolated from subsequent changes in the front-end. |
| M10 | Export life cycle | Prepare/Run/Pause/Cancel/Failure/Success displays true; partial protection, parent process exits without orphan tasks |
| M11 | Export content | 2X/3X/4X effective generated/Hold count, 96-pack 240fps, etc. synthesis contract hold; audio track check |
| M12 | volume | No audio track shows capability status; volume 0/middle/mute has evidence of real gain and does not change other application/system volumes |
| M13 | keyboard | V/space can be entered in the input box; the hidden control does not respond; full screen and focus are restored correctly |
| M14 | size layout | 100/125/150/200% pure layout without negative size/out of bounds/key button overlap; image contain |
| M15 | diagnosis | Actual error code, source/job distinction, same fingerprint count, upper limit of 64, masked preview and copy consistent |
| M16 | Return of existing products | SR4K resolution, true FG, parameter rollback, NVENC, CFR quantization/VFR rejection remain valid |

The performance threshold is a future acceptance target. It is not currently running and PASS must not be prefilled. If the hardware load is not up to standard, actual data and impact should be reported without modifying the denominator or deleting failed samples.

### 11.2 Visual inspection must look at the real window

- There are at least 7 states for daily playback, daily capture configuration/no device, professional enhancement, professional export, expanded diagnosis, full screen, and small window.
- The real text is clear, important buttons are not cropped, and long Chinese names are not squeezed; orange emphasizes the priority, and the video proportions are correct.
- The two sides of the original image/enhancement are in the same video content rectangle, and the drag bar is in the correct position; the focus will be restored after temporarily pressing and holding it.
- Do not treat source video screenshots or design draft composites as new EXE running screenshots.
- Only uses non-private composite media for the project; does not default to user capture content or desktop.
- Multi-screen/DPI traversal and capture disconnection that are not possible manually must be marked as untested and passed if there are no branches in the code.

### 11.3 New acceptance entrance (to be added, does not exist when this article is written)

```powershell
# Build independent timing
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release

# Will be added in the future; all subtests included in a call will abide by this 300 seconds
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-dual-mode.ps1 -Root . -MaxRuntimeSeconds 300 -Case all

# There is repair-v2 anti-regression, and another call can take up to 300 seconds.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/repair-v2.ps1 -Root . -MaxRuntimeSeconds 300 -Case all
```

The new entrance supports limited cases such as state/layout/switch/settings/audio/export/visual/all; preparing materials, subprocesses and probes are all included in the time limit of this call, and the timeout is recorded and only the own process tree is stopped. You cannot escape the single time limit by splitting infinite sub-processes, nor should you treat the historical accumulated time as the future remaining amount.

Evidence catalog recommendations:`logs/ui-dual-mode/<run-id>/`, including result.json, real command, stdout/stderr, EXE/hash, verifiable screenshot path, status/exit/time of each item, and reason for non-execution.

Suggested log events:

```text
ui-mode: actionId, from, to, layoutRevision, sourceSessionId, videoHwnd
ui-mode-state: ptsBefore/After, transportBefore/After, settingsRevisionBefore/After
ui-mode-resources: featureCreate/reset/sourceOpen counters before/after
ui-layout: dpi, clientExtent, contentRect, mode, resizeRequested/Completed
export-job: jobId, workerPid, frozenRevision, status, source/generated/hold/output
```

GPU, Present, and mode action time are separated; it is due to mode-change, and the actionId is associated instead of just comparing the total count (actual scene cut/user change settings may legally change the epoch). Normal and continuous playback of logs cannot increase the memory queue unboundedly.

## 12. Adversarial Review Checklist

The implementer answers each item before delivery, and the reviewer at least randomly checks these failure methods:

1. Do the so-called two modes actually close/restart the player? Do workers in hidden windows still work repeatedly?
2. Did Professional Cut Daily secretly change the resolution/magnification by loading "Daily Preset"?
3. The split screen is still open but the closed entrance cannot be seen daily. Is it possible that the effective generated frames are implicitly suppressed?
4. Does the export still use startExport and stop the foreground? Does the independent process transfer all settings, or only the NR/SR/FG CLI switches?
5. Is the mux, audio track and final file verification really completed at 100% progress? Does canceling only kill the UI and leave the GPU process?
6. Is the volume slider just relabeled? Does capture audio path and file WASAPI have actual capabilities to judge respectively?
7. Do the shortcut keys take away the V, space and direction keys of the input box? Will hidden controls still submit settings?
8. Does the right column collapse/expand consecutive ResizeBuffers cause stutter? Does the pause picture turn black due to mode switching?
9. Do UI fields, PresetStore and EngineController form three different sources of setting truth? Does the visual still show success when Applied fails?
10. Does the resident performance update synchronize file I/O or GPU wait, causing a new bottleneck in the UI?
11. Does "turn off enhancement" still run full load, or does it lose the user's model/optical flow settings on recovery?
12. Is there an unreachable export cancel/modal exit button on 125/150% font scaling with a 1366×768 screen?
13. Only the buttons have been changed to Chinese, but are the errors, tooltips, focus names and export status still in English?
14. Has the existing SR4K+4X performance limit been changed to a beautiful "240fps" theoretical number?
15. Does "Implemented/Passed" in the new document have the current EXE and run ID, instead of copying the old Phase or design draft?

## 13. Final Delivery and Stopping Points

Final delivery should contain:

- The new EXE and SHA256 can actually be run, and are still started by Veyra.cmd.
- Screenshots of daily and professional actual windows, operation instructions, and function mapping of the two modes.
- Measurement log, DPI/full screen/keyboard results of mode without restart/no parameter change.
- Background export and coexistence/freeze settings/cancel results, evidence of the real effect of volume.
- Build command/exit code/independent time-consuming; each short test time-consuming, run ID and failure/repair record; do not omit untested items.
- Read-only standalone Reviewer conclusions and scope; known performance and hardware limitations.
- Do not change the old Phase field, do not create a public initial release completion status, and do not package proprietary DLLs.

The design direction of this document has been confirmed by the user. Until the document is delivered this time, the only starting point for subsequent construction is **UI0 inventory protection → UI1 shared status and stable video host**, instead of directly stacking another row of buttons on main.cpp.
