# Veyra 2.0.9 · New version of NR, HDR adjustment and playback compatibility update

2026-10-17. This version integrates the NR, PR44, subtitle/game operation and issues 41–45 fixes that have been completed since 2.0.8, retaining the existing VFG mixed file, XeSS Edge Shield, low latency and capture/streaming functions. Only NVIDIA NR has been replaced with a new version of the community-compatible runtime library; AMD proprietary components and models remain original.

## Download and upgrade

- [NVIDIA Carrying Case](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.9/Veyra-2.0.9-NVIDIA-win64-portable.zip)
- [AMD Carrying Case](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.9/Veyra-2.0.9-AMD-win64-portable.zip)

Completely unzip to a new writable directory and run veyra_qml_ui.exe. There is no need to download the source code to run; the old version is retained for easy rollback. The two delivered test ZIPs are upgraded as they are, only the external release file name is changed, the 2.0.9-test and original folder/manifest flags in the package are maintained, and the Windows file version is 2.0.9.0. This method retains the actual verified bytes and does not pretend to have recompiled the official EXE.

**[Veyra Software Knowledge Base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home)**: Usage documents organized by four group chats, including common software settings, capture cards and troubleshooting. Please check it out if you are using it for the first time or encountering problems.

## 1. SF310.9.16 NR: Default performance model, retain the old model switch

- RTX20–50 selects SF310.9.16 compatible build by default, and a new "Enable performance optimized version" is added to each layer of the interface. It is enabled by default and uses the built-in model B; it is disabled and uses the old model A in the same DLL. No need to go back and forth to replace the DLL yourself.
- NVIDIA's original version continues to be retained, and the switch is grayed out when it is selected; AMD does not display this switch, and the runtime library/weight/kernel remains unchanged. The new NVIDIA package deletes Lecram and old SF-v2 files; the old 0/1 selection is migrated to the new version of SF, and the explicitly saved NVIDIA original/AMD selection is retained.
- Model switches are shared with per-layer parameters, copy/reset, presets, list/node individual sessions, resume last, and export. Active NR switching A/B needs to be rebuilt, and there may be a brief pause; adjusting invalid model settings when the effect is off/layer bypassed will not rebuild the playback. Existing styles, total change intensity up to 5, and automatic/manual picture controls are maintained.
- Preheating, recent image caching and automatic NR size pool have been adapted to the new version of SF; the cache distinguishes the actual DLL and the model, retaining the budget/exiting the release. There is no expansion of the old specific Lecram double-layer + DLSS automatic COMPUTE experimental range, nor is there any change to VFG or other frame generation models.

### Actual measurement under the same conditions on this machine

RTX5070 12GB, driver 616.56, GTA6 original 4K video, single-layer NR, intensity 1/style 0, control/SR/FG/HDR/color correction off, GPU priority is the same; the same 2.0.8 EXE only replaces the SF slot file, old/new/new/old order, comparison of the same 8–21 seconds of content.

| Internal NR dimensions | Old SF-v2 NR GPU mean | New SF310.9.16 default model | NR GPU time consumption decreases |
| --- | --- | --- | --- |
| 1920×1080 | 5.87296ms | 3.20118ms | 45.49% |
| Native 3840×2160 (supplementary) | About 21.29ms | About 11.79ms | About 44.6% |

1080 corresponds to the enhancement chain GPU stage of approximately 7.1681→4.4958ms. The first round of size fixtures mistakenly used native 4K, and after review, the real 1080 was measured and listed separately. The pictures of the old and new models may be different; the above is the GPU time consumption of specific content, not the same image quality FPS, screen end-to-end delay or universal image quality improvement for all models. The author's compatible build is for 20-50. This round of actual verification of the machine is 5070. 20/30/40 still needs to correspond to real card feedback.

## 2. HDR display adjustment: PR44 integration and performance adaptation

Thanks to contributor georgeg911 for PR44, retaining the original submission and source. The display page is now divided into five cards: reading, quick selection, basic adjustment, precise parameters, memory and automation; full-file presets or content × environment can be freely combined, and simplified shadow/light/highlight protection is linked to precise parameters. Switching the gear selection interface itself does not change the screen, and changing presets does not cover intensity and monitor peaks.

- It can memorize videos/display devices and give recommendations based on source container metadata and system display information; automatic file selection is off by default for the first time, and priority is given to saved videos. The recommendation is not to identify the plot frame by frame, nor does it replace screen calibration.
- Supports HDR output of native HDR10, scRGB and SDR converted by RTX Video HDR; the curve graph and metadata use the same actual analysis parameters, and the graph output/export surface will not be mistakenly modified by the preview display curve.
- When the reading card is expanded and the curve is in effect, statistics can be counted at most every 250ms, and only 20-byte counts are read back asynchronously; hidden stop, there is no normal playback pixel readback, additional submission, or frame-by-frame CPU waiting. Keep the 33ms/250ms interface rhythm to avoid modifying the interface and slowing down the playback. No claims of zero overhead or unmeasured performance percentages are made.
- Completed black frame zero reading, expired statistics cleanup, custom preset/unknown brightness status, illegal parameter rejection and "applied" real results; repaired early memory when opening the film source, stop/cut source missing save, and rebuild immediately after clearing. Up to 60 videos/32 monitors, 400ms anti-shake saving, compatible with old environment IDs.

## 3. Feature film subtitles, game screen alignment and custom penetration shortcut keys

- Issues discovered by adopting user-provided patches: the old 64MiB budget of the shared PGS bitmap cache will truncate the long film/multi-track backend, change to the default 4GiB on-demand budget, fix 64-bit multiplication and strict range checking, retain bad data/size/number/cancel protection. ** is the upper limit of RAM budget, does not pre-allocate 4GiB, and does not pre-occupy video memory. ** Reject log frequency limitation to avoid bad subtitles from flooding the screen.
- Five-track 200/75MiB actual compressed PGS samples reproduce the old budget rear section truncation, and the new budget five-track rear section can be located and displayed; PGS/SUP/VobSub/DVB/text and asynchronous loading continue to return. Not all user videos have been verified individually.
- The screen capture game mode is aligned according to the real visible boundary of the original window or the monitor area, and the mouse position is corrected; Qt scaling and physical rounding are handled, and the normal movie/professional playback bar layout is maintained. Windowed games are displayed in the original position/size, leaving the rest in black; if you need to fill the monitor, please use borderless full screen. The window follows the 250ms geometry buffer and does not add a new video frame buffer.
- Settings → Shortcut keys can customize "Game Mode: Adjust Screen" and "Game Mode: Exit Mouse Penetration". The default is Home/Ctrl+Alt+Home; it supports conflict check, save/restart and restore, and prompts to display the actual key positions synchronously. Independent keyboard message thread, left and right modifier keys/long press pairing, exit uninstall/old event invalidation to avoid repeated QML responses.
- Take over the input after the full-screen switch is completed to fix the focus error during re-entry. The independent process Raw Input target and the actual key/mouse landing point have been tested; exclusive/anti-cheating/privilege escalation games, and cross-screen mixed DPI still require a real machine, and there is no guarantee that all game Raw Input buttons will be blocked.

## 4. Playback and compatibility fixes

- **#42 Network Playback**: Home/Source menu "Playback Address", Ctrl+U, supports HTTP/HTTPS/RTSP direct media address and single address drag-in, sharing the original FFmpeg/audio/enhancement chain. Network operations end in 5 seconds and can be canceled; reconnection continues after the live broadcast is paused to avoid a backlog of old connections. Any web page/web page login content is not supported; whether it can be dragged is determined by the media and server Range capabilities. The title only displays the host, and the URL account/token does not enter recent files/playlists/configurations; no fake live broadcasts are exported offline.
- **#41 Automatic deinterlacing**: Settings → Save switch for playback, enabled by default, effective next time the file is opened; only processes files/network videos marked as interlaced by the decoder, and is bypassed line by line. software decoding bwdif, hardware decoding GPU processing, 50i→50p, 59.94i→59.94p, retain real field PTS, correct visible size, output fence/reference life cycle, EOF tail field and seek reset. Modules are explicitly grayed out when they are not available. capture/offline export is not expanded and does not guess incorrectly tagged footage sources.
- **Integrated deinterlacing build**: Fixed the issue where the old FFmpeg header files were given priority when reusing the CMake cache, and the option was turned on but were silently compiled into stubs; the prefix was explicitly verified, and the build failed for missing header files. The original patched FFmpeg5 DLL/dav1d is retained, and an independent LGPL avfilter module is added with corresponding source code/patch/license.
- **#45 VRR**: Separate G-SYNC Compatible "Current Mode Requestable" and "Drive Actual Active". Do not assume that the user has not enabled it just because possible/requested/activity is false; when no true activity status is received, it means waiting for confirmation, do not falsely report that it is enabled, and do not change the driver control panel. The real VRR income still needs to be verified by the corresponding monitor.
- **#43 English professional interface**: The description at the bottom of the parameter bar on the right is completely wrapped, the bottom bar is increased according to the content, the upper list is scrollable, and the reset button remains visible; narrow/wide window and OBS software interface verification are added.
- **RTX2060 waiting sample related fixes**: NVOF initialization resource registration completes the input/output fence and partial failure rollback synchronization; frame-by-frame fence is not occupied, and frame-by-frame CPU wait is not added. NR initialization/execution failure clearly displays the failure reason and does not "wait for samples" indefinitely or continue the old time consumption. 2060 User field recovery still requires feedback, and cannot be solved by asserting that the only root cause is 5070.
- Unified new entry English/Japanese/Traditional Chinese prompts, maintaining the existing default GPU priority, real timestamp, queue upper limit and other frame generation links.

## Verification, component identity and source code

- 52 build targets passed, 17 regression processes such as model settings/migration/presets/session/export snapshots passed; 77 Qt Quick items passed, 2424 translations were missing/placeholder errors were 0.
- Real GTA4K/1080NR covers A/B/original/two layers, list/node, style 2 intensity 5 automatic control, XeSS2X/DLSS2X; restart, save and restore. Warm-up, 50 recency cache switches, and 90-frame automatic size pooling are consistent with the reconstructed reference frame-by-frame SHA.
- Two independent export workers, A/B, each completed native 4K/30fps/6 frames and independently decoded and reviewed; 1080i soft/hardware decoding final and seek passed. After decompressing the two final ZIPs, the D3D12/OBS software interface passed a total of four 4K basic playbacks. Launching the AMD package on NVIDIA does not mean AMD enhanced real card acceptance.
- New SF original 310.9.16.0, 276162560bytes, **NotSigned/community experimental**, SHA256 `CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED`. The user file completely matches the original RAR extracted file of the author compat-fp16-310.9.16-cuda13.4.3; the identity of the NVIDIA original version is retained. The runtime audit list does not lock users into replacing DLLs themselves.
- NV's long-term memory growth is not claimed to be cured by this model change; 20/30/40, AMD/Intel real cards, real VRR, cross-screen/physical projection and optical delay are verified according to their respective evidence.
- [Complete corresponding source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.0.9-sources), [Instructions for building and running components](BUILD_2.0.9.md), [All submissions/product path index](RELEASE_2.0.9_CHANGE_INDEX.md), [NR actual measurement record](../reports/NR_SF_310916_REPORT_2026-10-17.md), [PR44 acceptance](../reports/PR44_HDR_DISPLAY_REPORT_2026-10-16.md). 

| publish file | SHA256 |
| --- | --- |
| NVIDIA ZIP | `6618461d722428aff65e8eee1847cd673aaa02d6c00beab87b7e661b97e0f843` |
| AMD ZIP | `e9224fb7f546253e351d2262168a8cedd3c80319f68379392699ecb439c6cc83` |

## English

**Veyra2.0.9 focuses on SF310.9.16 NR and combines completed HDR, subtitle, game-input and playback compatibility fixes since2.0.8.** The two delivered ZIPs are promoted unchanged under release filenames; internal2.0.9-test labels/manifests remain, PE2.0.9.0.

- **NR:** RTX20–50 defaults to the community-compatible SF runtime. Use performance model defaults on(B); off selects embedded legacyA. NVIDIA original remains available with this option disabled; AMD components/models are unchanged. Lecram/oldSF-v2 are removed, legacy choices migrate, and per-layer presets/List/Node sessions/export preserve models. Active changes rebuild NR; inactive edits do not interrupt playback. Existing strength5/picture controls remain.
- **Measured example:** RTX5070/616.56, GTA4K input, internal1080NR, sameEXE/settings/content and old/new/new/old runs: oldSF-v2 5.87296→newB3.20118ms, −45.49% NR GPU time; enhancement GPU chain7.1681→4.4958ms. Native4K supplemental NR21.29→11.79ms. Models can differ visually; these are not universal equal-quality FPS or optical-latency claims. RTX20/30/40 need actual hardware feedback.
- **HDR(PR44, georgeg911):** five cards, quick and content/environment presets, linked simple/precise controls, per-title/display memory and metadata recommendations, nativeHDR10/scRGB/RTXVideoHDR compatibility. Sparse20-byte counters at most4Hz only while visible; no playback pixel readbacks or extra submissions. Fix stale/black/unknown/custom status, premature or missing saves and false success; retain existing UI cadence.
- **Subtitles:** replace the shared64MiB compressed-bitmap budget that truncated late multi-trackPGS with a4GiB on-demand RAM ceiling and64-bit validation. This does not allocate4GiB upfront or consume that amount of VRAM. A five-track75MiB real decoder fixture verified the regression; PGS/SUP/VobSub/DVB/text/cancellation remain tested.
- **Game input:** align enhanced capture to actual window/monitor bounds with DPI rounding; windowed games retain original placement, borderless fullscreen fills the display. Configure adjustment and exit-passthrough hotkeys in Settings(defaultHome/Ctrl+Alt+Home), with conflict/persistence/reset support, an independent hook pump, paired/repeat handling and safe re-entry focus timing. Exclusive/anti-cheat/elevated games and mixed-DPI setups still require testing.
- **Playback fixes:** Ctrl+U/directHTTP/HTTPS/RTSP input with bounded cancellable network operations, genuine timestamps and privacy-aware history; saved automatic deinterlacing(softwarebwdif/GPU, final fields/seek preserved); G-SYNC Compatible eligibility separated from real driver activity; wrapped English Professional footer. Fix cached-FFmpeg-header precedence silently disabling deinterlacing, deploy its independentLGPLmodule and corresponding sources while retaining original patchedFFmpeg binaries.
- **NR initialization:** synchronize NVOF initialization registration/partial failure cleanup relevant to RTX2060 waiting-for-samples reports, without adding per-frame waits; show failures instead of indefinite waiting. The affected2060 still needs field feedback.
- **Validation:**52 targets,17 regression processes,77 QtQuick tests and complete2424-entry translations; realA/B/original/multi-layer/List/Node/XeSS/DLSS playback, separate4K model exports, persistence/cache/pool/interlace checks and four extracted-ZIP startups. SF DLL is NotSigned/community experimental; it matches the author's archive. Other hardware, long-run NVIDIA VRAM growth, physicalVRR and optical latency are not declared fixed or universally validated.

Use the download/source links above and the knowledge base. Existing community and sponsorship links are retained below.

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
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.0.7/docs/images/2.0.7/community-group.png" alt="Veyra Communication Group 6" width="220">
</p>

Left: WeChat sponsorship (voluntary, does not affect functionality); right: communication group. The group code is marked in the picture and is valid before **2026-10-19**. Please check the warehouse for updates when it expires.

Left: optional donation; right: community group. QR valid before 2026-10-19.

[Veyra Software Knowledge Base / Knowledge base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home): A collection of usage documents for four group chats, covering software and capture card FAQs.
