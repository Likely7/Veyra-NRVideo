# Capture, screenshots, subtitles and display synchronization repair records

Date: 2026-09-19. Branch:`codex/capture-ui-sync-20260919`; Pre-archive `7761f34`. 

## restoration and evidence

- Audio: PCM and compressed audio callbacks were rejecting valid data due to GetTime failure. Now when the timestamp is missing, the number of samples is used for continuous timing, breakpoints are re-anchored, and real timestamps are used first. The six clock contract checks passed and the WASAPI jitter input test passed.
- Audio: Confirmed Dolby/DTS decoding and pass-through misuse using NativeSink which only accepts PCM. A new independent compressed audio sink is added, which must be reconnected to maintain codec/media type changes. The compressed package does not apply to PCM alignment restrictions. Regressions include no WAVEFORMAT, no timestamp, odd byte packets, empty packet rejection, codec change rejection, unknown type rejection and original PCM/video contract, exit 0.
- Audio: Supplementary reading of IAMStreamConfig::GetFormat when discovering pins and selecting formats is compatible with drivers whose enumeration fails but the current format is available. There are no microphones randomly bound according to brands, and there is no private switch set for GC551 for GC553. This driver compatible branch has passed compilation and code inspection, and there is no evidence of corresponding actual card.
- capture: callbackFps is changed to a window of nearly two seconds, stopping until the frame returns to zero after one second; the cumulative average since startup is no longer used to represent the current input. Record the time and number of bytes from callback to lock acquisition and copy completion, and retain device negotiation and mailbox drop diagnosis. There is no software duplication of frames rounded up to 60, nor expansion of the queue. **Can't yet conclude that the GC573's 57fps is a readout issue or a real frame drop that has been fixed. **
- HDR screenshot: Add source format, size and HRESULT of each stage; continue FP16 scRGB JPEG XR lossless encoding, decoding integrity check and atomic drop, without overwriting existing files. The production path removes the bit-by-bit identical comparison gate, and independent testing retains pixel comparison. Real video NR+HDR direct processing screenshots passed; each of the four real engine combinations played/paused twice, and a total of eight screenshots were saved and reopened and passed. The engine combination test on the native SDR display uses SDR output and cannot be passed off as HDR display acceptance. The user's original error has not been reproduced on this machine, and it cannot be concluded that its root cause has been located.
- Subtitles: The track still uses the selection menu; the style/delay uses the permanent window, and the font size, bottom distance, delay, target number of lines, font, stroke, and background can be continuously adjusted. The default target is two lines, 0 is automatic, 1–8 custom; scale the layout after fully measuring the text, and do not discard the third line to achieve two lines. Prefer format v7, v6 migration defaults to two lines. Passed 20 consecutive edit, invalid input, out-of-focus recovery, delay, reopen, close, and host destruction tests. Supplementary cross-DPI adjustments and initial workspace positioning; complex ASS/bilingual/PGS/multi-DPI visual matrices have not yet been fully accepted.
- Volume: up and down keys 5% each time, supports repetition; normal mode video area and volume bar wheel to adjust volume, high-precision wheel accumulation; adjust to unmute. Text boxes, lists, other sliders, and pop-up windows do not grab keys. The Pro Mode video wheel continues to zoom. The volume bar refreshes with the engine value. The independent OSD or wheel usage settings of the original solution are not added. This wheel is based on the quick adjustment required by the user.
- Display sync: Distinguish between frame rhythm and display sync. XeSS retains SDK scheduling and only passes the selected VSync to the agent swapchain without superimposing external waits; when it is completely closed, both VSync and application waits are turned off. VSync for DLSS/plain DXGI no longer relies on the Max Queuing API to succeed. Record actual Present interval/flags/HRESULT, timing does not include new log overhead. Auto mode clearly shows that VRR is unknown; FSR still clearly shows that sync is not supported.

## Actual operation

Build entry:`scripts/build-isolated.ps1 -Root. -BuildDirectory E:/项目/Veyra/build/slider-reset-20260919 -DependencyCache E:/项目/Veyra/build/frame-pacing-20260918/CMakeCache.txt -TempDirectory E:/项目/Veyra/tmp/capture-ui-sync-20260919 -DisplayVersion 1.4.2 -Targets...`. 

Uniform use of tests `scripts/run-short-test.ps1`, each time not exceeding 240 seconds, the GPU use cases are executed sequentially. Log directory `E:/项目/Veyra/logs/capture-ui-sync-20260919/`, evidence directory `E:/项目/Veyra/tests/capture-ui-sync-20260919/`. 

| use case | actual results/log prefix |
| --- | --- |
| PCM/compressed audio/video sink contract | exit 0, capture-color-final |
| Audio jitter input | Exit 0, audio-jitter |
| UI Preference Migration and Clock Contract | Exit 0, ui-contract-final |
| Continuous adjustment of subtitle panel | Exit 0, subtitle-panel-final |
| NR+HDR real video image direct screenshot | Exit 0, hdr-real |
| Engine screenshot four combinations × play/pause | Exit 0, screenshots-final |
| HDR highlight, wide color gamut independent pixel comparison | Exit 0, hdr-integrity |
| XeSS 4X+VSync, 6 seconds | Exit 0, xess4-vsync; Present sync=1 flags=0 |
| XeSS 2X+ completely shuts down, 6 seconds | exit 0, xess2-off |
| DLSS 4X+VSync and life cycle | Exit 0, dlss4-vsync-lifecycle |

test material `E:/项目/Veyra/tests/1.4.2beta/visible-scene.mp4`. The Pacing parameters are material, evidence directory, mode, display strategy, magnification, seconds, and scene in order; the above three use cases are respectively `0 1 4 6 xess`, `-1 1 2 6 xess`, `0 1 4 6 lifecycle`. 

Process failures are kept faithfully: the first UI compilation had an std::max type inconsistency, which passed after correction; one build specified non-existent veyra_capture_source_tests and used the actual target instead; the screenshot matrix incorrectly assumed that SDR displays also generate JXR for the first time, and the eight items after the correction test expected to be the actual output contract passed. This is not a reproduction of the original user HDR bug.

## Upstream checks and restrictions

Check OBS `obsproject/libdshowcapture` fixed commit `c13d4b7b0c66979396ba0a9060c9aafc15bb7b22`, local read-only reference `E:/项目/Veyra/deps/libdshowcapture-audit-20260919`. The point is `source/device.cpp` GetTime/SetupAudioCapture/GetFormat. The implementation code is not copied, and the runtime library is not introduced.

This unit does not enumerate to GC551/GC573/VC-007PRO. It cannot be claimed that the silence and frame drops of the two AVerMedia cards have been solved through actual testing; subsequent actual cards need to compare the request/connection frame rate, actual callback, copy time, processing FPS, mailbox discarding and audio negotiation HRESULT. Different graphics cards and drivers, HDR monitors, VRR, physical screen tearing and eye latency still require independent acceptance. Ordinary software screenshots cannot prove that there is no tearing.

There is no packaging, pushing or publishing this round; the build process is at `E:/项目/Veyra/build/slider-reset-20260919/veyra.exe`. No new SDKs, models or runtime libraries have been added to source code Git.
