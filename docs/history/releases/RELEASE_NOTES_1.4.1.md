# Veyra 1.4.1

Summary of fixes relative to public version 1.4.0. Release date: 2026-09-18.

## Focus: RTX 30/40 DLSS and continuous frame generation

- Fixed the issue of RTX 30/40 being unable to enable DLSS frame generation, incomplete capability recognition, and requesting high magnification but falling back to 2X. Supports up to 6X. Compatible initialization covers NGX initialization, capability query, Feature creation and release, and no longer only changes the interface magnification.
- Fix RTX 3060 stuck directly when opening frame generation: restore the real architecture to participate in network selection, rebuild compatible programs according to the upstream range, correct program length, compression segment and font resource processing. After the preview compatibility detection fails, the child process is terminated promptly to avoid abnormal cleanup from continuing to drag the player to death.
- Fix for "frame generation throttling" in DLSS 4X/6X after running normally for a while: Fixed stat starvation after soft reset, expired rendering costs, double counting of GPU waits and fixed backoff; frames can be regenerated after load resumes.
- DLSS enhancement and rendering use independent queues and resource handovers, and real-time capture limits enhancement batches in progress to avoid the backlog of old tasks and the expiration of generated frames before they are displayed. Keep real timestamps and don't cover up underspeed by slowing down the playback speed.
- Fixed GPU timing slot coverage for 6X batch array capacity, encoding descriptor capacity, and 4th/5th generated frame; actual ability to synchronize after switching magnification, pausing, dragging, and resuming during playback.
- RTX 50 continues to use the native path and does not install the RTX 30/40 compatibility patch. The NVIDIA DLL on disk is not modified.

Affected users have confirmed after this round of testing that "everything is usable after testing"; this is user feedback on actual cards, not coverage of all 30/40 models by development machines. Compatibility unlocking is still a community experimental function, please see the source, fixed submissions and changes `THIRD_PARTY_NOTICES.md`. 

## player

- MKV embedded subtitles can be selected, and the main subtitles and subtitles can be set independently. They are enabled when selected. Multi-track subtitles are changed to a single background scan and progressive display, instead of repeatedly scanning the entire video for each subtitle.
- Added built-in audio track selection, you can switch between English, Spanish and other languages, and retain the playback position, pause state and volume; the selected audio track will also be used for export.
- Optimize large MKV opening and dragging: audio jumps are cropped after positioning using the video index, and repeated seek at the end of dragging is removed. The test file contains 32 subtitles and 17 audio tracks; the local hot cache first frame is about 367ms, and several jumps are about 31ms. Other machines and cold cache may be different.
- Fixed the issue where dragging during startup enhancement causes audio and video to wait for each other; when silent files are underspeed, the media clock is kept advanced and expired preview opportunities are evenly skipped according to the real time.
- Fixed the problem of NR, SR, NR running version and other settings being lost after closing the software; the adjusted parameters are still saved when the effect master switch is turned off.
- Prevent the system from automatically sleeping and screensaver when playing, and watch full screen without touching the mouse regularly; release the request when pausing, stopping and closing.
- Fixed the inconsistency in the agent swap chain buffer index when opening NR first and then XeSS. Resource barrier, drawing and rendering use the same buffer index.
- Integrates color grouping collapse, preset save row, bottom settings status and test launch script improvements since the 1.4.0 release.

## capture and audio

- Fixed the problem that when the audio output device fails briefly, the audio that is still input is not counted, and the stream is misjudged and the entire capture graph is restarted; stale audio is not accumulated during the output recovery period, and the real input interruption can still be restored.
- Fixed state switching for audio recovery and seek startup, and added regression checks for persistent underspeed, output interruption, and recovery.
- Merged AVerMedia audio switching fixes: Locate the video function using its real name in the device tree, wait for initialization and uninstallation as required by the component, try another USB function within the current connection, and keep the manufacturer component's own error log. The 5.1 pass-through of specific AVerMedia models still needs to be accepted on a unit-by-unit basis.

## Export

- Fixed matching NVENC 13.0 ABI, fixed the problem of only rolling back apiVersion but using another set of structure definitions; capability/version query is used for diagnosis, and the system encoder fallback and specific errors are retained when the actual call fails.
- Eliminates 120-frame qualification scans, strict CFR qualification gates, independent FG pre-detection, early interception of track queries/corruption flags, and reopens finished film frame-by-frame decoding checks after completion. Encoding, encapsulation, and file closing are completed directly to avoid additional waiting for the entire film to be re-inspected.
- The variable frame rate is encapsulated according to the real source frame time interval, and the encoding frame number and encapsulation timestamp are managed separately; missing or backward timestamps are automatically completed and recorded. All source frames are retained, and generated frames are distributed according to the intervals between adjacent source frames.
- Fixed 6X export resource capacity, frame pool callback release sequence, post-cancellation cleanup and worker error postback; export no longer silently changes to 2X or turns off frame generation.
- Export uses the currently requested effect and selected audio track, no longer waiting for the preview to successfully frame out first; HDR automatically switches to HEVC Main10 when H.264 is selected.
- If the actual encoding, encapsulation, or disk writing fails, an error will still be reported, and existing file protection will still be retained. Duplicate frames are only used for time slot completion and are not counted as DLSS generated frames.

## Validation and Boundaries

- The user confirmed that the latest test package is available; the development machine is RTX 5070 / 616.56. This unit was previously tested with real NR/FG, forced Ampere/Ada 2X to 6X lifecycle, real anomaly detection recovery, subtitles/tracks/settings, audio continuity, export and USB3 capture crash recovery. For the official version construction, short test delivery and decompression package evidence, please see [Release Record](RELEASE_1.4.1_EXECUTION.md). 
- Some composite patterns still suffer from content-dependent 6X interpolated position bias. High-resolution NR+SR+FG may exceed the single frame budget, and the low total GPU usage does not mean that the serial link will definitely reach the target frame rate; this time there is no commitment to 4K fully enhanced 360fps.
- The original 5090 NR→XeSS failure has not been reproduced on this machine. The identified buffer index problem has been corrected and the two enabling sequences have been verified; it cannot be concluded that all similar stucks have been covered.
- AMD/Intel export, all capture cards/audio devices and full-length playback are not accepted one by one; HDR MaxCLL/MaxFALL still uses the source and is not recalculated.
- The running components continue to use the original package, and the community NR components are retained. `HashMismatch` logo; does not imply NVIDIA, Intel or AMD certification. Attached is patched FFmpeg and Remote Play corresponding source code and third-party licenses.

## English

Veyra 1.4.1 focuses on RTX 30/40 DLSS frame generation up to 6X, RTX 3060 freezes on enabling FG, and sustained playback incorrectly remaining FG-limited. It corrects compatibility initialization and cleanup, 6X batch/timestamp capacity, GPU queue handoffs and overload recovery. RTX 50 retains its native path. Affected users confirmed successful testing; this does not establish coverage of every model and driver.

Other changes include selectable embedded dual subtitles and audio tracks, one background subtitle scan, faster large-MKV opening/seeking, saved NR/SR/runtime settings, playback sleep prevention, consistent NR/XeSS presentation, capture recovery without unnecessary video restarts, and AverMedia device naming/initialization fixes.

Export now uses a consistent NVENC ABI, preserves variable source timing and selected audio, supports recovery and accurate worker errors, and automatically chooses HEVC Main10 for HDR. Qualification gates and the final full-file decode pass are removed; real encoding/muxing/I/O failures still report errors. No source frames are discarded, and timing-fill repeats are not labeled as generated frames.

Community unlocks remain experimental. Content-dependent synthetic interpolation deviations and hardware-dependent performance limits remain documented. See the execution record for final build/package evidence and the runtime component list for unchanged binary identities.
