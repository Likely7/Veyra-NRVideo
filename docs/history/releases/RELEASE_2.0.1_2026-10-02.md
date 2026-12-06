# 2.0.1 (2026-10-02)

User requirements: Fix the 8K export failure, check Xbox again ("Other software can stream"), see if the video memory explosion is caught, fix it and release 2.0.1; README does not move; the Release text retains all the contents of 2.0.0 and adds this fix. 2.0.0 The content of the in-place update package that night is available here `docs/HOTFIX_2.0.0_2026-10-02.md`, 2.0.1 all included.

## Codex takeover review (current)

Current License Requirements Log 8/12 Video Memory and Log 11 Xbox will be fixed before release.`8f42fd5` The video memory changes only provide diagnostic/attribution prompts and do not resolve the growth; the Xbox null exception cannot prove that the host refuses to successfully negotiate. Xbox normal empty fields, incomplete response polling, numeric error codes and nullable ICE have been fixed, and universal UDP attribution has been removed; 80 protocols/real local WebRTC check passed, and the feedback host needs to be confirmed.

The negative number "released" in the original log of the video memory actually represents growth; the machine is also loaded `nvppex` is still stable, module loading is not enough to confirm cause and effect. Added emergency protection: after the setting is stable and full-screen growth continues, the window will be returned to the original source/enhancement. The current session is prohibited from full-screen again. Frame generation on/off fault injection has been verified, **not equal to fixing the root cause of allocation leaks**. The short test of 4K files and native 1440p60 capture has not been reproduced, and the user's 4K/225%/616.92 configuration of 5060 Ti has not yet been verified. For detailed evidence, source code isolation and product paths, see `FIELD_2.0.1_REPAIR_PLAN_2026-10-02.md`. The current candidates are the first to be selected, and the diagnosis is not released or passed off as a repair.

## Claude stage judgment (retain history, subject to takeover review)

| log | in conclusion |
|---|---|
| export-worker-8564 (RTX 4070 Ti SUPER, 8K 7680×3840, NR native, SF-v2) | GPU hang around frame 697, nvlddmkm 153/0x887A0006. The same machine playback log qml(10) also failed once at 8K + NR (internal 2560×1280). It's the same type as 4070S's "Community NR hangs randomly on Ada"; in 1.4.4 (another community version) this user hung at frame 2091 for the same movie. It is not an error in the export process itself |
| qml(10) after reset | same process `NGX Init_with_ProjectID` Return 0xBAD00001: NGX cannot start up again in the same process after device reset |
| qml(12) (RTX 5060 Ti, capture 4K60) | vram-watch caught: only increased when full screen (about 700 MiB/min, 32~128 MiB per piece), stopped when exiting full screen and did not fall back; rebuild the exchange chain 0 MiB, rebuild the processing chain −148~−225 MiB; third-party modules have `nvppex.dll`(NVIDIA App screen plug-in), no NvPresent64. Native 5070 (no nvppex in the process) full screen for two minutes, 0 growth, cannot be reproduced |
| xbox qml(9) (2.0.0 original package) | SDP response parsing throws an exception on the null field, and the real rejection reason is lost; the transmission, direction, channel, codec order of our offer and Greenlight are consistent, and the session parameters are the same. **Root cause not found**, you need to use the log of 2.0.1/updated 2.0.0 |

## change

- **Export cross-device reset and resume**:`VideoExportJob` When the GPU is reset, the whole segment will no longer fail: the dead device will not be drained, the received encoding packets and audio will be written and indexed, a legal segmented file will be obtained, and "from source time`ExportJobManager` After receiving, keep the segment and restart the export process with the same task number (up to 3 continuations, 4 segments); the last process uses `joinExportSegments` Copy and splice packet by packet (shift the timestamp according to the first frame source time of each segment, discard packets that do not advance at the seam, and require the track to be consistent with the video parameter set, otherwise keep each segment and explain it), and delete the segment after success. Cancel will delete all segments. Shared memory version 6→7. test hook `VEYRA_TEST_EXPORT_REMOVE_DEVICE_AT=<frame>`(Only takes effect in the first process, call `ID3D12Device5::RemoveDevice`). 
- **Video Memory Explosion**: Detected `nvppex.dll` / `NvPresent64.dll` At this time, the watchdog no longer performs reconstruction (the field proves that it cannot be released and the screen will flicker), prompting the NVIDIA App to turn off RTX HDR/intelligent smooth motion/dynamic vividness for Veyra;`overlay-hooks` Log when nvppex is injected.
- **Xbox**: The log writes the complete offer/answer SDP (the offer does not include the candidate address), and with the revised empty field processing in the update package, the next log can see the host's rejection reason.
- Version 2.0.1 (the data directory is still `user-data-2.0.0`, the settings are not lost); the packaging script accepts 2.0.x, the release notes are taken according to versions, and the runtime lock follows 2.0.0 (the runtime remains unchanged).

## verify

| project | result |
|---|---|
| Continue: 12 s 1080p30 with audio track, NR on, device removed at frame 120 | The first section of 116 frames ends, continuing from 3.850 s, the second section of 243 frames; splicing 921 packets, 0 discarded; output 359 frames = source frame number, duration 11.967 s, no inter-frame holes, complete decoding 0 errors, continuous pictures before and after the seam; the interface queue displays "Success 1", indicating "The graphics card was reset once and divided into 2 Segment export and lossless splicing" |
| Export regression (not injected): queue/lifecycle/lifecycle-boundary/mp4/mkv | All PASS |
| queue-unit / qml-data / color-chain worker | PASS (the old candidate directory required by qml-easing has been deleted during cleanup and has not been run) |
| Memory explosion prompt | Compilation passed; this machine does not have nvppex, **prompt path is not triggered on the actual machine** |
| Xbox | Compilation passed, xbox single test 72/72; **not actual machine** |

## Still waiting for user

- 8K export: 4070 Ti SUPER users please reboot with 2.0.1; hangs will still occur, but should resume automatically. If an export hangs more than 4 times, it will fail and list the saved segments.
- Exploding video memory: 5060 Ti users please turn off RTX HDR / Intelligent Smooth Motion / Dynamic Vividness on Veyra in the NVIDIA App and try it in full screen to confirm whether it is what it is.
- Xbox: Please use 2.0.1 to connect to the concurrent log again (`xbox` There will be host reason and full SDP in the row).
