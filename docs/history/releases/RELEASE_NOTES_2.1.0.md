# Veyra 2.1.0 · AMD NR dual model, anti-aliasing and face beautification

2026-10-19. After the integration of 2.0.9, Claude and Codex have been integrated into the mainline functions and fixes. The focus is on **AMD NR 0.44, small model switching, independent anti-aliasing, beautification and face original painting protection, and capture card resolution/format list repair**; it also includes network buffering, AVerMedia multi-channel, window capture and full-screen operation improvements.

## Download and upgrade

- [NVIDIA Carrying Case](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.0/Veyra-2.1.0-NVIDIA-win64-portable.zip)
- [AMD Carrying Case](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.0/Veyra-2.1.0-AMD-win64-portable.zip)

Select one according to the graphics card actually used by the software, completely unzip it to a new directory, and run `veyra_qml_ui.exe`. This time, two ZIPs that have been accepted by users are directly released. Only the external file names are changed, **no rebuilding, no recompression**; the directory, list and interface in the package are `2.1.0-test` Reserved, Windows file version is 2.1.0.0. The two official download and acceptance packages are consistent byte by byte. The new QR code is updated in the warehouse README and this page, and the documents in the original ZIP retain the bytes at the time of acceptance.

**[Veyra Software Knowledge Base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home)**: Summarizes the usage documents of four group chats, covering software settings, capture cards and FAQs. If you encounter problems, you can check it out first.

## 1. AMD NR: access lmxxf 0.44, support Small / original model

- Upgrading AMD NR from 0.39 to 0.44 hot-fix source code adaptation version, continuing to target **RX 9000 / RDNA 4 (gfx1200, gfx1201)**, requires the corresponding HIP 7 driver environment. This time, NR is not open to all AMD graphics cards, nor is RX 6000/7000 support added.
- Each layer of AMD's NR now also uses **"Enable performance optimized version"**, which is turned on by default, select Small 310.9.16; turned off to use the original model. The default screen after the upgrade may be different from the old version. If you need the old effect, you can turn off this switch. Model changes have image quality differences, and there is no guarantee that image quality will speed up.
- List, node, layer parameters, copy, preset, continue from last time, session and export configurations all save model selections. Different layers can select Small or original models respectively. The two independent modules prevent the upstream global model switch from causing serial changes in each layer. Modifying the model when turning off the NR or bypass layer only saves the settings and does not interrupt playback.
- At the same time, check the running module, actual model selection and Small resources; missing resources/old modules/conflicting configurations will clearly report errors, and there is no need to silently change the model to pretend to be successful. Existing internal 1080p budget, same-queue synchronization, reset and error handling are retained, and HDR NR boundaries remain unchanged.
- NVIDIA continues to use 2.0.9's SF310.9.16 and the original NVIDIA version; this version does not replace the NVIDIA model or add the Lecram plug-in.

The source is [lmxxf/dlss5-on-amd-9070xt-porting](https://github.com/lmxxf/dlss5-on-amd-9070xt-porting), fixed commit `4764e4f1a24f5234b8e29952dc41f493b2d77c90`. Veyra's self-built Small/Original modules, original weight/HIP resources and licenses are all listed; there is no dependence on Magpie or ReShade hosts. **This machine is RTX 5070 and has completed integration and contract verification. AMD real card performance percentage has not been measured. ** [Adaptation and verification details](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/docs/AMD_NR_044_REPORT_2026-10-18.md). 

## 2. Independent anti-aliasing: FXAA, SMAA, MLAA

A new anti-aliasing effector that can be switched on and off independently is added. It can be used in the "image quality" list page and node mode. It can be used with VSR and other super resolutions to reduce the aliasing of diagonal lines and thin edges.

- **FXAA**: Low cost, fast and smooth, providing quality level.
- **SMAA**: Blending according to edge morphology, providing low/medium/high/super high quality; additionally provides experimental time domain mode that is turned off by default.
- **MLAA**: Adjustable edge threshold and intensity, control smoothness according to material.
- Lists are processed before scaling up; nodes are at most two instances, placed before and after super resolution where allowed. Parameters, sequences, sessions, presets and lists can be exported offline to share processing graphs.
- Use perceived brightness to detect edges and online linear domain blending under HDR; reset the time domain history through source cutting, dragging, size changes, etc. Temporal SMAA is based on ready-made video frames and does not have game engine jitter sampling. It cannot be regarded as an equivalent implementation of the game's native TAA/SMAA T2x or 4x. Motion materials may smear and are turned off by default.

Ported from SAOG0721/Magpie fixed commit `d687997`, retain GPL source and SMAA license instructions. [Implementation and Data](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/docs/EFFECTS_INFRA_AA_53_PLAN_2026-10-17.md). In the 4K standard test of the native RTX 5070, FXAA is about 0.15ms, SMAA is about 0.30ms, and MLAA is about 0.30ms; dense edge and experimental time domain modes are more expensive. This is the GPU phase time for a given test graph, not a fixed cost for all assets or an overall FPS improvement commitment.

## 3. Beauty: 468-point face contour, original painting protection and skin resurfacing

Beauty is an independent effector; the list is after the NR group and its protection area, and before RTX Video HDR. The node mode can arrange the allowed order by itself, up to 6 layers, and new layers are turned off by default. Provides natural microdermabrasion, light microdermabrasion, face original painting protection, protection + natural microdermabrasion presets.

### Two independent sub-switches

- **Face original painting protection**: Automatically recognize faces and blend the original painting before any effects in the current frame back into the face area. What is protected is the color grading, super resolution, NR and the image before the previous beauty processing, not just canceling a certain layer of NR. Adjustable protection intensity, full face/skin coverage, zone expansion and feathering. When the source video has a low resolution, the information of the original picture before enlargement is restored, and the enhanced details cannot be retained, which is also called completely restoring the original picture.
- **Dermabrasion**: Only processes the images received by this node. You can select faces or all skin colors to adjust the overall intensity, degree of dermabrasion, radius, detail protection, texture retention and brightening; advanced skin color parameters can further limit the range. The identified eyes, eyebrows, and lips were excluded from the resurfacing area.

### Identify and track

YuNet face detection is paired with MediaPipe **468-point face grid** to generate masks according to face shape, reducing the problem of old elliptical masks that restore hair, hat brim or background together; supports 1–8 faces, detection quality levels, confidence and mask preview. All beauty layers share this frame recognition and do not run detection repeatedly for each layer.

Tracking changed to every new frame detection and One Euro smoothing to reduce lag/bounce caused by the old 15Hz detection, fixed smoothing and speed prediction. Missing detections will fade out after a short grace period; fall back to ellipses when the side face, lower head, and small face meshes are untrustworthy; ellipses may also be used in the first few frames of newly appeared faces. Not all images can recognize faces correctly.

Native RTX 5070, final grid version one face test: **1080p about 0.93ms, 4K about 1.42ms** (median beauty node plus recognition/tracking/grid mean); will increase GPU workload. Referring to 62 faces, the maximum difference in contour network coordinates is 0.00014 cropped pixels; 20,071 pixels of full-strength protection within the contours of a specific test image are equal to the original painting bit by bit, and 608 pixels within the facial features remain unchanged during strong skin resurfacing. The above are engineering sample results and do not represent the subjective effects of all real people/game characters or the performance of all GPUs.

Supports real-time preview and list video export, saving parameters of each layer; export automatically turns off the mask debugging display. The large image block path temporarily skips beautification and prompts; before and after comparison of a single node is not implemented, pausing parameter adjustment may still rerun the previous NR. [Full implementation, capabilities and limitations](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/docs/BEAUTY_IMPLEMENTATION_PLAN_2026-10-17.md). 

## 4. Capture card resolution/format cannot be selected: redo discovery and precise connection

Integrate PR57 and complete Windows measured adaptation, focusing on fixing "available in OBS, but not available in Veyra" and missing pixel formats in the menu.

- When the driver capability interface is not implemented, is empty, or has no parsable items, the native media type enumeration of the video pin is used; explicit permission/access errors retain the error reason. Give priority to real capture pins and do not blindly select preview pins.
- Reads driver size ranges, step sizes, and frame rate ranges, retains discrete terms, and provides **custom resolution checks**. Range derivation entries show "Range Candidates (verified at join time)"; these are not all combinations that have been confirmed to join.
- Fixed the problem of 100ns time rounding such as 166666/166667 causing the formats in the same group to be lost; each pixel format is listed in the same group, and the connection still uses its real frame interval. **Continue to differentiate between 59.94 and 60, progressive and interlaced**, without forging unknown frame rates.
- The triple menu constrains selection by resolution, frame rate, and pixel format; a new **"Legacy Format Selection" complete searchable list** is added to view items filtered by commonly used frame rates. Both entrances share selection and saving; MJPEG continues to be marked in red and marked "not recommended for use".
- When connecting, check SetFormat/GetFormat and the size, frame rate, pixel format and scanning method after the actual connection. The driver explicitly reports an error when changing modes or requesting unsupported formats, and **does not silently route to another format**.
- Fixed refresh queuing, device switching old receipt overwriting, selection save and restore. Flip, color, SDR, frame rate, audio, entrance, etc. are the same as last time; missing devices/audio/formats explicitly fail and retain the original selection to avoid incorrect results from overwriting settings.

The native MCS 4K-T911 found 1,136 driver template/range candidates, and the menu was accessible after turning on "Show all available frame rates"; NV12/YUY2 1080p60 real connection, reconnection, save and restore all passed. **We have not obtained the actual BMD card from the person who responded, and we do not claim that this time we have cured all BMD black screens or all driver combinations. ** Enumeration only occurs when opening/refreshing/configuring. There is no increase in UI drawing frequency or new frame-by-frame enumeration. [Windows Acceptance](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/docs/PR57_INTEGRATION_REPORT_2026-10-17.md). 

## 5. Online video and server playback (#48)

- Network and server files use shared demultiplexing sessions, and audio and video share bounded packet cache to prevent their respective read streams from competing for connections; local ordinary files retain their original direct read paths.
- Settings → Playback adds saveable network buffering, start-up pre-buffering, automatic reconnection after disconnection, and damaged picture processing options; supports automatic/off/small/medium/large buffering, and the pre-buffering can follow the gear or select the number of seconds. It will take effect next time you open the online video source.
- When the bandwidth continues to be lower than the video bit rate, buffering is paused and the reason is explained; the signal panel displays buffering seconds, download speed, reconnection and packet loss. Normal buffering displays "Buffering" and does not falsely report "Output is not up to standard". Buffering increases waiting or memory usage by gears and does not eliminate network latency for free.
- Distinguish between the entire 40-second opening period and the 15-second reading period; disconnect and reconnect to adapt to the live broadcast timeline restart, clean up the decoding history, and do not treat the frames after reconnection as the old timeline.
- The HLS main list selects the variant with the highest bit rate; repairs damaged network audio, interlaced IPTV damaged frames that stop directly, preview frame skip loop mishandling Waiting, and audio track switching and reading thread synchronization.
- Server file subtitle scanning waits for playback first, and then scans at a limited speed to reduce the delay in the start of large files being slowed down by subtitle reading. It will not increase the bandwidth of the server itself.

19/19 The local network matrix passed, and there was a supplementary test for interlaced damage; the public Twitch playback HLS actually played for 69 seconds, one session, 0 stutter /0 reconnection, and the edited MP4 played for 30 seconds. The real user NAS/SMB and the original problem address still need to be verified separately. [Network changes and complete test conditions](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/docs/NETWORK_BUFFER_48_PLAN_2026-10-17.md). 

## 6. AVerMedia capture audio (PR63 / PR64)

- Added AVerMedia manufacturer audio map, for use with AVerMedia / Live Gamer devices that meet the identity and non-"PCM only" mode; other capture cards retain the original DirectShow audio path. The corresponding official components need to be installed by the user, and there are no forged or substituted drivers in the package.
- Recognize IEC61937, decode AC-3/E-AC-3 and configure it according to the real channel layout. It can handle PCM/Dolby, sampling rate and channel number switching, and does not treat the compressed carrier as PCM noise.
- PR64 completes non-PCM switch query, enable and readback verification when necessary; the manufacturer monitors and enables sequence serialization, and does not blindly write if the interface is missing or the query fails. The callback watchdog, limited reconstruction and rollback are retained. Single block rejection no longer directly tears down the capture session. Continuous errors still trigger recovery.
- The complete encoded frame that has been sub-packaged is sent to decoding immediately. The first packet of AC-3/E-AC-3 outputs 1,536 samples at a time; at 48kHz, the 32ms waiting for the next packet in the decoding stage is removed, which is not equal to the actual measured reduction of 32ms in overall capture or screen latency**. Aggregation packets retain all tail frames, cache and no-progress recovery are capped.

The manufacturer's ABI fixture, real codec and ordinary capture card regression passed; this machine does not have a real AVerMedia card, and the GC553G2 results reported by the author are recorded separately from the native verification. MAT/TrueHD/DTS-HD and Atmos are not within the scope of this portal commitment. [PR63](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/docs/PR63_AVERMEDIA_AUDIO_REPORT_2026-10-18.md) / [PR64](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/docs/PR64_AVERMEDIA_REPORT_2026-10-19.md). 

## 7. Other operations, compatibility and underlying repairs

- **Window Game Mode**: Session, full-screen and shortcut key monitoring are ready to take over input, no additional waiting for home page animation or enhanced first frame; normal input is restored first when exiting, and shortcut keys are rebind after the window handle changes. Maintain abnormal recovery protection for 3 seconds.
- **Window screen alignment**: Accurate mouse penetration when fitting the original window; fill/stretch/native pixels/fixed ratio are truly applied. Prevents incorrect mouse penetration when the coordinates no longer correspond one-to-one after scaling, and the keyboard/handle is still handed over to the source window; there is no disguise to implement arbitrary scaling mouse mapping.
- **Capture Size Recovery**: The source window resize correctly updates the aspect ratio and source information; when there are no new frames after the static window is rebuilt, the WGC session and frame pool are rebuilt at once, and black borders/old size/waiting for new frames are restored. The original 300ms anti-shake and 250ms geometric heartbeat are retained.
- **Full-screen operation**: Clicking the full-screen button in professional mode no longer accidentally touches pause/continue; double-clicking to exit retains the original click attribution; the minimalist full-screen pointer is hidden according to the actual screen area, and the floating layer can operate normally; a quick double-click on the game panel no longer accidentally returns to full screen.
- **Effect Basics**: Processing chain capacity 16 → 32, full capacity will be explicitly rejected; anti-aliasing/beautification supports unified insertion position and timing, parameter saving, preset and session compatibility. Fixes include the failure of the entire chain sequence when a node is shut down by default and restoration, only rebinding for color grading when NR bypasses, block images inheriting the entire image execution plan resulting in rejection, and export worker protocol mismatch resulting in task rejection.
- **Homepage and Sponsored Page**: The title of the homepage is changed to Veyra NR Video, the coffee entrance is connected to the "Sponsored Author" page, WeChat/Alipay, Ko-fi and the author's homepage are retained; the Bilibili homepage has been corrected to the user's designated account. Completed the Traditional Chinese/English/Japanese and network 40-second timeout translations of newly added prompts.
- **Release Information**: Replace the new 7-group QR code (the picture indicates that it is valid before October 27), and retain WeChat sponsorship, Discord, Ko-fi and knowledge base. The original UI 33ms/250ms rhythm, default GPU priority, and current frame generation model will not change due to this release document update.

## Verification, source code and components

Integration build 43 goals passed; 58 sets of integration regression covering effect chain/save/four languages, anti-aliasing and beauty GPU and export, AMD interface/image contract, capture/audio and real UI. An existing NR chunking test failed because the Chinese source code path could not find ngx-local.json, but the normal size/chunking test case passed; it cannot be cleared to pass all. Finally, the two ZIPs linked to Bilibili completed four decompression cold starts of the GPU/software UI and GTA 4K basic playback, with 399–404 frames per game. The user subsequently confirmed that this two-pack actual test can be released.

Actual inference of AMD HIP, complete coverage of AMD/Intel and RTX20/30/40, real card feedback from AVerMedia/BMD, long-term memory stability and optical end-to-end latency are not replaced by native RTX5070 results. This time we do not claim that NVIDIA’s long-term graphics memory growth has been cured.

- [Complete corresponding source code and dependencies](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.0-sources)
- [Index of all commits and file changes](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/docs/RELEASE_2.1.0_CHANGE_INDEX.md)
- [Construction, original package and source code correspondence instructions](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/docs/BUILD_2.1.0.md)
- [Third Party Sources and Licenses](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.0/THIRD_PARTY_NOTICES.md)

| document | SHA256 |
| --- | --- |
| NVIDIA ZIP | `259a800768e24ee6b8b03e6ee537b5e2a1a7b9f60e7b39c6573055786da33391` |
| AMD ZIP | `e9ad547c0711f03d8277a47cae5e100b8817ee0da496916d56770d1c4927689e` |

## English

**Veyra 2.1.0 adds AMD NR 0.44 Small/Original models, independent anti-aliasing and face beauty/restoration, and fixes missing capture resolutions/formats.** The exact user-approved ZIPs are promoted without rebuilding/repacking; internal2.1.0-test labels remain, PE2.1.0.0. Pick one GPU package above; sources are on a separate non-latest release.

- **AMD NR:** RX9000/RDNA4 continues to use lmxxf, now0.44. Use performance model defaults on(Small310.9.16); off uses Original. Independent modules permit different models per layer, saved in presets/sessions/export. Inactive edits do not rebuild playback; missing assets or incompatible modules fail explicitly. This is not RX6000/7000 support. NVIDIA runtimes are unchanged; no Lecram/ReShade backend is included. No AMD hardware speedup percentage was measured locally.
- **Anti-aliasing:** FXAA/SMAA/MLAA in List and Nodes, quality/threshold/strength controls, up to two nodes, HDR handling, persistence and List export. Optional temporal SMAA defaults off and is an approximation without engine jitter. RTX5070 standard4K fixture GPU costs: roughly0.15/0.30/0.30ms; content changes costs.
- **Beauty:** independent original-face protection and skin smoothing, up to six layers, four presets, editable intensity/feather/range/detail/texture/skin selection. YuNet and468-point MediaPipe contours share detection across nodes; eyes/brows/lips are excluded from smoothing. Protection restores the pre-effect source, including removing earlier colour/SR/NR/beauty changes inside the mask. Per-frame detection and One Euro filtering reduce lag/bounce; uncertain meshes fall back to an ellipse. Final single-face RTX5070 examples:1080p~0.93ms,4K~1.42ms. List export is supported; tiled images skip beauty with a message.
- **Capture(PR57):** native media-type fallback, driver ranges/steps/custom-size checks, precise pixel-format/rate identities, distinct59.94/60 and progressive/interlaced entries, searchable legacy list, MJPEG warning, exact connection validation and saved/resumed capture settings. Driver substitutions fail explicitly. Range candidates still require actual connection; all BMD devices are not declared fixed.
- **Networking(#48):** shared bounded demux, adjustable buffering/prebuffer/reconnect/corrupt-frame policy, real buffering status, bitrate/download diagnostics, HLS best variant, restarted-live timelines, interlaced damage tolerance and throttled server subtitle scans.19-case matrix and short real Twitch tests passed; users' own NAS/streams remain separate validation.
- **AVerMedia(PR63/64):** vendor audio graph and non-PCM query/arming/readback, AC3/EAC3 multichannel decoding and transitions, bounded recovery, immediate complete-payload decoding. Removing one1536-sample decode-stage wait at48kHz is32ms at that stage, not a measured end-to-end latency claim. Local vendor tests used fixtures; real AVerMedia field validation remains required.
- **Other fixes:** earlier safe game-mode input handoff, scaling rules and hotkey/window recovery, static WGC resize recovery, fullscreen click/cursor behaviour,32-node capacity, disabled-node order restoration, NR-bypass slot rebinding, tiled image plans and export protocol consistency. New home/sponsor page, corrected Bilibili profile, complete new translations and refreshed community QR. Existing UI cadence/GPU priority/FG models are retained.

See the detailed sections and linked reports above for test evidence, hardware limitations and corresponding sources. Long-run NVIDIA VRAM growth and untested hardware are not claimed resolved.

## Support & feedback / Support & feedback

<p align="center">
  <a href="https://discord.gg/c9aREyMj8"><img src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Veyra on Discord" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/cw/Likely7" title="Patreon Home / Creator page"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-home.svg" alt="Patreon Home / Creator page" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/Likely7/posts/buy-me-coffee-175018110" title="Buy me a cup of coffee · US$5 / Coffee support"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-coffee.svg" alt="☕ Buy me a cup of coffee · US$5 / Coffee support" height="36"></a>
</p>

<p align="center">
  Check out the author’s updates on the Patreon homepage; ☕ Click the coffee button to go directly to the US$5 sponsorship page.<br>
  Visit the creator page for updates, or open the US$5 coffee support page.
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/community/group-7-20261020.png" alt="Veyra Communication Group 7" width="220">
</p>

Left: WeChat sponsorship (voluntary, does not affect functionality); right: communication group. The group code is marked in the picture and is valid before **2026-10-27**. Please check the warehouse for updates when it expires.

Left: optional donation; right: community group. QR valid before 2026-10-27.

[Veyra Software Knowledge Base / Knowledge base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home): A collection of usage documents for four group chats, covering software and capture card FAQs.
