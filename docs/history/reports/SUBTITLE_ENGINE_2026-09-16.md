# 2026-09-16 Subtitle system redone (multi-format/embedded track/bilingual/style/delay/auto-alignment)

User instruction: "Add all the subtitle functions you listed...fix the subtitles first, and leave the others alone." This round only changes related to subtitles
The code does not touch the 4K HEVC decoding path, playback/export link and other functions.

## 1. Delivery content

### 1.1 Engine (`include/veyra/engine/Subtitles.h`, `src/engine/Subtitles.cpp`)

- **Plug-in format**: SRT (original), **ASS/SSA**, **WebVTT**; by extension + content sniffing, UTF-8(BOM)/
  UTF-16LE, 16MB limit.
- **ASS/SSA parsing**:`[Script Info]` PlayResX/Y (for `\pos` conversion),`[V4+ Styles]`/
  `[V4 Styles]`(Font, font size, Primary/Outline/Back color **BGR→ARGB** (00 in ASS means opaque),
  Bold italic, stroke, shadow, alignment, margin),`[Events]`(time, style index,`\N`/`\n` line feed,
  `{\...}` cover block peeling,`\an` and `\pos` extract). Comment line (`Comment:`)jump over.
- **Embedded subtitle track** (Matroska/MP4...):`loadEmbeddedSubtitleTracks()` Track-by-track decoding with FFmpeg
  (subrip/ass/ssa/mov_text/webvtt). 2026-10-04 Fixed old record: FFmpeg `AVSubtitleRect.ass`
  yes `ReadOrder,Layer,Style,Name,ML,MR,MV,Effect,Text`, fixed eight header delimiters; the old implementation
  The body comma continuation is used as the header delimiter, and the comma truncation/multiline loss of Issue #18 does exist. Now just peel off
  The eight-field header of ASS rectangle, plain text does not strip the header, and the text commas and line breaks are retained. five truths
  30 author cues of external/embedded SRT/ASS/VTT tracks passed word-for-word and time comparison, three lines of overlay
  Raster/actual player subtitles pass; see PLAYBACK_SMOOTHNESS_PLAN_2026-10-04.md for proof.
  Graphical subtitles (PGS/DVB) This build **without decoder**: tracks are still listed and marked "Not Supported" and do not disappear silently.
- **Index lookup**:`rebuildIndex()` Create an array sorted by start time,`cuesAt()` Two points + retrace,
  Replaces the original "linear scan of all cues per frame" (long subtitle files no longer burn CPU in vain); multiple cues at the same time
  (ASS common) will be returned together.
- **Automatic Alignment (Experimental)**:`alignSubtitleToAudio()` Decode audio track (8kHz mono, up to 30 minutes) →
  20ms grid RMS envelope (with carry across frames, no time axis drift) → relative threshold (20% of peak 90th percentile) obtained
  "Vocal Activity" → Do a ±30 second cross-correlation with subtitle activity, **global F1 denominator + at least 50% overlap threshold**, avoid
  False positives of "pushing the subtitles out of the analysis range and relying on only a few matches to get high scores".

### 1.2 Rendering (`apps/veyra/ui/SubtitleOverlay.h/.cpp`)

Rewritten to styled multi-line rendering: font/size/color/stroke(width/color)/shadow/background-bar/alignment (numpad 1-9)/
margin/`\pos` Positioning; main subtitles at the bottom, subtitles at the top (bilingual); cached by content signature, only when content or size changes
Redraw. Fixed a hidden danger in the old implementation: function-level static GDI+ objects would be `GdiplusShutdown` Destruction afterwards
(This round of actual testing triggered a 0xC0000005 exit crash).

### 1.3 Player wiring (`apps/veyra/ui/AppShell.cpp` wait)

- When opening a file: first find the file with the same name in the same directory `.srt/.ass/.ssa/.vtt` Automatically load and then enumerate embedded tracks;
  The main subtitles give priority to the Chinese track, followed by the first available track; the "sub-subtitles" switch will select another track after remembering it.
- Subtitle menu (subtitle button) partition: switch, load plug-in, rescan embedded, **main subtitle track list**,
  **Subtitle list**, **Delay -1s/-50ms/Reset to zero/+50ms/+1s**, **Automatic alignment**,
  **Font size ±**, **Stroke switch**, **Background bar switch**, **Move position up/down**, **Font switch** (Arial/Helvetica/Arial/Segoe UI).
- shortcut key:`B` subtitle switch,`Z`/`X` Delay ∓50ms (`Shift` is ∓1 second),`T` Loop the main subtitle track,
  `Y` Loop the subtitle track.
- Prefer persistence:`ui-preferences` Upgraded to v3 (stroke/background bar/bilingual switch/margin/font index), old v1/v2
  The file is still readable.
- Debug/script switch (also the verification method for this round):`--subtitle-primary N`, `--subtitle-secondary N`, 
  `--subtitle-offset-ms N`, `--subtitle-font-size N`, `--subtitle-no-outline`, 
  `--subtitle-background`, `--subtitle-auto-align`. 

## 2. Verification evidence (native RTX 5070)

| scene | material | result |
| --- | --- | --- |
| MKV embedded SRT rail | `out/format-matrix/a16-subs.mkv` | `track codec=subrip cues=3` → screen text `Test the first/second/third line of subtitles`, exit 0, 457 frames |
| MKV embedded ASS track | Same as above | `codec=ass cues=2`, the covering block is stripped as `ASS subtitle test with style` |
| The plug-in ASS with the same name is automatically loaded. | `out/format-matrix/extauto.mp4` + `.ass` | `Plug-in · extauto.ass cues=2`; `\an8` Top alignment takes effect with multi-line text |
| bilingual | `a16`(Main SRT + Secondary ASS) | Same frame output `Second line of test subtitles \| Move positioning subtitles` |
| Delay shortcut key | `Z,Z,X,B` | `offsetMs=-50 → -100 → 0`, `B` Close subtitles; status bar echoes item by item |
| Auto-align (true value -3000ms) | `out/format-matrix/align-fixture.mp4` + SRT artificially shifted back 3 seconds | `shift=-3000ms score=0.949 ok=true` |

Regression: Fix contract test **180 items 0 failed** (added 10 items subtitle parsing/indexing), default round trip PASS,
UI contract PASS, delivery short test PASS `logs/delivery/48d9555716234d7ca3e1ad254c78c37c/result.json`. 

## 3. Not done (truthfully, including reasons)

- **OpenSubtitles online search/download**: API key required (and OpenSubtitles requires registered application + user level
  key), Internet behavior and privacy instructions. This is not possible without credentials, nor should you hardcode a third-party key - it's up to you to decide whether
  Apply for a key, which interface to use (OpenSubtitles / SubDL / Assrt), I will get the key and then connect.
- **libass-level ASS effects**:`\move`/`\t`/`\clip`/`\blur`/karaoke `\k`, vector drawing, etc. are not implemented;
  Currently it is a self-drawn "style class" ASS (font/color/stroke/shadow/alignment/margin/`\an`/`\pos`). Complete special effects need to be introduced
  libass (ISC, but with the freetype/fribidi/harfbuzz dependency chain and rendering to its bitmap output).
- **PGS/DVB graphics subtitles**: These two decoders are not compiled into native FFmpeg; to support them, you need to rebuild FFmpeg and do bitmap overlay.
- **Audio Track Selection** (Item 8 in the previous list): It belongs to the audio pipeline transformation and is not in the scope of "Subtitles". Press "Others Don't Move" this time
  Not done.
