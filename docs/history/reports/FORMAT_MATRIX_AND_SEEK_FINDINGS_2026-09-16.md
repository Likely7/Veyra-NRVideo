# 2026-09-16 Format matrix test + MKV jump troubleshooting (test only, product code not changed)

User instructions: "Test the import and export of various video formats to ensure there are no problems, and the player fluency has been fixed in 1.3.0
It seems to only take effect in mp4, MKV jump takes half a minute... This round is only for import and export testing and troubleshooting, don't start
Take care of yourself and repair yourself."

**No product codes have been modified** in this round. The only new ones are test materials and driver scripts:
`out/format-matrix/`(material + `run-seek.ps1`) with this document. The build product remains unchanged
 (`out/build/audio-continuity-repair-20260915`, EXE SHA256 `DE306CB0…`). 

## 1. Import (play) matrix: 20/20 passed

Each item `--smoke-seconds 5`,determination `exit=0 && frames>0 && failed=false`: 

| material | container/encoding/audio | result |
| --- | --- | --- |
| a1 | MP4 / H.264 / AAC | 279 frames, lateness P95 1.06ms |
| a2 | MKV / H.264 / AAC | 279 frames |
| a3 | MP4 / HEVC / AAC | 281 frames |
| a4 | MKV / HEVC / AAC | 281 frames |
| a5 | MOV / H.264 / AAC | 280 frames |
| a6 | MOV / H.264 / **PCM** | 278 frames |
| a7 | AVI / MPEG-4 / MP3 | 279 frames (the log has one `send_packet failed -22` but continue playing) |
| a8 | WebM / VP9 / Opus | 280 frames |
| a9 | TS / H.264 / AAC | 280 frames |
| a10 | FLV / H.264 / AAC | 278 frames |
| a11 | MKV / HEVC **10bit** / AAC | 281 frames |
| a12 | MOV / **ProRes** / PCM | 281 frames |
| a13 | TS / **MPEG-2** / MP2 | 280 frames |
| a14 | MKV / non-standard frame rate after frame extraction | 42 frames (8.57fps × 5s, as expected) |
| a15 | MP4/H.264+ **Rotate metadata 90°** | 281 frames (but direction is ignored, see §4) |
| a16 | MKV / H.264 + **Embedded SRT/ASS subtitles** | 281 frames (subtitle track ignored, see §5) |
| a17/a21 | MKV multi-track (AAC 2ch + AC3 5.1) | 281 frames (only audio track 1 is used, see §4) |
| a18 | MKV / **AV1**(dav1d) / AAC | 283 frames |
| a19 | MKV / **HEVC HDR PQ** / AAC 5.1 | 30 frames (1s footage) |
| a20 | MP4 / H.264 / **AAC 5.1** | 281 frames |

## 2. Derived matrix: 19/22 passed, category 3 rejected

Each item `--export-out … --max-frames 12 --no-nr --no-sr --no-fg`(HDR Plus `--hevc`), 
determination `exit=0` And the output is checked with ffprobe:

| result | material |
| --- | --- |
| ✅ Export H.264/H.265 normally | a1/a2/a3/a4/a5/a8/a9/a10/a11/a12/a13/a15/a16/a18/a19(HDR Main10)/a20(5.1)/a21/HLG 1080p/4K60 H.264/HEVC 1080p |
| ❌ **AVI (a7)** | preflight `CFR rejected … no timestamp-consistent rate candidate`. The timestamps of the first few frames of this AVI are 0 / 50 / 66.7 / 83.3 / 100 ms (interval min 16.666, max 50ms, 3 types), which is not strictly CFR |
| ❌ **Non-standard constant frame rate (a14, 8.57fps)** | Also dead in preflight: CFR candidates are only NTSC files such as 24/25/30/48/50/60/100/120 and 24000/1001. **Frame rates that are not in the table will be rejected** (mobile phone 15/10fps, screen recording 8.57fps, and animation 12fps will all be affected) |
| ❌ True VFR (uneven timestamps) | Similar paths have been covered by a14/a7; intermediate jumps will still be `export-timeline` Rejected (the last frame tolerance only covers the last 3 frames, see the 2026-09-16 export repair document) |

**Compatibility Note (not a failure, but worth knowing)**: PCM (a6/a12) and MPEG Layer 2 (a13) audio is copied **as is**
into MP4 (`pcm_s16le` / `mp3` Label). We can figure it out ourselves, but third-party players have poor PCM-in-MP4 support;
Our export verification only verifies **video** frame by frame, not audio playability.

## 3. 4K HEVC playback fails (the most important discovery this round, has nothing to do with MKV)

test `out/format-matrix/seek-4k-hevc-2s.{mp4,mkv}`(NVENC encoded 4K HEVC) vs.
**We exported it ourselves `out/hdr-audio-fixtures/export-4k-nr-vsr-fg.mp4`**: 

```
[ERROR] [media] decoder: send_packet failed code=-22 text=Invalid argument
[WARN ] [source-file] D3D12VA first-frame fallback to software reason=send-packet-error
[ERROR] [gpu-timestamp] query heap hr=0x887A0005        (DXGI_ERROR_DEVICE_REMOVED)
[ERROR] [gfx-util] upload buffer alloc failed size=4 hr=0x887A0005
→ smoke frames=0 failed=true (the entire session hangs)
```

Boundaries and attribution (all measured on this machine, driver 32.0.16.1656 / RTX 5070):

- Use **system ffmpeg to follow the same D3D12VA path** to decode the same file: `hardware accelerator failed to
  decode picture` + `Could not create the texture` - **Also failed**, so not Veyra's decoding
  The integration is wrong, but this hardware decoding path fails to process the code stream on this machine.
- **The software decodes the same file normally** (`ffmpeg -i … -f null -` exit 0; Veyra export path uses software decoding 12 frames
  Export + frame-by-frame verification passed).
- Item-by-item reduction: 4K HEVC fails regardless of 8bit/10bit, with or without B frames; **1440p / 1080p HEVC is normal**;
  4K **H.264** OK.
- Key comparison: 4K HEVC (Main/L5.0/including B frames) generated by **x265 can hardware decoding **, 4K HEVC generated by NVENC
  (Same as Main/L5.0) No → The difference lies in the code stream details of NVENC, not the resolution/grade itself.
- Use old bag `E:\App\Veyra-1.3.1beta-win64-portable\Veyra.exe` Retest the same file: **Same failure**
  → It is not a regression introduced in this round of changes.

Impact: **The 4K HEVC files we exported using NVENC cannot be saved on this machine**; fans transfer 4K HEVC to each other
Exports may also be stepped on. It needs to be reproduced on other machines (other drives/other 40/30 series) to confirm whether it is the driver side or the common side.

## 4. Other real-life issues

- **Rotation metadata ignored**:`a15-rotated90.mp4`(Pixels 1920×1080 + `rotate=90`) plays normally but the direction
  constant;`--smoke-save` The captured frame is still 1920×1080. Videos shot vertically on a mobile phone will be displayed horizontally, and they will also be horizontal after exporting.
  (Exported files without rotation metadata).
- **Only use the first track for multiple audio tracks**:`a21-multi-track.mkv`(AAC 2ch + AC3 5.1 + SRT + ASS) Playback Log
  `[audio] audio stream idx=1 codec=aac`;The export output is also `aac,2ch`. **No track selection UI**,
  5.1 AC3 rail is completely ignored (a disadvantage for PS5/home theater users).
- Embedded subtitle tracks (SRT/ASS) are not read and do not affect playback (see §5).

## 5. MKV jump (user feedback "stuck for half a minute") troubleshooting

Driver script:`out/format-matrix/run-seek.ps1`(PostMessage sends VK_RIGHT, +10s each time; the progress bar itself
Cannot be driven with external messages because the 250ms UI timer will write it back to the playback position). The data captured comes from ready-made
`[seek-latency]` log(`drainAndDemuxMs` = Empty + decapsulation time-consuming;`firstPresentMs` = to target frame
true on-screen;`decodedToTarget` = number of frames skipped from keyframe decoding to target).

| material | GOP | container | special effects | firstPresentMs | decodedToTarget |
| --- | --- | --- | --- | --- | --- |
| seek-hevc-2s | 2s | **MKV** | close | 17–62 ms | 8–61 |
| seek-hevc-2s | 2s | **MP4** | close | 14–64 ms | 8–59 |
| seek-hevc-2s | 2s | MKV, **cut off the tail index** | close | 22–57 ms | 8–60 |
| seek-hevc-2s | 2s | MKV | **NR+SR ON** | 25–56 ms | 8–59 |
| seek-hevc-20s | **20s** | MKV | close | **89–300 ms** | 113–423 |

Conclusion: **On this machine, MKV jump is no slower than MP4** (same content, same encoding, 20 – 60 milliseconds);
When the key frame interval is increased to 20 seconds, it is only 0.1–0.3 seconds; there is no index and NR+SR is turned on, which does not change the conclusion.
The code side also confirmed: the frame "decoded to target" after the jump is in `EngineController` Line 803
`if(pts+0.1<discardBefore)continue;` **Discarded before entering the enhancement image**, so only decoding time is spent,
No time spent on NR/SR/frame generation.

Where did those 30 seconds come from? Sorting by possibility, you need to confirm with user logs (it is just a guess to draw a conclusion now):

1. **His files are decoded by software** (in his log `[source-file] opened … hw=true/false` Visible at a glance).
   software decoding 1080p60 HEVC ≈ 60–150fps, skipping 2 seconds of GOP is 1–2 seconds; GOP of 30 seconds is 15–30 seconds ✓ Most similar.
2. **GOP is extremely long** (30-120 seconds per key frame for some recordings/streaming files), which can be tens of seconds with software decoding.
3. **Slow storage** (external disk/network disk/mechanical disk): It takes tens of MB of random data to be read from key frames to the target.
4. **The graphics card is occupied by its own NR/SR/frame generation**, or** hardware decoding failed on this code stream and went away §3 that "device was removed"
   Path ** (In that case, it is not slow, but the whole game hangs after getting stuck).

To locate, the user only needs to provide two lines of logs:`[source-file] opened … hw=?` and
`[seek-latency] request=? firstPresentMs=? decodedToTarget=?`(as well as
`[seek-latency] … drainAndDemuxMs=?`). like `drainAndDemuxMs` Large → Decapsulation/storage surface;
like `decodedToTarget` Big and `firstPresentMs` ≈ `decodedToTarget / decoding speed` → Decoding surface;
If stuck `failed=true` → Equipment removal surface of §3.

## 6. Subtitles (current status, code shall prevail)

- **Only supports plug-in SRT**:`loadSrt` parse `HH:MM:SS,mmm` SubRip;UTF-8(BOM)/UTF-16LE;
  The upper limit is 8MB / 50,000 items. Loading dialog filters are hardcoded `*.srt`. 
- **Auto-loading with the same name: Yes**.`openFile()` When opening a video, it will automatically try the same directory with the same name. `.srt`
   (`path.replace_extension(L".srt")`). This solves "the files don't match", but not the timeline.
- **MKV embedded subtitles: not supported**. The embedded SRT/ASS track (a16/a21) can play the video normally, but the subtitle track cannot be read at all.
  There is no subtitle track selection in the interface. The decoder for PGS/DVB graphics subtitles is not compiled into our FFmpeg at all.
- **Timeline Alignment/Delay Adjustment: None**. There is neither manual ±millisecond offset nor ffsubsync/alass kind of
  Automatically align according to audio fingerprints ("Automatically align videos with individual subtitle files" currently only relies on file name matching and cannot modify time offset).
- Rendering: only one text overlay + font size 22/28/34 three-way switching; no font/color/stroke/stroke shadow/position/
  Background bar/bilingual/style (ASS effects are not supported at all).
- Export: Subtitles are not burned or encapsulated (as stated on the export panel), and screenshots do not contain subtitles.
- Performance pitfalls:`subtitleAt()` Linearly scan all cues per frame (50,000 comparisons per frame at 50,000), long subtitle files
  Will cause unnecessary CPU overhead.

## 7. Suggested subtitle functions (sorted by cost-effectiveness, waiting for user approval)

1. **Subtitle delay fine-tuning (±10s, ±50ms step) + shortcut keys** (`Z`/`X` etc.): the cheapest and most salvageable
   The urgent need for "subtitles not matching" covers 80% of complaints.
2. **ASS/SSA support (libass rendering) + basic style**: A large number of animation/film and television subtitles are ASS; now they can’t even be read.
   To import libass (ISC licensed, statically linkable).
3. **MKV embedded subtitle track reading + subtitle track selection menu**: SRT reads the text track directly; ASS passes it to libass;
   PGS/DVB requires graphics subtitle decoding + overlaying (large workload, and requires FFmpeg to be compiled into the corresponding decoder).
4. **Multiple subtitles displayed at the same time (bilingual)**: Just needed for foreign language films/English learning scenes, two tracks occupy one line each.
5. **Subtitle automatic matching + download**: When opening the video, search and download by file name hash/title to OpenSubtitles
   (Internet connection and privacy instructions required).
6. **Automatic alignment of timeline (audio fingerprint, such as ffsubsync/alass idea)**: truly "align external subtitles with video",
   But to run offline alignment (a few seconds to tens of seconds), it is recommended to do "manual triggering".
7. **Style customization**: font/font size/color/stroke/shadow/bottom distance/background bar; follow the system font fallback (China, Japan and Korea).
8. **Audio track selection** (incidentally): Multi-audio track MKV/TS now only uses the first one, 5.1 users will scold; and subtitle track selection
   A set of "Track" menus can be shared.
9. Small optimization: cue uses binary search/indexing (smoothly reducing the per-frame overhead of long subtitle files).

## 8. Not done this round

- No product code has been changed, and any issues in §3/§4/§5 have not been modified (the user explicitly requested that only testing and checking be done).
- 4K HEVC hardware decoding failure has not been reproduced on other graphics cards/drivers; no feedback from users has been obtained `seek-latency` log.
- Not tested on AMD/Intel machines (this machine only has N cards).
