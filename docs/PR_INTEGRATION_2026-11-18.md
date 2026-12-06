# Compatible integration and verification of eight PRs

User requests #140, #136, #133, #127, #115, #99, #96, #75 should be integrated and GitHub main should be updated. This round is still the 2.1.9 mainline development version and does not replace the existing Release download package. Fixed input and authorization see [Plan](PR_INTEGRATION_PLAN_2026-11-18.md). 

## final function

| PR | Incorporate content and adapt |
|---|---|
| #140 | Xbox corrupted/hidden corrupted frame rejection, waiting for keyframe recovery; optional software decoding; fixed scaling lines when output size changes. Ordinary videos and other sources do not automatically switch to software decoding. |
| #136 | Bilibili browsing, search, collection/history, sharing, image quality/encoding, login, comment/interaction, subtitles/barrage; browser extension, HTTP and veyra protocol bridge; Dolby Vision P5/P7 RPU, EL pairing/synthesis and dynamic brightness following; automatic frame generation magnification turned off by default. |
| #133 | Four Chiaki upstream feedback history repairs, key combination/touch history encoding; compiled in an independent stage, without overwriting existing dependencies. |
| #127 | UVC HDR detection and color contracts for Elgato 4K X; other devices, manual format/color selection, and MK2 exceptions reserved. |
| #115 | Korean language, fonts, formatting status and long copy layout; complete this round of new content and virtual camera copy. |
| #99 | SDR video screenshots are forced to be opaque and retain RGB; transparent still images and HDR JXR are not uniformly erased. |
| #96 | Standalone Linux OBS filters: 3D LUT, Exposure/Contrast/Saturation, FXAA, Sharpen. It is not a Windows full player port, and Windows does not introduce libobs dependency. |
| #75 | 0–300% PCM volume, smooth gain, and peak limiting; current split audio panels, shortcut keys, node controls, theater strips, and configuration saves all aligned. |

Seven PRs retain the original head as a merged ancestor. #136 The original history carries DLL/LIB, and according to the project source code/binary isolation rules, pure source code import of the author and fixed source is retained, and its original head or compiled dependencies are not merged into the public history; the GitHub status of the original PR must be distinguished from this fact. Sources and licenses can be found in [Third Party Instructions](../THIRD_PARTY_NOTICES.md). 

## Additional corrections during integration

- New autoscale field only writes/reads in preset v22, fixes compatibility with old v16–21 presets; nested loads in node editor session v17 adopt the same cap. Preserve old files and extend side file policies.
- current main `volume` Setting priority, compatible with contributed versions `audioVolume`;Only restores buffs explicitly saved by the user, the new configuration remains at 100%. Recording/playback of PCM does not rely on the local monitor switch.
- Removed duplicate nesting of old inline display panels; new HDR/Dolby controls placed back into shared display panels, fixed HDR viewing state, and preserved collapse. Keep the GPU default high and the VFG auto-regulation default off.
- The repeated seek suppression of the dragging progress bar only acts on the same drag, preventing the subsequent drag to the same position from becoming unresponsive.
- Bilibili page parsing is moved out of the GUI thread; source switching and stopping invalidate expired parsing. Prevent blocking the GUI by overwriting in-progress tasks with new futures; list wait slots retain the latest requests.
- HTTP only listens to the loopback address, verifies the Host/extension origin, length and JSON/URL/cookie, and limits the connection, request body and time; it does not output cookies or signed URLs. Login information follows DPAPI. The protocol installation script verifies the actual EXE path and does not register or install extensions on behalf of the user.
- RPU parsing no longer writes the developer's D drive log frame by frame. FFmpeg is responsible for metadata allocation/alignment; fix the missing integer part of MMR constants and use libdovi built with matching source code.
- Linux LUT rejects empty files, duplicate sizes, non-finite numbers, illegal fields, missing/multiple data; bad LUT selection clears old effects; LUT uses texel centering; preserves premultiplied transparency; default effects are off.
- Bilibili's sidebar adapts to the width of the translation, and Korean long labels and login buttons no longer overflow. The five interface language missing and placeholder issues are all 0.

## This round of evidence

The directory is unified into `E:/项目/Veyra/{build,tests,logs,reports,tmp,deps}/codex-pr-integration-20261118`. Build concurrency 2, no more than 300 seconds per test process. Old failure records are retained, and the final pass result is specified as a receipt as shown in the table below. The first failure will not be counted as a pass.

| examine | Result/Receipt |
|---|---|
| Windows full product and related test targets | The build is successful; build/app, build-* receipt under logs. Keep patched FFmpeg. |
| Presets/Old Format/New Auto Scale/Node Editor | 634 PASS, 0 FAIL; PRESET-TEST.json / preset-final.log.  |
| QtQuick real controls, dragging and layout | 220 passed, 0 failed, 0 skipped; quick-final.txt. |
| five languages | UiLanguageTests 0 failed; extract.py --check all languages missing 0, placeholder issues 0. |
| PCM gain and real bridge save/restart | AudioGainTests passed; volume-final.log 16 checked, 0 failed. In the first stage, the Qt offscreen/test component is missing and causes a stagnation. It will be passed after it is completed; it is not silently skipped. |
| Audio DSP/replay | AudioWaveform 51/0, ReplayBuffer 37/0; AUDIO-TRANSPORT.json / TESTS.json.  |
| Restoration Contracts and Dolby Math | RepairContract 370/0; Live scheduling/effects chain passed. |
| Actual libdovi/FFmpeg ABI | Six sets of upstream P5/P8/FEL/MEL/integer coefficient RPU, 256/0; DOVI-TEST.json. |
| HTTP | 20/0, including segmented requests, cross-domain/Host, repeat length, over-length, non-HTTP, Cookie injection, etc.; PlaybackServerTests. |
| screenshot/capture color/compression decoding | All passed; screenshot GPU debug error-free, true H.264 soft/hardware decoding, resize, recovery/PTS and old frame lifecycle passed. |
| PS5 feedback | patched stage accurate verification; two native sender/upstream regression programs passed; 8 historical packets of actual Takion encryption and loopback UDP passed. Host not connected. |
| camera | GPU 523/0, debugErrors=0; 73 items each for 32/64-bit transmission; actual short test of 4X→60/120 FPS has 0 repetitions and 0 reverse order; APP-CADENCE.json. |
| Product linkage | Camera + recording + playback are enabled at the same time; when the monitoring is muted and the gain is 300%, the two recordings are 267/296 frames respectively, AAC RMS 0.08822/0.08821, both are non-muted; PARALLEL-AUDIO.json. |
| Browser/interface | After the HTTP handover, the stop/film change and GUI heartbeat are normal; the actual Bilibili recommendation list and Korean display settings screenshots are manually viewed, and the sidebar/folding is normal. Use private configuration and fake test cookies. |
| Linux | [Final Commit Ubuntu 24.04 CI](https://github.com/Likely7/Veyra-NRVideo/actions/runs/44288445800) Compiled libobs module, 14 LUT inputs checked and installed layout passed. |
| Packaging entrance | New open source DLLs are packaged with MIT LICENSE following the built prefix; PACKAGING-TEST.json verifies that duplicates and missing build runtime rejects. No new Release is made/uploaded. |

The initial round of Quick failure to locate shared control layouts, duplicate display panels, and cross-drag seek states has been fixed; the logs of offscreen and real Windows controls are retained. The black video area in the new screenshot is proof that the Qt grab does not contain a native D3D child window, not the camera or recording black screen; the latter was verified with actual output files/consumers.

## boundary

Bilibili membership, scan code login and interactive writing operations have not been tested using real accounts; comments/likes/coins have not been sent on behalf of users. There is no field acceptance of Elgato 4K P7 EL synthesis remains experimental, and missing/failed EL will be rolled back to the base layer according to the existing contract; this round of RPU/mathematical verification is not equal to the image quality acceptance of the complete dual-layer library. New verification for Linux is compilation, parser and installation layout, contributor history RTX3090 image measurements separately credited. The virtual camera still only contains SDR video, and the sound needs to be captured separately by the live broadcast software; the system camera registration, driver or user configuration has not been changed.

Release ZIP, history tags, BGM distribution rules, paused research branches, and dirty work trees remain preserved. The actual remote submission and original PR status of the merge are subject to remote verification of WORKLOG and external FINAL.json.

## Remote merge results

Integration [PR #146](https://github.com/Likely7/Veyra-NRVideo/pull/146) Merged into main on 2026-11-18, merged and submitted `bd35431a6fe42ff4757fba4dec887e72a066e545`. Final commit 5d9a2aee's [Windows CI](https://github.com/Likely7/Veyra-NRVideo/actions/runs/44288445771) Both times with Linux CI were successful. #140/#133/#127/#115/#99/#96/#75 has been verified as merged; #136 has been closed as adopted. Keep the original text and explain the correspondence between the pure source code import and #146. The merged flag is false and does not pretend to be merged with the original head.

The local only main working tree has been fast-forwarded to the above merge commit. QA's 32/64-bit temporary HKCU camera registration has been removed (only the registration pointing to the QA directory of this task has been deleted), system-level components and user configurations have not been changed; private probes have been removed, and a single reusable stage remains in the tests directory. Subsequent main builds use a separate output directory, and the build script refuses to reuse the CMake cache of other source-roots.

Duplicate CI after main merge has timed out twice in the dependency download phase, and the actual runner's mirror+file indirect source has been adapted; [Final main CI](https://github.com/Likely7/Veyra-NRVideo/actions/runs/44351556868) All steps successful. During this period, the mistaken writing of the test list has been atomically restored from the original release ZIP, and the 1695 files in the official NVIDIA directory are consistent SHA by SHA, and the ZIP has not changed; the test writing function has been repaired and the hard link fixture regression has been completed. Complete failure and recovery receipts are retained in the report directory for this round.
