# frame generation 60 Hz repair and rework: delay does not increase (2026-11-01)

> Follow-up: The user authorized the merge on 2026-11-01, and the corresponding changes to this article have been submitted as is`6e79a5e`And fast forward local main. Merger inspection and continued interview [MAIN_INTEGRATION_2026-11-01.md](MAIN_INTEGRATION_2026-11-01.md). "Not merged/not submitted" etc. below are the construction status at that time; the performance and untested boundaries are still understood according to the original evidence and have not been pushed/released.

After reading the associated problems fixed in 10-31, the user requested: "Fix all of them and maintain low latency. The increase in latency is unacceptable to me." Later, he asked that "the VFG problem also needs to be solved" and adjusted the local monitor to 60 Hz for me to retest.

branch `claude/fg-no-latency-growth-20261101`, based on main `13016a8`. Not merged, not pushed, not released. The evidence is `E:/项目/Veyra/reports/claude-fg-sidefx-20261101`, the table is one of `hz60-summary.txt`. 

## removed

Edition 10-31 (`docs/FG_60HZ_PACING_2026-10-31.md`) by waiting for dropped frames, all of these are undone:

- When the automatic mode is close to the refresh rate, it will change to a frame queue (`automaticQueueWanted`, status text and description in the prompt). This also takes away the bug of waiting for objects to be rolled back.
- Generate frames under vertical synchronization and wait until the next frame expires (`liveGeneratedCapacityExpired`). 
- Lateness tolerance and VFG budget relaxed to 16.2 ms (`liveGeneratedGrace100ns`, `graceMs`), which is the source of the 29–32 ms flip region.
- `displayFgOutputFits/Near`, `kDisplayFgNearRatio`, `[fg-near-refresh]`. 

## current rules

| item | rule | scope |
|---|---|---|
| render anchor | Source PTS plus tracked offset (`LiveArrivalSmoother`), second order, the clock difference has no lag and is advanced by 0.5 ms. A single outlier retracement does not move the baseline, and two consecutive ones on the same side will follow it. | Physical and screen capture, in-image frame generation. Streaming, content deduplication, XeSS unchanged |
| Admission and Expiration | budget and `LivePairLatency` Still press callback; generate frame expiry press "smooth expiry or callback to whichever is later + 10 ms" | Same as above |
| Vertical sync capacity wait | `min(interval/2, clamp(2-(interval-5)/12, 1, 2))`: 60 Hz 2X about 1 ms, high brush MFG is still the original 2 ms rule | Same as above; other sources still `min(2, interval/2)` |
| VFG automatic regulation (interface switch, on by default) | The generated frame of this pair of frames will not catch up with the refresh (`liveFramesShareRefresh`) or when the budget is insufficient, switch to the next model: high → medium, medium → low | Real-time 2X, physical and screen capture, video memory budget margin ≥4.3 GB. Variable refresh and allow tearing only keep the budget line. Low range and 3X or above switches are grayed out |
| VFG cost | After the selected model has not been run for 1 second continuously, the first 2 times of pressing the preheat sample will be recorded. After detection failure, try again after 2, 4, or 8 seconds. | Real-time VFG |

`VEYRA_TEST_LEGACY_LIVE_PACING=1` Reinstatement of pre-10-31 rules.

User request: "If you want this function, put it in the VFG parameters and call it VFG automatic regulation." There is a switch under "VFG Quality" on the list page and node page (`EnhancementSettings::vfgAutoRegulate`), it exists in the interface preferences like "DLSS Performance Mode" and does not enter the default setting. The second model is not loaded after closing and does not take up that ~1.9 GB. Switching will rebuild the frame generation graph, and the frame rate will briefly drop for a few seconds, just like changing the VFG quality. For test program `VEYRA_TEST_VFG_NO_AUTO_REGULATE=1` Turn it off.

At the same time, according to user requirements, the "Automatically identify content rhythm" in "Content Rhythm" was renamed to "Remove duplicate frames automatically" (en: Remove duplicate frames automatically). Only the text is changed, and the behavior and archive values remain unchanged. The title of the line "Content Rhythm" remains unchanged.

New log:`[live-anchor]`, `[vfg-fast]`(How many pairs were run for each of the two models, and how long did each take),`[vfg-probe]`, `[display-latency] replacedAtLeast`, `[fg-drops]`. 

## Why VFG high-end loses 20–30%

The generated frame must be calculated after B arrives. The upper limit of the presentation time of the real frame is an input interval plus basic processing. So when the model takes more than half the input interval (16.7 ms at 30 fps), the interval between the generated frame and the real frame is shorter than one refresh. The 5060 Ti runs high gear in about 23 ms, and the gap between two frames is only about 7–10 ms. When the phase falls in the interval between two frames without refreshing, the real frame is replaced by the generated frame, and the picture drops to 30 fps for a few seconds, looping with the 16.5 second beat rate.

The ratio of dropped frames is approximately equal to `(refresh interval - interval between two frames) / refresh interval / 2`, which is consistent with the actual measurement. You can keep it by waiting for the next refresh, but the real frame has to wait for up to one more refresh. This is the increase in the rejected delay. So switch models instead: mid-range is about 4–5 times faster, and in these phases it’s too late.

## Real 60 Hz measured

Conditions: The native RTX 5070, 2560×1440 screen is adjusted to 60.000 Hz (adjusted by the user). The 4K source is sent in according to the capture card rhythm: its own clock bias is 800 ppm, callback jitter is 1.9 ms, and adaptive phase. Output 59.7/s, 14 seconds per round. "5060 Ti speed" is 9.4 ms for high-end and 2.8 ms for mid-range on the VFG worker thread, resulting in a frame ready of 26 ms, consistent with the field log.

Automatic mode:

| gear | rule | Display frames/second | Worst second | Real frame rendering average/P95 (from capture clock line) ms | callback → render P95 ms |
|---|---|---|---|---|---|
| High end, 5060 Ti speed | old | 43.0 | 31 | 34.04 / 37.65 | 34.43 |
| | New, without fast model | 41.3 | 30 | 33.54 / 34.30 | 36.33 |
| | new | **59.2** | 57 | 33.53 / 34.30 | 36.32 |
| High-end, native speed | old | 56.7 | 49 | 34.05 / 37.62 | 34.43 |
| | new | **58.5** | 55 | 33.53 / 34.36 | 36.31 |
| Mid-range | old | 57.6 | 53 | 22.27 / 25.59 | 22.52 |
| | new | **58.8** | 52 | 21.73 / 22.33 | 24.51 |

Vertical sync:

| gear | rule | Display frames/second | Worst second | Real frame rendering average/P95 ms | Present→Scan P50 ms |
|---|---|---|---|---|---|
| High end, 5060 Ti speed | old | 58.2 | 55 | 37.12 / 44.01 | 14.61 |
| | new | **60.0** | 60 | 33.54 / 34.34 | 8.38 |
| Mid-range | old | 59.0 | 57 | 22.31 / 25.64 | 9.22 |
| | new | **59.8** | 59 | 21.75 / 22.52 | 7.62 |

- In the high-end 5060 Ti speed round, the selected model ran 118–128 pairs, the fast model 235–246 pairs, and the budgeted 60 pairs were used at launch. Native speed is only 24 pairs (plus 60 pairs to boot).
- Real VFG super budget (4K super resolution + high end + 8X, 320 Hz): failed detections retry in 2, 4, 8, 8... seconds; evaluate 37→20 groups in 40 seconds at 60 fps, rendering P50/P95 17.37/18.32→16.84/17.23 ms. This result is from a previous version of the accelerated model; 8X does not load the accelerated model.

"Display frames/second" for automatic mode comes from `[display-latency] samples`, is the lower limit.`replacedAtLeast` The situation of "real frames replacing late generated frames" cannot be caught, and it can no longer be counted as dropped frames.

## cost

- **Upscale is no longer always upscale. ** About two-thirds of the pairs on slow graphics cards use mid-range, switching in sections with the beat frequency. Fast graphics cards are basically unaffected. There is no verification whether the switch is visible to the naked eye.
- **Video memory is about 1.9 GB more** (native 3973→5834 MB). If the budget margin is less than 4.3 GB, it will not be loaded and will return to running only the selected model. Loads 0.2–0.5 seconds longer.
- **The software's own "callback→render" P95 is about 2 ms high. ** The callback time itself is jittery, and frames arriving in advance have to wait for the baseline. Calculated from the capture clock line, P95 is about 3 ms lower, and the average is 0.5 ms lower. It's a caliber difference, but the numbers on the interface do get bigger.
- The mid-range in automatic mode will also lose about 1.5% (58.8/59.7), which cannot be saved when the callback is late and exceeds the time saved by low-range.

## Other 320 Hz results (fix one round before jitter hook)

- Windowed capture without injected jitter, 22 groups × 3 times: Capture → Presenting P50 low 0–0.6 ms, P95 flat or lower (worst high 0.04 ms).
- The first two sets of data with jitter are invalid: the hook is idling on the engine thread, blocking the scheduler. The P99 difference doesn't count either, with about 13 frames at the beginning of each round being 10 ms slower, both for old and new rules. The whole round after repair was not run, only 1 set was completed: capture → presentation P50/P95 24.39/28.09 → 23.70/25.31, callback P95 20.97 → 22.08.

## return

60 Hz screen: cpu2 12/0, QtQuick 123/0/1 skipped, no QML errors on startup, lifecycle 2/0, gpu 20/0 (VFG, DLSS 6X, FSR, XeSS, overload). live 5/1:`--source-gap` The EOF snapshot failed, and the same item was passed only once out of three times on the unchanged main. 2715 translations with no missing items. The RX 7000 / lmxxf contract has not been rerun and the NR code has not been touched.

Switching and renaming: the real program is launched twice (private configuration). On by default; high-end 2X is available, low-end and 4X are grayed out; it is still off after turning it off and restarting; new names are displayed in both Chinese and English; no QML errors, screenshots `reports/claude-fg-sidefx-20261101/ui-edit.png`. During operation, each operation of on, off, and on was successful. The fast model was loaded twice and the graph was built three times in the log. The switch screen has been adjusted back to 320 Hz by the user: fast models are loaded when on and not when off. The switch on the node page only verifies that the page can be loaded, not clicked. After re-running cpu, cpu2, qml, smoke, and lifecycle, all passed; gpu and live were not re-run. This time, only setting fields and judgment conditions were added.

## Not verified

- **No real capture card and RTX 5060 Ti. ** "5060 Ti speed" is an artificial delay, the basic processing is not slowed down, and the interval between two frames is shorter than field (7 ms vs. 10 ms).
- In the field log, the phenomenon of a single high-speed of 39.6 ms in full screen mode cannot be reproduced on this machine. If the graphics card is still downclocked when running a fast model, high-end recovery may be slower, resulting in more mid-range use and no dropped frames.
- Image quality jump when switching between selected model and fast model.
- There are no fast models running on variable refresh screens and 144/240 Hz.

## rerun

`E:/项目/Veyra/reports/claude-fg-sidefx-20261101/tools/verify.py`: `hz60 slow 9.4`(old/new no fast model),`hz60 fast 9.4`, `hz60 plainfast`, `ab plain|field|vfg|vfgfield|vfgover [number of times]`. The video source uses ffmpeg from `nr-1080p30.mp4` Goes to 29.87 fps 4K (see WORKLOG for commands). Environment variables:`VEYRA_TEST_REPLAY_AS_CARD`, `VEYRA_TEST_ARRIVAL_JITTER_MS`, `VEYRA_TEST_ADAPTIVE_SCREEN_PHASE`, `VEYRA_TEST_VFG_DELAY_MS`. 

field look `[vfg-fast]` and `[display-latency] samples`, don’t look at submitting FPS.
