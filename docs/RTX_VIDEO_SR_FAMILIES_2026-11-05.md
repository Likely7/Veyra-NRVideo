# RTX video super resolution three versions (standard/high bit rate/streaming media) and dual super resolution (2026-11-05, Claude)

## User requirements and current status

- **Round 1**: "Add Video Super Resolution and RIFE to the software and open a new branch to do it."
- **Round 2 (Current Range)**:
  - "The entire RIFE was deleted because the VFG patch of the 30 series has been connected before";
  - RTX's new video super resolution is integrated into "high bit rate for high bit rate, streaming media for streaming media, and then select the gear therein";
  - The original 1234 gears are changed to low, medium, high and super high;
  - Dual super resolution adapted to high bit rates and streaming media.

| project | content |
|---|---|
| branch | `claude/vsr-rife-20261105`, based on main `8eda262`, independent working tree `worktrees/claude-vsr-rife-20261105`;The branch name retains the writing method of the first round |
| state | Claude work has been archived as `ba00ce3`, Integrated into local main on 2026-11-05, see [Integration Record](MAIN_INTEGRATION_2026-11-05.md); Not pushed, not released, not packaged. The following descriptions such as "not in main" retain the original construction time point. |
| receipt | `E:/项目/Veyra/reports/claude-vsr-rife-20261105/FINAL.json` |
| Manual test entry | `E:/项目/Veyra/tests/claude-vsr-rife-20261105/Start RTX video super resolution test.cmd`(Private configuration, logs, temporary directories; running directory is private `tests/claude-vsr-rife-20261105/app`) |

- **Preliminary research**:`E:/项目/Veyra/reports/claude-video-sr-fi-survey-20261105/FINDINGS.md`. 
- **Codex’s shared construction tree and shared run directory** `tests/claude-sr-stage-20261028/app` None moved.

## Why delete RIFE

- **User Measurement**: RIFE 2X at 4K 30 fps is estimated to take 35–40 ms per frame pair, exceeding the 33 ms budget and some frame pairs are rejected.
- **Native supplementary test**: Export serial and the extra time for each source frame is as follows.

  | Frame generation | 1080p | 4K |
  |---|---|---|
  | VFG Medium | +2.2 ms | +6.6 ms |
  | VFG high | +15.1 ms | +13.2 ms |
  | RIFE | +9.0 ms | +32.1 ms |

- ** image quality **: RIFE 25.08 dB for 60 fps true, 25.36 dB in VFG, RIFE not dominant.
- **Applicable scope**: RIFE was originally only meaningful for 30 series without VFG; 30 series VFG is compatible with Codex in `codex/vfg-ampere-20261102` (`edad6e9`) is completed. **It is not in main, nor in this branch**; both sides have been changed `EffectAvailability.h`, `Hardware.cpp`, `i18n/catalog.json`, pay attention when merging (`ampere` fields and "GeForce RTX 30" judgments have been written the same as this branch).
- **Code processing**: All code of RIFE has been removed: workers, protocols, backends, shaders,`PairFrameGenerator` Interface, frame generation backend value 5, interface, nodes, presets and translations. All frame generation related files are returned to main, and VfgBackend has not been changed.
- **Downloads and dependencies remain on local machine, not deleted** (approx. 1.6 GB):
  - `downloads/claude-vsr-rife-20261105` (1.1 GB); 
  - `deps/claude-vsr-rife-20261105` (241 MB); 
  - `build/claude-vsr-rife-20261105/bench`(247 MB, benchmark program).

  Deletion is decided by the user. The RIFE runtime component (343 MB copy) in the test program has been removed.

## Changes visible to users

- **"Super resolution algorithm" drop-down** is changed to: DLSS SR, RTX video super resolution · Standard, RTX video super resolution · High bit rate, RTX video super resolution · Streaming media, FSR.
- **"Gear"** (formerly "Quality 1/2/3/4") changed to "Low/Medium/High/Extra High".
  - Streaming media has only two modes: medium and ultra-high: the SDK only has two modes: 21 and 23.
  - The gear is retained when switching between the three versions; when switching from outside streaming to streaming, low/medium corresponds to medium, and high/ultra high corresponds to ultra high.
- **Dual super resolution **All three versions can be opened.
  - The second super resolution has its own "second super resolution algorithm" (three versions are available, which can be different from the basic one) and "second super resolution gear".
  - Any combination can be run. For example, streaming media first cleans up compression traces, and then uses a high bit rate to retain details.
- **"super resolution" is retracted to "**(supersampling). All three versions can also be used.
- **Card Summary** Example: "RTX video super resolution · streaming · 4K→1080p→4K · medium/high bitrate ultra high".
- **Only zoom in for high bit rate and streaming media**: It will not run when the video source has reached the target size, and there will be a prompt under the super resolution area "Please use standard for same size restoration". Only the standard version will be repaired to the same size.
- **Availability**: Standard requires RTX; high bitrate requires RTX plus Video Effects runtime; streaming also requires RTX 30 and newer.

## design

- **Storage value remains unchanged**, following the SDK numbers: standard 1–4, high bitrate 16–19, streaming 21/23, DLSS 0, FSR 5.
  - New `VideoSrFamily` and `videoSrFamily / videoSrTier / videoSrQualityFor / rtxVideoSr / ngxVideoSr`. 
  - Original `srStageBackend` It only means standard, change the name `ngxVideoSr`. The judgments of double, oversampling, and first drop are used instead. `rtxVideoSr`(three versions).
- **Interface Bridge** Newly added `srAlgorithmOf / srTierOf / srQualityFor / srTierChoices / srQualityLabel`. 
  - Algorithm id:`rtx` / `rtx-hb` / `rtx-st`, DLSS and FSR still use numbers.
  - These functions are shared by lists, nodes, and summaries that save presets.
- **Select the runtime library for each super resolution**:
  - last use `dualSrQuality`(double) or `videoSrQuality`;First time (double only) use `videoSrQuality`. 
  - The standard is NGX; high bit rate and streaming media are each one `VfxSrBackend` Example.
  - NGX is created only when standards are used.
  - When two NGX instances share a creation key, the original reuse rules apply.
- **Video Effects Handover**: Copy in → Submit → Queue Signal → CUDA Run → Queue Wait → Copy out the next command list in the same slot, there is no CPU waiting on the queue of the graph.
  - CUDA streams must be blocking streams: VideoSuperRes has some work queued on the old default stream; non-blocking streams will read old input and output incorrect frames. The first round has been fixed, see below.
- **The first time when double is Video Effects but not amplified** (the video source has reached the basic target): the first time the result is a direct copy of the video source. Log as `firstRuntime=copy`. 
- **Video Memory Access**:
  - Counted into the shared input and output buffers of each super resolution of Video Effects;
  - When doubling or supersampling, 256 MiB is reserved per loaded model (one share for NGX and one for each Video Effects instance). This is an estimate, not a measured SDK peak.
- **Set availability check** also overrides the second super resolution version.

## persistence

- **Set Preset** (PresetStore): Write v35 when 16–23 is used in basic or second super resolution, otherwise keep the original version (standard dual is still v34).
- **Preset Library** (v18) and **Mode Session** (v13): written when using 16–23 `.video-ai` For attached files, the bytes of the old file remain unchanged, and the old version still reads the old file.
- **Export worker protocol unchanged**: new values do not change field layout.

## Dependencies (without entering Git)

- **Runtime Library**: High bit rate and streaming media needs `runtime/nvidia-vfg` inside `nvVFXVideoSuperRes.dll` and `nvngx_vsr.dll` 1.8.3.0, from `deps/vfg-python-20261003/nvvfx/libs` (`nvidia-vfx` 0.2.0.0, SDK 1.3.0, which is also the source of the existing VFG runtime).
- **Relationship with original standard super resolution**: Experimental area `runtime/experimental/nvngx_vsr.dll` 1.6.0.0 is for use by the standard (NGX), and the two have no influence on each other.
- **These two files have not been included in the packaging manifest** (42 KB and 56.4 MB).

## Verification (native RTX 5070, compute 12.0, 2026-11-05)

Material: There are only synthetic test images in the project, so I made a panning video using real game screenshots in the warehouse and placed it `tests/claude-vsr-rife-20261105/media`(720p and 540p, plus 60 fps true).

### Export probe `veyra_video_ai_export_probe`(60 frames per group)

- **Result**: All ok, the output frame number and size are correct.
- **Check method**: Output aligns the source frame frame by frame (grayscale 320×180 MAE to see if it is more similar to adjacent frames).

| combination | actual runtime library | output | Deviation from source frame | staggered frame |
|---|---|---|---|---|
| Standard Ultra High, 720p → 1440p | NGX | 2560×1440 | 2.38 | 0 |
| High bit rate: ultra high, 720p → 1440p | Video Effects | 2560×1440 | 2.28 | 0 |
| Streaming Ultra High, 720p → 1440p | Video Effects | 2560×1440 | 5.13 | 0 |
| Dual: High Bitrate Ultra → 1080p → Streaming Ultra | VFX + VFX | 3840×2160 | 4.26 | 0 |
| Dual: Standard Ultra High → 1080p → High Bitrate Ultra | NGX + VFX | 3840×2160 | 2.32 | 0 |
| Dual: High Bitrate Ultra → 1080p → Standard Ultra | VFX + NGX | 3840×2160 | 2.31 | 0 |
| Double: Standard → Standard (Return) | NGX + NGX | 3840×2160 | 2.41 | 0 |
| Supersampling: high bit rate medium, 4K then scaled back to 1440p | Video Effects | 2560×1440 | 2.21 | 0 |
| Dual: 4K source, high bitrate → 1080p → streaming medium | Copy + VFX | 3840×2160 | 3.42 | 0 |

### Time consumption in each mode (1080p → 4K, total time for each frame of serial export; decoding and encoding are the same, only the difference is seen)

| Version | Low | 中 | high | super high |
|---|---|---|---|---|
| standard | 7.1 ms | 7.3 ms | 7.3 ms | 8.6 ms |
| High code rate | 6.9 ms | 6.9 ms | 8.1 ms | 12.2 ms |
| streaming media | — | 7.3 ms | — | 12.4 ms |

- Screen comparison:`reports/claude-vsr-rife-20261105/sr-modes-labeled*.png`. 
- High bitrate preserves fine textures; streaming media cleans the strongest and may enlarge fine textures; standard is somewhere in between.
- The test material is a photo taken of the monitor with fine vertical lines. Please refer to the user's own actual photo source.

### actual interface

- **New clamp `scripts/acceptance/sr-families-ui.qml`**: Private run script `tmp/claude-vsr-rife-20261105/ui_runner.py`,and `sr-stage-ui.py` The same Loader injection, but with this task's private test program.
  - cover:
    - Standard → High bit rate retention gear → Medium → Streaming media (only medium/ultra high);
    - Open dual → change to high bit rate for the second time → change to low → change the basic code rate back to standard;
    - Card summary.
  - Result: All 15 checks passed, no errors, no QML errors.
  - screenshot:`tests/claude-vsr-rife-20261105/sr-families-ui.png`. 
  - There are actually three dual combinations in the log: "streaming media + standard", "streaming media + high bit rate" and "standard + high bit rate".
- **Original return fixture `dual-sr-ui.qml`**(only changed the summary assertion to the new format): 1080p source, all 21 checks passed. Covers regular 8K, 8K→4K Oversampled, Dual, Node Dual 8K, and 4K Dual + NR + VFG.

### Unit and regression testing

| test | result |
|---|---|
| new `veyra_video_ai_settings_tests` | 240 / 0 (gear mapping, checksum, actual plan for double/supersampling, three storages and old file protection) |
| VFG settings | 683 / 0 |
| Effect availability | 72 / 0 |
| Effect chains, preset libraries, NR model setup, UI contracts | Pass |
| translate | 0 failed;`extract.py --check` Missing 0 |
| QtQuick | 132 / 0 / 1 |
| frame generation settings integration (two modes) | 16 / 0 each |

## Not verified / known limitations

- **Hardware**: Only tested on this machine's RTX 5070; not tested on 20/30/40 series, laptops, or multiple graphics cards.
- **HDR/PQ content**: Not verified with Video Effects super resolution (using existing RGBA8 proxy).
- **Same size fix**: High bit rate and streaming media are not available (SDK amplification mode), only standard is available.
- **Packaging and Authorization**: The new runtime library is not added to the packaging list; redistribution is handled from the same source as the existing VFG runtime library and needs to be checked before release.
- **Video Memory Reservation**: This is an estimate, not a measured SDK peak.
