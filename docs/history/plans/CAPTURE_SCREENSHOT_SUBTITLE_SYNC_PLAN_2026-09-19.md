# capture, HDR screenshots, subtitles and anti-tear repair solutions

Date: 2026-09-19. Already in `codex/capture-ui-sync-20260919` Implement and complete the targeted build and regression of this machine; the repairs have been archived in `7761f34`. The user confirms that AVerMedia equipment does not have logs. This round of construction does not rely on supplementing logs. The actual card and physical display acceptance is not completed, and the result is `docs/CAPTURE_UI_SYNC_ACCEPTANCE_2026-09-19.md` Subject to this, the original design and acceptance objectives will be retained below.

## 1. GC551 has no audio

Current status: CaptureCardSource.cpp supports video filter embedded audio pins and independent audio devices, and is compatible with audio pins without capture category. If the embedded pin cannot be found, it will stop invalid retries and prompt to select an independent device; there is no evidence to prove whether this failure occurs specifically in enumeration, connection, PCM/bit stream negotiation, or output after receiving data.

Scenario: Logging video/audio device stable path, Container ID, pin media type, connection HRESULT, actual WAVEFORMAT, number of audio callbacks/bytes and output underrun. Automatically recommend the audio endpoint of the same card based on device association, leaving manual selection; you cannot bind another card or microphone just because the brand is the same. Clearly distinguish between no audio pin, no compatible format, successful connection but no data, data received but not played. Supplement the PCM/bit stream type based on actual negotiation and use the existing decoding path without first setting the proprietary switches of other AVerMedia models.

Acceptance: The same parameters of GC551 HDMI PCM are compared with OBS sequence, cold start/reconnection/audio and video running simultaneously are 60 seconds each; there is no serial selection when there are multiple audio devices. If the user input is Dolby, the PCM pass cannot be used instead of the bit stream.

## 2. 573 RGB 60fps only 57fps

Current status: Manual frame rate is negotiated through AvgTimePerFrame, and the log clearly states softwareLimiter=0. callbackFps is the cumulative average from first frame to the latest frame, not the current rolling window; processing/rendering FPS is different from capture callback FPS. The interface 57 cannot be used to directly determine that the device has only 57, nor can the OBS output 60 prove 60 frames from different sources.

Solution: Simultaneously record request/connection media type and exact fractional frame rate, callback rolling FPS, source PTS interval, processing/rendering FPS, mailbox coverage, callback time consumption, lock wait, and buffer negotiation actual values. Sequentially compare all off, NR, VideoHDR and combination, 60 seconds each. First use the actual number of callbacks to determine which segment has fewer frames: callback 60, processing 57, check RGB upload/GPU and owner blocking; callback 57, check DirectShow graph, pin, buffering and callback reactivation; if the cumulative reading is low, modify the statistical display. Keep the latest mailbox, do not pretend to be 60 by extending the queue or repeating frames; keep the user selection of RGB.

Acceptance: Confirm that RGB24/32, resolution, 59.94 or 60, device buffering and OBS settings are consistent. Use source serial number/PTS and wall clock reporting, do not force 59.94 to be displayed as dropped frames. The root cause is not declared before the real card log is missing.

## 3. NR + RTX Video HDR screenshot failed

Current situation: EngineController.cpp enters saveHdrScreenshot according to graph.hdrOutput; ImageExportSink.cpp accepts FP16 scRGB or RGB10 PQ, writes JPEG XR and then re-decodes it and requires FP16 to be the same bit by bit. A large number of failed exits directly return false, and the general prompt cannot identify the resource format, GPU readback, WIC encoding or readback verification failure. Whether the bit-level comparison mistakenly rejects this output remains to be verified.

Solution: Record HRESULT, format, size, source frame identity, output path and necessary numerical summary for each failure stage. Run four combinations of the same material (all off/NR only/HDR only/NR+HDR), including paused screenshots and continuous screenshots; check the output texture color contract, fence/resource validity period and FP16 non-limited value. Fix resource or coding issues as evidenced; do not silently turn off any effect. Production screenshots retain the write success/integrity check, and move the comprehensive pixel-by-pixel comparison to testing; the HDR output is still HDR, and the SDR compatible preview should be independently clear if added, and do not pretend to be HDR with 8-bit PNG.

Acceptance: The four combinations can be saved and reopened, the size is correct, HDR highlights are retained, and there are no blanks or damage; existing files are not overwritten; the playback is retained and specific reasons are given for failure. scRGB/PQ and SDR monitor previews are verified separately.

## 4. Volume interaction

Need to add new processing: up and down arrow keys and scroll wheel to adjust the volume. The current professional mode screen wheel is used for zooming and must be retained.

Solution: The up and down keys are adjusted by 5 percentage points in the playback shortcut key context, and long press is supported; text input, pop-up windows, and slider/list operations do not grab keys. The normal mode screen scroll wheel and the volume control wheel adjust the volume. The professional mode screen continues to zoom by default and provides options for the use of the scroll wheel. Reuse engine.setVolume with existing persistence, clarify the adjustment behavior when muting, accumulate high-precision scroll wheel delta, and display short-term volume OSD.

## 5. Continuous adjustment and incomplete display of subtitles

Confirmed: AppShell::subtitleMenu executes a single action only after calling popupSelector and returns. Each click on the font size/offset/position must close the menu. SubtitleOverlay.cpp is formatted in a height*2 area. Non-positioned subtitles are stacked from bottom to top. There is no total height adaptation. Multi-line/bilingual subtitles can go beyond the viewport.

Solution: Track selection retains the selector; change the style/time to permanent to close the panel, use sliders/numeric input/steppers for font size, offset, and position, updates take effect immediately, focus is stable, and the panel is not rebuilt. Text subtitles default to two lines per track, with the option of automatic or custom lines. Line breaks are measured according to the actual font, and all text is retained. If the space exceeds the limit, the font size will be reduced appropriately and limited to the bottom safe area; the third line cannot be cut off as a repair. Bilinguals are jointly assigned heights by both tracks. When extremely long text cannot meet the requirements of fixed font size/fixed two lines/no loss of content at the same time, priority is given to complete display and clear number of lines as the layout goal. ASS positioning/multi-role and graphic subtitles retain the original format and can be individually scaled/safely adapted without being forced into two lines. Set up persistence and migrate old configuration together.

Acceptance: 20 consecutive adjustments without closing the panel or grabbing focus; long Chinese and English, manual line wrapping, bilingual, positioning ASS, PGS, small window/full screen/high DPI without cutting text or blocking the control bar.

## 6. Frame synchronization and tearing

Confirmed: PresentationSettings default display=Tearing; low queuing/Reflex mainly controls the queue, not anti-tearing. PresentSink::present Present(1,0) only if vsync is true, otherwise DXGI_PRESENT_ALLOW_TEARING is allowed. configurePacing forces vsync=false in the XeSS/FSR branch, and VideoPresenter also has the ability to fallback on the provider path. Therefore, "turning on frame synchronization will eliminate tearing" is not true in the current implementation.

Solution: Independently display the frame rhythm mode and display synchronization strategy (allow tearing/vertical synchronization/auto), and explain the requested value and the actual effective value. Anti-tearing must be implemented in the final Present, vertical synchronization prohibits tearing flag; leave it completely closed. No frame generation/DLSS first verifies DXGI parameters and a rhythm higher than the refresh rate; XeSS/FSR checks the SDK's support for synchronization intervals/flags and the final agent rendering behavior before accessing. You cannot just change the outer Boolean value and pretend it takes effect, nor can you stack two waiters. VSync is explicitly used when VRR is unknown in automatic mode, and G-SYNC is not claimed to be recognized. Synchronization may increase waiting and reporting costs; it is not promised that any magnification can be displayed with a fixed refresh rate screen.

Acceptance: Each backend is closed/2X/4X, window/full screen, refresh rate up and down, VRR switch, check the final Present parameters and actual display events; tearing is observed with motion test charts and external screens. Ordinary software screenshots are not enough to prove that there is no tearing. At the same time, the output rhythm, queuing time and delay control are retained, and the software delay does not appear as a delay to the eyes.

## Construction sequence and delivery

1. HDR screenshot failure positioning and repair, subtitle continuous adjustment/layout, and volume interaction.
2. GC551/573 diagnosis and corresponding capture repair requires actual card evidence acceptance.
3. Display synchronization and frame rhythm are separated, with true anti-tear support and delayed regression from each provider.

When executing, the archive and construction status are updated first to protect existing XeSS and other changes; the source code/documentation is in the warehouse, and the build/test/log is unified into the corresponding directory of E:/项目/Veyra. A single targeted test shall not exceed 300 seconds. This round of release is currently not authorized; the report is divided into items that have been reproduced, code evidence, and those waiting for actual card verification.
