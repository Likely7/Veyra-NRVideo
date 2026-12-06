# Design draft function completion list (2026-09-29)

Source: control `prototypes/ui-redesign-2026-09-25`(Design draft version 3) and the current 2.0.0 QML page, only the "design draft has, but does not have now" functions are added; existing functions that are not in the design draft will be retained and will not be deleted for aligning the design draft. Users circled items item by item (2026-09-29).

## User decision

| serial number | content | Decide | landing point |
|---|---|---|---|
| A1 | Motion estimation quality Performance/Balance/Quality | Do | List: frame generation page; node: input node |
| A2 | AMD performance profile (optical flow width and height are halved), only displayed when AMD optical flow is used | Do | Same as above |
| A3 | Content cadence: source timestamp/auto/30/50/60/capture 60→30 | Do | List: frame generation page; node: input node |
| A4 | Display sync: Allow tearing/vsync/auto | Do | List: frame generation page; node: output node |
| A5 | Output cap: off/follow monitor/custom frame rate | Do | List: frame generation page; node: output node |
| A6 | Instructions on how to turn on Smooth Motion | Do | settings page |
| B7 | Live broadcast compatibility mode | Delete (useless in actual testing) | Interface not provided; engine field remains off by default |
| B8 | Original painting/enhanced split-screen contrast, the dividing line can be dragged | Do | Professional page display tab + drag on the screen |
| B9 | Aspect Ratio Adapt/Original/Fill | Do | Show tabs |
| B10 | Force SDR preview | Do | Display tab (same setting as capture card "convert to SDR display") |
| B11 | "Hold V to view original painting" switch | Do | Show tabs |
| C12 | Export preview original painting/enhance split screen | Do | export page |
| C13 | The code rate can be directly entered as a value | Do | export page |
| C14 | Audio track row (which one to export, copy as is) | Do | export page |
| C15 | Estimated output file size | Do | export page |
| C16 | Timeline film thumbnail, queue thumbnail | Do | Export page (thumbnails are only from the currently open file; other queue items show icons) |
| D17 | capture card "60Hz at 30fps" | Don't do it | — |
| D18 | Audio Settings "Current Deviation" Readout | Do | audio dialog |
| D19 | Save Preset "With Color Correction / With Audio Offset" | Do | Each item has been checked (effect chain/color/frame generation/sound); add "Save as startup default" |
| E20 | 'Continue Last' Expands to PS5 with Screen Captures | Do | front page |
| F21 | NR Layer "Restore Default" | Do | Professional Page NR Card |
| F22 | "frame generation" shortcut card at the bottom of the image quality page | Don't do it | — |
| F23 | The card flashes when positioning | Do | Professional page |
| F24 | Frame time polyline | Do | Professional page frame rate card |
| G25 | Set the PS5 page to directly change the default encoding/bitrate and exit PSN | Do | Settings page (write the pairing file when connecting, the same as the pop-up window) |
| G26 | decoding "force hardware decoding" | Do | Settings page; when hardware decoding fails, an error is clearly reported and software decoding is not silently rolled back |

## Implementation points

- The engine already has:`FlowQuality`, `amdFlowHalfResolution`, `ContentRate`, `PresentationSettings`(show sync/output cap/low latency queue,`requestPresentation`), `comparison(mode, base, split)`, `PreviewView`, `forceSdrPreview`. This round is only exposed on the bridge and connected to the UI.
- Incidentally corrected: The "Low Latency Queue" switch on the frame generation page has been changed to `lowLatency`(The engine meaning is "NR first and then super resolution"), change `PresentationSettings.enabled`(Synonymous with 1.4.4).
- Rendering settings and content pacing are persisted to `qml-preferences.v1.json`, resumes on startup; XeSS takes over when presented (`presentationProviderOwned`) control is grayed out and explained.
- G26 needs to add a new file source option "only use hardware decoding": if the opening fails, an error will be reported instead of falling back to software decoding (`IFrameSource`/`MediaFileSource`/`EngineController`). 

## Result (2026-09-29, same candidate `E:/项目/Veyra/tests/design-gap-20260929/candidate-final2`, EXE SHA256 `65f86c3a9a3fa199f6731df0e095ebdacc2fd6540af85c3776da8766be651e95`)

All "do" items have been implemented and tested (`tests/design-gap-20260929/gt` Real mouse and keyboard 24 items,`gt2` persist across reboots):

| item | verify |
|---|---|
| A1 | frame generation page point "Quality" → Motion estimation quality 2; the node input box has the same control |
| A2 | Hides when NVIDIA optical flow is enabled; appears after switching AMD, the switch takes effect |
| A3 | Pull down and select "capture 60→30" → content rhythm 5; the node input box has the same control; restart and maintain |
| A4/A5 | Vertical sync, custom 90 fps delivery engine (`ui-presentation` Log); the node output box is switched to "automatic" to take effect; it remains after restarting |
| low latency queue | Change the presentation queue, and the switching will not change the NR order. |
| A6 | Settings → Playback to expand the description |
| B8 | For split-screen comparison, drag the dividing line on the screen to 0.31 |
| B9 | Scale on fill 1.068 (852×512 window, 1920×1080 output), fit recovery 1.0 |
| B10 | Force SDR preview switch to take effect |
| B11 | Pressing V after shutdown no longer triggers comparison (incidentally deletes the old hard-coded V filter in main.cpp); persists on restart |
| C12 | Export page split screen comparison |
| C13 | Direct input 350 Mbps |
| C14 | The track row shows "und · aac", copied as is |
| C15 | Approximately 1.83 GB (350 Mbps × 0:45, audio track excluded); estimated as written during export |
| C16 | Timeline 13/13 frame thumbnails are solved, and the thumbnail of the current item is displayed. |
| D18 | "Current Deviation" row ("Untested" when the file is played) |
| D19 | Save as startup default |
| E20 | Continue from last → Screen capture DISPLAY1 |
| F21 | NR layer 0.40 → restore default 1.00 |
| F23 | Highlight the card after positioning |
| F24 | 37 frame time samples playing; polyline shown on wide card (≥380px) |
| G25 | Set the PS5 page encoding/code rate/image quality/PSN line, and enter the same form for encoding changes (the test does not connect, does not write files, and does not click PSN to exit) |
| G26 | Force hardware decoding: H.264 files go to D3D12VA (`hardware-only`), keep it after restarting; MJPEG sample (this machine cannot hardware decode) is rejected and prompts, does not fall back to software decoding, changes back to "automatic" and the same film can be played (`gt3`;The first run found that the first frame fallback path bypasses the setting, which has been fixed) |
