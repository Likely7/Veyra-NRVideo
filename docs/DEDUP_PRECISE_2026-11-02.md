# Automatically remove duplicate frames: tolerate sporadic noise (2026-11-02)

branch `claude/dedup-precise-20261102`, based on main `30337c8`, **Not committed, not merged, not pushed/Release**. User requirements: Revise the "automatic elimination of duplicate frames" according to the investigation conclusion, and make it as accurate as possible; do not automatically turn on the VFG automatic control (do not do item 2 of the original plan); keep the PS5 on, and use the same 30-frame game for actual measurement.

## cause

User 2.1.2 field (Codex monitoring, for troubleshooting see `E:/项目/Veyra/reports/claude-live-monitor-20261102/FINDINGS.md`): 
- Settings are T911 4K60 NV12, VFG High 2X, auto-removal of duplicate frames.
- The 95 seconds that retain more than 32 frames per second only account for 7% of the entire scene, but 83% of the frame generation is skipped before calculation.
- The reason is that repeated frames are judged as new pictures: under the old rules, as long as one component of the entire picture exceeds ±3 levels, it is considered a new picture. A misjudged frame splits the 33 ms frame into two 16.7 ms frames. The VFG is skipped if it cannot fit in the high-end mode, and the rhythm is also messed up.
- There is also a rough judgment of 64×36 brightness points in the picture. After the generated frames are calculated, they are judged as duplicates and thrown away. The still picture shows "30 real + 15 generated = 45 fps".

## Actual measurement: T911 4K60 NV12, PS5 30 frames game

They are all read using ffmpeg original format (dshow NV12 3840×2160@60) when Veyra is closed and the capture card is idle. The original pictures have been deleted after analysis.

1. **5 seconds of raw footage (296 frames)**
   - Duplicate frames: about 15–31% of luminance points differ by 1 level; 12–11 217 luminance points differ by 2 levels, and there are clusters (maximum clump of 33); luminance up to 2 points to 3 levels; chroma up to 2 levels.
   - New Frames: At least 106,000 components exceeded ±3 levels, with a maximum difference of 51–207 per frame, over 92% of which were filmed.
2. **Comparison of two rules on the same batch of screens, 90 seconds online, 5401 samples**

   | rule | Misjudgement (repeated frames are judged as new frames) | Reserved every second |
   |---|---:|---|
   | Old: 1 component out of bounds is considered a new frame | 5 sheets | Occasionally 31–32 |
   | New: No more than 64 out-of-bounds components are still considered duplicates | 0 pictures | Always 30 |

   - The five misjudgments are all with a single brightness difference of 4 levels, and the positions are all at the edge of the white text on the HUD (the cropped image is at `tests/claude-dedup-precise-20261102/lab-90s/crops`). 
   - The actual new frame has at least 113,000 components.
3. **User field log (minimum value per second)**
   - For those seconds with multiple reserved frames, the minimum new frame difference is all ≤47;
   - True new frame minimum 156 (small changes in still images);
   - Completely neutral between 47 and 156.
   - Another 17 seconds retain 60 frames per second, and the minimum difference is always 14: the picture is almost motionless, and only small elements change with each sample (presumed to be a menu running at 60 frames, unconfirmed).

## change

- **`PictureCompare.h`**: Duplicate frames are allowed at most `toleranceFor(number of components) = number of components / 196608` components exceed ±3 levels (63 for 4K NV12, 15 for 1080p, 0 for less than 196608 components, which is the original rule).
  - The reference frame is still the last new frame, so small changes will accumulate, and a new frame will be considered if it exceeds the tolerance.
  - P010 counts by words.
  - 60→30 The same set of screen numbers is used to distinguish the first and second copies, and they are adjusted together.
- **`EnhanceGraph`**: Delete the repeated determination of 64×36 brightness points in the picture, and the two places where the generated frame is marked as invalid based on it. Related fields (`FrameOutputs::contentDuplicate`, `fgDuplicateSuppressed`, `fgBothDisabled`) and delete them together.
  - Reason: 64×36 points cannot capture small real changes, which is inconsistent with deduplication of the entire picture; two identical pictures are inserted into the same picture; the generated frames have been calculated before being thrown, which does not save computing power.
  - The part of the same sample used for scene switching judgment remains unchanged.
- **log**
  - `[content-dedup]` Increase `repeatMaxOver`(The maximum number of out-of-bounds components in repeated frames per second), you can directly see how much margin is left in the tolerance.
  - `[fg-validity]` remove `contentDuplicate=` and `both=` Two fields.
  - `[capture-dedup]` The description text fills in the tolerance.
- **No change**: VFG automatic regulation (it is originally turned off in the user's settings,`vfgAutoRegulate=false`), smooth anchor points in deduplication mode, budget admission, 33 ms statistics, 250 ms status refresh, GPU default priority.

## Verification (RTX 5070, 320 Hz screen)

- **Build**:`veyra_live_timing_tests` 19.8 s; `veyra_qml_ui` and three presentation tests 33.2 s, exit 0.
- **Sequential single test**: Passed all 159 items, 8 more than the original test. New coverage:
  - Under 4K, 1 point difference level 4 and 63 out-of-bounds points are considered duplicates, and the 64th one is considered a new frame;
  - 13×12 small changes (156 components) count as new frames;
  - 14 components flashing back and forth is not a new picture;
  - Small changes are accumulated to 70 components to calculate a new frame;
  - 4K P010 63/64 by words.
- **Real machine comparison**: The private copy set by the user in 2.1.2, open the original URI given by the user's capture dialog box, log frame by frame, 75 seconds each time, and remove the first 12 seconds from the statistics. Older version is 2.1.2 same EXE (`7f9ee826…`), the new version is this branch.

  | | Old version (51 seconds) | New version (57 seconds) |
  |---|---|---|
  | Reserved every second | 30–31, with 2 seconds to 32 | Constantly 30–31 |
  | Duplicate frames misjudged as new frames | 2 cards (only 1 point difference) | 0 |
  | Frames with out-of-bounds points are still judged as duplicates. | not applicable | 86/1735 (30 points max, 7 levels difference) |
  | skip before calculation | 0.58% | 0.29% |
  | Expired and invalid after generation | 0 | 0 |
  | Content fps dropped to 0 | 0 times | 0 times |

  - The new version does not have a second shorter than 30, and there is no static hold, indicating that no real frames are swallowed; the minimum real new frame has 124,000 components.
  - The two times are two different scenes, and the noise in the new version is obviously larger (out of bounds frames account for 5% of the repeated frames), so strictly look at the comparison of the same batch of pictures in the second article above.
- **return**(`tmp/claude-dedup-precise-20261102/verify.py`): 
  - cpu: 14 items passed, and the other 7 items were missing parameters and printing usage exited (same as before);
  - cpu2: 12/12; 
  - gpu: 20/20, no D3D12 bug;
  - live: 5/6. `--source-gap` Failed ("last real source frame is completed and current epoch fully presented"); it also failed on the old main baseline of 10-29, EOS is 1200/1198, which is an original problem.
- **Pre-release catalog** `tests/claude-sr-stage-20261028/app` Replaced with this branch EXE `fb1e3ad7…`, 97 running components are verified to be consistent.

## Unvalidated and borderline

- Tolerance 63 comes from this card and this game: the maximum noise point is 30 points (actual measurement in the new version), the field second-by-second minimum value is 47; the real new frame is at least 156. Noisier scenes than this, or smaller real changes than 156, may still be misjudged. Now `repeatMaxOver` Will write it down.
- Other capture cards, 1080p/1440p, and P010 HDR have not been tested on real machines.
- Content that actually runs at 60fps, VFG High End will still skip frames at 4K due to budget. This item is not changed according to user requirements, and the VFG automatic adjustment will not be turned on by itself.
- Those 17 seconds of "change every sample" are not menus, there is no screen evidence.
- Neither the number of submissions nor the logs equal actual scans of the screen; the user's subjective perception is not verified.

## evidence

- Report:`E:/项目/Veyra/reports/claude-dedup-precise-20261102/` (stage/cpu/cpu2/gpu/live/gap.json, FINAL.json). 
- Actual measurement:`E:/项目/Veyra/tests/claude-dedup-precise-20261102/`(lab-90s sampling and cropping, live-old/live-new logs).
- script:`E:/项目/Veyra/tmp/claude-dedup-precise-20261102/` (analyze_clip.py, analyze_repeats.py, live_dedup_lab.py, live_run.py, live_compare.py, verify.py). 
