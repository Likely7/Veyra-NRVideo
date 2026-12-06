# P5 design draft screen-by-screen comparison list of differences (2026-09-29)

Compare: Design draft `prototypes/ui-redesign-2026-09-25`(17 screens, headless Edge rendering final state) and candidates `tests/design-gap-20260929/candidate-final2` (EXE `65f86c3a…1e95`, the copy is running, silent, and does not query the capture card). The screenshots of the same status and the left and right comparison pictures are at `E:/项目/Veyra/tests/p5-compare-20260929/` (`ref/` design draft,`cur/` current,`pair/` comparison,`verify*/` Real screen review). User decision: 100% restoration is not required, and existing functions will not be deleted; this list is for decision-making on an item-by-item basis whether to change or not. No product codes have been changed.

## 1. Actual bug (review with real screenshots)

| serial number | question | Evidence/reason |
|---|---|---|
| X1 | When there is a video, the 5 pop-up windows of subtitle settings, save as preset, capture card, PS5, and screen capture are covered by the screen (the entire window of subtitle settings cannot be seen when opened in minimalist mode; most of the professional page save preset is blocked) | `verify2/` Real screenshots; each of these 5 pop-up windows has its own `objectName`, covering the video for digging holes `"videoCover"` mark,`main.cpp` If you can’t find it, don’t dig a hole (no logs) `SetWindowRgn`). Audio and management presets are not covered, normal |
| X2 | The frame generation page "frame generation mode" displays the original id `dlss` | `ProPage.qml` `value: veyra.fgBackendName` Not changed to label |
| X3 | Switching to the node confirmation box still says "Entering the node configuration for the first time will copy the current list", which is inconsistent with the previous round of "Nodes are empty by default" | `ProPage.qml` switchDialog copywriting |
| X4 | After leaving the minimalist mode, the window height stops at the video ratio (such as 1280×720); the design draft will return to the original height after leaving the minimalist mode. | Screenshot size;`core.js` Clear altitude when leaving min |
| X5 | The thumbnail of the current file on the export page takes the last frame of the ending, which is usually a black frame. | `ExportPage.qml` Pick `duration` at |
| X6 | (To be reviewed) 2.39 Subtitles overlap with the playback bar in the video window mode screenshot | It may be that the play bar has just popped up and the subtitles have not moved up yet. |

## 2. Differences in appearance/structure (there is one in the design draft, but it is different now)

| serial number | page | difference |
|---|---|---|
| H1 | front page | The subtitle of the source card is fixed copy ("HDMI capture device" "LAN streaming"); the design draft displays the last device name and the number of saved hosts. |
| M1 | Minimalist play bar | The cover on the left is a black block; the design draft is a thumbnail of the video screen |
| M2 | Minimalist play bar | The playback bar is semi-transparent, and the part extending below the window reveals through the desktop; the design draft is dark and opaque |
| M3 | Minimalist play bar | The volume bar is filled with orange; the design draft is white |
| M4 | Minimalist play bar | The progress bar has no buffer section (the design draft has a light gray buffer section) |
| D1 | capture card pop-up window | The real-time preview and signal status line at the top are missing ("Signal normal · 1920×1080 · 59.94 fps · YUY2"); refresh is a text button (design draft icon); the bottom prompt "Close other software occupying the same capture card" is missing; the main button has no icon |
| D2 | PS5 pop-up window | The design draft is the host card (name/IP/pairing status/"saved" label/wake/delete icon) + the entire line "Find LAN host"; the resolution is segmented, and the bit rate slider; at the bottom "External network streaming has not been implemented yet". Currently drop-down + text button |
| D3 | Screen capture popup | The design draft is a window/monitor thumbnail grid click; currently a drop-down list |
| D4 | Subtitle settings | The top real-time preview is missing (the sample subtitles are superimposed on the screen); the delay is − value + stepper (the current four text buttons); the "restore default" is missing |
| D5 | Save as default | The name of the design draft is at the top, and the effects and parameters to be saved are listed one by one; currently, press the effect chain/color/frame generation/sound switch to check, and the name is at the bottom |
| D6 | Switch to node to confirm | The design draft is two comparison cards + three key points of "list mode/node mode"; currently it is pure text |
| D7 | Manage presets | The end of the line of the design draft is the icon button, the "Start Default" orange label, and the import/export next to the tab; the current text button |
| D8 | All pop-ups | The mask does not darken the video screen (limited by the native video window); the entire page of the design draft is darkened |
| P1 | Professional top bar | The source button only says "film source", the design draft is "capture card · device name ▾"; the format label design draft is "1080p60 · YUY2 · BT.709"; the list/node and default buttons are missing icons |
| P2 | Below the video on the professional page | Design draft "Source 1080p60 / Output 3840×2160 / 2X" with text label and orange magnification; currently two unlabeled resolutions |
| P3 | Professional · image quality | The design draft multi-layer NR is a "NR picture enhancement · N layer" parent card with each layer embedded; currently each layer is an independent card |
| P4 | Professional · frame generation | The design draft does not show the "Processing Order" block. The frame generation is a master card with a switch ("Always after all image quality effects"), which is divided into two foldable groups: "Optical Flow·Motion Estimation" and "Display Synchronization and Output Upper Limit"; currently tiled |
| P5 | Professional·Color | The card at the top of the design draft contains tool icons, "press and hold to see the original image" button style, and "one-click restore"; currently "press and hold to see the original image" is a line of pure text. The design draft of the light and dark slider is filled with color from the middle to both sides. |
| E1 | Export | The left column of the design draft is a queue list with thumbnails and progress bars; currently only the current file + image entry is available |
| E2 | Export | The descriptions of the resolution, audio track, etc. rows in the output settings are squeezed into 3–4 rows (the label column is too narrow) |
| E3 | Export | The design draft has a "Type Video/Picture" section, a save path input box + a folder icon, an "Estimated Time Elapsed + Size" at the bottom, and a Start Export button with an icon. |
| E4 | Export | When the design draft is split-screen, the left and right corners are labeled "Original painting / Enhanced (preview)" |
| S1 | Setting | Left navigation design draft with icons |
| S2 | Setting | The accent color design draft is color block dots; the default page is segmentation; the language is drop-down |
| S3 | Setting | The width limit of the design draft content card is about 560px; it is currently full |
| N1 | node | Design draft card headers are colored by type (toned olive, super resolution blue, NR orange brown, HDR amber, frame generation green); current dark header + small color dot |
| N2 | node | The color grading node of the design draft is a collapsed grouped list (6 bright items, 4 color items...); currently the entire color grading panel is expanded in the node, which is very long. |
| N3 | node | The top bar of the design draft has a video source drop-down and a "node default" drop-down; currently it is the play button + return to the list (the default is in the bottom toolbar) |
| K1 | top dock | The height and retracting distance are different from the design draft (original VA07); currently there are more minimize/maximize/close (required for borderless windows, retained) |

## 3. Motion effects (compare M01–M42)

Existing and generally consistent: M01–M26 (dock, page entry and exit, buttons, switches, segments, sliders, menus, pop-up windows, home page, minimalist window/screen expansion/play bar), M28/M29 (parameter card expansion and arrows), M34 (node placement), M36 (right-click menu), M40 (node page time-consuming bar), M42 (toast).

| serial number | animation | difference |
|---|---|---|
| A27 | GPU elapsed time bar appears | The design draft 800 ms staggers peaks one by one; the current 600 ms simultaneously |
| A30 | Add/delete parameter card | Missing zoom fade in/out (only positioning flash) |
| A31 | Switch tab | Missing content appears one by one at staggered peaks (original VA06) |
| A32 | Switch settings partition | Missing content appears one by one (original VA06) |
| A33 | Node addition/deletion | Missing zoom animation |
| A37 | Mixer color block selected | Different size/fillet/scale parameters (original VA05) |
| A38 | Loading circle icon | Missing (only text when querying devices and searching for hosts) |
| A39 | audio track equalizer bar | Bounce bar missing active audio track |
| A41 | Delete preset | Missing row collapse animation |

## 4. User decision (2026-09-29)

Original words: "X is fully repaired, H1 is as good as it is now, M1 needs to see if the movie has a thumbnail cover, and if it is displayed, keep it black, M2M3M4 is not required. D1 is required, D2D3 is not required, D4 is required, D5 is required, D6 is required, D7 is required, do not have default presets at the same time, delete them all, D8 is required, P1, P2 P3, P4, P5, all, E, all, S, all, N, all motion effects, start writing the plan, and then kill them all."

| Do | Don't do it |
|---|---|
| X1–X6, M1, D1, D4, D5, D6, D7 (and delete all built-in presets), P1–P5, E1–E4, S1–S3, N1–N3, A27/A30/A31/A32/A33/A37/A38/A39/A41 | H1, M2, M3, M4, D2, D3, D8, K1 (not circled) |

"Do not have default presets, delete them all" and press "Delete the four built-in presets of Original Painting/Smooth/Balanced/Extreme" to execute; user-created presets and "Set as startup default" are retained.

## 5. Plan

**X class (bug)**
- X1: `DLayer`/`VConfirm`/`VMenu` Increase `property bool videoCover: true`, `main.cpp collectCovers` Instead, they are identified by this attribute (compatible with the old objectName), and the respective objectNames of the pop-up windows are reserved for testing.
- X2: The frame generation mode pulls down to display the Chinese label of the selected item. X3: The text of the confirmation box is changed to "The first time you enter the node configuration is a blank canvas."
- X4: Remember the window height before entering minimalism, and restore it when leaving minimalism (non-full screen/maximized).
- X5: Actual measurement first (thumbnails are loaded asynchronously after 13 films); if it is just the loading order, the thumbnail of the current item is requested first and the film is delayed.
- X6: Window Mode 2.39 Check subtitles and playbar; if they overlap, the subtitles will be raised according to the actual height of the playbar pressed into the screen.

**M1**: New cover for thumbnail service: read the attached picture of the file (MP4 `attached_pic`, MKV picture attachment), the left side of the play bar is displayed and does not remain black.

**Pop-up**
- D1 capture card: Top preview area (when there is a picture, save a small preview image every 2 seconds with the existing screenshot; when there is no picture, it is a black background prompt) + signal status line (signal normal/recovering/not connected · resolution · fps · format); refresh is changed to an icon button; the bottom prompts "Close other software occupying the same capture card"; the main button adds a play icon.
- D4 subtitles: top real-time preview (current picture thumbnail or dark background + sample subtitles, changes in real time with font size/font/stroke/background bar/bottom distance); delay changed to − value + stepper (±50 ms, Shift ±1 s, value can be entered directly); added "restore default".
- D5 Save Preset: The name is on the top and a real-time prompt of duplicate/empty name is given; the effects and parameters to be saved are listed one by one according to the design draft in the middle (green dot = enabled, gray = turned off); the "options" below retain the existing effect chain/color/frame generation/sound check and "set as startup default after saving".
- D6 switching confirmation: two comparison cards + three key points in list mode/node mode; switching back to the list is also changed to a key point list.
- D7 management presets: in-row icon button (set as startup default/copy/delete), "start default" orange label, import/export next to the tab; delete row collapse animation. Remove four built-in presets:`PresetLibrary` Added "Exclude built-in defaults" switch, only used by the new interface (old Win32 behavior remains unchanged), removes entries with built-in tags in old files when loading, and clears when starting the default to point to built-in. Import/Export:`PresetLibrary` Added the ability to export a single preset to a file and import from a file (the same name will automatically add a suffix).

**Professional page**
- P1 top bar: The source button displays "File name / capture card · Device name / PS5 / Screen · Target" + drop-down arrow; the format label displays "1080p60 · Format · Color"; the list/node and preset buttons add icons.
- Below the P2 video: "Source 1080p60" "Output 3840×2160" with text labels, orange magnification labels when frame generation is on ("frame generation off" is displayed when it is off).
- P3 NR: A parent card (layer indicator bar) with "NR picture enhancement·N layers processed in sequence", each layer of cards is embedded in it, and "Add NR layer" is in the card.
- P4 frame generation page: Remove the "Processing Order" block; frame generation master card (switch + "Always after all image quality effects"); "Optical Flow·Motion Estimation" and "Display Synchronization and Output Upper Limit" two collapsible groups (with number of items).
- P5 color page: The top card contains undo/redo/copy/paste icons (bridge adds color history and clipboard, and drags the slider to merge into one step), "press and hold to see the original image" button style, and "one-click restore"; the center slider fills color from the midpoint to both sides.

**Export**
- The left column of E1 is changed to a queue list: each thumbnail (the current file uses the playback source, other files use the thumbnail service to decode by path), name, format/duration, status and progress bar (bridge tracks queue items according to the output path).
- The label column of the E2 output setting line is widened, and the description line wrap is no longer squeezed into multiple lines.
- E3 "Video/Picture" type switch; the save path is displayed as an input box style + a folder icon; the "Estimated time consumption and size" at the bottom (calculated according to the progress during export, only the size is displayed before starting); an icon is added to the start export button.
- The left and right corners of the E4 split-screen comparison are marked "Original painting/After enhancement (preview)".

**Settings**: S1 navigation icon; S2 accent color block, default page segmentation, language drop-down (Simplified Chinese only); S3 content limit 720px.

**Node**: N1 card head is colored by type (color #E0C341, super resolution #4F7BFF, NR #FF8A3D, protection #8A8A96, HDR #FFB547, frame generation #3DDC84, gradient); N2 color correction node is changed to a collapsible group list (6 items are highlighted..., click on the parameter adjustment within the group); N3 Add source drop-down, list/node segmentation, and node preset drop-down to the top bar (retain the play button).

**Animation effect**: A27 GPU bar-by-bar peak stagger of 800 ms; A30 parameter card new pop-up (scale.85/y-8, 600 ms spring) and deletion (scale.9, 300 ms); A31 tab content appears one by one (460 ms, 30 ms for each item, y10); A32 setting partition appears one by one (480 ms, 40 for each item) ms, y12); A33 node added (scale.6, 600 ms)/deleted (scale.7); A37 mixer color block 22px, rounded corner 7, selected 1.08, 400 ms spring; A38 added circle component (querying device, finding host, export preparation, medium busy state); A39 audio track balance bar (selected and jumping during playback); A41 preset deletion and shrinking. When the reduction animation is turned on, all jump to the final state.

**Acceptance**: Build; real mouse and keyboard interaction test covers every item; real screenshot review X1/X6 and visual items; restart retention (preset deletion, import and export); full set of existing regressions. Mute, do not open/query capture card (D1 uses file source to verify preview and status line), do not connect to PS5.

## 6. Results (2026-09-29, the same candidate `E:/项目/Veyra/tests/p5-fix-20260929/candidate-final`, EXE SHA256 `a553e995ecdbfbb07391747db6f03c9d7ad559f951f70a222b99f774b737b93d`, QML is consistent with the source code)

Added real mouse and keyboard interaction test `tests/p5-fix-20260929/p5t`(29 items, with real animation effects, without `--reduced-motion`) all passed; screenshots are at `tests/p5-fix-20260929/final-pair/`(Design draft on the left, current version on the right).

| item | result |
|---|---|
| X1 | Fix: Pop-up windows are used instead `videoCover` attribute tag,`main.cpp` Dig holes by attributes. Measured minimalist mode subtitle settings and professional page save presets are available when opened. `SetWindowRgn covers=2`, the pop-up window in the screenshot is above the screen |
| X2 | The frame generation mode displays "DLSS frame generation" |
| X3 | Change the confirmation box to "The first entry is a blank canvas, and the last node chain will be retained thereafter" |
| X4 | Minimalist 720 px → Professional Restoration 800 px |
| X5 | Not a bug: the thumbnail is taken from the 10% position instead of the end of the film; in the first round of screenshots, it is loaded asynchronously after 13 films and will be displayed later (the queue row thumbnail has been tested as Ready) |
| X6 | It’s not a bug: the subtitles of the test film are burned into the screen, and the play bar presses the lower edge of the screen. The external subtitles are raised 56 px according to the window pixels, which is higher than the 46 px pressed by the play bar. |
| M1 | MP4 cover (PNG), MKV image attachment (MJPEG) are displayed, and files without cover remain black. The built-in FFmpeg does not have a PNG decoder, and the PNG cover is decoded by Qt instead. |
| D1 | Preview area + signal status line (signal normal/recovering/not connected · resolution · fps · format) + icon refresh (circle when querying) + bottom prompt + main button icon. The preview image only uses the first frame of the existing session of the engine, and does not perform periodic frame capture (the frame capture is read back in the rendering thread + encoded PNG, which will slow down the real-time capture); in most cases during real-time capture, "the picture is played in the main window". Actual measurement without capture card connected |
| D4 | Real-time preview (current screen thumbnail + current subtitles or sample sentences, changes with font size/font/stroke/background bar/bottom distance), − value + stepper, restore to default |
| D5 | Name on top + real-time prompt (empty name/can be saved/duplicate name), item-by-item effect list (green dot/closed), options (including effect chain/color/frame generation/sound, set as startup default after saving) |
| D6 | Two comparison cards of list/node + three key points; switching back to the list is also the key point |
| D7 | Icon button (set as startup default/copy/delete), startup default orange label, import/export (.vpreset); delete action animation; four built-in presets have been deleted from the new interface (built-in entries in old files are discarded when loading, and startup defaults are cleared when pointing to built-in) |
| P1/P2 | The source button displays the file name/device name + drop-down arrow; the format label is "1080p60 · SDR" (capture card includes pixel format); below the video is "source/output/magnification or frame generation off" |
| P3 | The NR master card (layer indicator bar, experiment label) has embedded cards for each layer (numbering, copy/restore default/delete menu) and add button |
| P4 | The frame generation page removes the processing sequence block; frame generation total card + "optical flow·motion estimation" and "display synchronization and output upper limit" two groups |
| P5 | Color grading top card: undo/redo/copy/paste (bridge adds color grading history, drag the slider to combine it into one step), press and hold the view original image button, and restore with one click; the two-way color filling of the center slider already exists |
| E1–E4 | Queue list (thumbnail, status, progress, tracked by output path); output setting instructions changed to the bottom of the line; video/picture type, path input box, estimated time consumption/size, button icon; split screen corner mark |
| S1–S3 | Navigation icons, accent color blocks, default page segmentation, language drop-down, content limitation 720 |
| N1–N3 | Node heads are colored by type; coloring nodes are collapsed into groups (N items); top bar source/list node segments/node presets |
| animation | A30/A31/A32/A33/A39/A41 The actual measured animation is sampled midway (transparency or zoom < 1, and returns to 1 when it ends); A38 The measured rotation of the circle component (connected to the busy state of capture card query and PS5 search, the test does not trigger both); A27 page display peaks again (the time consumption bar is 0 when there is no enhancement on this machine, only the trigger is checked); A37 was originally consistent |

**Discovered and fixed by the way**: All pop-up window height formulas are undercalculated by 24 px (header and footer each have 16 px margins), and the last line is hidden in the scroll when the content is small ("No presets yet" cannot be seen when managing the empty preset list).

**Adaptation of existing tests (the original file remains unchanged, the adaptation copy is in `tests/p5-fix-20260929/`) **: gt (the save dialog box becomes longer, scroll first and then click "Save and set as startup default"; button name is "Save Preset"), tf (new copy of "Add NR layer"), a32 nodeedit (the coloring node group is collapsed by default, expand "Light" first). Component testing `tst_components.qml` The NR card header assertion is updated with "NR layer N" (baseline h).

**All the same candidates passed**: single test (including 10 items of new PresetLibrary without built-in/import/export), smoke, component 21/21, offline/live broadcast regression, tier23, nodeedit, gt/gt2/gt3, tf/tf2, 17-screen inspection (excluding capture card), P4-b/b-img/b-mf/c/f/g, p5t 29 items. Not running: P4-d audio endpoint switching, P4-e capture card (to avoid interfering with user capture); D1 is not connected to the capture card for actual measurement.
