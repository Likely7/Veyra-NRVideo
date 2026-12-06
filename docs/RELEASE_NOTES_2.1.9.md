# Veyra 2.1.9 · "Welcoming the arrival of GTA6"

This summary summarizes all the functions, fixes and compatibility adjustments of the **public version after 2.1.6**. 2.1.7/2.1.8 are not released separately and are directly upgraded to 2.1.9.

### 💜 Community Support / Community Support

**English**

A huge thank you to the Pump.fun community for supporting Veyra!

I've received creator fees from a community-created Veyra token. These contributions will help support the continued development of Veyra.

**Chinese**

Big thanks to the Pump.fun community for supporting Veyra!

I have received creator fees from Veyra tokens created by the community themselves. These revenues will help support Veyra's continued development.

**Token Contract Address (CA) / Token Contract Address: **

`i6Aop7z5qLaY47kseaoUt6kGq4Pi2ySg8j7cxRkpump`

**Disclaimer / Disclaimer: ** This token was independently created by the community and is not an official Veyra release or investment recommendation. Veyra remains free and open-source.

This token is independently created by the community and is not an officially issued token by Veyra, nor does it constitute investment advice. Veyra remains free and open source.

---

## Sunset interface, startup animation and music

- Added the default **Sunset Color**, new version of the neon controller logo and Veyra NR wordmark, and layered startup animation; Settings → Appearance can switch back to the classic color scheme, or turn off the startup animation separately. Classic colors retain their original values.
- Start the music and play it once every time you open the software. It will continue after the opening or skipping without looping. Classic color matching, turning off animation or reducing dynamic effects can also be played.
- When opening media such as videos, pictures, capture or streaming, the music will stop when you initiate the opening, and the music will not start again if the opening fails. The corner button only stops this time and will still play when you restart the software; the "Start Music" switch in the settings is the long-term option for saving.
- Fixed the issue where the corner stop button was mistakenly written to be permanently closed, resulting in no music on the second startup. Animations are synchronized with music settings and four-language descriptions.
- Music provides users with and confirms files that can be distributed with the runtime package, placed in`media/startup-music.mp3`, **does not enter source code Git or source code ZIP**, and does not include the GPL license of Veyra source code.

## Full effect culling: areas are finally visible and draggable

- Added **"Display area red frame"** switch; existing areas can continue to be displayed after drawing is completed.
- Click "Select" in the area list, or directly click and drag the position in the screen; rectangles and ellipses are supported, and the movement maintains the size and is limited to the screen. Selected areas have thicker borders and corner markers.
- Window/full screen, list/node/minimalist shared coordinate transformation, following scaling, translation, rotation and screen black borders. Drag to preview first, then release and submit once; Esc cancels the move, and cutting the source or switching the processing chain will cancel the old edit.
- Hiding the red frame does not delete the area or turn off the culling effect. The red box is the editing display layer, **no screenshots, recording or exporting** will be written.

## Fixed browser window getting stuck after capturing full screen

- Fixed the issue where XeSS's cumulative rendering count returns to zero after the window size changes and the swap chain is rebuilt, but continues to decrement the old count, causing unsigned underflow and out-of-control statistical loops.
- Provider counts are reset by session/rollback recognition, statistics windows are counted by batch, and no longer cycle sequentially with external counts; actual generation/commit statistics semantics are preserved.
- According to user dump positioning; the real WGC dynamic window of this machine + XeSS2X/4X completed six size changes and normal stops respectively. The NVIDIA cold start JIT wait in another log does not belong to this infinite loop, and it is not promoted as a simultaneous cure.

## capture card sound: monitoring and recording separately

- Separate the **audio input** and **local audio monitoring**. After turning off monitoring, the unit will not play capture sound. Game audio can still be obtained during recording and instant playback; the microphone option remains independent.
- The original "Don't monitor audio" actually turns off the input, and now it is accurately renamed to "Don't capture audio". To record silently, please select the capture card audio input first, and then turn off "Local audio monitoring". Do not select "Do not capture audio".
- Switches shared by the capture dialog, Pro Audio panel, and Cinema Audio settings; saved values apply when first opened, live switching, resume, and reconnect.

## Capture, G-SYNC and dual graphics cards

- Incorporated [PR #104](https://github.com/Likely7/Veyra-NRVideo/pull/104): Screen capture lists and selects windows on **other Windows virtual desktops**, with windows on the current desktop showing first.
- Incorporated [PR #108](https://github.com/Likely7/Veyra-NRVideo/pull/108): Added Veyra's own **NVIDIA G-SYNC configuration check, repair and recovery**. Only modify the application driver configuration when clicking the corresponding button, and back it up before writing.
- Added capture target monitor's graphics card, Veyra processing graphics card and cross-card path identification. When crossing cards, the names of the two cards, copy cost prompts, and logs are recorded.
- Specify the secondary card: Settings → Performance → "GPU Usage Monitoring" select the graphics card → turn on "Also use this graphics card for computing" → reopen the media. Enhancement, frame generation and export use the selected graphics card together. It is not currently supported to assign NR and frame generation to two cards respectively.
- **The new addition related to dual-SIM is path identification and prompts. Cross-SIM frame drops are not claimed to be cured. ** Existing RX7000+ core display device selection repair will be retained and automatically effective.

## AMD frame generation

- Added **AMD FRC · Video frame generation · 2X**, which uses the AMD driver’s own AMF FRC runtime library to process the front and rear frames on the GPU without relying on game engine motion vectors. The option is only provided when the AMD graphics card and the corresponding driver runtime library are available; the AMF SDK and driver DLL are not distributed with the package.
- The new RX9000 configuration will give priority to the existing **FSR4 ML 2X**; the explicitly saved FSR3.1 will be retained. When the ML provider is unavailable, creation fails, or the preview operation fails, FSR3.1 is used instead and 2X is maintained, and the interface prompts the actual backend.
- Export still strictly uses the selected backend and does not replace silently. FSR4 ML itself still lacks RX9000 real card verification; the AMF native verification results cannot be extended to pass all AMD independent graphics or all image quality scenes.

## Verify data and existing functions

| Inspections and Conditions | native results |
|---|---|
| QtQuick component returns | 209 passed, 0 failed, 0 skipped; subsequent music repair will require actual program restart verification. |
| Continuous startup, temporary stop/long-term shutdown/restart of the same configuration | All 8 actual processes passed |
| Play the original BGM in full | It ends naturally at about 115.8 seconds without looping; the audio position spans the beginning of about 3.26 seconds |
| Region editor | Actual program in four languages; drag the real mouse once for each window/full screen, the area size is maintained; screenshots and 14 sample recording frame checks without editing red edges |
| WGC+XeSS2X/4X dynamic size switching | 6 reps per set, 12 reps in total; count reset and stop recovery normal |
| AMF: Native AMD core display, 640×360 synthetic moving bar | 48 input frames, 45 generated frames after history reset; 45/45 intermediate position check passed, maximum error 0.5 pixels, D3D12 debugging layer 0 error |
| capture audio zero gain | The local output is muted; the recording/playback consumer obtains 52800/105600 frames, non-zero sound, and timestamp monotonic respectively. |

These data come from the corresponding modules and stages and do not add up to the total number of independent use cases. They do not represent game FPS improvements or physical screen end-to-end delays. [Detailed conditions and restrictions](RELEASE_VALIDATION_2.1.9.md). The user has confirmed that there is "nothing wrong" with this round of local testing; other hardware is still specified according to the tested range.

**Automatic frame rate/deduplication, 60→30, NV12 callback optimization, instant playback/F9, microphone mixing/dual track, GPU priority is high by default, and VFG automatic control is turned off by default. It is already included in 2.1.6 and is retained this time. It will be added if it is not repeated. ** [Complete updates and performance data from previous version](RELEASE_NOTES_2.1.6.md). ANR self-written adaptation is retained, and public packages continue to not include DLLs/models/packages that are prohibited from beta redistribution by upstream.

## Download and upgrade

- Select the NVIDIA or AMD complete portable package according to the actual graphics card used by Veyra, completely unzip it to a new writable directory, and run`veyra_qml_ui.exe`; Only one running package is needed, and the source code package is used for recompilation.
- The original explicitly saved settings are retained. Start music: The corner button only stops this time; to turn it off all the time, go to Settings → Appearance to turn off startup music.
- The latest communication group has been changed to **Group 13**, the original image is marked as valid until **2026-11-23**; sponsorship, Discord, author homepage and English-Chinese tutorials are retained, and English videos are played from scratch.

## English

**Veyra 2.1.9 · Welcoming GTA6** collects changes since the public 2.1.6 release. Versions 2.1.7 and 2.1.8 were not published separately.

- **Dusk appearance:** new default sunset palette, logo/wordmark and layered intro. Classic colors remain selectable; intro animation has its own switch.
- **One-shot startup music:** plays once on every launch, continuing after the intro or when the intro is skipped/disabled. Opening media immediately stops it, even if opening fails. The corner button stops only this launch; the saved Appearance setting controls future launches. Fixed the corner button accidentally disabling music permanently. The user-authorized music is included only in runnable packages, excluded from Git/source archives and the application source license.
- **Editable exclusion regions:** persistent red-outline toggle, list/picture selection and dragging, size-preserving bounds, shared transforms across window/fullscreen/list/node/cinema views. Dragging previews first and commits on release; hiding outlines preserves the mask. Editor outlines are excluded from screenshots, recordings and exports.
- **XeSS capture hang:** fixed unsigned counter underflow following resize/swapchain recreation and bounded rate-statistics work. User dumps established the affected loop; real WGC resize tests passed at 2X/4X. Separate NVIDIA cold JIT waits are not claimed fixed.
- **Capture audio:** select audio input independently of local monitoring. Muting monitoring keeps game audio available to recording/replay; “No audio input” truly disables capture. Live toggles, reopen and recovery use the saved monitoring preference.
- **Virtual desktops / G-SYNC:** merged PRs #104 and #108 for windows on other Windows virtual desktops and explicit check/repair/restore of Veyra's NVIDIA G-SYNC application profile, with backup before writes.
- **Multi-GPU diagnostics:** identify the display and processing GPUs and warn about cross-adapter copies. Choose a GPU under Settings → Performance → GPU usage monitoring, enable “Also use this GPU for processing”, then reopen media. Enhancement, FG and export use that GPU together; split NR/FG devices and a complete cross-GPU stutter fix are not implemented. Existing RX7000/iGPU device-selection repairs remain automatic.
- **AMD:** added driver-backed AMF FRC 2X. New RX9000 configurations prefer FSR4 ML; unavailable/failed ML falls back to FSR3.1 2X in preview with an explicit notice. Saved FSR3.1 choices remain; export does not silently substitute backends. RX9000 ML and discrete AMD hardware coverage remain limited.
- **Evidence:** component tests 209/0/0; eight same-profile launch cycles; original audio ends once around 115.8 s; 12 WGC resize transitions; actual region dragging and screenshot/record checks; AMD iGPU synthetic FRC midpoint checks 45/45, maximum 0.5 px error. These are module/stage checks, not a general game-FPS or optical-latency claim.

Choose one complete NVIDIA/AMD portable package for the GPU used by Veyra and extract into a new writable folder. All 88 shaders, notices/manifests and runtime identities are checked. Source assets and fixed dependency-source links are provided separately. ANR beta binaries remain excluded. Previous 2.1.6 dedup/60→30/NV12, replay/microphone and default-setting changes are preserved, not counted again as new work. Community QR updated to group 13, valid before 2026-11-23.
